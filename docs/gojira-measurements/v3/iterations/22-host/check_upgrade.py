#!/usr/bin/env python3
"""22-host-prep · does the INSTALLED build keep the projects of the previous one? Offline, through the Audio Units.

    python3 -I check_upgrade.py AU_PROBE OLD_plugins.json        (NEW = plugins.json next to this file)

U1 every old parameter keeps its address: hash, AU index and VST3 index; the plug-in keeps its AU type, VST3 class ID and REAPER id
U1n names of the plug-in and of its parameters are the old ones or exactly the ones declared by 24-names (make_projects.declared_names);
   until 23.12.2026 names were part of U1, then 24-names changed them on purpose
U2 the installed AU takes the old states: old parameters equal (exact text values), new ones at their default (relative 1e-6)
U3 the declared latency is the one of the new default state
U4 (from 23.12.2026) the root element of the old state comes back with the same attributes: an old project gets no mark of a new sound law
   it did not have (cabCleanLaw), so it keeps its old sound; a state of the installed build comes back with all its marks
States: defaults of all plug-ins; BuzzRig also with each shared section switch off and with every "...On" switch off;
Grit also in each mode with changed knobs.
"""
import json, os, plistlib, re, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_projects as mp   # noqa: E402
probe, old, new = sys.argv[1], json.load(open(sys.argv[2])), mp.PLUGINS
NAMES = mp.declared_names(); head = lambda s: sorted(re.search(r"<(?!\?)[^>]*>", s)[0].strip("<>").split())     # JUCE may reorder the attributes
get = lambda s: {k: float(v) for k, v in re.findall(r'<PARAM id="([^"]+)" value="([^"]+)"', s)}; bad = 0


def load(code, xml):
    with tempfile.TemporaryDirectory() as t:
        open(t + "/i", "wb").write(mp.au_plist(code, xml))
        out = subprocess.run([probe, new[code]["au_type"], code, "48000", t + "/i", t + "/o"], capture_output=True, text=True).stdout
        if "ERR" in out or "LAT" not in out: return out[:80], {}, []
        x = plistlib.load(open(t + "/o", "rb"))["jucePluginState"][8:].rstrip(b"\0").decode()
        return float(re.search(r"LAT (\S+)", out)[1]), get(x), head(x)


for c, o in old.items():
    n = new[c]; moved = [k for k, v in o["params"].items() if any(n["params"].get(k, {}).get(f) != v[f] for f in ("hash", "au_index", "vst3_index"))]
    moved += [f for f in ("au_type", "vst3_uid", "vst3_cid") if n[f] != o[f]]
    pairs = {k: (v["name"], n["params"][k]["name"]) for k, v in o["params"].items() if k in n["params"]} | {"": (o["name"], n["name"])}
    diff = {k: v for k, v in pairs.items() if v[0] != v[1]}; wrong = {k: v for k, v in diff.items() if NAMES.get(c, {}).get(k) != v}
    print(f"{'FAIL' if moved else 'PASS'}  U1 {o['name']}: старых {len(o['params'])}, стало {len(n['params'])}, адрес сдвинулся или пропал {moved}"); bad += bool(moved)
    print(f"{'FAIL' if wrong else 'PASS'}  U1n {o['name']}: новых имён {len(diff)}, из них не объявлено в 24-names {wrong}"); bad += bool(wrong)
    if n["state"] != o["state"]:
        h = load(c, n["state"])[2]; ok = h == head(n["state"]); bad += not ok; print(f"{'PASS' if ok else 'FAIL'}  U4 {n['name']}, новое состояние: пометки {[a for a in h if '=' in a]}")
    ons = [k for k in get(o["state"]) if k.endswith("On")]
    cases = {"по умолчанию": {}} | ({"Pitch Section выкл": dict(pitchSecOn=0), "Pre-FX Section выкл": dict(preFxSecOn=0), "всё выкл": dict.fromkeys(ons, 0)} if c == "BzRg" else {})
    if c == "BzGr": cases |= {f"режим {m}, свои ручки": dict(mode=m, grind=31, low_cut=180, mid_boost=7, out_trim=-4, clip=m % 2) for m in range(3)}
    dflt = get(n["state"])
    for name, p in cases.items():
        x = o["state"]
        for k, v in p.items(): x = re.sub(rf'(id="{k}" value=")[^"]*', rf"\g<1>{float(v)}", x)
        lat, g, h = load(c, x); w = get(x); ref = load(c, n["state"])[0] if not p else lat
        d = [k for k in w if g.get(k) != w[k]] + [k for k in g if k not in w and abs(g[k] - dflt[k]) > 1e-6 * max(1, abs(dflt[k]))]
        ok = bool(g) and not d and lat == ref; bad += not ok
        print(f"{'PASS' if ok else 'FAIL'}  U2 {o['name']}, {name}: старых значений {len(w)}, новых {len(g) - len(w)}, задержка {lat}, расхождения {d[:5]}")
        ok = h == head(x); bad += not ok; print(f"{'PASS' if ok else 'FAIL'}  U4 {o['name']}, {name}: {'пометки те же' if ok else (h, head(x))}")
sys.exit(1 if bad else 0)
