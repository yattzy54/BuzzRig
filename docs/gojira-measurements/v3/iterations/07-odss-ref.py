#!/usr/bin/env python3
"""07-od-small-signal (derived from 07-odlf-ref.py / 07-s4-ref.py). Modes: sstrain (S4 -48/-27 Drive 0; S4 -36 Drive .05/.25/.5/1 and Drive 0 Tone 0/10), ssval (independent, captured after the constants were fixed; see report).
07-od-drive-lf (derived from 07-s4-ref.py) · OD low-Drive captures of Gojira X. Modes: lfval (Drive .05/.1/.25 at S4_-18, Tone 5), lflev (Drive 0 at S4_-36 / S4_-6, Tone 5), lfd0 (Drive 0 repeat).
07-s4 · fresh Archetype Gojira X captures of the six S4 pedal cases (OD/DRT x 0/0.5/1) for reference repeatability.
Usage (repo root): python3 07-s4-ref.py OUT_DIR [REPEATS]
Isolated REAPER CLI (-newinst -renderproject), 48 kHz float32 stereo, 1x offline. State = archive parameters.tsv defaults,
sections off exactly as capture-primary.lua reset(), then the case changes. Input = S4_-18 with 1.5 s silence prepended
(async-init warm-up); analysis trims it. Stdlib only."""
import hashlib, os, subprocess, sys, time
from pathlib import Path

REAPER = '/Applications/REAPER.app/Contents/MacOS/REAPER'
ARCH = Path('docs/archive')
SYNDIR = Path(os.environ['ODSS_SYN'])   # S4_-48 / -27 are S4_-18 scaled by ffmpeg volume (float32)
LEAD = 1.5
DUR = 17.0
OFF = [2, 5, 7, 8, 12, 16, 17, 21, 25, 27, 32, 57, 83, 120, 121, 132]
CASES = {}
for name, act, dist, lvl, tone in (('17', 17, 18, 19, 20), ('21', 21, 22, 23, 24)):
    for v in (0, 0.5, 1):
        CASES[f'pedal_{name}_{v:g}_S4_-18'] = {16: 1, act: 1, dist: v, lvl: 0.5, tone: 0.5}

MODE = sys.argv[3]
CASES = {}   # name -> (state, input level tag)
if MODE == 'sstrain':
    for lv in ('S4_-48', 'S4_-27'):
        CASES[f'ss_17_d0_t0.5_{lv}'] = ({16: 1, 17: 1, 18: 0, 19: 0.5, 20: 0.5}, lv)
    for d in (0.05, 0.25, 0.5, 1.0):
        CASES[f'ss_17_d{d:g}_t0.5_S4_-36'] = ({16: 1, 17: 1, 18: d, 19: 0.5, 20: 0.5}, 'S4_-36')
    for t in (0, 1):
        CASES[f'ss_17_d0_t{t:g}_S4_-36'] = ({16: 1, 17: 1, 18: 0, 19: 0.5, 20: t}, 'S4_-36')
if MODE == 'ssgrid':   # level grid for the level-dependence of the saturated levels (Tone 5)
    for d, lvs in ((0.1, ('S4_-27',)), (0.5, ('S4_-48', 'S4_-27', 'S4_-18', 'S4_-6')), (1.0, ('S4_-48', 'S4_-27', 'S4_-18', 'S4_-6'))):
        for lv in lvs:
            CASES[f'ss_17_d{d:g}_t0.5_{lv}'] = ({16: 1, 17: 1, 18: d, 19: 0.5, 20: 0.5}, lv)
