#!/usr/bin/env python3
"""07-s4 · fresh Archetype Gojira X captures of the six S4 pedal cases (OD/DRT x 0/0.5/1) for reference repeatability.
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
CASES = {}
for name, act, dist, lvl, tone in (('17', 17, 18, 19, 20), ('21', 21, 22, 23, 24)):
    for v in (0, 0.5, 1):
        CASES[f'pedal_{name}_{v:g}_S4_-18'] = {16: 1, act: 1, dist: v, lvl: 0.5, tone: 0.5}

if len(sys.argv) > 3 and sys.argv[3] == 'tone':  # knob law probe: Dist/Drive 0.5, Level 0.5, Tone/Filter 0..1
    CASES = {}
    for name, act, dist, lvl, tone in (('17', 17, 18, 19, 20), ('21', 21, 22, 23, 24)):
        for t in (0, 0.25, 0.5, 0.75, 1):
            CASES[f'tone_{name}_{t:g}_S4_-18'] = {16: 1, act: 1, dist: 0.5, lvl: 0.5, tone: t}

if len(sys.argv) > 3 and sys.argv[3] == 'hold':  # 07-drt-filter hold-out: DRT Filter at positions not used for the fit
    CASES = {f'tone_21_{t:g}_S4_-18': {16: 1, 21: 1, 22: 0.5, 23: 0.5, 24: t} for t in (0.125, 0.375, 0.625, 0.875)}

if len(sys.argv) > 3 and sys.argv[3] == 'holdod':  # 07-od-tone: OD Tone hold-out at Drive 5 + Tone x Drive cross-check (Drive 0/10)
    CASES = {f'tone_17_{t:g}_S4_-18': {16: 1, 17: 1, 18: 0.5, 19: 0.5, 20: t} for t in (0.125, 0.375, 0.625, 0.875)}
    for dv in (0, 1):
        for t in (0, 0.5, 1):
            CASES[f'td_17_d{dv:g}_t{t:g}_S4_-18'] = {16: 1, 17: 1, 18: dv, 19: 0.5, 20: t}

if len(sys.argv) > 3 and sys.argv[3] == 'valod':  # 07-od-tone: independent validation positions (not used in any fit)
    CASES = {f'tone_17_{t:g}_S4_-18': {16: 1, 17: 1, 18: 0.5, 19: 0.5, 20: t} for t in (0.0625, 0.1875, 0.3125, 0.6875, 0.8125, 0.9375)}

if len(sys.argv) > 3 and sys.argv[3] == 'val2':  # 07-od-tone: second independent set, taken after the 1/16 end knots were added to the fit
    CASES = {f'tone_17_{t:g}_S4_-18': {16: 1, 17: 1, 18: 0.5, 19: 0.5, 20: t} for t in (0.03125, 0.09375, 0.90625, 0.96875)}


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
    reps = int(sys.argv[2]) if len(sys.argv) > 2 else 2
    inp = out / 'in_S4_-18_lead.wav'
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(S4), '-af', f'adelay={int(LEAD * 1000)}:all=1', '-ar', '48000',
                    '-ac', '2', '-c:a', 'pcm_f32le', str(inp)], check=True)
    base = params()
    log = out / 'captures.tsv'
    with log.open('w') as lg:
        lg.write('case\trepeat\tsha256\tseconds\n')
        for rep in range(1, reps + 1):
            for case, ch in CASES.items():
                state = {i: v[0] for i, v in base.items()}
                for i in OFF:
                    state[i] = 0
                state[0] = state[1] = state[4] = 0.5
                state.update(ch)
                proj, wav = out / f'{case}_r{rep}.rpp', out / f'{case}_r{rep}.wav'
                proj.write_text(rpp(inp, wav, state, base))
                for attempt in (1, 2):
                    wav.unlink(missing_ok=True)
                    t = time.time()
                    r = subprocess.run([REAPER, '-newinst', '-nosplash', '-renderproject', str(proj)], capture_output=True, text=True, timeout=180)
                    if wav.exists():
                        break
                if not wav.exists():
                    sys.exit(f'render failed {case} r{rep} rc={r.returncode}')
                lg.write(f'{case}\t{rep}\t{sha(wav)}\t{time.time() - t:.1f}\n'); lg.flush()
                print(case, rep, 'ok', flush=True)
    print('input_sha256', sha(inp))


main()
