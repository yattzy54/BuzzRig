#!/usr/bin/env python3
"""M6 Freeze regression. Usage: 14-freeze.py baseline candidate new-run-directory.
WAVs stay in the run directory. Requires ffmpeg; optional Rabea reference is read from rabea.wav.
"""
import array
import math
from pathlib import Path
import subprocess
import sys
import wave

base, candidate, run = [Path(p).resolve() for p in sys.argv[1:4]]
run.mkdir(parents=True, exist_ok=True)
params = dict(postFxSecOn=1, shimmerOn=1, shimmerMix=100, shimmerDuck=0,
              shimmerDamping=6500, shimmerDecay=15, stereoIn=1)


def probe(sr, freq, anti=False, second=False):
    path = run / f'probe-{sr}-{freq}-{anti}-{second}.wav'
    data = array.array('h')
    for i in range(2 * sr):
        v = int(10000 * math.sin(2 * math.pi * freq * i / sr)) if i < sr else 0
        data.extend((v, -v if anti else v))
    if second:
        data = array.array('h', [0]) * (8 * sr) + data
    with wave.open(str(path), 'wb') as f:
        f.setparams((2, 2, sr, 0, 'NONE', ''))
        f.writeframes(data.tobytes())
    return path


def render(exe, src, tag, settings, block=512, tail=64, automation=()):
    path = run / f'{tag}.wav'
    command = [str(exe), '--all-off', '--in', str(src), '--out', str(path),
               '--block', str(block), '--tail-sec', str(tail), '--alloc-check', '--sr-check']
    for key, value in settings.items():
        command.extend(['--set', f'{key}={value}'])
    for env in automation:
        command.extend(['--automate-env', env])
    result = subprocess.run(command, capture_output=True, text=True, check=True)
    log = result.stdout + result.stderr
    assert 'alloc_check_new_calls\t0' in log, log
    print(tag, log.strip().replace('\n', ' '), flush=True)
    return path


def decode(path):
    return array.array('f', subprocess.check_output(['ffmpeg', '-v', 'error', '-i', str(path), '-f', 'f32le', '-']))


def db(value):
    return 20 * math.log10(max(1e-12, value))


def window(x, sr, t):
    y = x[2*sr*t:2*sr*(t+1)]
    assert len(y) == 2*sr and all(map(math.isfinite, y))
    return db(math.sqrt(sum(v*v for v in y)/len(y))), db(max(map(abs, y)))


def hold(path, sr, start=2, verify=True):
    x = decode(path)
    levels = [window(x, sr, t) for t in range(start, start+61)]
    drift = levels[-1][0] - levels[0][0]
    peak_growth = max(p for _, p in levels) - levels[0][1]
    print(path.stem, f'RMS {levels[0][0]:.3f} -> {levels[-1][0]:.3f}, drift {drift:.3f}, '
          f'RMS span {max(r for r,_ in levels)-min(r for r,_ in levels):.3f}, peak growth {peak_growth:.3f}, endpoint peak delta {levels[-1][1]-levels[0][1]:.3f} dB', flush=True)
    if verify:
        assert abs(drift) <= 1.0 and levels[0][0] > -90
        assert levels[-1][1] <= levels[0][1] + 1.0 and max(p for _,p in levels) < 0
    return x


