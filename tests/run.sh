#!/bin/sh
# Compares the compiled code with the interpreter in tests/emu/ref.c, in three ways: s one instruction a block, e exact flags, n normal, nh normal with short frames.
#   sh tests/run.sh [folder with .SNA and .Z80 files] [frames]      48.ROM (and 128.ROM) must be in the main folder
# Without exact flags, flag bits that nothing uses may differ where an interrupt pushes them away from the stack's top: look, before you worry.
set -e
cd "$(dirname "$0")/.."; SPASM=${SPASM:-../spasm}; export SPASM; sh tests/build.sh
[ -f 48.ROM ] || { echo "48.ROM is missing"; exit 1; }
cp ./*.ROM build/; cd build; n=${2:-100}; bad=0; ok=0
for m in s e n nh; do ./host -c 1 TESTER.TOS - 100 $m | tail -1; done
if [ -n "$1" ]; then
    case "$1" in /*) d=$1;; *) d=../$1;; esac
    for f in "$d"/*.SNA "$d"/*.Z80; do
        [ -f "$f" ] || continue; cp -f "$f" "g.${f##*.}"
        if ./host -c 1 TESTER.TOS "g.${f##*.}" "$n" n > out.txt 2>&1; then ok=$((ok+1)); else bad=$((bad+1)); echo "$f: $(head -1 out.txt)"; fi
    done
    echo "$ok the same, $bad not"
fi
