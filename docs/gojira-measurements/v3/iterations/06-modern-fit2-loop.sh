#!/bin/bash
# 06-modern-fit2 · closed-loop calibration of the CORR tables against the C++ core (run from the repo root):
#   1. python3 06-modern-fit2-fit.py corr <model.json>           first fit from the model without CORR
#   2. python3 06-modern-fit2-export.py <model.json>             tables -> FuzzVintage.h
#   3. this script <dir>   build the core, measure all anchors at -84/-36/-12 dBFS -> <dir>/sw/errors.json
#   4. python3 06-modern-fit2-fit.py calib <model.json> <dir>/sw/errors.json   refit the anchors to (their response - measured error); back to 2 (3-4 rounds)
set -e
D=$1; mkdir -p $D; I=docs/gojira-measurements/v3/iterations
clang++ -std=c++20 -O2 -Isrc tests/buzzrig_fuzz_vintage_test.cpp -o $D/fuzz_test
uv run --offline --with numpy python3 $I/06-modern-fit2-sweepcmp.py $D/fuzz_test $D/sw center bass0 bass25 bass75 bass100 treble0 treble25 treble75 treble100 fuzz0 fuzz6.25 fuzz18.75 fuzz25 fuzz75 fuzz100 > $D/sw.txt
