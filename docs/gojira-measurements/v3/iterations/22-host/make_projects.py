#!/usr/bin/env python3
"""22-host-prep · writes REAPER test projects for BuzzRig, PolyShift and the nine satellites (AU and VST3).

    python3 -I make_projects.py --di DI_A01.wav --di-low DI_B01.wav --out NEW_DIR [--sr 48000]

Writes into NEW_DIR (must not exist, must be outside a git work tree):
  22-host-listen-AU.rpp, 22-host-listen-VST3.rpp   one track per plug-in with a ready setting; solo decides what is heard
  22-host-pdc-AU.rpp,    22-host-pdc-VST3.rpp      latency: every 2 s an impulse through one transparent plug-in minus the
                                                   dry impulse. The first impulse (control) has no dry pair and is heard.
  impulse.wav, tone.wav
Never starts REAPER. Existing projects are never touched. The DI files are referenced by path, not copied.

plugins.json holds the default state and the parameter order of the INSTALLED plug-ins (refresh_plugins.py).
State chunks follow the layout REAPER 7.86 itself wrote in the projects of 04-sub-c-host, 08-key-host and 10-wow-host;
check_rpp.py rebuilds those chunks byte by byte. REAPER opening the result is NOT checked here.
"""
import argparse, array, base64, json, math, os, plistlib, re, struct, subprocess, sys, uuid, wave

HERE = os.path.dirname(os.path.abspath(__file__))
PLUGINS = json.load(open(HERE + "/plugins.json"))
MANU = "BzOt"
fourcc = lambda s: int.from_bytes(s.encode(), "big")
guid = lambda *a: "{" + str(uuid.uuid5(uuid.NAMESPACE_URL, "22-host/" + "/".join(map(str, a)))).upper() + "}"
wrap = lambda b, ind: "".join(f"{ind}{s[i:i + 128]}\n" for s in [base64.b64encode(b).decode()] for i in range(0, len(s), 128))
VST3_TAIL = bytes(8) + b"JUCEPrivateData\x00\x01\x01Bypass\x00\x01\x01\x03\x00\x1d" + bytes(7) + b"JUCEPrivateData"

