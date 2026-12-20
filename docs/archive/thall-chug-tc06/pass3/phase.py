"""Quiet plucks at different starting phases. Repeat each capture twice."""
import array
import csv
import math
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from measure import SR, metrics, ref_render, render, wav

samples = array.array('f')
events = []
for phase in (0, 0.37, 1.2, 2.4):
    for freq in (41.2034, 46.2493, 55, 65.4064, 82.4069):
        samples.extend([0] * SR)
        start = len(samples)
        note = []
        for i in range(SR // 4):
            t = i / SR
            y = sum(a * math.exp(-t * (1 + 0.15*k) / 1.6)
                    * math.sin((k+1) * (2*math.pi*freq*t + phase))
                    for k, a in enumerate((1, .55, .35, .22, .14, .09, .06, .04)))
            note.append(y * min(1, t/.004, (.25-t)/.05))
        gain = 10**(-30/20) / max(map(abs, note))
        samples.extend(v*gain for v in note)
        events.append(((phase, freq), start, len(samples)))

with tempfile.TemporaryDirectory() as work, open('phase.csv', 'w') as f:
    src, dst = Path(work)/'src.wav', Path(work)/'dst.wav'
    wav(src, samples)
    dry = metrics(src, events)
    out = csv.writer(f)
    out.writerow(['engine','phase','hz','dry_attack','attack_delta','body_delta','repeat_max_db'])
    for name, exe in zip(('before','after','thall'), sys.argv[1:]):
        runs = []
        for _ in range(2):
            if name == 'thall':
                ref_render(src, dst, 100, exe)
            else:
                render(exe, src, dst, 100)
            runs.append(metrics(dst, events))
        for (tag, _, _), d, a, b in zip(events, dry, *runs):
            out.writerow([name, *tag, d[0], a[0]-d[0], a[1]-d[1], max(abs(a[i]-b[i]) for i in (0,1))])