def prepare_reference(source):
    """Isolated REAPER project, based on the Rabea X 00e parameter inventory."""
    reference_input = run / 'reference-input.wav'
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(source), '-af',
                    'adelay=2000:all=1,apad=pad_dur=62', '-c:a', 'pcm_f32le',
                    str(reference_input)], check=True)
    settings = {0: .5, 1: .5, 2: 0, 4: .5, 5: 0, 7: 0, 55: 0, 62: 0,
                67: 0, 73: 0, 79: 0, 80: 0, 81: 0, 110: 0, 134: 0, 168: 1,
                183: 0, 184: 1, 185: 1, 186: 0, 187: .5, 188: .5, 189: 1, 190: 1, 191: 0}
    envelopes = []
    for key, value in settings.items():
        envelope = f"      <PARMENV {key}:{key} 0 1 0.5\n        ACT 1 -1\n        PT 0 {value} 1\n"
        if key == 191:
            envelope += '        PT 3.2 1 1\n'
        envelopes.append(envelope + '      >')
    env = '\n'.join(envelopes)
    project = run / 'reference.rpp'
    project.write_text(f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE 48000 1 0
  RENDER_FILE "{run / 'rabea.wav'}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 48000
  RENDER_1X 2
  RENDER_RANGE 1 0 66 18 0
  RENDER_RESAMPLE 3 0 1
  RENDER_ADDTOPROJ 0
  RENDER_STEMS 0
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAQ==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
  <TRACK {{A1B2C3D4-0001-4000-8000-000000000099}}
    NAME "RabeaFreeze"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
    FX 1
    MAINSEND 1 0
    <FXCHAIN
      SHOW 0
      LASTSEL 0
      DOCKED 0
      BYPASS 0 0 0
      <AU "AU: Archetype Rabea X (Neural DSP)" "Neural DSP: Archetype Rabea X" "" 1635085670 1314016600 1313100624
      >
      WAK 0 0
{env}
    >
    <ITEM
      POSITION 0
      LENGTH 66
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{reference_input}"
      >
    >
  >
>
''')
    return reference_input


if __name__ == '__main__':
    src = probe(48000, 55)
    a = render(base, src, 'base', dict(params, shimmerPitch=4), 64)
    hold(a, 48000, verify=False)
    b = render(candidate, src, 'off', dict(params, shimmerPitch=4), 64)
    assert decode(a) == decode(b), 'Freeze-off changed the sound'
    for index in range(6):
        path = render(candidate, src, f'interval-{index}', dict(params, shimmerPitch=index), 64,
                      automation=('shimmerFreeze=0:0:1,1.2:1:1',))
        hold(path, 48000)
    for sr, block in ((44100, 512), (96000, 1024)):
        path = render(candidate, probe(sr, 55, True), f'low-anti-{sr}',
                      dict(params, shimmerPitch=5), block, automation=('shimmerFreeze=0:0:1,1.2:1:1',))
        hold(path, sr)
    # Capture from silence; a later signal must not enter the frozen network at AUX 100%.
    p = render(candidate, probe(48000, 55, second=True), 'empty-hold', dict(params, shimmerFreeze=1), tail=2)
    assert max(map(abs, decode(p))) < 1e-6
    # New input must not contaminate an already held tail (wet AUX).
    with wave.open(str(src), 'rb') as f:
        samples, fmt = f.readframes(f.getnframes()), f.getparams()
    extra_src = run / 'two-notes.wav'
    with wave.open(str(extra_src), 'wb') as f:
        f.setparams(fmt)
        f.writeframes(samples + bytes(6 * 48000 * 4) + samples)
    p = render(candidate, extra_src, 'input-isolation', dict(params, shimmerPitch=4), 64, 0,
               ('shimmerFreeze=0:0:1,1.2:1:1',))
    held = decode(run / 'interval-4.wav')
    x = decode(p)
    difference = max(abs(a-b) for a,b in zip(x, held))
    print('held input isolation max difference FS', difference, flush=True)
    assert difference <= 1e-6
    # Transient capture at minimum decay, with quick capture/release before final hold.
    impulse = run / 'impulse.wav'
    with wave.open(str(impulse), 'wb') as f:
        f.setparams((2, 2, 48000, 0, 'NONE', ''))
        data = array.array('h', [0]) * (48000 * 4)
        data[24000*2] = data[24000*2+1] = 30000
        f.writeframes(data.tobytes())
    p = render(candidate, impulse, 'transient-fast-freeze',
               dict(params, shimmerPitch=5, shimmerDecay=0.2, shimmerDamping=14000), 64, 64,
               ('shimmerFreeze=0:0:1,0.58:1:1,0.59:0:1,0.60:1:1',))
    hold(p, 48000)
    # Release and recapture, then bypass/re-enable on silence.
    p = render(candidate, src, 'release-recapture', dict(params, shimmerPitch=4, shimmerDecay=4.5), 64, 18,
               ('shimmerFreeze=0:0:1,1.2:1:1,4:0:1,5:1:1,8:0:1', 'shimmerOn=0:1:1,12:0:1,13:1:1'))
    x = decode(p)
    step = max(abs(x[i]-x[i-2]) for i in range(2,len(x)))
    print('release/recapture max step',step,'RMS',*[window(x,48000,t)[0] for t in (2,3,6,7,9,11,14)],flush=True)
    assert step <= .025 and window(x,48000,14)[0] < -100
    assert abs(window(x,48000,7)[0]-window(x,48000,6)[0]) <= 1
    assert window(x,48000,11)[0] < window(x,48000,9)[0]-10
    for name in ('DI_A01.wav', 'DI_B01.wav'):
        src = Path('docs/archive/v2/ab-verification/work/in') / name
        duration = float(subprocess.check_output(['ffprobe', '-v', 'error', '-show_entries', 'format=duration', '-of', 'default=noprint_wrappers=1:nokey=1', str(src)]))
        # Capture while the last second of actual DI is still present.
        capture = max(1, int(duration)-1)
        path = render(candidate, src, name+'-hold', dict(params, shimmerPitch=4), 512,
                      automation=(f'shimmerFreeze=0:0:1,{capture}:1:1',))
        hold(path, 48000, start=capture+1)
    # Repeat the original hold criterion on a recaptured, partially decayed tail.
    src = probe(48000, 55)
    p = render(candidate, src, 'long-recapture', dict(params, shimmerPitch=4, shimmerDecay=4.5), 64, 66,
               ('shimmerFreeze=0:0:1,1.2:1:1,4:0:1,5:1:1',))
    hold(p, 48000, start=6)
    reference_input = prepare_reference(src)
    for exe, tag, auto in ((base, 'reference-base', ()),
                           (candidate, 'reference-candidate', ('shimmerFreeze=0:0:1,3.2:1:1',))):
        path = render(exe, reference_input, tag, dict(params, shimmerPitch=1), 512, 0, auto)
        hold(path, 48000, start=4, verify=tag == 'reference-candidate')
    if (run/'rabea.wav').exists():
        hold(run/'rabea.wav', 48000, start=4, verify=False)
    else:
        print('Reference project prepared; render in an isolated REAPER instance with -newinst -nosplash -renderproject',
              run/'reference.rpp', flush=True)
