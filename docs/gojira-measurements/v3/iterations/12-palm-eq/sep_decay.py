# 12-palm-eq-detect, step (a), offline screening on the dev set only.
#   uv run --with numpy --with scipy python sep_decay.py RENDERS   (RENDERS/st0, RENDERS/st-12: cabinet output)
# Feature: fall of a causal mean-square envelope (tau >= 8 ms) from its peak since the attack,
# read T ms after the DI peak with 3 ms of lookahead. Attack times come from the DI (oracle).
import sys
import numpy as np, scipy.signal as sg
from detect_common import *

TAUS = [8, 12, 16, 24]
TS = [10, 20, 30, 40, 50, 60, 80, 100, 120]
LOOK = 3 * MS

def envelope(x, tau):
    a = 1 - np.exp(-1 / (tau * 1e-3 * SR))
    return 10 * np.log10(sg.lfilter([a], [1, a - 1], x * x) + 1e-14)

def features(x, ev, tau):
    e = envelope(x, tau)
    out = np.full((len(ev), len(TS)), np.nan)
    for i, (s, _) in enumerate(ev):
        seg = e[s:s + TS[-1] * MS + LOOK + 1]
        drop = np.maximum.accumulate(seg) - seg
        for j, t in enumerate(TS):
            idx = t * MS + LOOK
            if idx < len(drop):
                out[i, j] = drop[idx]
    return out

def control():
    """Positive control: the same feature on the DI itself, which defines the labels."""
    print('## control: same feature on the dry DI (dev)')
    for tau in [8, 24]:
        F = {'mute': [], 'open': []}
        for nm in DEV[:-1]:
            ev = events(nm)
            f = features(load(di_path(nm)), ev, tau)
            for cls in F:
                F[cls] += [f[i] for i, (_, c) in enumerate(ev) if c == cls]
        m, o = np.array(F['mute']), np.array(F['open'])
        if tau == 8:
            for lab, v in [('mute', m), ('open', o)]:
                print('  DI %s p50 dB | ' % lab + ' '.join('%5.1f' % q for q in np.nanmedian(v, axis=0)))
        print('  DI %3d ms | ' % tau + ' '.join('%5.2f' % auc(m[:, j], o[:, j]) for j in range(len(TS))))

def alignment(root):
    """Lag of the render's onset strength behind the DI, to make sure T counts from the same attack."""
    for st in ['0', '-12']:
        lags = {}
        for nm in DEV:
            a, b = (np.maximum(np.diff(envelope(load(p), 8)[::MS]), 0) for p in (di_path(nm), f'{root}/st{st}/{nm}.wav'))
            n = min(len(a), len(b))
            c = sg.correlate(b[:n], a[:n], 'full')
            lags[nm] = int(np.argmax(c[n - 101:n + 100]) - 100)
        print(f'## onset lag render - DI, ms, transpose {st}: {lags}')

def main(root):
    control()
    alignment(root)
    for st in ['0', '-12']:
        data = {}
        for nm in DEV:
            y = load(f'{root}/st{st}/{nm}.wav')
            data[nm] = (events(nm), {'full': y, 'bell': bell(y)})
        print(f'\n## transpose {st}: AUC(mute > open) of the drop, dev DI (A01 A02 A03 B02)')
        print('signal tau | ' + ' '.join('T=%3d' % t for t in TS))
        for sig in ['full', 'bell']:
            for tau in TAUS:
                F = {'mute': [], 'open': []}
                for nm in DEV[:-1]:
                    ev, sigs = data[nm]
                    f = features(sigs[sig], ev, tau)
                    for cls in F:
                        F[cls] += [f[i] for i, (_, c) in enumerate(ev) if c == cls]
                m, o = np.array(F['mute']), np.array(F['open'])
                print('%4s %3d ms | ' % (sig, tau) + ' '.join('%5.2f' % auc(m[:, j], o[:, j]) for j in range(len(TS)))
                      + '   n=%d/%d' % (len(m), len(o)))
                if tau == 8:
                    for lab, a in [('mute', m), ('open', o)]:
                        p = np.nanpercentile(a, [10, 50, 90], axis=0)
                        for q, row in zip([10, 50, 90], p):
                            print('     %s p%d dB | ' % (lab, q) + ' '.join('%5.1f' % v for v in row))
                ev, sigs = data['DYN']
                f = features(sigs[sig], ev, tau)
                sec = np.array([s / SR for s, _ in ev])
                chord = f[(sec >= 6.9) & (sec < 7.5)]
                palm = f[(sec >= 9.9) & (sec < 12)]
                if tau in (8, 24):
                    print('     dynamic.wav first chord event of %d, dB | ' % len(chord) + ' '.join('%5.1f' % v for v in chord[0]))
                    print('     dynamic.wav palm median (n=%d) | ' % len(palm) + ' '.join('%5.1f' % v for v in np.median(palm, axis=0)))
        print('events:', {nm: (sum(c == 'mute' for _, c in data[nm][0]), sum(c == 'open' for _, c in data[nm][0])) for nm in DEV})

if __name__ == '__main__':
    main(sys.argv[1])
