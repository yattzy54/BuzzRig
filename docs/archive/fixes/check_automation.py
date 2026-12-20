"""Measure zipper sidebands against sample-accurate automation and check split WOW blocks."""
import math
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "regression"))
from regress import A, CD, SR

CASES = {
    "revLowCut": ("40:1000", ["postFxSecOn", "revOn"], [32, 512]),
    "eqHpf": ("20:500", ["eqSecOn"], [32, 512]),
    "wowMix": ("0:100", ["pitchSecOn", "wowOn"], [1024, 2048, 4096]),
}


def spectrum(samples):
    x = samples[SR // 5:]
    n = 1 << (len(x) - 1).bit_length()
    windowed = [s * (0.5 - 0.5 * math.cos(2 * math.pi * i / (len(x) - 1)))
                for i, s in enumerate(x)]
    return [abs(z)**2 for z in A.fft(windowed + [0.] * (n - len(x)))[:n // 2 + 1]]


def zipper(candidate, ref, block):
    df = SR / (2 * (len(ref) - 1))
    bins = set()
    for harmonic in range(1, 7):
        for k in (-4, -3, -2, -1, 1, 2, 3, 4):
            center = 440 * harmonic + k * SR / block
            if 25 < center < SR / 2 - 25 and abs(math.remainder(center, 440)) > 10:
                bins.update(range(math.ceil((center - 3) / df), math.floor((center + 3) / df) + 1))
    excess = sum(candidate[i] - ref[i] for i in bins)
    return 10 * math.log10(max(excess, 0) / sum(ref) + 1e-12)


def check(renderer, work):
    source, output = work / 'tone.wav', work / 'render.wav'
    subprocess.run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', f'sine=440:r={SR}:d=1.5',
                    '-af', 'volume=4', '-ac', '2', '-c:a', 'pcm_f32le', source], check=True)

    def render(block, prepare):
        subprocess.run([renderer, '--quiet', '--in', source, '--out', output,
                        '--block', str(block), '--prepare-block', str(prepare),
                        '--warmup-sec', '0.02' if block == 1 else '1',
                        '--all-off', *settings, '--automate', f'{name}={span}'], check=True)
        return CD.read_wav(output)[1]

    passed = True
    for name, (span, switches, blocks) in CASES.items():
        settings = [arg for key in switches for arg in ('--set', key + '=1')]
        ref = spectrum(render(1, 1)[0])
        for block in blocks:
            split = name == 'wowMix'
            audio = render(block, 512 if split else block)
            level = zipper(spectrum(audio[0]), ref, block)
            exact = not split or audio == render(block, block)
            print(name, block, f'{level:.1f} dB', f'split identical={exact}' if split else '')
            passed &= level <= -70 and exact
    return passed


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        sys.exit(0 if check(sys.argv[1], Path(tmp)) else 1)
