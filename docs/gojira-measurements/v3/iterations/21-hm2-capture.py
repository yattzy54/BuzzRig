#!/usr/bin/env python3
"""21-hm2: capture of Swedish Chainsaw (Helix Stadium Native AU) through 21-hm2-auhost.mm. No REAPER, no window.

  clang++ -std=c++20 -O2 -fobjc-arc 21-hm2-auhost.mm -framework Cocoa -framework AudioToolbox -o WORK/host
  WORK/host dump WORK/helix_state.plist
  python3 21-hm2-capture.py WORK rig                 (numpy, cbor2)
  python3 21-hm2-capture.py WORK ir ir2 bt s1 s2 imd v1 w v3 flat x r44100 r96000 [--di DI_A01.wav, needed by x]
WORK/d_<set>.pkl = (rate, [(input, knobs)], [output]). The plug-in state carries the preset as CBOR: one block is inserted, its four
knobs are set there. The plug-in runs at 48 kHz inside; its latency (16 / 57 / 93 samples at 48 / 44.1 / 96 kHz) is left in the output."""
import hashlib, json, pickle, plistlib, struct, subprocess, sys
from pathlib import Path
import cbor2
import numpy as np

WORK = Path(sys.argv[1]).resolve()
SEG, AN = .25, .1      # s per level step, s analysed at its end
LV = [-80, -70, -62, -54, -46, -38, -30, -22, -14, -6]
DT = [0, .05, .1, .15, .2, .25, .35, .5, .6, .75, .85, 1]
KT = [0, .1, .25, .4, .6, .75, .9, 1]
V1 = [(.07, .33, .67, .4), (.18, .8, .2, .6), (.3, .62, .85, .7), (.42, .05, .55, .35), (.55, .95, .95, .55), (.68, .45, .3, .8), (.8, .7, .72, .5), (.93, .2, .05, .65)]
V2 = [(.04, .72, .38, .45), (.22, .93, .88, .58), (.38, .15, .17, .33), (.57, .56, .93, .62), (.62, .97, .82, .52), (.72, .3, .45, .72), (.88, .85, .12, .38), (.96, .08, .78, .68)]
# 21-hm2-fit: held out before changing the clipper.
V3 = [(.06, .44, .87, .47), (.16, .91, .14, .61), (.28, .18, .58, .34), (.46, .77, .27, .53),
      (.54, .59, .96, .66), (.69, .06, .63, .41), (.83, .81, .08, .57), (.94, .26, .81, .73)]
BT = [(1, 1), (0, 0), (1, 0), (0, 1), (.75, .75), (.25, .25), (.9, .75), (.25, .9)]
knobs = lambda v: dict(zip(('drive', 'bass', 'treble', 'level'), v))


def state(block=True, enabled=True, **k):
    d = plistlib.load(open(WORK/'helix_state.plist', 'rb')); b = d['Line6PresetData']; o = b.index(b'APSH')
    size = struct.unpack('<I', b[o+8:o+12])[0]; m = cbor2.loads(b[o+32:o+24+size]); flow = m['preset']['flow'][0]
    f32 = lambda v: struct.unpack('<f', struct.pack('<f', v))[0]
    if block:
        flow['b13'] = flow['b01']
        flow['b01'] = {'@enabled': {'value': enabled}, 'harness': {'@enabled': {'value': True}}, 'path': 0, 'position': 1, 'type': 'fx',
                       'slot': [{'@enabled': {'value': enabled}, 'clonecid': 0, 'clonehash': None, 'model': 'HD2_DistSwedishChainsawMono', 'version': 0,
                                 'params': {n.capitalize(): {'value': f32(k.get(n, .5))} for n in ('bass', 'drive', 'level', 'treble')}}]}
    c = b'rpshrobc'+cbor2.dumps(m)
    d['Line6PresetData'] = b[:o]+b''.join(t+struct.pack('<IIIII', 1, len(c), 0, 0, x)+c for t, x in ((b'APSH', 1), (b'BPSH', 0)))
    return d


def run(jobs, sr=48000):
    D = WORK/'m'; D.mkdir(exist_ok=True); lines, outs = [], []
    for i, (x, k) in enumerate(jobs):
        st = D/('s_'+hashlib.md5(json.dumps(k, sort_keys=True).encode()).hexdigest()[:10]+'.plist'); plistlib.dump(state(**k), open(st, 'wb'))
        raw = np.asarray(x, '<f4').tobytes(); src = D/('i_'+hashlib.md5(raw).hexdigest()[:10]+'.f32'); src.write_bytes(raw)
        outs.append(D/f'o_{i}.f32'); lines.append(f'{sr}\t{st}\t{src}\t{outs[-1]}')
    (D/'jobs').write_text('\n'.join(lines)+'\n')
    p = subprocess.run(['nice', '-n', '10', str(WORK/'host'), str(D/'jobs')], capture_output=True, text=True, timeout=170)
    if p.returncode: sys.exit(f'host failed {p.returncode}: {p.stderr[-400:]}')
    return [np.fromfile(o, '<f4') for o in outs]


