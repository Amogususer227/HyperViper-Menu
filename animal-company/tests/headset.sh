#!/usr/bin/env bash
# Runs headset/run.sh on a PC against pretend headsets.
cd "$(dirname "$0")/.."
lib=libhyperviper-animal-company.so failed=0
try() {  # name, what the game does, exit code, then texts that must be in the output
    local d; d=$(mktemp -d); mkdir -p $d/{bin,here,proc,tmp}
    touch $d/here/{frida-inject,load.js,$lib}
    sed "s#/data/local/tmp#$d/tmp#g; s#/proc/#$d/proc/#g; s#n -le 90#n -le 4#; s#n -le 60#n -le 4#" headset/run.sh > $d/here/run.sh
    printf 'case "$1" in -u) echo 0;; esac\n' > $d/bin/id
    printf '[ -d %s/proc/77 ] && echo 77\n' $d > $d/bin/pidof
    printf 'mkdir -p %s/proc/77; echo libil2cpp.so > %s/proc/77/maps\n' $d $d > $d/bin/monkey
    printf 'rm -rf %s/proc/77\n' $d > $d/bin/am
    printf 'cat %s/reason 2>/dev/null\n' $d > $d/bin/dumpsys
    printf 'case "$*" in *crash*) echo "signal 11 (SIGSEGV)";; *) cat %s/log 2>/dev/null;; esac\n' $d > $d/bin/logcat
    printf 'exec /usr/bin/sleep 0.05\n' > $d/bin/sleep
    local mapped="echo $lib >> $d/proc/77/maps; echo 'I waiting for your player' > $d/log"
    local dies="rm -rf $d/proc/77; echo '  reason=5 (APP CRASH(NATIVE)) status=11' > $d/reason"
    case $2 in
        works) echo "$mapped; echo 'I ready' >> $d/log";;
        crashes) echo "$mapped; $dies";;
        other) echo "$mapped; echo 'E the menu is staying off' >> $d/log";;
        slow) echo "$mapped";;
        again) echo "$mapped; echo 'I ready' >> $d/log"; mkdir -p $d/tmp/hyperviper-animal-company; echo '  reason=5 (APP CRASH(NATIVE)) status=11' > $d/reason;;
    esac > $d/inject
    sed "s#\$work/frida-inject -p#sh $d/inject -p#; s#timeout 60 ##" -i $d/here/run.sh
    chmod +x $d/bin/*; for f in $d/bin/*; do sed -i '1i #!/bin/sh' $f; done
    local out code; out=$(PATH="$d/bin:$PATH" sh $d/here/run.sh 2>&1); code=$?
    local name=$1 want=$3; shift 3
    [ $code = $want ] || { echo "FAILED $name: exit $code"; echo "$out"; failed=1; }
    for t in "$@"; do case $out in *"$t"*) ;; *) echo "FAILED $name: no '$t'"; echo "$out"; failed=1;; esac; done
    if [ "$name" = works ]; then
        out=$(PATH="$d/bin:$PATH" sh $d/here/run.sh 2>&1); case $out in *"already loaded"*) ;; *) echo "FAILED second launch"; failed=1;; esac
    fi
    rm -rf $d
}
try works works 0 "Opening" "Loading into" "Loaded. Waiting" "I ready"
try crash crashes 1 "APP CRASH" "SIGSEGV" "waiting for your player" "STOP: the game closed"
try "other version" other 1 "STOP: the menu doesn't fit"
try "player appears later" slow 0 "Loaded. Waiting"
try "after a crash" again 0 "Last time the game closed" "SIGSEGV" "I ready"
[ $failed = 0 ] && echo "headset script: all passed"; exit $failed