# ------------------------------------------------------------------ settings
B, P = "BzRg", "PShf"
OFF = dict(pitchSecOn=0, preFxSecOn=0, ampSecOn=0, eqSecOn=0, cabSecOn=0, postFxSecOn=0, odOn=0, gateThresh=-96, stereoIn=1, ampCabLink=0)
DRYPITCH = dict(OFF, pitchSecOn=1, wowMix=0, octDry=100, oct1=0, oct2=0)
# The guitar plays at 5-8, 17-20, 29-32 and 41-44 s in "di" (DI_A01) and from 8 to 35 s without a pause in "low" (DI_B01): put what has to be
# heard there, and what has to be silent into the pauses.
# number and name, plug-in, parameters, source, envelopes {parameter: [(second, normalized value, shape)]}, extra
ramp = [(0, 0, 0), (4, 0, 0), (8, 1, 0), (12, 1, 0), (16, 0, 0)]
onoff = [(0, 0, 1), (6, 1, 1), (12, 0, 1), (18, 1, 1)]
PAIR1 = dict(tgOn=1, octOn=1, oct1=100)                      # PRE-FX chops, PITCH adds the lower octave
PAIR2 = dict(drtOn=1, drtDist=8, phsrOn=1, phsrMix=10)       # DRIVE distorts, MOD sweeps
STUDIO = dict(DRYPITCH, preFxSecOn=1, driveLayout=1)
LISTEN = [
    ("01 BuzzRig по умолчанию", B, {}, "di", {}, ""),
    ("02 BuzzRig WOW педаль", B, dict(wowOn=1), "di", {"wowPedal": [(0, 1, 0), (5, 1, 0), (6, 0, 0), (7, 1, 0), (7.3, 0, 0), (7.6, 1, 0), (10, 1, 0), (18, 0, 0)]}, ""),
    ("03 BuzzRig Gate от ключа", B, dict(OFF, kgOn=1, kgDetector=1), "tone", {}, "key"),
    ("04 BuzzRig ритм от темпа", B, dict(tremOn=1, tremSync=1, tremNote=5, tremDepth=80, dlyOn=1, dlySync=1, dlyNote=5), "di", {}, ""),
    ("05 BuzzRig Chug и низ", B, dict(chugAdv_engine=1, chug=50, transpose=-5), "low", {"chugAdv_sub_mix": [(0, 0, 0), (6, 0, 0), (10, 0.5, 0), (20, 0.5, 0), (24, 0, 0)]}, ""),
    ("06 BuzzRig Shimmer Freeze", B, dict(shimmerOn=1), "di", {"shimmerFreeze": [(0, 0, 1), (6, 1, 1), (12, 0, 1), (18, 1, 1), (24, 0, 1)]}, ""),
    ("07 BuzzRig DRT и OD новые", B, dict(drtOn=1, drtDist=2, drtFilter=2), "low", {}, ""),
    ("08 BuzzRig DRT и OD старые", B, dict(drtOn=1, drtDist=2, drtFilter=2, _old=1), "low", {}, ""),
    # 24-sections: a project from before it; the shared switch of a pair is off (09) or automated (10)
    ("09а BuzzRig пара PRE-FX и PITCH выключена", B, dict(PAIR1, pitchSecOn=0), "di", {}, ""),
    ("09б BuzzRig пара DRIVE и MOD выключена", B, dict(PAIR2, preFxSecOn=0), "di", {}, ""),
    ("10а BuzzRig Pitch Section по линии", B, dict(PAIR1, pitchSecOn=0), "di", {"pitchSecOn": onoff}, ""),
    ("10б BuzzRig Pre-FX Section по линии", B, dict(PAIR2, preFxSecOn=0), "di", {"preFxSecOn": onoff}, ""),
    ("11 Chug", "BzCh", {}, "low", {"sub_mix": [(0, 0, 0), (6, 0, 0), (10, 0.5, 0), (20, 0.5, 0), (24, 0, 0)]}, ""),
    ("12 Grind", "BzGr", {}, "di", {"grind": ramp}, ""),
    ("13 Gate от ключа", "BzGt", dict(detector=1), "tone", {}, "key"),
    ("14 Transpose", "BzTr", dict(semitones=-5), "low", {"mix": [(0, 1, 0), (10, 1, 0), (12, 0, 0), (14, 1, 0)]}, ""),
    ("15 Shimmer", "BzSh", {}, "di", {"freeze": [(0, 0, 1), (6, 1, 1), (12, 0, 1), (18, 1, 1), (24, 0, 1)]}, ""),
    ("16 Radio", "BzRd", {}, "di", {"mix": ramp}, ""),
    ("17 Glitch", "BzGl", {}, "di", {"bypass": [(0, 1, 1), (4, 0, 1), (8, 1, 1), (12, 0, 1)]}, ""),
    ("18 Synth от гитары", "BzSy", dict(mix=60), "di", {}, ""),
    ("19 Synth от MIDI", "BzSy", dict(source=1, mode=1, mix=100), "", {}, "midi"),
    ("20 Multivoicer", "BzMv", {}, "di", {"mix": ramp}, ""),
    ("21 Multivoicer от MIDI", "BzMv", dict(mode=2, mix=70), "di", {}, "midi"),
    ("22 PolyShift", P, dict(transpose=-5), "low", {}, ""),
    ("23 BuzzRig SUB", B, {}, "low", {"subLevel": [(0, 0, 0), (6, 0, 0), (7, 0.5, 0), (14, 0.5, 0), (15, 1, 0), (24, 1, 0), (25, 0, 0)]}, ""),
    ("24 BuzzRig HM-2 против OD", B, dict(driveLayout=1), "low", {"hm2On": onoff}, ""),
    ("25 BuzzRig Radio", B, {}, "low", {"radio_bypass": [(0, 1, 1), (10, 0, 1), (14, 1, 1), (18, 0, 1)], "radio_mode": [(0, 1, 1), (22, 0, 1), (26, 0.5, 1), (30, 1, 1)]}, ""),
    # Amp, EQ, Cab and the default rest are linear: the place of the EQ is heard only with something between the two places (SUB)
    ("26 BuzzRig EQ до и после Cab", B, dict(subLevel=60, eq65=-9, eq125=-9), "low", {"eqPosition": onoff}, ""),
    ("27 BuzzRig два рига A и B", B, dict(_b=dict(ampChannel=0, dlyOn=1), _active=0), "low", {}, ""),
    ("28 BuzzRig программы", B, {}, "low", {}, ""),
    # 07-od-stale, 05-amp-stale, 24-mute-stale: each switch goes off inside a phrase of DI_A01 and comes back in the pause after it
    ("29 BuzzRig выключатели в паузе", B, dict(drtOn=1, driveSel=3), "di", {"ampSecOn": [(0, 1, 1), (7, 0, 1), (11, 1, 1)], "cabSecOn": [(0, 1, 1), (19, 0, 1), (23, 1, 1)],
     "preFxSecOn": [(0, 1, 1), (31, 0, 1), (35, 1, 1)], "driveLayout": [(0, 0, 1), (43, 1, 1), (45.5, 0, 1)]}, ""),
    ("30 BuzzRig тюнер с эхом", B, dict(dlyOn=1, dlyMix=40, revOn=1, revMix=40), "di", {"tunerMute": [(0, 0, 1), (7, 1, 1), (11, 0, 1), (31, 1, 1), (35, 0, 1)]}, ""),
]
PDC = [("BuzzRig Live", B, DRYPITCH), ("BuzzRig HQ", B, dict(DRYPITCH, pitchHq=1)), ("BuzzRig HQ WOW OCT", B, dict(DRYPITCH, pitchHq=1, wowOn=1, octOn=1)),
       ("BuzzRig Studio Drive", B, STUDIO), ("BuzzRig SUB, PITCH выкл", B, dict(DRYPITCH, subLevel=100, secPitchOn=0)),
       ("BuzzRig HM-2, DRIVE выкл", B, dict(STUDIO, hm2On=1, secDriveOn=0)),
       ("BuzzRig EQ в конце, EQ выкл", B, dict(DRYPITCH, eqPosition=1)), ("BuzzRig Radio, Mix 0", B, dict(DRYPITCH, radio_bypass=0, radio_mix=0)),
       ("BuzzRig A Live и B HQ, играет A", B, dict(DRYPITCH, _b=dict(DRYPITCH, pitchHq=1), _active=0)),
       ("BuzzRig A Live и B HQ, играет B", B, dict(DRYPITCH, pitchHq=1, _b=DRYPITCH, _active=1))] + \
      [(n, c, dict(bypass=1)) for n, c in (("Chug", "BzCh"), ("Grind", "BzGr"), ("Gate", "BzGt"), ("Transpose Live", "BzTr"))] + \
      [("Transpose HQ", "BzTr", dict(bypass=1, quality=1))] + \
      [(n, c, dict(bypass=1)) for n, c in (("Shimmer", "BzSh"), ("Radio", "BzRd"), ("Glitch", "BzGl"), ("Synth", "BzSy"), ("Multivoicer", "BzMv"))] + \
      [("PolyShift", P, dict(mix=0))]
