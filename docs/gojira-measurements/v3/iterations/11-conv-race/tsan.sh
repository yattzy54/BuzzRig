#!/bin/sh
# ThreadSanitizer stress of DualCabIR (11-conv-race). macOS, from any directory:
#   sh tsan.sh <build dir outside the sources> [loads per block size] [source root] [stress source]
set -e
OUT=$1
LOADS=${2:-1000}
ROOT=${3:-$(cd "$(dirname "$0")/../../../../.." && pwd)}
HERE=$(cd "$(dirname "$0")" && pwd)
M=$ROOT/third_party/JUCE/modules
FLAGS="-std=c++20 -O1 -g -fsanitize=thread -DNDEBUG=1 -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 \
 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0 -I$M -I$ROOT/src"
mkdir -p "$OUT"
# JUCE once per build dir; our two files every time.
for src in juce_core/juce_core.mm juce_core/juce_core_CompilationTime.cpp juce_audio_basics/juce_audio_basics.mm \
           juce_audio_formats/juce_audio_formats.mm juce_dsp/juce_dsp.mm; do
    obj=$OUT/$(basename "${src%.*}").o
    [ -f "$obj" ] || clang++ $FLAGS -c "$M/$src" -o "$obj" &
done
clang++ $FLAGS -c "$ROOT/src/buzzrig/dsp/DualCabIR.cpp" -o "$OUT/DualCabIR.o" &
clang++ $FLAGS -c "${4:-$HERE/stress.cpp}" -o "$OUT/stress.o" &
wait
clang++ -fsanitize=thread "$OUT"/*.o -o "$OUT/stress" -framework Cocoa -framework Foundation -framework IOKit \
    -framework Security -framework Accelerate -framework CoreAudio -framework CoreMIDI -framework AudioToolbox
TSAN_OPTIONS="halt_on_error=0 abort_on_error=0 history_size=7 exitcode=66 $TSAN_OPTIONS" "$OUT/stress" "$LOADS"
