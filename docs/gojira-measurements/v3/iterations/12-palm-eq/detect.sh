#!/bin/sh
# 12-palm-eq-detect, dev set only (the held-out DI are never opened).
#   sh docs/gojira-measurements/v3/iterations/12-palm-eq/detect.sh WORKDIR RENDERER
# Run from the repo root. DI: $PALM_DI_ROOT, else docs/archive. Needs clang++ and uv. Two processes at most.
set -e
W=${1:?workdir}; R=${2:-${BUZZRIG_RENDER:?renderer}}
S=$(pwd)/docs/gojira-measurements/v3/iterations/12-palm-eq
export PALM_DI_ROOT="${PALM_DI_ROOT:-$(pwd)/docs/archive}" PYTHONDONTWRITEBYTECODE=1
mkdir -p "$W/bin" "$W/renders/st0" "$W/renders/st-12"
clang++ -O3 -Wall -Wextra -Wpedantic -std=c++20 -Isrc tests/buzzrig_palm_eq_test.cpp -o "$W/bin/test"
"$W/bin/test"
render() { # transpose
  for d in A01 A02 A03 B02 DYN; do
    in="$PALM_DI_ROOT/v2/ab-verification/work/in/DI_$d.wav"; [ $d = DYN ] && in="$PALM_DI_ROOT/dynamic.wav"
    "$R" --in "$in" --out "$W/renders/st$1/$d.wav" --all-off --set pitchSecOn=1 --set ampSecOn=1 --set ampChannel=2 \
      --set ampUseNam=0 --set cabSecOn=1 --cab-preset A=2 --block 512 --compensate-latency --quiet --set transpose=$1
  done
}
render 0 & a=$!; render -12 & b=$!; wait $a; wait $b
py() { uv run --with numpy --with scipy python "$@"; }
py "$S/sep_decay.py" "$W/renders" > "$W/sep.txt" & a=$!; py "$S/oracle.py" "$W/renders" > "$W/oracle.txt" & b=$!; wait $a; wait $b
py "$S/sens_sweep.py" "$W/bin/test" "$W/renders" "$W/sweep0.json" 0 > "$W/sweep0.txt" & a=$!
py "$S/sens_sweep.py" "$W/bin/test" "$W/renders" "$W/sweepm12.json" -12 > "$W/sweepm12.txt" & b=$!; wait $a; wait $b
cat "$W/sep.txt" "$W/oracle.txt" "$W/sweep0.txt" "$W/sweepm12.txt"
