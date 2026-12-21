#!/usr/bin/env python3
"""07-od-small-signal (derived from 07-od-di-ref.py) · Archetype Gojira X captures of the first 20 s of two real DI (A01, A06) through OD at LOW Drive (0, 1, 2.5; Level 5, Tone 5).
Usage (repo root): python3 07-s4-ref.py OUT_DIR [REPEATS]
Isolated REAPER CLI (-newinst -renderproject), 48 kHz float32 stereo, 1x offline. State = archive parameters.tsv defaults,
sections off exactly as capture-primary.lua reset(), then the case changes. Input = S4_-18 with 1.5 s silence prepended
(async-init warm-up); analysis trims it. Stdlib only."""
import hashlib, os, subprocess, sys, time
from pathlib import Path

REAPER = '/Applications/REAPER.app/Contents/MacOS/REAPER'
ARCH = Path('docs/archive')
S4 = ARCH / 'v2/inputs/synthetic/S4_-18.wav'
LEAD = 1.5
DUR = 17.0
OFF = [2, 5, 7, 8, 12, 16, 17, 21, 25, 27, 32, 57, 83, 120, 121, 132]
DIS = {'A01': ARCH / 'v2/ab-verification/work/in/DI_A01.wav', 'A06': ARCH / 'v2/ab-verification/work/in/DI_A06.wav'}
DUR = 20.0 + LEAD + 0.5
CASES = {f'di_{k}_d{d:g}': (k, {16: 1, 17: 1, 18: d, 19: 0.5, 20: 0.5}) for k in DIS for d in (0, 0.1, 0.25)}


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
    NAME "Gojira07s4"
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


def main():
    out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True)
    base = params()
    ins = {}
    for k, src in DIS.items():
        ins[k] = out / f'in_{k}_lead.wav'
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(src), '-t', '20', '-af', f'adelay={int(LEAD * 1000)}:all=1', '-ar', '48000',
                        '-ac', '2', '-c:a', 'pcm_f32le', str(ins[k])], check=True)
    for case, (k, ch) in CASES.items():
        state = {i: v[0] for i, v in base.items()}
        for i in OFF:
            state[i] = 0
        state[0] = state[1] = state[4] = 0.5
        state.update(ch)
        proj, wav = out / f'{case}.rpp', out / f'{case}.wav'
        proj.write_text(rpp(ins[k], wav, state, base))
        for attempt in (1, 2):
            wav.unlink(missing_ok=True)
            r = subprocess.run([REAPER, '-newinst', '-nosplash', '-renderproject', str(proj)], capture_output=True, text=True, timeout=240)
            if wav.exists():
                break
        if not wav.exists():
            sys.exit(f'render failed {case} rc={r.returncode}')
        print(case, 'ok', flush=True)


main()
