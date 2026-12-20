"""Re-render all TC-06 inputs against the saved Thall deltas and check the two bands."""
import csv
import math
import sys
import tempfile
from pathlib import Path
from statistics import median

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base.parent))
from measure import TC02, TC05, metrics, render

sources = {'di': (TC02/'inputs/tc02_di.wav', 81),
           'tempo': (base/'tempo.wav', 48),
           'low': (TC05/'inputs/tc05_chug_in.wav', 30)}
with open(base/'attack-body.csv') as f:
    rows = list(csv.DictReader(f))

failed = []
with tempfile.TemporaryDirectory() as work:
    dst = Path(work)/'wet.wav'
    for series, (src, count) in sources.items():
        errors = {'attack': [], 'body': []}
        repeat = 0
        for c in (25, 50, 75, 100):
            batch = [r for r in rows if r['series']==series and int(r['chug'])==c]
            events = [(r['event'], int(r['start']), int(r['end'])) for r in batch]
            if len(set(events)) != count or len(batch) != count:
                raise ValueError(f'Incomplete {series} at {c}%')
            if c == 25:
                expected = events
                render(sys.argv[1], src, dst, 0)
                dry = metrics(dst, events)
            if events != expected:
                raise ValueError('Inconsistent event positions')
            render(sys.argv[1], src, dst, c)
            for row, x, y in zip(batch, dry, metrics(dst, events)):
                for i, key in enumerate(errors):
                    delta = y[i] - x[i]
                    err = abs(delta - float(row['ref_'+key]))
                    if not math.isfinite(err):
                        raise ValueError('Non-finite band measurement')
                    errors[key].append(err)
                    repeat = max(repeat, abs(delta - float(row['after_'+key])))
        for key, values in errors.items():
            med, p90 = median(values), sorted(values)[math.ceil(.9*len(values))-1]
            print(series, key, len(values), 'median', round(med,4), 'p90', round(p90,4))
            if med > 1.5 or p90 > 3:
                failed.append((series,key))
        print(series, 'max deviation from saved candidate (dB)', repeat)
if failed:
    sys.exit(f'Outside TC-06 thresholds: {failed}')
