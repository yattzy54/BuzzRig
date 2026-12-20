#!/bin/bash
# BuzzRig side: chug-only on combined input (0/25/50/75/100), plus full chain Transpose+Chug on E2 source.
set -e
cd "$(dirname "$0")/.."
R=../../../build/buzzrig_render
for c in 0 25 50 75 100; do
  $R --in inputs/tc05_chug_in.wav --out raw/bz_chugonly_c$c.wav --all-off --set chug=$c --set stereoIn=0 --compensate-latency --quiet
done
for hq in 0 1; do for st in 0 -4 -7 -10 -12; do for c in 0 100; do
  $R --in inputs/tc05_src_E2.wav --out raw/bz_full_hq${hq}_st${st}_c$c.wav --all-off --set transpose=$st --set chug=$c --set pitchHq=$hq --set stereoIn=0 --compensate-latency --tail-sec 0.2 --quiet
done; done; done