# not transparent, so not in the pdc project: check_rpp.py measures them through the AU only. Last item: parameters
# of the Radio satellite whose own peak is the reference (its filters move the peak)
WIDE = dict(bypass=0, low_cut=80, high_cut=8000, drive=0); RADIO = {"radio_" + k: v for k, v in WIDE.items()}
ACTIVE = [("BuzzRig SUB 100 %", dict(DRYPITCH, subLevel=100), 58, None), ("BuzzRig SUB 100 %, HQ", dict(DRYPITCH, subLevel=100, pitchHq=1), 1023, None),
          ("BuzzRig HM-2", dict(STUDIO, hm2On=1), 62, None), ("BuzzRig HM-2 + SUB", dict(STUDIO, hm2On=1, subLevel=100), 62, None),
          ("BuzzRig Radio", dict(DRYPITCH, **RADIO), 58, WIDE), ("BuzzRig Radio, HQ", dict(DRYPITCH, pitchHq=1, **RADIO), 1023, WIDE),
          ("BuzzRig EQ в конце, +9 дБ на 2 кГц", dict(DRYPITCH, eqSecOn=1, eqPosition=1, eq2k=9), 58, None)]
MIDI = [(0, 4, (57, 60, 64)), (4, 4, (53, 57, 60)), (8, 2, (48,)), (10, 2, (55,)), (12, 4, (45, 52, 57))]   # beat, length, notes; repeated every 16 beats


