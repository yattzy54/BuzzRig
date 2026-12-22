#!/usr/bin/env python3
"""06-modern-fit4 · offline host for the reference (AU Archetype Rabea X via pedalboard, no REAPER).
  from the repo root: <venv with pedalboard numpy>/bin/python docs/gojira-measurements/v3/iterations/06-modern-fit4-host.py
Run as a script it checks the rig: 48 kHz 00e probes (main + linear) against the stored REAPER captures 00e-modern-*.csv."""
import csv, ctypes, importlib.util, sys, tempfile, time
from pathlib import Path
import numpy as np
HERE = Path(__file__).resolve().parent
def load(name, file):
    spec = importlib.util.spec_from_file_location(name, HERE/file); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m
e00 = load('e00', '00e-vintage.py'); base = e00.base
AU = '/Library/Audio/Plug-Ins/Components/Archetype Rabea X.component'
_cf = ctypes.CDLL('/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation')
_cf.CFRunLoopRunInMode.argtypes = [ctypes.c_void_p, ctypes.c_double, ctypes.c_bool]
_mode = ctypes.c_void_p.in_dll(_cf, 'kCFRunLoopDefaultMode')
def pump(sec):
    """Serve the macOS message loop like any host does: without it the plug-in never finishes its start-up and stays silent."""
    end = time.time()+sec
    while time.time() < end: _cf.CFRunLoopRunInMode(_mode, .02, False)
class Rabea:
    """Modern Fuzz only (same switches as 00e-rabea-capture.make_rpp); render() returns latency-aligned left output."""
    def __init__(self, sr=48000, block=512):
        import pedalboard
        self.p = pedalboard.load_plugin(AU); self.sr, self.block = sr, block
        self.keys = list(self.p.parameters); self.last = None
        self.p.process(np.zeros((2, sr), np.float32), sr, block, True); pump(3)   # asynchronous DSP initialisation
        self.lag = 0; d = np.zeros(sr); d[sr//2] = .5; y = self.render(d, p73=0)   # latency from the dry path (REAPER compensates it itself)
        self.lag = int(np.argmax(np.abs(y)))-sr//2
    def set(self, ch):
        params = {**base.BASE_ALL_OFF, 55: 1, 70: 1, 73: 1, **ch}
        for pid, v in params.items():
            lo, hi, _ = base.PARAM_RANGE.get(pid, (0, 1, .5))
            self.p.parameters[self.keys[pid]].raw_value = (v-lo)/(hi-lo)
        self.p.process(np.zeros((2, self.sr), np.float32), self.sr, self.block, False); pump(.5)
    def render(self, x, **ch):
        ch = {int(k[1:]): v for k, v in ch.items()}
        if ch != self.last: self.set(ch); self.last = ch
        self.p.process(np.zeros((2, self.sr), np.float32), self.sr, self.block, False)
        x = np.concatenate([x, np.zeros(self.lag)]); s = np.stack([x, x]).astype(np.float32)
        y = self.p.process(s, self.sr, self.block, False)
        assert y.shape == s.shape and np.isfinite(y).all(); return y[0, self.lag:].astype(np.float64)
if __name__ == '__main__':
    R = Rabea(); print('latency', R.lag); tmp = Path(tempfile.mkdtemp())
    for lin, f in ((False, '00e-modern-metrics.csv'), (True, '00e-modern-linear.csv')):
        x, sg = e00.probe(48000, tmp/'p.wav', lin)
        print(f, 'probe SHA256', base.sha256_file(tmp/'p.wav'))
        ref = {r['segment']: r for r in csv.DictReader(open(HERE/f)) if r['sr'] == '48000' and r['case'] == 'center'}
        y = R.render(x); worst = {}
        for s in sg:
            m = e00.metrics(x, y, 48000, s)
            for k, v in m.items():
                if k in ('segment', 'start_s') or not ref[s[0]].get(k) or 'nonharm' in k or (k.startswith('h') and v < -90): continue
                d = abs(v-float(ref[s[0]][k])); g = 'dc' if k == 'dc' else 'rms/peak/gain' if ('rms' in k or 'peak' in k or 'gain' in k) else 'harmonics'
                if d > worst.get(g, (-1,))[0]: worst[g] = (d, s[0], k)
        print('max |new - stored|:', worst, flush=True)
