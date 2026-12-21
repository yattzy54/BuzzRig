#!/bin/bash
# usage: run.sh BIN OUTDIR [extra --set args applied to every config]  (e.g. --set doublerLayout=1)
# 8 configurations x 44.1/48/96 kHz; prints SHA-256 of every output. Input: DI_A01 left channel, 8 s, as stereo.
set -e
BIN=$1; OUT=$2; shift 2; EXTRA=("$@")
DI=/Volumes/yattzy/ReaperProjects/Pitch/docs/archive/v2/ab-verification/work/in/DI_A01.wav
mkdir -p "$OUT/in"
for sr in 44100 48000 96000; do
  [ -f "$OUT/in/di_$sr.wav" ] || ffmpeg -loglevel error -y -i "$DI" -t 8 -af "pan=stereo|c0=c0|c1=c0" -ar $sr -c:a pcm_f32le "$OUT/in/di_$sr.wav"
done
COMMON=(--all-off --set eqSecOn=1 --set ampSecOn=1 --set cabSecOn=1 --set postFxSecOn=1 --set preFxSecOn=1 --cab-preset A=2 --block 512 --tail-sec 4)
run() { # name sr sets...
  local name=$1 sr=$2; shift 2
  "$BIN" --in "$OUT/in/di_$sr.wav" --out "$OUT/${name}_$sr.wav" "${COMMON[@]}" "$@" "${EXTRA[@]}" --quiet >/dev/null 2>&1
  echo "$(shasum -a 256 "$OUT/${name}_$sr.wav" | cut -c1-16) ${name}_$sr"
}
for sr in 44100 48000 96000; do
  for m in 0 1 2 3; do run "eq${m}_dbl_dlyrev" $sr --set eqMode=$m --set doublerOn=1 --set dlyOn=1 --set revOn=1 --set stereoIn=0; done
  run "eq0_dbl_nofx"     $sr --set doublerOn=1 --set stereoIn=0
  run "eq0_nodbl_dlyrev" $sr --set doublerOn=0 --set dlyOn=1 --set revOn=1 --set stereoIn=0
  run "eq0_dbl_stereo"   $sr --set doublerOn=1 --set dlyOn=1 --set revOn=1 --set stereoIn=1
  run "eq0_dbl_pp0"      $sr --set doublerOn=1 --set dlyOn=1 --set revOn=1 --set dlyPingPong=0 --set stereoIn=0
done
