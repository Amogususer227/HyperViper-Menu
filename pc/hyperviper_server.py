# SPDX-License-Identifier: GPL-3.0-or-later
"""Compiles the menus when their source changes and offers them, signed, to HyperViper Launcher.

Only the answers below exist; no other file on this PC can be requested.
  UDP 47801  "HYPERVIPER?"  -> "HYPERVIPER 47800"   (how the launcher finds this PC)
  GET /update               -> four lines: ready|building|failed, error, manifest, signature
  GET /menu.zip             -> the last good build
  GET /ac/update, /ac/menu.zip   the same for Animal Company
"""
import base64, hashlib, http.server, io, ipaddress, json, os, re, shutil, socket, subprocess, threading, time, zipfile
from dataclasses import dataclass
from pathlib import Path

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

ROOT = Path(__file__).resolve().parent.parent
HTTP_PORT, FIND_PORT = 47800, 47801
KEYS = Path.home() / ".hyperviper"  # outside the source folder, so it can't be shared by accident
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)


@dataclass(frozen=True)
class Game:
    title: str
    target: str          # what CMake builds
    headset: str         # the folder with run.sh and load.js
    zip: str             # what the finished zip is called here
    sources: tuple       # folders that end up in the .so
    path: str            # in front of /update and /menu.zip
    published: str       # its file on the "updates" branch

    @property
    def lib(self):
        return f"lib{self.target}.so"


GT = Game("HyperViper GT Server", "hyperviper-menu", "scripts/headset", "HyperViper-Menu", ("src",), "", "update.bin")
AC = Game("HyperViper AC Server", "hyperviper-animal-company", "headset", "HyperViper-Animal-Company", ("src", "extern/imgui"),
          "/ac", "update-ac.bin")
LIB = GT.lib


def ac_root(root=ROOT):
    """Animal Company's source: inside this folder (as on GitHub), next to it, or in Downloads."""
    name = "HyperViper-Animal-Company"
    for p in (Path(root) / "animal-company", Path(root).parent / name, Path.home() / "Downloads" / name):
        if (p / "CMakeLists.txt").is_file():
            return p


def builders(log=print, root=ROOT):
    """One for each game whose source is here."""
    found = [Builder(root, log)]
    if ac := ac_root(root):
        found.append(Builder(ac, log, AC))
    return found


def signing_key():
    path = KEYS / "update-key.pem"
    if not path.exists():
        KEYS.mkdir(exist_ok=True)
        key = ec.generate_private_key(ec.SECP256R1())
        path.write_bytes(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                           serialization.NoEncryption()))
    return serialization.load_pem_private_key(path.read_bytes(), None)


class BuildError(Exception):
    pass


