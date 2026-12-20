import sys, subprocess
from pathlib import Path
import numpy as np, soundfile as sf
G = Path('/Users/mamontov/Nextcloud/BuzzOuter/ReaperProjects/Pitch/docs/archive')
RAW = G / 'v2/runs/2026-12-19-v2/raw/reference'; SYN = G / 'v2/inputs/synthetic'
sys.path.insert(0, str(G / 'v2/ab-verification')); import chains_ab as C
BIN = sys.argv[1]; EXTRA = sys.argv[2:]
W = Path('/private/tmp/claude-501/s/724825147025/scratchpad/pedal2/w')
def sm(x): return 10 * np.log10(np.mean((x[:, 0] - x[:, 1]) ** 2) / np.mean((x[:, 0] + x[:, 1]) ** 2) + 1e-30)
def lv(x): return 10 * np.log10(np.mean(x ** 2) + 1e-30)
base = dict(preFxSecOn=1, chrOn=1, chrRate=1.87, chrDepth=5, chrFb=5, chrMix=10)
for case, inp, ov in [('chorus_31_0.25_S7_noise', SYN / 'S7_noise.wav', dict(chrMix=2.5)), ('chorus_31_0.5_S7_noise', SYN / 'S7_noise.wav', dict(chrMix=5)),
                      ('chorus_31_0.75_S7_noise', SYN / 'S7_noise.wav', dict(chrMix=7.5)), ('chorus_28_0.5_S7_noise', SYN / 'S7_noise.wav', dict(chrMix=10)),
                      ('chorus_mid_A03', C.IN / 'DI_A03.wav', dict(chrMix=10))]:
    ref = C.load(RAW / f'{case}.wav'); out = W / 'chr.wav'
    C.br(inp, out, dict(base, **ov), EXTRA); y = C.load(out); n = min(len(ref), len(y))
    print(f'{case:26s} S/M ref {sm(ref[:n]):+6.1f} ours {sm(y[:n]):+6.1f} | level ref {lv(ref[:n]):6.1f} ours {lv(y[:n]):6.1f} | L-R corr ref {np.corrcoef(ref[:n,0],ref[:n,1])[0,1]:+.2f} ours {np.corrcoef(y[:n,0],y[:n,1])[0,1]:+.2f}')
