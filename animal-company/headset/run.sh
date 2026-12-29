#!/system/bin/sh
# Loads the mod into the game. Run on the headset as root.
# The game is only restarted if an older version of the mod is loaded, because a loaded mod
# can't be swapped. "run.sh restart" restarts it anyway, which stops any other menu too.
game=woosterGames.animalCompany
lib=libhyperviper-animal-company.so
here=$(cd "$(dirname "$0")" && pwd)
work=/data/local/tmp/hyperviper-animal-company  # programs can't run from /sdcard
fail() { echo "STOP: $*"; exit 1; }
# Why the game closed: Android's own reason, then the crash itself
why() {
    dumpsys activity exit-info $game 2>/dev/null | grep -m1 -A3 "reason="
    logcat -d -b crash 2>/dev/null | tail -n 90
}
closed() {
    sleep 2  # Android is still writing it down
    echo "Mod log:"
    mod_log
    echo "Crash report:"
    why
    fail "the game closed or crashed. Press Copy in the Console tab to share why"
}
mod_log() { logcat -d --pid="$pid" -s HyperViper; }

[ "$(id -u)" = 0 ] || fail "this needs root"
for f in frida-inject load.js $lib; do
    [ -f "$here/$f" ] || fail "$f is missing, extract the whole zip"
done
loaded() { for p in $(pidof $game); do grep -qE "$lib" "/proc/$p/maps" && return 0; done; return 1; }

if loaded && [ "$1" != restart ] && cmp -s "$here/$lib" "$work/$lib"; then
    echo "This menu is already loaded. Press Y in the game to open it. Mod log:"
    logcat -d --pid="$(pidof $game)" -s HyperViper
    exit 0
fi
if loaded || [ "$1" = restart ]; then
    echo "Stopping the current menu (this closes the game)..."
    am force-stop $game
    n=0
    while pidof $game >/dev/null; do
        n=$((n + 1)); [ $n -le 10 ] || fail "couldn't close the game. Close it yourself, then run this again"
        sleep 1
    done
fi
if ! pidof $game >/dev/null; then
    case "$(dumpsys activity exit-info $game 2>/dev/null | grep -m1 "reason=")" in
        *CRASH*|*SIGNALED*|*EXIT_SELF*) [ -d $work ] && { echo "Last time the game closed by itself:"; why; } ;;
    esac
    echo "Opening Animal Company..."
    monkey -p $game -c android.intent.category.LAUNCHER 1 >/dev/null 2>&1
    n=0
    until pidof $game >/dev/null; do
        n=$((n + 1)); [ $n -le 30 ] || fail "the game didn't open"
        sleep 1
    done
fi
pid=$(pidof $game) || fail "the game closed while loading"
case "$pid" in *" "*) fail "found more than one Animal Company process: $pid" ;; esac

mkdir -p $work && cp "$here/frida-inject" "$here/load.js" "$here/$lib" $work/ || fail "couldn't copy the files"
chmod 755 $work $work/frida-inject $work/$lib

# The menu waits for the rest of the game by itself
n=0
until grep -q libil2cpp.so "/proc/$pid/maps" 2>/dev/null; do
    [ -d "/proc/$pid" ] || closed
    n=$((n + 1)); [ $n -le 60 ] || fail "the game didn't start"
    sleep 1
done

echo "Loading into Animal Company ($pid)..."
TMPDIR=/data/local/tmp timeout 60 $work/frida-inject -p "$pid" -s $work/load.js -e
echo "frida-inject finished with code $?"
[ -d "/proc/$pid" ] || closed
grep -q $lib "/proc/$pid/maps" || fail "the mod didn't load"

echo "Loaded. Waiting for your player..."
n=0
until mod_log | grep -qE "ready|staying off|not found"; do
    [ -d "/proc/$pid" ] || closed
    n=$((n + 1)); [ $n -le 90 ] || break
    sleep 1
done
sleep 3  # a crash right after it starts should be noticed too
[ -d "/proc/$pid" ] || closed
echo "Mod log:"
mod_log
mod_log | grep -q "staying off" && fail "the menu doesn't fit this version of the game. Press Copy in the Console tab to share why"
exit 0
