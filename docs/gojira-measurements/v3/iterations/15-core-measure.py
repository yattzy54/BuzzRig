#!/usr/bin/env python3
"""15-core · Radio / Lo-Fi: probe generation, Thall Lo-Fi reference render, analysis (pure Python, no numpy).

  15-core-measure.py probe  <dir>                     write probe.wav (48 kHz float32 stereo) + segments.json
  15-core-measure.py ref    <dir> <lofi> [<lofi>...]  render AU 'thall amp' with only Lo-Fi active (REAPER -newinst)
  15-core-measure.py analyze <dir> <name.wav> [...]   metrics CSV rows for rendered files

Reference isolation: Amplifier/Cab/Tone Matching/Pitch/Shape power = 0, Hi-Cut open, Lo-Cut 0.
The probe starts with 1.5 s silence (async plugin init) and is rendered at 48 kHz.
"""
import json, math, os, random, struct, subprocess, sys, array

SR = 48000
REAPER = "/Applications/REAPER.app/Contents/MacOS/REAPER"
T0 = 1.5
SWEEP = [round(60 * (12000 / 60) ** (i / 23)) for i in range(24)]
SEG = 0.30


def build_segments():
    segs, t = [], T0
    def add(name, dur, **kw):
        nonlocal t
        segs.append(dict(name=name, t0=t, t1=t + dur, **kw))
        t += dur
    for f in SWEEP:
        add(f"sw{f}", SEG, f=f, db=-24, kind="tone", l=1, r=1)
    for db in (-42, -30, -18, -6):
        add(f"t1k_{-db}", 0.5, f=1000, db=db, kind="tone", l=1, r=1)
    add("t200_18", 0.5, f=200, db=-18, kind="tone", l=1, r=1)
    add("t3k_18", 0.5, f=3000, db=-18, kind="tone", l=1, r=1)
    add("anti1k", 0.5, f=1000, db=-18, kind="tone", l=1, r=-1)
    add("lonly1k", 0.5, f=1000, db=-18, kind="tone", l=1, r=0)
    add("silence", 1.5, kind="silence")
    add("pinkish", 2.0, kind="noise", db=-30)
    add("tail", 0.5, kind="silence")
    return segs, t


def write_probe(d):
    segs, tend = build_segments()
    n = int(tend * SR)
    L = array.array("f", [0.0]) * n
    R = array.array("f", [0.0]) * n
    rnd = random.Random(15)
    for s in segs:
        i0, i1 = int(s["t0"] * SR), int(s["t1"] * SR)
        if s["kind"] == "tone":
            a = 10 ** (s["db"] / 20)
            fade = int(0.004 * SR)
            for i in range(i0, i1):
                k = i - i0
                w = min(1.0, k / fade, (i1 - i - 1) / fade)
                x = a * w * math.sin(2 * math.pi * s["f"] * k / SR)
                L[i], R[i] = x * s["l"], x * s["r"]
        elif s["kind"] == "noise":
            a = 10 ** (s["db"] / 20)
            b = 0.0
            for i in range(i0, i1):
                b = 0.97 * b + rnd.gauss(0, 1) * 0.25
                L[i] = a * b
            R[i0:i1] = L[i0:i1]
    os.makedirs(d, exist_ok=True)
    wav = os.path.join(d, "probe.wav")
    inter = array.array("f", [0.0]) * (2 * n)
    inter[0::2], inter[1::2] = L, R
    data = inter.tobytes()
    with open(wav, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 2, SR, SR * 8, 8, 32))
        f.write(b"data" + struct.pack("<I", len(data)) + data)
    json.dump(dict(sr=SR, dur=tend, segments=segs), open(os.path.join(d, "segments.json"), "w"), indent=1)
    return wav, tend


