"""Builds the menu for Quest and puts everything the headset needs in Downloads/HyperViper-Animal-Company.zip.
Needs the Android NDK, CMake and Ninja."""
import os, subprocess, sys, zipfile
from pathlib import Path

root = Path(__file__).resolve().parent
ndk = Path(os.environ.get("ANDROID_NDK_HOME") or Path.home() / "android-ndk-r29").as_posix()
lib = root / "build/libhyperviper-animal-company.so"
for command in (["cmake", "-S", ".", "-B", "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                 f"-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake",
                 "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-29", "-DANDROID_STL=c++_static"],
                ["cmake", "--build", "build"]):
    if subprocess.run(command, cwd=root).returncode:
        sys.exit("The build failed, so the zip was not changed.")
out = root.parent / "HyperViper-Animal-Company.zip"
new = out.with_suffix(".new")
with zipfile.ZipFile(new, "w", zipfile.ZIP_DEFLATED) as z:
    def add(path, name):
        data = path.read_bytes()
        if path.suffix in (".sh", ".js"):
            data = data.replace(b"\r\n", b"\n")  # Windows line endings break shell scripts
        z.writestr(name, data)
    add(lib, lib.name)
    for f in ("headset/run.sh", "headset/load.js", "extern/frida/frida-inject", "extern/frida/FRIDA-LICENSE.txt", "README.md", "LICENSE"):
        add(root / f, Path(f).name)
    for folder in ("src", "tests", "headset", "extern/imgui"):
        for f in sorted((root / folder).rglob("*")):
            if f.is_file() and "__pycache__" not in f.parts:
                add(f, "source/" + f.relative_to(root).as_posix())
    for f in ("CMakeLists.txt", "build.py", "build.bat", "README.md", "LICENSE"):
        add(root / f, "source/" + f)
new.replace(out)
print(f"Made {out.name} ({out.stat().st_size / 1e6:.0f} MB)")