class Builder:
    def __init__(self, root=ROOT, log=print, game=GT):
        self.root, self.game = Path(root), game
        self.log = lambda m: log(f"{game.title}: {m}")
        self.lock = threading.Lock()
        self.state, self.error = "building", ""
        self.zip = self.manifest = self.signature = None
        self.tried = None  # hash of the source last compiled, whether or not it worked
        self.key = signing_key()

    def sources(self):
        files = [self.root / "CMakeLists.txt", self.root / "LICENSE"]
        files += [self.root / self.game.headset / n for n in ("run.sh", "load.js")]
        return files + [p for s in self.game.sources for p in sorted((self.root / s).rglob("*")) if p.is_file()]

    def fingerprint(self):
        h = hashlib.sha256()
        for f in self.sources():
            data = f.read_bytes()
            h.update(f"{f.relative_to(self.root).as_posix()}\0{len(data)}\0".encode() + data)
        return h.hexdigest()

    def refresh(self, force=False):
        """Compiles if the source changed. Safe to call at any time from any thread."""
        if not self.lock.acquire(blocking=False):
            return  # already compiling
        try:
            source = self.fingerprint()
            if source == self.tried and not force:
                return
            self.state = "building"
            self.log("Source changed, compiling..." if self.tried else "Compiling...")
            start = time.time()
            self.package(self.compile(), source)
            self.tried, self.state = source, "ready"
            self.log(f"Build {self.manifest.split()[0]} is ready ({time.time() - start:.0f}s)")
        except (BuildError, OSError) as e:
            self.tried, self.state, self.error = source if "source" in locals() else None, "failed", str(e)
            self.log(f"Build failed: {e}")
        finally:
            self.lock.release()

    def run(self, *command):
        r = subprocess.run(command, cwd=self.root, capture_output=True, text=True, errors="replace",
                           creationflags=NO_WINDOW)
        if r.returncode:
            text = r.stdout + r.stderr
            first = next((l for l in text.splitlines() if "error:" in l.lower()), text.strip()[-300:])
            # Folder names on this PC are nobody else's business
            for root in (str(self.root), self.root.as_posix()):
                first = re.sub(re.escape(root) + r"[\\/]?", "", first, flags=re.I)
            raise BuildError(first.strip().replace(str(Path.home()), "~").replace(Path.home().as_posix(), "~"))

    def compile(self):
        ndk = Path(os.environ.get("ANDROID_NDK_HOME") or Path.home() / "android-ndk-r29").as_posix()
        if not os.path.exists(f"{ndk}/build/cmake/android.toolchain.cmake"):
            raise BuildError("The Android NDK isn't installed")
        for tool in ("cmake", "ninja"):
            if not shutil.which(tool):
                raise BuildError(f"{tool} isn't installed")
        self.run("cmake", "-S", ".", "-B", "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                 f"-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake",
                 "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-29", "-DANDROID_STL=c++_static")
        self.run("cmake", "--build", "build", "--target", self.game.target)
        return (self.root / "build" / self.game.lib).read_bytes()

    def package(self, lib, source):
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
            def add(name, data):  # fixed dates, so the same source always gives the same zip
                z.writestr(zipfile.ZipInfo(name, (2020, 1, 1, 0, 0, 0)), data, zipfile.ZIP_DEFLATED)
            add(self.game.lib, lib)
            for f in self.sources():
                name = f.relative_to(self.root).as_posix()
                data = f.read_bytes()
                if name.startswith(self.game.headset + "/"):
                    data = data.replace(b"\r\n", b"\n")  # Windows line endings break shell scripts
                    add(f.name, data)
                add("source/" + name, data)
            add("LICENSE", (self.root / "LICENSE").read_bytes())
        data = out.getvalue()
        sha = hashlib.sha256(data).hexdigest()
        # Starting the server again must not make the same build look like a new one
        saved = self.root / f"build/{self.game.zip}.json"
        try:
            old = json.loads(saved.read_text())
        except (OSError, ValueError):
            old = {}
        built = old["built"] if old.get("sha256") == sha else int(time.time())
        info = {"version": source[:7], "built": built, "size": len(data), "sha256": sha}
        saved.write_text(json.dumps(info))
        (self.root / f"build/{self.game.zip}.zip").write_bytes(data)
        # version, build time, size and hash of the zip. This line is what gets signed.
        self.zip, self.manifest = data, f"{info['version']} {built} {len(data)} {sha}"
        self.signature = base64.b64encode(
            self.key.sign(self.manifest.encode(), ec.ECDSA(hashes.SHA256()))).decode()

    def answer(self):
        threading.Thread(target=self.refresh, daemon=True).start()
        time.sleep(0.15)  # long enough to notice a change
        state = self.state
        error = " ".join(self.error.split()) if state == "failed" else ""
        # After a failed build this is still the last good one
        good = state != "building" and self.manifest
        return "\n".join([state, error, self.manifest if good else "", self.signature if good else ""])


def local_address():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        try:
            s.connect(("192.0.2.1", 9))  # sends nothing; just picks the network card
            return s.getsockname()[0]
        except OSError:
            return "127.0.0.1"


def start(builders, log=print, http_port=HTTP_PORT, find_port=FIND_PORT):
    answers = {b.game.path + "/update": b for b in builders}
    zips = {b.game.path + "/menu.zip": b for b in builders}

    class Handler(http.server.BaseHTTPRequestHandler):
        timeout = 20

        def do_GET(self):
            if not ipaddress.ip_address(self.client_address[0]).is_private:
                return self.send_error(403)  # home network only
            if self.path in answers:
                body, kind = answers[self.path].answer().encode(), "text/plain; charset=utf-8"
            elif self.path in zips and zips[self.path].zip:
                body, kind = zips[self.path].zip, "application/zip"
                log(f"{zips[self.path].game.title}: sending the menu to {self.client_address[0]}")
            else:
                return self.send_error(404)
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *a):
            pass

    class Server(http.server.ThreadingHTTPServer):
        allow_reuse_address = False  # on Windows, True would let two copies share the port
        daemon_threads = True

        def handle_error(self, *a):
            pass  # a headset that went to sleep mid-download

    server = Server(("0.0.0.0", http_port), Handler)
    find = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    find.bind(("0.0.0.0", find_port))

    def answer_searches():
        while True:
            try:
                data, who = find.recvfrom(64)
                if data == b"HYPERVIPER?" and ipaddress.ip_address(who[0]).is_private:
                    find.sendto(f"HYPERVIPER {http_port}".encode(), who)
            except ConnectionResetError:
                continue  # Windows reports a previous reply that nobody received
            except OSError:
                return

    def watch(builder):
        while True:
            try:
                builder.refresh()
            except OSError:
                pass  # a file was being saved; try again next time
            time.sleep(2)

    for job in (server.serve_forever, answer_searches):
        threading.Thread(target=job, daemon=True).start()
    for b in builders:
        threading.Thread(target=watch, args=(b,), daemon=True).start()
    return server, find