def declared_names():
    """Intended renames, code -> {parameter ID: (old name, new name)}; "" is the plug-in itself. BuzzRig: the table of 24-names.md."""
    rows = re.findall(r"^\| `(\w+)` \| ([^|]+?) → ([^|]+?) \|", open(HERE + "/../24-names.md").read(), re.M)
    return {B: {k: (o, n) for k, o, n in rows}, "BzGr": {"": ("BuzzRig Grind", "BuzzRig Grit"), "grind": ("Grind", "Grit")}}


# ------------------------------------------------------------------ plug-in chunks
def state_xml(code, params):
    xml = PLUGINS[code]["state"]
    if params.get("_old"):      # a project saved before 07-*: these marks are absent and the old pedal curves are used
        xml, n = re.subn(r' (?:drtFilterLaw|odToneLaw|odClipLaw)="[^"]*"', "", xml)
        if n != 3: raise SystemExit("BuzzRig: the marks of the new pedal curves changed")
    for k, val in params.items():
        if k[0] == "_": continue
        xml, n = re.subn(rf'(<PARAM id="{re.escape(k)}" value=")[^"]*"', rf'\g<1>{float(val)}"', xml)
        if n != 1: raise SystemExit(f"{code}: no parameter {k} in the installed state")
    if "_b" in params:          # 24-rig-ab: the rig that is not playing, a state of the same kind without a side of its own
        other = re.sub(r"^<\?xml[^>]*\?>\s*", "", state_xml(code, params["_b"]).strip()); i = xml.rindex("</")
        xml = f'{xml[:i]}<AB_SIDES active="{params["_active"]}">{other}</AB_SIDES>{xml[i:]}'
    return xml


def split_sides(xml):           # -> state of the playing rig, state of the other one or "", number of the playing side
    m = re.search(r'<AB_SIDES active="(\d)">(.*)</AB_SIDES>', xml, re.S)
    return (xml[:m.start()] + xml[m.end():], m[2].strip(), int(m[1])) if m else (xml, "", 0)


def juce_blob(xml): b = xml.encode(); return b"VC2!" + struct.pack("<I", len(b)) + b + b"\0"
def pins(n):   # n channels one to one, or a list of channel masks
    m = [1 << i for i in range(n)] if isinstance(n, int) else n
    return struct.pack("<I", len(m)) + b"".join(struct.pack("<Q", x) for x in m)


def vst3_chunk(code, xml, nin=2, ind=" " * 8, program=None):
    p = PLUGINS[code]; comp = juce_blob(xml) + VST3_TAIL; body = struct.pack("<II", len(comp), 1) + comp + bytes(8)
    program = (0 if code == B else 0xFFFF) if program is None else program
    head = struct.pack("<II", p["vst3_uid"], 0xFEED5EEE) + pins(nin) + pins(2) + struct.pack("<III", len(body), 1, program)
    return wrap(head, ind) + wrap(body, ind) + ind + "AAAAAAAA\n"


def au_plist(code, xml):
    p = PLUGINS[code]
    return plistlib.dumps({"jucePluginState": juce_blob(xml), "manufacturer": fourcc(MANU), "name": "Untitled", "subtype": fourcc(code),
                           "type": fourcc(p["au_type"]), "version": 0, "data": b""})


def au_chunk(code, xml, nin=2, ind=" " * 8):
    b = au_plist(code, xml)
    return wrap(struct.pack("<II", 0x3E9, 0) + pins(nin) + pins(2) + struct.pack("<I", len(b)) + b + b"\x01" + bytes(9), ind)


