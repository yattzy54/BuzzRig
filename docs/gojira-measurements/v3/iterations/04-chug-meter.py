"""Private meter probe. From root: python3 04-chug-meter.py BUILD (Release Ninja shell test)."""
from pathlib import Path
import shlex
import subprocess as sp
import sys
import tempfile

# Ballistics are already sample-rate compensated in lowGain. Read only the
# active channels after processing and exclude the static HPF and output trim.
method = """
    friend struct MeterReference;
    float reductionDb(int channels) const noexcept {
        if (channels <= 0 || (topology_ == Topology::Advanced
            ? advancedWet_.getCurrentValue() <= 0.f : wetBlend_ <= 0.f))
            return 0.f;
        const float gain = channels == 1 ? state_[0].lowGain
                                         : std::min(state_[0].lowGain, state_[1].lowGain);
        const float db = -20.f * std::log10(std::max(gain, 1.e-6f));
        return db < .005f ? 0.f : db;
    }
"""
target = 'buzzrig_chug_shell_test'
build = Path(sys.argv[1]).resolve()
dsp = Path('src/buzzrig/dsp').resolve()
commands = sp.check_output(['ninja', '-C', build, '-t', 'commands', target], text=True).splitlines()
cc = shlex.split(next(c for c in commands if c.endswith('/'+target+'.cpp')))
link = shlex.split(commands[-1].split('&&')[1])
with tempfile.TemporaryDirectory() as work:
    tmp = Path(work)
    header = (dsp/'ChugShaper.h').read_text()
    marker = '    float getActivity()'
    assert header.count(marker) == 1
    (tmp/'ChugShaper.h').write_text(header.replace(marker, method+marker))
    (tmp/'ChugShaper.cpp').write_bytes((dsp/'ChugShaper.cpp').read_bytes())
    obj, exe = tmp/'meter.o', tmp/'meter'
    sp.run(cc[:cc.index('-MD')] + ['-I', tmp, '-I', dsp, '-c',
           Path(__file__).resolve().with_suffix('.cpp'), '-o', obj], cwd=build, check=True)
    link[link.index('-o')+1] = str(exe)
    link[next(i for i, t in enumerate(link) if t.endswith('/'+target+'.cpp.o'))] = str(obj)
    sp.run(link, cwd=build, check=True)
    sp.run([exe], check=True)
