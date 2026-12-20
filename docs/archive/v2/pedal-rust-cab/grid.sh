#!/bin/zsh
# usage: grid.sh "T1" "T2" ...
V=/private/tmp/claude-501/s/143553947784/scratchpad/venv/bin/python3; B=/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/build-pedal/buzzrig_render
for T in "$@"; do echo "$T | $($V /private/tmp/claude-501/s/724825147025/scratchpad/pedal2/tune.py $B $T | grep SCORE)"; done