def fxchain(fmt, code, params, envs=None, nin=2, tag=""):
    p = PLUGINS[code]; name = p["name"]; xml = state_xml(code, params)
    q = lambda s: f'"{s}"' if " " in s else s
    if fmt == "VST3":
        head = f'<VST "VST3: {name} (BuzzOuter)" {q(name + ".vst3")} 0 "" {p["vst3_uid"]}{{{p["vst3_cid"]}}} ""'; body = vst3_chunk(code, xml, nin)
    else:
        head = f'<AU "AU: {name} (BuzzOuter)" "BuzzOuter: {name}" "" {fourcc(p["au_type"])} {fourcc(code)} {fourcc(MANU)}'; body = au_chunk(code, xml, nin)
    s = f"    <FXCHAIN\n      SHOW 0\n      LASTSEL 0\n      DOCKED 0\n      BYPASS 0 0 0\n      {head}\n{body}      >\n      FLOATPOS 0 0 0 0\n      FXID {guid(tag, 'fx')}\n"
    for k, pts in (envs or {}).items():
        a = p["params"][k]
        s += (f'      <PARMENV {a["vst3_index" if fmt == "VST3" else "au_index"]}:{a["hash"]} 0 1 0.5 "{a["name"]} / {name}"\n        EGUID {guid(tag, k)}\n        ACT 1 -1\n'
              "        VIS 1 1 1\n        LANEHEIGHT 0 0\n        ARM 1\n        DEFSHAPE 0 -1 -1\n" + "".join(f"        PT {t} {y} {sh}\n" for t, y, sh in pts) + "      >\n")
    return s + "      WAK 0 0\n    >\n"


# ------------------------------------------------------------------ project text
def wave_item(wav, pos, length, tag):
    return (f'    <ITEM\n      POSITION {pos}\n      LENGTH {length:.6f}\n      LOOP 0\n      FADEIN 1 0 0 1 0 0 0\n      FADEOUT 1 0 0 1 0 0 0\n      IGUID {guid(tag, "i")}\n'
            f'      NAME "{os.path.basename(wav)}"\n      VOLPAN 1 0 1 -1\n      GUID {guid(tag, "t")}\n      <SOURCE WAVE\n        FILE "{wav}"\n      >\n    >\n')


def midi_item(length, bpm, tag):
    ev, beats = [], int(length * bpm / 60) // 16 * 16
    for b0 in range(0, beats, 16):
        for b, n, notes in MIDI:
            for k in notes: ev += [((b0 + b) * 960, 1, f"90 {k:02x} 64"), ((b0 + b + n) * 960 - 60, 0, f"80 {k:02x} 00")]
    ev.sort(); t = 0; lines = ""
    for at, _, m in ev: lines += f"        E {at - t} {m}\n"; t = at
    lines += f"        E {beats * 960 - t} b0 7b 00\n"
    return (f'    <ITEM\n      POSITION 0\n      LENGTH {beats * 60 / bpm:.6f}\n      LOOP 0\n      IGUID {guid(tag, "i")}\n      NAME "MIDI"\n      VOLPAN 1 0 1 -1\n'
            f'      GUID {guid(tag, "t")}\n      <SOURCE MIDI\n        HASDATA 1 960 QN\n{lines}      >\n    >\n')


def track(name, tag, items="", fx="", nch=2, solo=0, send=1, recv="", phase=0, defeat=0):
    return (f'  <TRACK {guid(tag)}\n    NAME "{name}"\n    VOLPAN 1 0 -1 -1 1\n    MUTESOLO 0 {solo} {defeat}\n    IPHASE {phase}\n    NCHAN {nch}\n    FX 1\n    TRACKID {guid(tag)}\n'
            f"{recv}    MAINSEND {send} 0\n{fx}{items}  >\n")


def project(tracks, sr, out, length):
    return (f'<REAPER_PROJECT 0.1 "7.86/macOS-arm64" 1797680000 0\n  SAMPLERATE {sr} 1 0\n  RENDER_FILE "{out}"\n  RENDER_PATTERN ""\n  RENDER_FMT 0 2 {sr}\n  RENDER_1X 0\n'
            f"  RENDER_RANGE 1 0 {length:.3f} 18 0\n  RENDER_RESAMPLE 3 0 1\n  RENDER_ADDTOPROJ 0\n  RENDER_STEMS 0\n  RENDER_DITHER 0\n  <RENDER_CFG\n    ZXZhdyAAAQ==\n  >\n"
            f"  TEMPO 120 4 4 0\n  MASTER_NCH 2 2\n  MASTER_VOLUME 1 0 -1 -1 1\n{''.join(tracks)}>\n")


