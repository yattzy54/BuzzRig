#!/usr/bin/env python3
"""09-hq-stop-ref · Archetype Gojira X Transpose after a hard stop (same synthetic notes as the 09-hq-stop test).
Usage (repo root): python3 09-hq-stop-ref.py OUT_DIR [REPEATS]
Isolated REAPER CLI (-newinst -renderproject), 48 kHz float32 stereo, 1x offline. Only Active Pitch Section on, Transpose = st,
all other sections off as in 07-s4-ref.py. Input = 3 notes (82.4/110/196 Hz, 11 harmonics, tau 0.6 s, 1.0 s long, 3 ms linear
fade-out, 1.0 s silence) one after another, 1.5 s silence first; written to OUT_DIR/in_notes.wav together with the per-note mono
files in_<f0>.wav that pitch_cli/splice_cli use. Stdlib + ffmpeg-free."""
import hashlib, math, os, random, struct, subprocess, sys, time, wave
from pathlib import Path

REAPER = '/Applications/REAPER.app/Contents/MacOS/REAPER'
ARCH = Path('docs/archive')
SR = 48000
LEAD = 1.5
F0S = (82.4, 110, 196)
STS = (-12, -5, 7)
DUR = LEAD + 2.0 * len(F0S) + 0.5
OFF = [2, 5, 7, 8, 12, 16, 17, 21, 25, 27, 32, 57, 83, 120, 121, 132]


def note(f0, dur=1.0, stopms=3, tau=0.6, seed=1):
    r = random.Random(seed); n = int(SR * dur); N = int(SR * (dur + 1.0)); ph = [r.uniform(0, 6.28) for _ in range(12)]
    x = [sum((1 / k) * math.sin(2 * math.pi * f0 * k * i / SR + ph[k]) * math.exp(-(i / SR) * (1 + 0.5 * k) / tau) for k in range(1, 12)) for i in range(N)]
    pk = max(abs(v) for v in x[:n]); m = int(SR * stopms / 1000)
    for i in range(N):
        g = 1.0 if i < n else (1 - (i - n) / m if i < n + m else 0.0); x[i] *= 0.3 / pk * g
    return x


def wr(p, chans):
    n = len(chans[0]); data = b''.join(struct.pack('<' + 'f' * len(chans), *[c[i] for c in chans]) for i in range(n)); ch = len(chans)
    hdr = b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, ch, SR, SR * 4 * ch, 4 * ch, 32) + b'data' + struct.pack('<I', len(data))
    Path(p).write_bytes(hdr + data)


def params():
    rows = {}
    for line in (ARCH / 'parameters.tsv').read_text().splitlines()[1:]:
        c = line.split('\t')
        rows[int(c[0])] = (float(c[3]), float(c[4]), float(c[5]))  # value (raw), min, max
    return rows


def rpp(inp, out, state, base):
    env = []
    for i in sorted(state):
        _, lo, hi = base[i]
        env.append(f'      <PARMENV {i}:{i} {lo:g} {hi:g} {lo:g}\n        ACT 1 -1\n        PT 0 {state[i]:.9g} 1\n      >')
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE 48000 1 0
  RENDER_FILE "{out}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 48000
  RENDER_1X 2
  RENDER_RANGE 1 0 {DUR:.3f} 18 0
  RENDER_RESAMPLE 3 0 1
  RENDER_ADDTOPROJ 0
  RENDER_STEMS 0
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAQ==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
  <TRACK {{A1B2C3D4-0001-4000-8000-0000000000E1}}
    NAME "Gojira09stop"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
    FX 1
    MAINSEND 1 0
    <FXCHAIN
      SHOW 0
      LASTSEL 0
      DOCKED 0
      BYPASS 0 0 0
      <AU "AU: Archetype Gojira X (Neural DSP)" "Neural DSP: Archetype Gojira X" "" 1635085670 1313294936 1313100624
      >
      WAK 0 0
{chr(10).join(env)}
    >
    <ITEM
      POSITION 0
      LENGTH {DUR:.3f}
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{inp}"
      >
    >
  >
>
'''


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def main():
    out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True)
    reps = int(sys.argv[2]) if len(sys.argv) > 2 else 2
    seq = [0.0] * int(LEAD * SR)
    for f0 in F0S:
        x = note(f0); wr(out / f'in_{f0}.wav', [x]); seq += x
    seq += [0.0] * (int(DUR * SR) - len(seq))
    inp = out / 'in_notes.wav'; wr(inp, [seq, seq])
    base = params()
    with (out / 'captures.tsv').open('w') as lg:
        lg.write('st\trepeat\tsha256\tseconds\n')
        for rep in range(1, reps + 1):
            for st in STS:
                state = {i: v[0] for i, v in base.items()}
                for i in OFF:
                    state[i] = 0
                state[0] = state[1] = 0.5
                state.update({16: 1, 7: 1, 4: (st + 12) / 24})
                proj, wav = out / f'tr_{st:+d}_r{rep}.rpp', out / f'tr_{st:+d}_r{rep}.wav'
                proj.write_text(rpp(inp, wav, state, base))
                for attempt in (1, 2):
                    wav.unlink(missing_ok=True)
                    t = time.time()
                    r = subprocess.run([REAPER, '-newinst', '-nosplash', '-renderproject', str(proj)], capture_output=True, text=True, timeout=180)
                    if wav.exists():
                        break
                if not wav.exists():
                    sys.exit(f'render failed st={st} r{rep} rc={r.returncode}')
                lg.write(f'{st}\t{rep}\t{sha(wav)}\t{time.time() - t:.1f}\n'); lg.flush()
                print(st, rep, 'ok', flush=True)
    print('input_sha256', sha(inp))


main()
