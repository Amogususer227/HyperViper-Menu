#!/usr/bin/env bash
# Runs the tests on a PC and draws the menu. Needs g++, and Python with Pillow for the pictures.
set -e
cd "$(dirname "$0")/.."
out=build-tests; mkdir -p $out
flags="-std=c++20 -O1 -g -Itests/stubs -isystem extern/imgui -DHV_OUT=\"$out\" -DHV_SAVE_PATH=\"$out/saved.txt\""
for f in imgui imgui_draw imgui_tables imgui_widgets; do [ -f $out/$f.o ] || g++ $flags -c extern/imgui/$f.cpp -o $out/$f.o & done; wait
for f in src/mod src/mods src/ui tests/tests; do g++ $flags -Wall -Wextra -c $f.cpp -o $out/$(basename $f).o & done; wait
g++ -static $out/{imgui,imgui_draw,imgui_tables,imgui_widgets,mod,mods,ui,tests}.o -o $out/tests.exe
g++ $flags -Wall -Wextra -static src/il2cpp.cpp tests/engine.cpp -o $out/engine.exe && $out/engine.exe
bash tests/headset.sh
$out/tests.exe; $out/tests.exe again
[ "$1" = quick ] || python -I tests/render.py $out
