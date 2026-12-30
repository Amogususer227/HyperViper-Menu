# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds HyperViper for the Steam version: python steam/build.py [game folder]
Makes build/steam/HyperViper.dll and build/steam/HyperViper Steam Launcher.exe, which has the DLL inside.
Needs the .NET SDK, and the game with BepInEx: the DLL is compiled against your own copy of both."""
import base64, struct, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "build/steam"
GAME = Path(sys.argv[1] if len(sys.argv) > 1 else r"C:\Program Files (x86)\Steam\steamapps\common\Gorilla Tag")
sys.path.insert(0, str(HERE.parent / "pc"))
import hyperviper_server as hv, publish

FRAMEWORK = Path(r"C:\Windows\Microsoft.NET\Framework64\v4.0.30319")


def compiler():
    line = subprocess.run(["dotnet", "--list-sdks"], capture_output=True, text=True, check=True).stdout.strip().splitlines()[-1]
    version, folder = line.split(" ", 1)
    return Path(folder.strip("[]")) / version / "Roslyn/bincore/csc.dll"


def compile(kind, out, sources, references, *more):
    # deterministic and pathmap: no names of folders on this PC end up inside
    r = subprocess.run(["dotnet", str(compiler()), "-nologo", "-noconfig", "-nostdlib", "-langversion:9", "-optimize", "-debug-", "-deterministic", f"-pathmap:{HERE}=/steam",
                        "-warn:4", "-nowarn:1701,1702", f"-target:{kind}", f"-out:{out}", *more, *(f"-r:{x}" for x in references), *map(str, sources)], capture_output=True, text=True)
    print(r.stdout.replace(str(HERE), "steam").strip() or f"{Path(out).name}: {Path(out).stat().st_size // 1024} KB")
    if r.returncode:
        sys.exit(1)


def plugin():
    managed = GAME / "Gorilla Tag_Data/Managed"
    if not managed.is_dir() or not (GAME / "BepInEx/core/BepInEx.dll").is_file():
        sys.exit("Gorilla Tag with BepInEx wasn't found. Give its folder: python steam/build.py <folder>")
    skip = {"System.Numerics.Vectors.dll"}
    references = [p for p in sorted(managed.glob("*.dll")) if p.name not in skip] + [GAME / "BepInEx/core" / n for n in ("BepInEx.dll", "0Harmony.dll")]
    compile("library", OUT / "HyperViper.dll", sorted((HERE / "plugin").glob("*.cs")), references)


def launcher():
    names = ("mscorlib", "System", "System.Core", "System.Drawing", "System.Windows.Forms")
    icon = HERE / "launcher/icon.ico"
    exe = OUT / "HyperViper Steam Launcher.exe"
    # Its version, and where it finds updates and the key they are signed with
    version, place = OUT / "version.cs", OUT / "update.txt"
    version.write_text(f'[assembly: System.Reflection.AssemblyVersion("{publish.steam_version(HERE.parent)}.0.0")]\n')
    name, key = publish.repository(), publish.public_numbers(hv.signing_key())
    place.write_text((publish.update_url(name, publish.STEAM) if name else "") + "\n" + base64.b64encode(key).decode(), newline="\n")

    def make(*more):
        compile("winexe", exe, [*sorted((HERE / "launcher").glob("*.cs")), version], [FRAMEWORK / f"{n}.dll" for n in names],
                f"-resource:{OUT / 'HyperViper.dll'},HyperViper.dll", f"-resource:{place},update.txt", f"-win32manifest:{HERE / 'launcher/app.manifest'}", "-platform:anycpu", *more)
    if not icon.is_file():  # the launcher draws its own icon. An .ico is a small header with a PNG after it
        make()
        png = OUT / "icon.png"
        subprocess.run([str(exe), "--logo", str(png)], check=True)
        data = png.read_bytes()
        icon.write_bytes(struct.pack("<HHH", 0, 1, 1) + struct.pack("<BBBBHHII", 0, 0, 0, 0, 1, 32, len(data), 22) + data)
        png.unlink()
    make(f"-win32icon:{icon}")
    version.unlink(), place.unlink()
    (OUT / "built-from.txt").write_text(publish.steam_fingerprint(HERE.parent))


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    plugin()
    if list((HERE / "launcher").glob("*.cs")):
        launcher()
