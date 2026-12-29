# SPDX-License-Identifier: GPL-3.0-or-later
"""Publishes the current builds and their source to a public GitHub repository.

  branch "updates": update.bin and update-ac.bin (manifest line, signature line, then the zip) and the launcher APK
  branch "main":    the source code, so the repository always matches the newest builds (Animal Company in animal-company)

Git does the signing in: its own window opens in the browser the first time. Nothing here sees a password.
The repository's name is kept in .hyperviper/github.txt as owner/name.
"""
import os, re, shutil, subprocess, sys
from pathlib import Path

import hyperviper_server as hv

SHARED = [".gitattributes", ".gitignore", "CMakeLists.txt", "HyperViper Server.pyw", "LICENSE", "README.md",
          "dev-build.bat", "launcher", "pc", "scripts", "src", "tests"]
SHARED_AC = ["CMakeLists.txt", "LICENSE", "README.md", "build.bat", "build.py", "extern/imgui", "headset", "src", "tests"]
SETTING = "github.txt"


class PublishError(Exception):
    pass


def repository():
    try:
        name = (hv.KEYS / SETTING).read_text().strip()
    except OSError:
        return ""
    return name if valid(name) else ""


def valid(name):
    return re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9-]{0,38}/[A-Za-z0-9._-]{1,100}", name) is not None


def update_url(name):
    return f"https://raw.githubusercontent.com/{name}/updates/update.bin"


def shared_files(root, tops=SHARED):
    for top in tops:
        path = root / top
        for f in sorted(path.rglob("*")) if path.is_dir() else [path]:
            if f.is_file() and "__pycache__" not in f.parts and f.suffix not in (".apk", ".pem", ".keystore", ".pyc"):
                yield f.relative_to(root).as_posix(), f.read_bytes()


def check_private(files):
    """Last line of defence: nothing with a private key or this PC's user folder in it goes public."""
    home = str(Path.home())
    secrets = [b"-----BEGIN " + b"PRIVATE KEY", b"-----BEGIN " + b"EC PRIVATE KEY",
               *(h.lower().encode() for h in (home, home.replace("\\", "/"), home.replace("\\", "\\\\")))]
    for name, data in files.items():
        if any(s in data or s in data.lower() for s in secrets):
            raise PublishError(f"Not published: {name} has private information in it (a key or your user folder's name).")


def ready(builder):
    """A game's finished build, and its source."""
    builder.refresh()
    with builder.lock:  # so the build can't change halfway
        if builder.state != "ready":
            raise PublishError(f"The newest code of {builder.game.title} doesn't compile yet, so nothing was published.")
        ac = builder.game is hv.AC
        source = {("animal-company/" if ac else "") + n: d for n, d in shared_files(builder.root, SHARED_AC if ac else SHARED)}
        return f"{builder.manifest}\n{builder.signature}\n".encode() + builder.zip, source, builder.manifest.split()[0]


def publish(builders, name, log=print, apk=None, remote=None):
    """`builders` has to start with Gorilla Tag's."""
    if not valid(name):
        raise PublishError("The repository has to look like owner/name.")
    source, build, versions = {}, {}, []
    for b in builders:
        update, files, version = ready(b)
        source.update(files)
        build[b.game.published] = update
        versions.append(f"{b.game.title.split()[1]} {version}")
    check_private({**source, **build})
    if apk:
        build["HyperViper-Launcher.apk"] = Path(apk).read_bytes()
    remote = remote or f"https://github.com/{name}.git"
    title = "Build " + ", ".join(versions)
    # The source goes first: a build is never public without its source
    changed = push(builders[0].root / "build/github-main", remote, name, "main", source, title, log, replace=True)
    changed |= push(builders[0].root / "build/github-updates", remote, name, "updates", build, title, log, replace=False)
    log(f"{title} is public. Launchers get it the next time they check." if changed else f"{title} was already public.")


def push(folder, remote, name, branch, files, title, log, replace):
    """Makes `branch` hold `files`. `folder` is only this script's own copy of the branch."""
    env = {**os.environ, "GIT_TERMINAL_PROMPT": "0", "TZ": "UTC"}
    owner = name.split("/")[0]

    def git(*command, ok=(0,)):
        r = subprocess.run(["git", "-c", "core.autocrlf=false", "-c", "core.safecrlf=false", "-c", "commit.gpgsign=false",
                            "-c", f"user.name={owner}", "-c", f"user.email={owner}@users.noreply.github.com", *command],
                           cwd=folder, env=env, capture_output=True, text=True, errors="replace", creationflags=hv.NO_WINDOW)
        if r.returncode not in ok:
            lines = [l for l in r.stderr.splitlines() if l.strip()]
            raise PublishError(f"GitHub: {lines[0] if lines else 'git ' + command[0] + ' failed'}")
        return r

    folder.mkdir(parents=True, exist_ok=True)
    if not (folder / ".git").exists():
        git("init", "-q")
        git("remote", "add", "origin", remote)
    git("remote", "set-url", "origin", remote)
    if git("ls-remote", "--heads", "origin", f"refs/heads/{branch}").stdout.strip():
        git("fetch", "-q", "--depth", "1", "origin", f"refs/heads/{branch}")
        git("checkout", "-q", "-f", "--detach", "FETCH_HEAD")
    else:
        git("checkout", "-q", "--orphan", f"new-{branch}", ok=(0, 128))
    if replace:
        for old in folder.iterdir():
            if old.name != ".git":
                shutil.rmtree(old) if old.is_dir() else old.unlink()
    for path, data in files.items():
        target = folder / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    git("add", "-A", "-f")
    if git("diff", "--cached", "--quiet", ok=(0, 1)).returncode == 0:
        return False
    git("commit", "-q", "-m", title)
    log(f"Sending {'the source code' if branch == 'main' else 'the build'} to GitHub...")
    git("push", "-q", "origin", f"HEAD:refs/heads/{branch}")
    return True


if __name__ == "__main__":  # python pc/publish.py [launcher.apk]
    try:
        publish(hv.builders(), repository(), apk=sys.argv[1] if len(sys.argv) > 1 else None)
    except PublishError as e:
        sys.exit(str(e))
