"""python 04-chug-detector.py BUILD > results.csv. Offline upper bound with known level calibration."""
from pathlib import Path
import csv
import runpy
import sys
import tempfile

import numpy as np
from scipy import signal
from scipy.io import wavfile

here = Path(__file__).parent
r = runpy.run_path(str(here / '04-chug-recovery.py'))
chain = runpy.run_path(str(here / '04-chug-chain.py'))
labels = runpy.run_path(str(here / '04-chug-labels.py'))
with (here / '04-chug-labels.csv').open() as f:
    rows = list(csv.DictReader(f))

# Freeze before evaluation. No envelope is allowed to open the detector by itself.
law = r"""
static void adjust(float& s, float& ms, float x) {
    if (ms >= 0) return;
    static float low = 0, bass = 0, full = 0;
    low += .02712f * (x - low); // ~210 Hz
    bass += .00416f * (low*low - bass);
    full += .00416f * (x*x - full);
    s *= .8f + .2f * std::clamp(bass / (full + 1.e-10f), 0.f, 1.f);
}
"""


def events(s):
    last = -2160
    for i in np.flatnonzero(np.diff((s >= .8).astype(int)) == 1) + 1:
        if i-last >= 2160:
            yield i, i+1, 'trigger'
            last = i


writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(['di', 'shift', 'input_db', 'law', 'miss_mute', 'miss_open', 'extra', 'attack_p95'])
with tempfile.TemporaryDirectory() as work:
    tmp = Path(work)
    exe = r['compile_probe'](tmp, law)
    for name in sorted({a['di'] for a in rows}):
        sub = [a for a in rows if a['di'] == name]
        x = r['read'](name, sub[0]['sha256'])
        calibration = .04 / np.sqrt(np.mean(x.astype(float)**2))
        # Keep context across separated windows. Only score marked intervals.
        start = max(0, min(int(a['start_ms']) for a in sub)-600)
        stop = max(int(a['end_ms']) for a in sub)+100
        x = x[start*48:stop*48]
        marks = [((int(a['start_ms'])-start)*48, (int(a['end_ms'])-start)*48,
                  a['label'], a['end_kind']) for a in sub]
        for shift in ([0, -2, -5, -12] if name in ('A03', 'B01') else [0]):
            z = x
            if shift:
                wavfile.write(tmp/'in.wav', 48000, x)
                z, _, _ = chain['render'](Path(sys.argv[1])/'buzzrig_render', tmp/'in.wav',
                                          tmp/'out.wav', 'bypass', shift, 'chug', False, False, None)
            for db in (-12, 0, 12):
                level = 10**(db/20)
                for mode in ('stock', 'cal', 'bass'):
                    scale = level if mode == 'stock' else calibration
                    y, _, s, _ = r['probe'](exe, z*scale, 75, -1 if mode == 'bass' else 0)
                    hf = signal.sosfilt(signal.butter(4, [1000, 5000], btype='bandpass',
                                                     fs=48000, output='sos'), y/scale)
                    attack = np.array([10*np.log10(1e-20+np.mean(hf[a:a+960]**2))
                                       for a, b, tag, _ in marks if tag in ('mute', 'open')])
                    if mode == 'stock':
                        ref = attack
                    hits = list(events(s))
                    _, extra = labels['score'](marks, hits)
                    misses = [sum(tag == t and not any(abs(i-a) <= 720 for i, _, _ in hits)
                                  for a, b, tag, _ in marks) for t in ('mute', 'open')]
                    writer.writerow([name, shift, db, mode, *misses, extra,
                                     round(np.percentile(abs(attack-ref), 95), 5)])
