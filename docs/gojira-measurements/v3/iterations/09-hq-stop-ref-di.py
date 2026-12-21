#!/usr/bin/env python3
"""09-hq-stop-ref-di · Archetype Gojira X Transpose on real DI (A01, A02, B02, first 45 s each) for hard-stop tails.
Usage (repo root): python3 09-hq-stop-ref-di.py OUT_DIR DI_DIR   (DI_DIR holds A01.wav A02.wav B02.wav, mono 48 kHz, 24-bit)
Same REAPER state as 09-hq-stop-ref.py (only Pitch Section on, Transpose -12/-5/+7). Input = DI cut to 45 s with 1.5 s silence first."""
import sys, subprocess, struct, wave
from pathlib import Path
src = open(Path(__file__).with_name('09-hq-stop-ref.py')).read()
exec(src.split('def main():')[0].split('def sha(p):')[0] + 'def sha(p):\n    return hashlib.sha256(Path(p).read_bytes()).hexdigest()\n')
CUT = 45.0
DUR = LEAD + CUT + 0.5
out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True); di = Path(sys.argv[2])
base = params()
for name in ('A01', 'A02', 'B02'):
    w = wave.open(str(di / f'{name}.wav')); n = int(CUT * SR); b = w.readframes(n); sw = w.getsampwidth(); w.close()
    x = [int.from_bytes(b[sw * i:sw * i + sw], 'little', signed=True) / 2 ** (8 * sw - 1) for i in range(len(b) // sw)]
    seq = [0.0] * int(LEAD * SR) + x + [0.0] * int(0.5 * SR)
    inp = out / f'in_{name}.wav'; wr(inp, [seq, seq]); wr(out / f'mono_{name}.wav', [x])
    for st in STS:
        state = {i: v[0] for i, v in base.items()}
        for i in OFF: state[i] = 0
        state[0] = state[1] = 0.5
        state.update({16: 1, 7: 1, 4: (st + 12) / 24})
        proj, wav = out / f'{name}_{st:+d}.rpp', out / f'{name}_{st:+d}.wav'
        proj.write_text(rpp(inp, wav, state, base))
        for attempt in (1, 2, 3):
            wav.unlink(missing_ok=True)
            r = subprocess.run([REAPER, '-newinst', '-nosplash', '-renderproject', str(proj)], capture_output=True, text=True, timeout=400)
            if wav.exists(): break
        if not wav.exists(): sys.exit(f'render failed {name} {st}')
        print(name, st, 'ok', sha(wav)[:12], flush=True)
