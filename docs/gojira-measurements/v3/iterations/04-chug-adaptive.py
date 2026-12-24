"""Offline recovery experiment. Pass the same Ninja build as for 04-chug-recovery.py."""
from pathlib import Path
import runpy
import tempfile

import numpy as np

r = runpy.run_path(str(Path(__file__).with_name('04-chug-recovery.py')))
law = r"""
static void adjust(float& s, float& ms, float) {
    if (ms >= 0) return;
    // One instance per process. Forget tempo after 450 ms without reliable attacks.
    static int elapsed = 21601, count = 0, gaps[3]{};
    static float release = 120.f;
    static bool armed = true;
    if (++elapsed > 21600) { count = 0; release = 120.f; }
    if (s < .25f) armed = true;
    if (s >= .8f && armed) {
        armed = false;
        if (elapsed >= 2160) {
            if (elapsed <= 21600) {
                gaps[count++ % 3] = elapsed;
                if (count >= 3) {
                    auto sorted = std::array{gaps[0], gaps[1], gaps[2]};
                    std::sort(sorted.begin(), sorted.end());
                    const float goal = std::clamp(.72f * static_cast<float>(sorted[1]) / 48.f, 35.f, 120.f);
                    release += std::clamp(goal - release, -25.f, 25.f);
                }
            }
            elapsed = 0;
        }
    }
    ms = release;
}
"""
with tempfile.TemporaryDirectory() as work:
    exe = r['compile_probe'](Path(work), law)
    a = r['read']('A03', 'a1c90128d9b6da832d68bb198f0359325ec40dc9f40c94cc22843479110d5e63')
    for gaps in ([100]*8+[75]*8+[150]*8, [83, 83, 167, 83, 50, 33, 83, 500, 83, 83],
                 [111, 111, 111, 222, 111, 56, 55, 111, 111, 111]):
        hits = np.cumsum([0]+gaps)*48
        # Diagnostic gate on an existing DI, with a 1 ms ramp at both edges.
        x = a[28772*48:28772*48+hits[-1]].copy()
        for start, end in zip(hits, hits[1:]):
            x[start+30*48:end] = 0
            x[start:start+48] *= np.linspace(0, 1, 48)
            x[start+29*48:start+30*48] *= np.linspace(1, 0, 48)
        print('gaps', gaps)
        for ms in (0, 35, 70, 120, 220, -1):
            y, cut, strength, release = r['probe'](exe, x, 75, ms)
            assert np.all((release >= 34.99) & (release <= 220.01))
            if ms < 0:
                assert release[0] == 120 or abs(release[0]-120) < .001
                print('release', np.round(release[hits[1:]-1], 1))
            rows = r['measures'](x, y, cut, hits)
            print(ms, *np.median(rows, axis=0).round(3))
