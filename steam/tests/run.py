# SPDX-License-Identifier: GPL-3.0-or-later
"""Compiles and runs the tests of the Steam version. They don't need the game."""
import shutil, subprocess, sys, tempfile
from pathlib import Path
STEAM = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(STEAM)); sys.argv = sys.argv[:1]
import build
F = build.FRAMEWORK
exe = Path(tempfile.mkdtemp()) / "tests.exe"
extra = [Path(p) for p in (STEAM / "launcher/Installer.cs", STEAM / "launcher/BotSettings.cs", STEAM / "tests/InstallerTests.cs") if p.is_file()]
build.compile("exe", exe, [STEAM / "plugin/BotLink.cs", STEAM / "plugin/BotBrain.cs", STEAM / "plugin/LobbyGate.cs", STEAM / "tests/Tests.cs", *extra],
              [F / f"{n}.dll" for n in ("mscorlib", "System", "System.Core", "System.Numerics", "System.Numerics.Vectors")])
headset = exe.with_name("headset.exe")
if shutil.which("g++"):
    subprocess.run(["g++", "-std=c++20", "-O1", "-static", str(STEAM / "tests/headset.cpp"), str(STEAM.parent / "src/bot_link.cpp"), "-lws2_32", "-o", str(headset)], check=True)
sys.exit(subprocess.run([str(exe), *([str(headset)] if headset.is_file() else [])]).returncode)