if MODE == 'ssval':   # independent hold-out: captured while the constants were still being fitted, but NEVER used in any fit (evaluated only after the constants were frozen)
    for d in (0.02, 0.075, 0.15, 0.35):
        CASES[f'ssv_17_d{d:g}_t0.5_S4_-36'] = ({16: 1, 17: 1, 18: d, 19: 0.5, 20: 0.5}, 'S4_-36')
    for lv in ('S4_-42', 'S4_-30', 'S4_-12'):
        CASES[f'ssv_17_d0_t0.5_{lv}'] = ({16: 1, 17: 1, 18: 0, 19: 0.5, 20: 0.5}, lv)
    CASES['ssv_17_d0.1_t0.5_S4_-48'] = ({16: 1, 17: 1, 18: 0.1, 19: 0.5, 20: 0.5}, 'S4_-48')
    CASES['ssv_17_d0.75_t0.5_S4_-27'] = ({16: 1, 17: 1, 18: 0.75, 19: 0.5, 20: 0.5}, 'S4_-27')
    for t in (0.25, 0.75):
        CASES[f'ssv_17_d0_t{t:g}_S4_-36'] = ({16: 1, 17: 1, 18: 0, 19: 0.5, 20: t}, 'S4_-36')
    for lv_, lvl in (('L25', 0.25), ('L75', 0.75)):
        CASES[f'ssv_17_d0.1_t0.5_{lv_}_S4_-36'] = ({16: 1, 17: 1, 18: 0.1, 19: lvl, 20: 0.5}, 'S4_-36')
if MODE == 'lfval':
    for d in (0.05, 0.1, 0.25):
        CASES[f'lf_17_d{d:g}_t0.5_S4_-18'] = ({16: 1, 17: 1, 18: d, 19: 0.5, 20: 0.5}, 'S4_-18')
if MODE == 'lflev':
    for lv in ('S4_-36', 'S4_-6'):
        CASES[f'lf_17_d0_t0.5_{lv}'] = ({16: 1, 17: 1, 18: 0, 19: 0.5, 20: 0.5}, lv)
if MODE == 'lfhold':   # independent hold-out, captured AFTER the constants fx0 = 27 Hz, p = 5 were fixed
    for d in (0.02, 0.075, 0.15, 0.35):
        CASES[f'lf_17_d{d:g}_t0.5_S4_-18'] = ({16: 1, 17: 1, 18: d, 19: 0.5, 20: 0.5}, 'S4_-18')
    for t in (0, 1):
        CASES[f'lf_17_d0.1_t{t:g}_S4_-18'] = ({16: 1, 17: 1, 18: 0.1, 19: 0.5, 20: t}, 'S4_-18')
    for lv in ('S4_-36', 'S4_-6'):
        CASES[f'lf_17_d0.1_t0.5_{lv}'] = ({16: 1, 17: 1, 18: 0.1, 19: 0.5, 20: 0.5}, lv)
if MODE == 'lfd0':
    CASES['lf_17_d0_t0.5_S4_-18'] = ({16: 1, 17: 1, 18: 0, 19: 0.5, 20: 0.5}, 'S4_-18')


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
    reps = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    inps = {}
    for tag in sorted({v[1] for v in CASES.values()}):
        inps[tag] = out / f'in_{tag}_lead.wav'
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(SYNDIR / f'{tag}.wav'), '-af', f'adelay={int(LEAD * 1000)}:all=1', '-ar', '48000',
                        '-ac', '2', '-c:a', 'pcm_f32le', str(inps[tag])], check=True)
    base = params()
    with (out / 'captures.tsv').open('w') as lg:
        lg.write('case\trepeat\tsha256\tseconds\n')
        for rep in range(1, reps + 1):
            for case, (ch, tag) in CASES.items():
                state = {i: v[0] for i, v in base.items()}
                for i in OFF:
                    state[i] = 0
                state[0] = state[1] = state[4] = 0.5
                state.update(ch)
                proj, wav = out / f'{case}_r{rep}.rpp', out / f'{case}_r{rep}.wav'
                proj.write_text(rpp(inps[tag], wav, state, base))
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
    for tag, p in inps.items():
        print('input_sha256', tag, sha(p))


main()