def stairs(steps, sr):
    n = int(SEG*sr); t = np.arange(n)/sr; w = np.minimum(1, np.minimum(np.arange(n), np.arange(n)[::-1])/(.003*sr))
    return np.concatenate([w*sum(a*np.sin(2*np.pi*f*t) for f, a in s) for s in steps])
def imp(sr, a=1e-5): x = np.zeros(sr); x[200] = a; return x
levels = lambda f, sr: stairs([[(f, 10**(l/20))] for l in LV], sr)
imd = lambda sr: stairs([[(a, 10**(l/20)/2), (b, 10**(l/20)/2)] for a, b in ((110, 170), (440, 560), (1000, 1300), (3000, 3700)) for l in (-60, -40, -20)], sr)


def jobs(name):
    s = 48000; held = lambda V: [(imp(s), knobs(v)) for v in V]+[(levels(f, s), knobs(v)) for v in V for f in (180, 900, 2600)]+[(imd(s), knobs(v)) for v in V]
    if name == 'ir': return s, [(imp(s), dict(drive=d)) for d in DT]+[(imp(s), {k: v}) for k in ('bass', 'treble', 'level') for v in KT]
    if name == 'ir2': return s, [(imp(s), dict(drive=d)) for d in (.025, .125, .65, .9)]
    if name == 'bt': return s, [(imp(s), dict(bass=b, treble=t)) for b, t in BT]
    if name in ('s1', 's2'): return s, [(levels(f, s), dict(drive=d)) for d in ((0, .1, .25) if name == 's1' else (.5, .75, 1)) for f in (110, 440, 1500, 4000)]
    if name == 'imd': return s, [(imd(s), dict(drive=d)) for d in (0, .25, .5, 1)]
    if name == 'v3': return s, held(V3)
    if name == 'flat': return s, held([(d, .5, .5, level) for d, _, _, level in V3])
    if name in ('v1', 'w'): return s, held(V1 if name == 'v1' else V2)
    if name.startswith('r') and name[1:].isdigit():
        r = int(name[1:]); return r, [(imp(r), dict(drive=d)) for d in (0, .25, .5, 1)]+[(imp(r), dict(bass=1)), (imp(r), dict(treble=1))]+[(10**(-12/20)*np.sin(2*np.pi*7310*np.arange(r)/r), {})]
    if name == 'x':     # repeats, DI, aliasing
        import soundfile
        di, r = soundfile.read(sys.argv[sys.argv.index('--di')+1]); di = di if di.ndim == 1 else di[:, 0]; assert r == s
        a = max(0, int(np.argmax(abs(di)))-24000); di = di[a:a+4*s]; mix = np.concatenate([imp(24000, 1e-4), di[:s]])
        return s, [(mix, k) for k in ({}, knobs(V1[6])) for _ in range(5)]+[(di, {}), (di, knobs(V1[6]))]+[(10**(-12/20)*np.sin(2*np.pi*f*np.arange(s)/s), {}) for f in (3110, 7310)]
    sys.exit('unknown set '+name)


def rig():
    s = 48000; t = np.arange(s)/s; x = np.zeros(3*s); x[s:2*s] = .06*np.sin(2*np.pi*220*t); x[int(2.5*s)] = .25; x = x.astype('<f4')
    C = [('empty preset', dict(block=False)), ('block off', dict(enabled=False)), ('all .5', {}), ('drive 0', dict(drive=0)), ('drive 1', dict(drive=1)), ('level .8', dict(level=.8)),
         ('bass 1', dict(bass=1)), ('treble 0', dict(treble=0))]
    for (name, _), y in zip(C, run([(x, k) for _, k in C])):
        F = abs(np.fft.rfft(y[int(1.3*s):int(1.8*s)].astype(float))); db = lambda v: 20*np.log10(max(v, 1e-12))
        print(f'{name:13s} rms {db(y[int(1.3*s):int(1.8*s)].std()):7.2f}  H2..H5', [round(float(db(F[110*k]/F[110])), 1) for k in range(2, 6)], 'max|y[16:]-x| %.3g' % abs(y[16:]-x[:-16]).max())


if __name__ == '__main__':
    a = sys.argv[2:]; a = a[:a.index('--di')] if '--di' in a else a
    for name in a:
        if name == 'rig': rig(); continue
        sr, J = jobs(name); Y = run(J, sr); pickle.dump((sr, J, Y), open(WORK/f'd_{name}.pkl', 'wb')); print(name, len(J), 'done', flush=True)
