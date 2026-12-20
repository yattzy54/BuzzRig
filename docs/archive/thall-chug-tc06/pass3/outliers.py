"""List all low-note attack errors over 3 dB without applying a noise floor."""
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from measure import TC05, band, rms

dry = band(TC05 / 'inputs/tc05_chug_in.wav', 1000, 5000)
with open('attack-body.csv') as src, open('outliers.csv', 'w') as dst:
    out = csv.writer(dst)
    out.writerow(['event', 'chug', 'dry_dbfs', 'thall_delta', 'buzz_delta', 'error_db'])
    for row in csv.DictReader(src):
        if row['series'] != 'low' or abs(float(row['after_attack_error'])) <= 3:
            continue
        start = int(row['start'])
        level = rms(dry, start, min(start + 960, int(row['end'])))
        out.writerow([row['event'], row['chug'], level, row['ref_attack'],
                      row['after_attack'], row['after_attack_error']])
