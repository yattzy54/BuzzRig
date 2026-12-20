"""Measure residual attenuation on a quiet held note following a loud mute."""
import array
import csv
import math
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from measure import SR, band, decode, render, rms, tempo_input, wav, ref_render

with tempfile.TemporaryDirectory() as work:
    src = Path(work) / 'input.wav'
    dst = Path(work) / 'output.wav'
    events = tempo_input(src)
    tempo = decode(src)
    audio = array.array('f')
    windows = []
    for bpm in (120, 180, 240):
        _, a, b = next(row for row in events if row[0] == f'{bpm}bpm_-18_mute')
        for mute in (False, True):
            audio.extend([0] * SR)
            audio.extend(tempo[a:b] if mute else [0] * (b-a))
            start = len(audio)
            for i in range(SR):
                phase = 2 * math.pi * 82.4 * i / SR
                audio.append(0.02 * min(1, i / 240, (SR-i) / 240) * (math.sin(phase) + 0.5 * math.sin(phase * 2)))
            windows.append((bpm, mute, start))
    wav(src, audio)
    with open('follow.csv', 'w') as f:
        out = csv.writer(f)
        out.writerow(['engine', 'bpm', 'from_ms', 'to_ms', 'preceded_minus_isolated_db'])
        for name, exe in zip(('before', 'after', 'thall'), sys.argv[1:]):
            if name == 'thall':
                ref_render(src, dst, 100, exe)
            else:
                render(exe, src, dst, 100)
            y = band(dst, 120, 250)
            for bpm, mute, start in windows:
                values = [(a, b, rms(y, start+a*48, start+b*48)) for a,b in [(20,100),(100,200),(200,400),(400,900)]]
                if not mute:
                    isolated = values
                else:
                    for (a,b,v), (_,_,u) in zip(values, isolated):
                        out.writerow([name, bpm, a, b, round(v-u, 4)])