def read_wav(path):
    raw = open(path, "rb").read()
    pos, fmt, data = 12, None, None
    while pos < len(raw):
        cid, csz = raw[pos:pos + 4], struct.unpack("<I", raw[pos + 4:pos + 8])[0]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", raw[pos + 8:pos + 24])
        elif cid == b"data":
            data = raw[pos + 8:pos + 8 + csz]
        pos += 8 + csz + (csz & 1)
    tag, ch, sr, _, _, bits = fmt
    assert tag == 3 and bits == 32 and ch == 2, fmt
    a = array.array("f"); a.frombytes(data[: len(data) // 8 * 8])
    return sr, a[0::2], a[1::2]


AU_ID = '"AU: thall amp (Odeholm Audio)" "Odeholm Audio: thall amp" "" 1635085670 1416115309 1331970421'
# index: normalized value; everything but Lo-Fi neutral/off
THALL_BASE = {3: 1.0, 5: 0.0, 7: 0.0, 11: 0.0, 22: 0.0, 29: 0.0, 4: 0.0, 20: 0.0, 13: 1.0, 14: 0.0,
              19: 0.5, 21: 0.5, 30: 1.0, 12: 0.0, 25: 0.0}


def make_rpp(inwav, outwav, dur, params):
    env = "\n".join(f"      <PARMENV {k}:{k} 0 1 0.5\n        ACT 1 -1\n        PT 0 {v:.9g} 1\n      >" for k, v in sorted(params.items()))
    return f'''<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0
  SAMPLERATE {SR} 1 0
  RENDER_FILE "{outwav}"
  RENDER_PATTERN ""
  RENDER_FMT 0 2 {SR}
  RENDER_1X 2
  RENDER_RANGE 1 0 {dur:.3f} 18 0
  RENDER_RESAMPLE 3 0 1
  RENDER_ADDTOPROJ 0
  RENDER_STEMS 0
  RENDER_DITHER 0
  <RENDER_CFG
    ZXZhdyAAAQ==
  >
  MASTER_NCH 2 2
  MASTER_VOLUME 1 0 -1 -1 1
  <TRACK {{A1B2C3D4-0001-4000-8000-0000000000F5}}
    NAME "Lofi15"
    VOLPAN 1 0 -1 -1 1
    NCHAN 2
    FX 1
    MAINSEND 1 0
    <FXCHAIN
      SHOW 0
      LASTSEL 0
      DOCKED 0
      BYPASS 0 0 0
      <AU {AU_ID}
      >
      WAK 0 0
{env}
    >
    <ITEM
      POSITION 0
      LENGTH {dur:.3f}
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0 1 0 0 0
      VOLPAN 1 0 1 -1
      <SOURCE WAVE
        FILE "{inwav}"
      >
    >
  >
>
'''


def render_ref(d, values):
    segs = json.load(open(os.path.join(d, "segments.json")))
    inwav = os.path.abspath(os.path.join(d, "probe.wav"))
    for v in values:
        out = os.path.abspath(os.path.join(d, f"thall_lofi_{v:g}.wav"))
        rpp = os.path.join(d, f"thall_lofi_{v:g}.RPP")
        p = dict(THALL_BASE); p[0] = float(v)
        open(rpp, "w").write(make_rpp(inwav, out, segs["dur"], p))
        r = subprocess.run([REAPER, "-newinst", "-nosplash", "-renderproject", os.path.abspath(rpp)], capture_output=True, text=True, timeout=300)
        print(v, "rc", r.returncode, os.path.exists(out) and os.path.getsize(out))


def goertzel(x, f, sr):
    w = 2 * math.pi * f / sr
    c = 2 * math.cos(w)
    s1 = s2 = 0.0
    for v in x:
        s0 = v + c * s1 - s2
        s2, s1 = s1, s0
    n = len(x)
    re = s1 - s2 * math.cos(w)
    im = s2 * math.sin(w)
    return 2 * math.hypot(re, im) / n  # amplitude


def hann(x):
    n = len(x)
    return [v * (0.5 - 0.5 * math.cos(2 * math.pi * i / (n - 1))) for i, v in enumerate(x)]


def dbv(v):
    return 20 * math.log10(max(v, 1e-12))


def analyze(d, name):
    segs = json.load(open(os.path.join(d, "segments.json")))["segments"]
    sr, L, R = read_wav(os.path.join(d, name))
    rows, g = {}, {}
    for s in segs:
        i0, i1 = int(s["t0"] * sr), int(s["t1"] * sr)
        a, b = i0 + int(0.6 * (i1 - i0)) if s["kind"] != "silence" else i0 + int(0.2 * (i1 - i0)), i1 - int(0.02 * sr)
        if s["kind"] == "silence":
            seg = [(L[i], R[i]) for i in range(a, i1)]
            rl = math.sqrt(sum(l * l for l, _ in seg) / len(seg)); rr = math.sqrt(sum(r * r for _, r in seg) / len(seg))
            pk = max(max(abs(l), abs(r)) for l, r in seg)
            cov = sum(l * r for l, r in seg) / len(seg)
            corr = cov / (rl * rr) if rl * rr > 1e-12 else float("nan")
            rows[s["name"]] = dict(rmsL_db=dbv(rl), rmsR_db=dbv(rr), peak_db=dbv(pk), corr=corr)
        elif s["kind"] == "noise":
            win = lambda ch: [ch[i] for i in range(a, b)]
            l, r = win(L), win(R)
            rows[s["name"]] = dict(rmsL_db=dbv(math.sqrt(sum(v * v for v in l) / len(l))), peak_db=dbv(max(abs(v) for v in l + r)))
        else:
            amp = 10 ** (s["db"] / 20)
            n = int(0.1 * sr)
            for ch, arr in (("L", L), ("R", R)):
                x = [arr[i] for i in range(b - n, b)]
                fund = goertzel(hann(x), s["f"], sr) * 2  # hann coherent gain 0.5
                rows.setdefault(s["name"], {})["gain" + ch + "_db"] = dbv(fund / amp)
                if ch == "L":
                    hs = [goertzel(hann(x), s["f"] * k, sr) * 2 if s["f"] * k < sr / 2.1 else 0 for k in (2, 3, 4, 5)]
                    rows[s["name"]]["h2_db"] = dbv(hs[0] / max(fund, 1e-12)); rows[s["name"]]["h3_db"] = dbv(hs[1] / max(fund, 1e-12))
                    rows[s["name"]]["thd_db"] = dbv(math.sqrt(sum(h * h for h in hs)) / max(fund, 1e-12))
    return rows


def main():
    cmd = sys.argv[1]
    d = sys.argv[2]
    if cmd == "probe":
        print(write_probe(d))
    elif cmd == "ref":
        render_ref(d, [float(v) for v in sys.argv[3:]])
    elif cmd == "compare":  # compare <dir> <cand.wav> <ref.wav> : shape vs reference, normalised at 1 kHz
        c, r = analyze(d, sys.argv[3]), analyze(d, sys.argv[4])
        cn, rn = c["t1k_18"]["gainL_db"], r["t1k_18"]["gainL_db"]
        worst = {"100-6000": 0.0, "60-12000": 0.0}
        for k in c:
            if k.startswith("sw"):
                f = int(k[2:]); e = (c[k]["gainL_db"] - cn) - (r[k]["gainL_db"] - rn)
                print(f"{f:6d} ref {r[k]['gainL_db'] - rn:7.2f} cand {c[k]['gainL_db'] - cn:7.2f} diff {e:6.2f}")
                worst["60-12000"] = max(worst["60-12000"], abs(e))
                if 100 <= f <= 6000: worst["100-6000"] = max(worst["100-6000"], abs(e))
        print("ref passband gain at 1 kHz %.2f dB, cand %.2f dB; max |diff| %s" % (rn, cn, {k: round(v, 2) for k, v in worst.items()}))
    elif cmd == "analyze":
        out = {n: analyze(d, n) for n in sys.argv[3:]}
        json.dump(out, open(os.path.join(d, "metrics.json"), "w"), indent=1)
        for n, rows in out.items():
            print("==", n)
            for k, v in rows.items():
                print(f"{k:12s}", {a: round(b, 2) for a, b in v.items()})


if __name__ == "__main__":
    main()
