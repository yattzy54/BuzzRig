"""From root: python 04-chug-recovery.py BUILD (Release Ninja with buzzrig_chug_shell_test built).
Compile a private mono probe using the actual Advanced source and the test's JUCE link flags.
"""
import hashlib
import shlex
import subprocess as sp
import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile

here = Path(__file__).resolve().parent
sr = 48000
di = Path('docs/archive/v2/ab-verification/work/in')
driver = r"""
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "ChugShaper.h"
float releaseMs;
#include "law.h"
#include "probe.inc"
int main(int argc, char** argv) {
    using namespace buzzrig;
    if (argc != 3) return 1;
    releaseMs = std::strtof(argv[2], nullptr);
    ChugShaper core;
    core.prepare(48000, ChugShaper::Topology::Advanced);
    core.setSubVoiceEnabled(false);
    ChugShaper::ModuleValues v;
    v.chugPct = std::strtof(argv[1], nullptr);
    float data[512];
    while (auto n = std::fread(data, sizeof(float), 512, stdin)) {
        float* p = data;
        juce::AudioBuffer<float> block(&p, 1, (int)n);
        core.processModule(block, v);
        for (size_t i = 0; i < n; ++i) {
            float record[] = {data[i], trace[i][0], trace[i][1], trace[i][2]};
            std::fwrite(record, sizeof(float), 4, stdout);
        }
        trace.clear();
    }
}
"""


def compile_probe(tmp, law=''):
    build = Path(sys.argv[1]).resolve()
    target = 'buzzrig_chug_shell_test'
    commands = sp.check_output(['ninja', '-C', build, '-t', 'commands', target], text=True).splitlines()
    cc = shlex.split(next(c for c in commands if c.endswith('/'+target+'.cpp')))
    link = shlex.split(commands[-1].split('&&')[1])
    dsp = Path('src/buzzrig/dsp').resolve()
    src = (dsp / 'ChugShaper.cpp').read_text()
    before = 'st.trigger = std::max(s, st.trigger - releaseStep_);'
    after = 'const float lowGain = st.lowGain;'
    assert src.count(before) == src.count(after) == 1
    src = src.replace(before, """
        float detected = s;
        float ms = releaseMs;
        adjust(detected, ms, chPtrs[ch][i]);
        const float step = ms > 0 ? 1.f / (48.f * ms) : releaseStep_;
        st.trigger = std::max(detected, st.trigger - step);""")
    src = src.replace(after, after+' trace.push_back({lowGain, detected, 1.f / (48.f * step)});')
    (tmp / 'probe.inc').write_text(src)
    (tmp / 'law.h').write_text('std::vector<std::array<float, 3>> trace;\n' +
                               (law or 'static void adjust(float&, float&, float) {}'))
    (tmp / 'probe.cpp').write_text(driver)
    obj = tmp / 'probe.o'
    exe = tmp / 'probe'
    sp.run(cc[:cc.index('-MD')] + ['-I', dsp, '-c', tmp / 'probe.cpp', '-o', obj], cwd=build, check=True)
    link[link.index('-o')+1] = str(exe)
    link[next(i for i, t in enumerate(link) if t.endswith('/'+target+'.cpp.o'))] = str(obj)
    sp.run(link, cwd=build, check=True)
    return exe


def probe(exe, x, amount, ms):
    raw = sp.check_output([exe, str(amount), str(ms)], input=np.pad(x, (0, 58)).astype('<f4').tobytes())
    rec = np.frombuffer(raw, '<f4').reshape(-1, 4)
    assert len(rec) == len(x)+58 and np.isfinite(rec).all()
    return rec[58:, 0], -20*np.log10(rec[:-58, 1]), rec[:-58, 2], rec[:-58, 3]


def read(name, sha):
    path = di / f'DI_{name}.wav'
    assert hashlib.sha256(path.read_bytes()).hexdigest() == sha
    rate, x = wavfile.read(path)
    assert rate == sr and x.dtype.kind == 'f'
    return x[:, 0] if x.ndim > 1 else x


def measures(x, y, cut, hits):
    def power(z, freq):
        sos = signal.butter(4, freq, 'bandpass', fs=sr, output='sos')
        return signal.sosfilt(sos, z)**2

    def db(z):
        return 10*np.log10(np.mean(z)+1e-20)

    low = power(y, [60, 250])
    high = power(y-x, [1000, 5000])
    rows = []
    for a, b in zip(hits, hits[1:]):
        w = low[a:min(b, a+5760)]
        frame = np.array([db(w[i:i+480]) for i in range(0, len(w)-479, 480)])
        rows.append([cut[b-48], db(w), np.ptp(frame), db(high[a:b])])
    return np.array(rows)


if __name__ == '__main__':
    x = read('A02', 'efedd7e1fd9c19c1f2a69c1ca74302193d10b450c81cc1af14adc17ef8d7261c')
    hits = np.array([5222, 5534, 5830])*48
    with tempfile.TemporaryDirectory() as work:
        exe = compile_probe(Path(work))
        print('amount ms residual_db low_dbfs ripple_db high_diff_dbfs 100ms 83ms 75ms')
        for amount in (50, 75, 100):
            for ms in (0, 35, 70, 120, 220):
                z = x[:6200*48]
                y, cut, *_ = probe(exe, z, amount, ms)
                m = measures(z, y, cut, hits).mean(axis=0)
                # Read the original two long intervals early, without inventing new notes.
                windows = [cut[hits[:-1]+dt-48].mean() for dt in (4800, 4000, 3600)]
                print(amount, ms, *np.round([*m, *windows], 3))
