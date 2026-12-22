#!/usr/bin/env python3
"""22-host-prep · does the INSTALLED build keep the projects of the previous one? Offline, through the Audio Units.

    python3 -I check_upgrade.py AU_PROBE OLD_plugins.json        (NEW = plugins.json next to this file)

U1 every old parameter keeps its hash, name, AU index and VST3 index
U2 the installed AU takes the old states: old parameters equal (exact text values), new ones at their default (relative 1e-6)
U3 the declared latency is the one of the new default state
States: defaults of all plug-ins; BuzzRig also with each shared section switch off and with every "...On" switch off.
"""
import json, os, plistlib, re, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_projects as mp   # noqa: E402
probe, old, new = sys.argv[1], json.load(open(sys.argv[2])), mp.PLUGINS
get = lambda s: {k: float(v) for k, v in re.findall(r'<PARAM id="([^"]+)" value="([^"]+)"', s)}; bad = 0


def load(code, xml):
    with tempfile.TemporaryDirectory() as t:
        open(t + "/i", "wb").write(mp.au_plist(code, xml))
        out = subprocess.run([probe, new[code]["au_type"], code, "48000", t + "/i", t + "/o"], capture_output=True, text=True).stdout
        if "ERR" in out or "LAT" not in out: return out[:80], {}
        return float(re.search(r"LAT (\S+)", out)[1]), get(plistlib.load(open(t + "/o", "rb"))["jucePluginState"][8:].rstrip(b"\0").decode())


for c, o in old.items():
    n = new[c]; moved = [k for k, v in o["params"].items() if n["params"].get(k) != v]
    print(f"{'FAIL' if moved else 'PASS'}  U1 {o['name']}: старых {len(o['params'])}, стало {len(n['params'])}, сдвинулось или пропало {moved}"); bad += bool(moved)
    ons = [k for k in get(o["state"]) if k.endswith("On")]
    cases = {"по умолчанию": {}} | ({"Pitch Section выкл": dict(pitchSecOn=0), "Pre-FX Section выкл": dict(preFxSecOn=0), "всё выкл": dict.fromkeys(ons, 0)} if c == "BzRg" else {})
    dflt = get(n["state"])
    for name, p in cases.items():
        x = o["state"]
        for k, v in p.items(): x = re.sub(rf'(id="{k}" value=")[^"]*', rf"\g<1>{float(v)}", x)
        lat, g = load(c, x); w = get(x); ref = load(c, n["state"])[0] if not p else lat
        d = [k for k in w if g.get(k) != w[k]] + [k for k in g if k not in w and abs(g[k] - dflt[k]) > 1e-6 * max(1, abs(dflt[k]))]
        ok = bool(g) and not d and lat == ref; bad += not ok
        print(f"{'PASS' if ok else 'FAIL'}  U2 {o['name']}, {name}: старых значений {len(w)}, новых {len(g) - len(w)}, задержка {lat}, расхождения {d[:5]}")
sys.exit(1 if bad else 0)
