#!/usr/bin/env python3
"""07-s4 driver: run archive regress.py block S4Drive with plan paths remapped (docs/gojira-measurements/v2 -> docs/archive/v2).
Usage (repo root): python3 -I docs/gojira-measurements/v3/iterations/07-s4-run.py <regress.py args...>
Archive files are not modified."""
import importlib.util, sys
from pathlib import Path
REG = Path('docs/archive/regression/regress.py').resolve()
spec = importlib.util.spec_from_file_location('regress', REG)
m = importlib.util.module_from_spec(spec)
sys.modules['regress'] = m
sys.argv = [str(REG)] + sys.argv[1:]
spec.loader.exec_module(m)
orig = m.load_plan
def load_plan():
    rows = orig()
    for r in rows:
        for k in ('input',):
            r[k] = r[k].replace('docs/gojira-measurements/v2', 'docs/archive/v2')
    return rows
m.load_plan = load_plan
from concurrent.futures import ThreadPoolExecutor  # spawn-start workers cannot import this dynamically loaded module
m.ProcessPoolExecutor = ThreadPoolExecutor
sys.exit(m.main())