def listen(fmt, src, dur, sr, out):
    # solo defeat: the key and the MIDI keep playing into a soloed track
    helpers = [track("КЛЮЧ гитара (на мастер не идёт)", f"{fmt}/key", wave_item(src["di"], 0, dur["di"], f"{fmt}/key"), send=0, defeat=1),
               track("MIDI аккорды (на мастер не идёт)", f"{fmt}/midi", midi_item(min(dur["di"], 40), 120, f"{fmt}/midi"), send=0, defeat=1),
               track("00 гитара без обработки", f"{fmt}/dry", wave_item(src["di"], 0, dur["di"], f"{fmt}/dry")),
               track("00 гитара без обработки, низкий строй", f"{fmt}/drylow", wave_item(src["low"], 0, dur["low"], f"{fmt}/drylow"))]
    tr = []
    for name, code, params, s, envs, extra in LISTEN:
        tag = f"{fmt}/{name}"; key = extra == "key"
        recv = "    AUXRECV 0 0 1 0 0 0 0 0 2 -1:U 0 -1 ''\n" if key else "    AUXRECV 1 0 1 0 0 0 0 -1 0 -1:U 0 -1 ''\n" if extra == "midi" else ""
        tr.append(track(name, tag, wave_item(src[s], 0, dur[s], tag) if s else "", fxchain(fmt, code, params, envs, 4 if key else 2, tag), 4 if key else 2, int(not tr), recv=recv))
    return project(helpers + tr, sr, out, max(dur["di"], dur["low"]))


def pdc(fmt, imp, sr, out):
    tr = [track("контроль: щелчок слышен", f"{fmt}/pdc/ctl", wave_item(imp, 0, 1, f"{fmt}/pdc/ctl"))]
    for i, (name, code, params) in enumerate(PDC, 1):
        tag = f"{fmt}/pdc/{name}"
        tr += [track(f"{2 * i:02d} с · {name}", tag, wave_item(imp, 2 * i, 1, tag), fxchain(fmt, code, params, tag=tag)),
               track(f"{2 * i:02d} с · минус сухой", tag + "/dry", wave_item(imp, 2 * i, 1, tag + "/dry"), phase=1)]
    return project(tr, sr, out, 2 * len(PDC) + 2)


def write_wav(path, x, sr):
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(3); w.setframerate(sr)
        w.writeframes(b"".join(struct.pack("<i", round(v * 8388607))[:3] * 2 for v in x))


def main():
    a = argparse.ArgumentParser(); a.add_argument("--di", required=True); a.add_argument("--di-low", required=True); a.add_argument("--out", required=True)
    a.add_argument("--sr", type=int, default=48000); a = a.parse_args()
    out = os.path.realpath(a.out)
    if os.path.exists(out): sys.exit(f"{out} exists: give a new directory")
    par = os.path.dirname(out)
    if not os.path.isdir(par): sys.exit(f"{par} does not exist")
    if subprocess.run(["git", "-C", par, "rev-parse", "--is-inside-work-tree"], capture_output=True).returncode == 0: sys.exit("--out is inside a git work tree")
    src = {"di": os.path.realpath(a.di), "low": os.path.realpath(a.di_low), "tone": out + "/tone.wav"}; dur = {}
    for k in ("di", "low"):
        with wave.open(src[k]) as w: dur[k] = min(60.0, w.getnframes() / w.getframerate())
    dur["tone"] = dur["di"]; os.makedirs(out)
    n = int(dur["tone"] * a.sr); write_wav(src["tone"], [0.12 * sum(math.sin(2 * math.pi * 110 * h * i / a.sr) / h for h in (1, 2, 3, 4)) for i in range(n)], a.sr)
    write_wav(out + "/impulse.wav", [0.5 if i == a.sr // 4 else 0.0 for i in range(a.sr)], a.sr)
    for fmt in ("AU", "VST3"):
        open(f"{out}/22-host-listen-{fmt}.rpp", "w").write(listen(fmt, src, dur, a.sr, f"{out}/listen-{fmt}.wav"))
        open(f"{out}/22-host-pdc-{fmt}.rpp", "w").write(pdc(fmt, out + "/impulse.wav", a.sr, f"{out}/pdc-{fmt}.wav"))
    print("\n".join(f"{out}/{f}" for f in sorted(os.listdir(out))))


if __name__ == "__main__": main()
