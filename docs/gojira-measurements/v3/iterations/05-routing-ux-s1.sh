#!/bin/bash
S=/private/tmp/claude-501/s/540162299190/scratchpad
pass=0; fail=0
for blk in 64 512; do
 for prog in 0 1 2 7; do
  for cfg in "" "--nam 0=$S/s1/ampA.nam" "--nam 0=$S/s1/ampA.nam --ir A=$S/s1/irA.wav" "--pedal-nam $S/s1/ampA.nam --set pedalNamOn=on"; do
   for b in base cand; do
     bin=$S/build/buzzrig_render; [ $b = base ] && bin=$S/basebuild/buzzrig_render
     $bin --in $S/s1/in.wav --out $S/s1/$b.wav --block $blk --program $prog $cfg --tail-sec 0.5 >/dev/null 2>&1
   done
   if cmp -s $S/s1/base.wav $S/s1/cand.wav; then pass=$((pass+1)); else fail=$((fail+1)); echo "DIFF blk=$blk prog=$prog cfg=$cfg"; fi
  done
 done
done
echo "S1 bitwise: $pass identical, $fail differ"
