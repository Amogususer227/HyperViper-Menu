# HyperViper Animal Company

A menu for Animal Company on Quest, drawn with [Dear ImGui](https://github.com/ocornut/imgui). 52 mods and 7 buttons.

## Start it
Extract the zip on the headset, then run as root:

    su -c "sh '/sdcard/Download/HyperViper-Animal-Company/run.sh'"

The menu gets ready by itself the moment your player appears. If the game closes, the script prints Android's crash report.

Press **Y** to open the menu. Point with your right hand, pull the trigger to click, use the right stick to scroll,
and hold grip to move the menu. All of that can be changed under Settings.

## Join Modded Server
Joins a room with a random 8 letter code that nobody else knows. Mods work only there, and only while you are alone.
They pause as soon as anyone else joins, and start again when you are alone.

Using mods can still get your account banned.

## Build it
Run `build.bat`. Run the tests on a PC with `bash tests/run.sh`.

## How it finds things
The game renames Unity's engine functions in every version, but not their order. `src/functions.hpp` finds them by their
place in Unity 6000.3's own source. If their number changes, the menu stays off. Nothing is hidden from the game.

## Licences
GPL-3.0-or-later, see LICENSE. Dear ImGui is MIT (`extern/imgui/LICENSE.txt`), frida-inject is under the wxWindows
Library Licence (`FRIDA-LICENSE.txt`). The class names of the game were looked up in
[SillyAC](https://github.com/Paka0987/SillyAC); none of its code is used.
