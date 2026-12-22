#!/usr/bin/env python3
"""22-host-prep · rebuilds plugins.json from the INSTALLED Audio Units (read-only): default state, parameter hashes, both orders.

    python3 -I refresh_plugins.py AU_PROBE BUZZRIG_RENDER

AU_PROBE = compiled au_probe.mm, BUZZRIG_RENDER = buzzrig_render of the same code: its --print-params gives the VST3 order.

AU order = AudioUnit parameter list; VST3 order = order of registration = order in the sources (both rules match the
PARMENV indices REAPER wrote in earlier projects, see check_rpp.py). The VST3 class IDs follow JUCE: ABCDEF019182FAEB +
manufacturer + plug-in code. The 32-bit REAPER id of a VST3 is taken from REAPER's own plug-in cache.
"""
import json, os, plistlib, re, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = HERE.split("/docs/")[0]
sys.path.insert(0, HERE)
from check_bundles import plugins   # noqa: E402
ORDER = {c: s.split() for c, s in {   # src/plugin/PluginProcessor.cpp, src/card/ModuleParams.cpp, src/card/*Card.h, src/card/modules/*Desc.h
    "PShf": "transpose fine mix formant attack mode snap stereoLink chug inputGain outputGain",
    "BzCh": "chug low_cut focus_freq out_trim mode bypass sub_mix",
    "BzGl": "mode rate grain_len pitch_drop chaos filter mix sync_daw bypass free_bpm smooth seed",
    "BzMv": "key scale voices detune mix mode humanize bypass position",
    "BzSy": "osc_wave cutoff resonance env_mod attack decay sustain release mode mix bypass slope source",
    "BzGt": "threshold release hold range hpf_sc detector bypass mode",
    "BzGr": "grind low_cut mid_boost out_trim mode clip bypass",
    "BzRd": "low_cut high_cut drive mode mono noise mix bypass",
    "BzSh": "pitch decay damping duck mix freeze bypass",
    "BzTr": "semitones cents mix mode bypass quality"}.items()}
ORDER["BzRg"] = [l.split("\t")[0] for l in subprocess.run([sys.argv[2], "--print-params"], capture_output=True, text=True).stdout.splitlines()[1:]]
cache = open(os.path.expanduser("~/Library/Application Support/REAPER/reaper-vstplugins_arm64.ini"), errors="replace").read()
juce_hash = lambda s: __import__("functools").reduce(lambda h, c: (31 * h + ord(c)) & 0xFFFFFFFF, s, 0)
out = {}
for p in plugins(ROOT):
    with tempfile.TemporaryDirectory() as t:
        txt = subprocess.run([sys.argv[1], p["type"], p["code"], "48000", "-", t + "/s"], capture_output=True, text=True, check=True).stdout
        xml = plistlib.load(open(t + "/s", "rb"))["jucePluginState"][8:].rstrip(b"\0").decode()
    au = re.findall(r"^P (\d+)\t([^\t]*)\t(\S+)\t(\S+)\t(\S+)$", txt, re.M); byhash = {int(a[0]): (i, a[1]) for i, a in enumerate(au)}
    cid = "ABCDEF019182FAEB" + (p["manu"] + p["code"]).encode().hex().upper()
    m = re.search(r"=[0-9A-F]+,(\d+)\{" + cid + ",", cache)
    if not m: sys.exit(f"{p['name']}: not in REAPER's VST3 cache")
    params = {}
    for k in re.findall(r'<PARAM id="([^"]+)"', xml):
        h = juce_hash(k) & 0x7FFFFFFF     # JUCE: AU and VST3 parameter IDs
        params[k] = {"hash": h, "name": byhash[h][1], "au_index": byhash[h][0]}
    assert len(params) == len(au), p
    out[p["code"]] = {"name": p["name"], "au_type": p["type"], "vst3_uid": int(m[1]), "vst3_cid": cid, "state": xml, "params": params}
for c, ids in ORDER.items():
    assert sorted(ids) == sorted(out[c]["params"]), (c, set(ids) ^ set(out[c]["params"]))
    for i, k in enumerate(ids): out[c]["params"][k]["vst3_index"] = i
json.dump(out, open(HERE + "/plugins.json", "w"), indent=0, ensure_ascii=False)
print({c: len(v["params"]) for c, v in out.items()})
