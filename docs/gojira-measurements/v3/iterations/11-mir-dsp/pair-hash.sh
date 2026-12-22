#!/bin/sh
# 11-mir-dsp: does Cab A + Cab B still put out the same bits? macOS, from any directory:
#   sh pair-hash.sh <work dir outside the sources> [base commit]
# Builds pair-hash.cpp against DualCabIR of the base commit and of this tree and compares the hashes.
set -e
OUT=$1
BASE=${2:-cd8e0ac}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../../../.." && pwd)
M=$ROOT/third_party/JUCE/modules
FLAGS="-std=c++20 -O3 -DNDEBUG=1 -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_STANDALONE_APPLICATION=1 \
 -DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0 -I$M"
mkdir -p "$OUT/juce" "$OUT/base/buzzrig/dsp"
for src in juce_core/juce_core.mm juce_core/juce_core_CompilationTime.cpp juce_audio_basics/juce_audio_basics.mm \
           juce_audio_formats/juce_audio_formats.mm juce_dsp/juce_dsp.mm; do
    obj=$OUT/juce/$(basename "${src%.*}").o
    [ -f "$obj" ] || clang++ $FLAGS -c "$M/$src" -o "$obj"
done
for f in DualCabIR.h DualCabIR.cpp; do git -C "$ROOT" show "$BASE:src/buzzrig/dsp/$f" > "$OUT/base/buzzrig/dsp/$f"; done
for v in base new; do
    src=$OUT/base; [ $v = new ] && src=$ROOT/src
    clang++ $FLAGS "-I$src" "$src/buzzrig/dsp/DualCabIR.cpp" "$HERE/pair-hash.cpp" "$OUT"/juce/*.o -o "$OUT/pair-hash-$v" \
        -framework Cocoa -framework Foundation -framework IOKit -framework Security -framework Accelerate \
        -framework CoreAudio -framework CoreMIDI -framework AudioToolbox
    "$OUT/pair-hash-$v" > "$OUT/$v.txt"
done
echo "scenarios: $(wc -l < "$OUT/new.txt"); differing lines, base < and new >:"
diff "$OUT/base.txt" "$OUT/new.txt" || true
grep -v switch "$OUT/base.txt" > "$OUT/base.same"; grep -v switch "$OUT/new.txt" > "$OUT/new.same"
cmp "$OUT/base.same" "$OUT/new.same" && echo "PASS: every scenario but the On/Off switch is bit-identical"
