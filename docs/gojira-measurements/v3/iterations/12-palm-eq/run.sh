#!/bin/sh
# 12-palm-eq measurement. Run from the repo root: sh docs/gojira-measurements/v3/iterations/12-palm-eq/run.sh WORKDIR
# Needs build/buzzrig_render, clang++, uv (numpy, scipy) and ffmpeg (sample-rate check only).
set -e
W=${1:?workdir}; R=build/buzzrig_render; S=$(pwd)/docs/gojira-measurements/v3/iterations/12-palm-eq
mkdir -p "$W/bin" "$W/post" "$W/postm12" "$W/dyn0" "$W/dynm12"
clang++ -O3 -Wall -Wextra -Wpedantic -std=c++20 -Isrc tests/buzzrig_palm_eq_test.cpp -o "$W/bin/test"
"$W/bin/test"
CHAIN="--all-off --set pitchSecOn=1 --set ampSecOn=1 --set ampChannel=2 --set ampUseNam=0 --set cabSecOn=1 --cab-preset A=2 --block 512 --compensate-latency --quiet"
for d in A01 A02 A03 A04 A06 B01 B02; do
  $R --in docs/archive/v2/ab-verification/work/in/DI_$d.wav --out "$W/post/$d.wav"   $CHAIN --set transpose=0
  $R --in docs/archive/v2/ab-verification/work/in/DI_$d.wav --out "$W/postm12/$d.wav" $CHAIN --set transpose=-12
done
$R --in docs/archive/dynamic.wav --out "$W/dyn0/DYN.wav"   $CHAIN --set transpose=0
$R --in docs/archive/dynamic.wav --out "$W/dynm12/DYN.wav" $CHAIN --set transpose=-12
cd "$W"
PY="uv run --with numpy --with scipy python"
PYTHONPATH=$S $PY $S/evalpalm.py postm12 cand_default      # default parameters, -12 st
PYTHONPATH=$S $PY $S/evalpalm.py post c0_default           # default parameters, 0 st
PYTHONPATH=$S $PY $S/dyn.py                                # synthetic chord / palm mutes
PYTHONPATH=$S $PY $S/grid.py                               # Threshold sensitivity table
