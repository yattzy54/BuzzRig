"""Run the TC-05 checks in independent processes for each rate and input layout."""
import csv
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from itertools import product
from pathlib import Path

scripts = Path(__file__).resolve().parents[2]/'thall-chug-tc05/scripts'
source = (scripts/'checks.py').read_text()
matrix = 'product([44100,48000,96000],[0,1])'
if source.count(matrix) != 1:
    raise RuntimeError('Check TC-05 matrix before splitting the run')
renderer = Path(sys.argv[1]).resolve()

def check(case):
    with tempfile.TemporaryDirectory() as work:
        script = 'import sys; sys.path.insert(0,' + repr(str(scripts)) + ')\n' + source.replace(matrix, repr([case]))
        log = subprocess.check_output([sys.executable, '-c', script, renderer], cwd=work, text=True)
        with open(Path(work)/'checks.csv') as f:
            rows = list(csv.DictReader(f))
        if len(rows) != 24 or any(float(row['block_diff']) != 0 for row in rows):
            raise ValueError(case)
        return log, rows

with ThreadPoolExecutor(max_workers=6) as pool, open('technical.csv','w') as f:
    writer = None
    for log, rows in pool.map(check, product([44100,48000,96000],[0,1])):
        print(log.strip(), flush=True)
        if writer is None:
            writer = csv.DictWriter(f, fieldnames=rows[0].keys())
            writer.writeheader()
        writer.writerows(rows)
