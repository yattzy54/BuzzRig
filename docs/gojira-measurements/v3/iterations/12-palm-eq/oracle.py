# 12-palm-eq-detect: how late may a perfect decision come? Dev set only.
# Ideal classifier, real cut y = x - (1-g)*BP(x): "engage" switches the cut on T ms after a mute attack,
# "release" keeps it on from the start and drops it T ms after an open attack. 5 ms ramp in both.
import sys
import numpy as np
from detect_common import *

TS = [0, 5, 10, 15, 20, 25, 30, 40, 50, 60, 80, 100]

def profile(t_ms, engage, gr_db):
    t = np.arange(20 * MS, 120 * MS) / MS - t_ms
    r = np.where(t > 0, 1 - np.exp(-t / 5.0), 0.0)
    g = 10 ** (-gr_db * (r if engage else 1 - r) / 20)
    return 1 - g

def main(root):
    for st in ['0', '-12']:
        data = []
        for nm in DEV:
            x = load(f'{root}/st{st}/{nm}.wav')
            data.append((nm, events(nm), x, bell(x), band(x), band(bell(x))))
        # The cut moves slowly against 100-200 Hz, so band(y) = band(x) - cut * band(BP x).
        for gr in [3, 6]:
            for engage, cls in [(True, 'mute'), (False, 'open')]:
                for label, names in [('dev DI', DEV[:-1]), ('dynamic.wav', ['DYN'])]:
                    row = []
                    for t in TS:
                        cut = profile(t, engage, gr)
                        vals = []
                        for nm, ev, x, bp_, bx, bb in data:
                            if nm not in names:
                                continue
                            if nm == 'DYN':
                                a, b = (10, 12) if cls == 'mute' else (7, 10)
                                c = np.zeros((b - a) * SR)
                                for s, _ in ev:
                                    lo = s + 20 * MS - a * SR
                                    if a <= s / SR < b or (cls == 'open' and 6.9 <= s / SR < b):
                                        n = min(len(c) - lo, len(cut))
                                        if n > 0:
                                            c[lo:lo + n] = cut[:n]
                                            # hold the last value until the next attack
                                            c[lo + n:] = cut[-1]
                                ref = bx[a * SR:b * SR]
                                y = ref - c * bb[a * SR:b * SR]
                                vals.append(20 * np.log10(np.linalg.norm(y) / np.linalg.norm(ref)))
                                continue
                            for s, c in ev:
                                w = window(s)
                                if c != cls or w.stop > len(x):
                                    continue
                                ref = bx[w]
                                if np.sqrt(np.mean(ref ** 2)) < 1e-5:
                                    continue
                                y = ref - cut * bb[w]
                                vals.append(20 * np.log10(np.linalg.norm(y) / np.linalg.norm(ref) + 1e-12))
                        row.append(np.median(vals))
                    print('st %3s GR %d %-7s %-11s median dB | ' % (st, gr, 'engage' if engage else 'release', label)
                          + ' '.join('T%d=%.2f' % (t, v) for t, v in zip(TS, row)))

if __name__ == '__main__':
    main(sys.argv[1])
