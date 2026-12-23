#!/usr/bin/env python3
"""22-host-prep · offline check of the projects written by make_projects.py. REAPER is not started.

    python3 -I check_rpp.py PROJECT_DIR --ref OLD.rpp [OLD2.rpp ...] [--probe AU_PROBE] [--made-with OLD_plugins.json]

--ref: projects that REAPER itself wrote or rendered earlier (01-host, 04-sub-c-host, 08-key-host, 10-wow-host).
--made-with: the plugins.json of the build the projects were made for. What a project must hold (plug-in names, states, marks) is then
taken from it, and what the installed plug-ins offer (addresses, names) from the plugins.json next to this file.

Criteria, fixed before the first run:
  C1 structure   every block closes, one <REAPER_PROJECT, every FILE exists, GUIDs are unique, AUXRECV points to an existing track
  C2 grammar     every keyword inside every kind of block also occurs in the same block of a reference, with a field count seen
                 there or lower; whatever has no reference is listed and stays "НЕ ПРОВЕРЕНО"
  C3 chunk bytes from the state XML of a reference VST3 chunk our writer rebuilds the chunk byte for byte; for AU the header,
                 the tail and the JUCE state inside the property list are identical
  C4 parameters  hash and name of every PARMENV exist in the installed plug-in and the index is the one of plugins.json. From 23.12.2026
                 the names are counted apart (C4n): a name in a project may be the old one only if 24-names declares the change
  C9 same plug-in every VST/AU block carries the codes (AU type, subtype, manufacturer; VST3 REAPER id and class ID) of an installed
                 plug-in, whatever its name. Which of name, file and code REAPER searches by is НЕ ПРОВЕРЕНО here
  C5 state (AU)  the installed AU loads the state taken back out of the project: every parameter equals the requested one
                 (relative difference <= 1e-4) and the marks of the state element survive
  C6 latency     (pdc projects, AU) measured delay == latency the AU declares, +-1 sample; gain 1 +-0.001; everything else < 1e-3
  C7 active      SUB, HM-2, Radio and EQ at the end switched on: the declared latency at 48 kHz is the one of the same rig without
                 them and the peak of an impulse is within 1 sample of it (not transparent, so there is no null test). Radio: within
                 1 sample of it plus the peak of the Radio satellite with the same knobs. The first wording for Radio, 2 samples
                 without the satellite, FAILED with 5: the 8 kHz filter itself moves the peak
  C8 sides (AU)  a state with two rigs: the installed AU gives back the same playing side and, for the rig that is not playing,
                 every requested parameter (relative difference <= 1e-4) and the marks of its element; states without a second
                 rig come back without one. Fixed 23.12.2026 before its first run
The VST3 state holds the same JUCE block as the AU one; loading it in the VST3 itself is НЕ ПРОВЕРЕНО here.
"""
import argparse, base64, collections, glob, json, os, plistlib, re, shlex, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_projects as mp   # noqa: E402

B64 = re.compile(r"^[A-Za-z0-9+/]+=*$"); bad = 0


def say(ok, name, text):
    global bad; bad += not ok
    print(f"{'PASS' if ok else 'FAIL'}  {name}: {text}")


def fields(l):
    q, out, cur = None, [], ""
    for ch in l:
        if q: (cur, q) = (cur, None) if ch == q else (cur + ch, q)
        elif ch in "\"'`": q = ch; cur += "\0"
        elif ch == " ": out.append(cur); cur = ""
        else: cur += ch
    return [x.replace("\0", "") for x in out + [cur] if x]


def parse(path):
    root = ("", [], []); st = [root]
    for i, l in enumerate(open(path, errors="replace").read().replace("\r", "").split("\n"), 1):
        l = l.strip()
        if not l: continue
        if l.startswith("<"): n = (fields(l[1:])[0], fields(l[1:]), []); st[-1][2].append(n); st.append(n)
        elif l == ">":
            st.pop()
            if not st: raise ValueError(f"line {i}: extra >")
        else: st[-1][2].append(l)
    if len(st) != 1: raise ValueError(f"{len(st) - 1} blocks not closed")
    return root


def walk(n, kind=""):
    yield kind, n
    for c in n[2]:
        if isinstance(c, tuple): yield from walk(c, n[0])


def grammar(root):
    g = collections.defaultdict(set)
    for parent, n in walk(root):
        if n[0]: g[(parent, "<" + n[0] + (" " + n[1][1] if n[0] == "SOURCE" else ""))].add(len(n[1]))
        kind = n[0] + (" " + n[1][1] if n[0] == "SOURCE" else "")
        for c in n[2]:
            if isinstance(c, str) and not (n[0] in ("VST", "AU", "RENDER_CFG", "RECORD_CFG", "NOTES") or kind == "SOURCE MIDI" and c[0] == "E"): f = fields(c); g[(kind, f[0])].add(len(f))
            elif isinstance(c, str) and kind == "SOURCE MIDI": g[(kind, "E")].add(len(fields(c)))
    return g


def masks(h):
    n = struct.unpack("<I", h[8:12])[0]; i = list(struct.unpack(f"<{n}Q", h[12:12 + 8 * n])); h = h[12 + 8 * n:]; m = struct.unpack("<I", h[:4])[0]
    return i, list(struct.unpack(f"<{m}Q", h[4:4 + 8 * m]))


def decode(n):
    lines = [c for c in n[2] if isinstance(c, str)]
    if n[0] == "AU": return base64.b64decode("".join(lines))
    k = next(i for i, l in enumerate(lines) if len(l) < 128 or l.endswith("=")) + 1
    return base64.b64decode("".join(lines[:k])), base64.b64decode("".join(lines[k:-1])), lines[-1]


def main():
    a = argparse.ArgumentParser(); a.add_argument("dir"); a.add_argument("--ref", nargs="+", required=True); a.add_argument("--probe"); a.add_argument("--made-with"); a = a.parse_args()
    now = mp.PLUGINS; names = mp.declared_names()
    if a.made_with: mp.PLUGINS = json.load(open(a.made_with))
    refs = {p: parse(p) for p in a.ref}; rg = collections.defaultdict(set)
    for r in refs.values():
        for k, v in grammar(r).items(): rg[k] |= v
    # C3
    n3 = collections.Counter(); fail3 = []
    for p, r in refs.items():
        for _, n in walk(r):
            code = next((c for c, q in mp.PLUGINS.items() if n[0] in ("VST", "AU") and n[1][1].split(": ")[1] == q["name"] + " (BuzzOuter)"), None)
            if not code: continue
            if n[0] == "VST":
                h, b, last = decode(n)
                nin, nout = masks(h)
                if nout != [1, 2]: n3["skipped (4 outputs)"] += 1; continue
                xml = b[16:16 + struct.unpack("<I", b[12:16])[0]].decode()
                ours = parse_chunk("VST", mp.vst3_chunk(code, xml, nin))
                ok = ours[:2] == (h, b) and (last == "AAAAAAAA") <= (ours[2] == last)
                if last != "AAAAAAAA": n3["VST3 with a program name in the last line"] += 1
                ok &= f"{mp.PLUGINS[code]['vst3_uid']}{{{mp.PLUGINS[code]['vst3_cid']}}}" == n[1][5]
            else:
                x = decode(n); i = x.index(b"<?xml"); st = plistlib.loads(x[i:i + struct.unpack("<I", x[i - 4:i])[0]]); nin = masks(x)[0]
                xml = st["jucePluginState"][8:].rstrip(b"\0").decode(); y = parse_chunk("AU", mp.au_chunk(code, xml, nin)); j = y.index(b"<?xml")
                ys = plistlib.loads(y[j:-10]); ok = x[:i - 4] == y[:j - 4] and x[-10:] == y[-10:] and all(st[k] == ys[k] for k in ("jucePluginState", "type", "subtype", "manufacturer", "version"))
                ok &= [str(mp.fourcc(mp.PLUGINS[code]["au_type"])), str(mp.fourcc(code)), str(mp.fourcc(mp.MANU))] == n[1][4:7]
            n3[f"{n[0]} {mp.PLUGINS[code]['name']}"] += 1
            if not ok: fail3.append(os.path.basename(p))
    say(not fail3 and any(k.startswith("VST ") for k in n3) and any(k.startswith("AU ") for k in n3), "C3 chunks", f"{dict(n3)}; расхождений {len(fail3)} {fail3[:3]}")
    seen_chunk = {k.split(" ", 1)[1] for k in n3 if k[:3] in ("VST", "AU ")}
    unknown = collections.defaultdict(set); more = set(); total = 0
    for p in sorted(glob.glob(a.dir + "/*.rpp")):
        b = os.path.basename(p)
        try: r = parse(p)
        except ValueError as e: say(False, "C1 " + b, str(e)); continue
        top = [n for n in r[2]]; tr = [n for n in top[0][2] if isinstance(n, tuple) and n[0] == "TRACK"]; txt = open(p).read()
        files = re.findall(r'FILE "([^"]+)"\n', re.sub(r"RENDER_FILE.*", "", txt)); ids = re.findall(r"(?:<TRACK|IGUID|FXID|EGUID|\bGUID) (\{[^}]+\})", txt)
        rec = [int(x) for x in re.findall(r"AUXRECV (\d+) ", txt)]
        fx = [(t, n) for t in tr for _, n in walk(t) if n[0] in ("VST", "AU")]
        say(len(top) == 1 and top[0][0] == "REAPER_PROJECT" and all(map(os.path.exists, files)) and len(ids) == len(set(ids)) and all(x < len(tr) for x in rec),
            "C1 " + b, f"дорожек {len(tr)}, плагинов {len(fx)}, файлов {len(set(files))}, посылов {len(rec)}, GUID {len(ids)} без повторов")
        for k, v in grammar(r).items():
            total += 1
            if k not in rg: unknown[k].add(b)
            elif max(v) > max(rg[k]): more.add((k, max(v), max(rg[k])))
        odd = {n[1][1] for _, n in fx} - {f"{f}: {q['name']} (BuzzOuter)" for f in ("AU", "VST3") for q in mp.PLUGINS.values()}
        if odd: say(False, "C9 " + b, f"имён {sorted(odd)} нет в plugins.json: проект другой сборки, нужен --made-with"); continue
        env = [(t, n) for t in tr for _, n in walk(t) if n[0] == "PARMENV"]; e4 = []; new4 = {}; bad4 = []; e9 = []; new9 = set()
        for _, n in fx:
            nm = n[1][1].split(": ")[1].removesuffix(" (BuzzOuter)")
            c = next((c for c, q in now.items() if (n[1][5] == f"{q['vst3_uid']}{{{q['vst3_cid']}}}" if n[0] == "VST" else n[1][4:7] == [str(mp.fourcc(s)) for s in (q["au_type"], c, mp.MANU)])), None)
            if not c or nm != now[c]["name"] and names.get(c, {}).get("") != (nm, now[c]["name"]): e9.append(n[1])
            elif nm != now[c]["name"]: new9.add(f"{nm} → {now[c]['name']}")
        say(not e9, "C9 " + b, f"{len(fx) - len(e9)} из {len(fx)} с кодами установленных плагинов; под другим именем: {sorted(new9) or 'нет'} {e9[:3]}")
        for t, n in env:
            idx, h = n[1][1].split(":"); c = next(c for c, q in mp.PLUGINS.items() if n[1][5].endswith(" / " + q["name"])); fmt = "vst3_index" if "VST3" in b else "au_index"
            k = next((k for k, v in now[c]["params"].items() if str(v["hash"]) == h and str(v[fmt]) == idx), None)
            if not k: e4.append(n[1]); continue
            was, is_ = n[1][5].removesuffix(" / " + mp.PLUGINS[c]["name"]), now[c]["params"][k]["name"]
            if was != is_: new4[was] = is_; bad4 += [n[1]] * (names.get(c, {}).get(k) != (was, is_))
        if env: say(not e4, "C4 " + b, f"{len(env) - len(e4)} из {len(env)} огибающих: хеш и индекс есть в установленном плагине {e4}"); say(not bad4, "C4n " + b, f"новые имена {new4 or 'нет'}, не объявлено {bad4}")
        if a.probe and "-AU" in b:
            worst, changed, miss, lines6, bad6, sides, miss8 = 0, 0, [], [], [], 0, []
            for t, n in fx:
                code = next(c for c, q in mp.PLUGINS.items() if q["name"] + " (BuzzOuter)" == n[1][1].split(": ")[1]); x = decode(n); i = x.index(b"<?xml"); name = [fields(l)[1] for l in t[2] if isinstance(l, str) and l.startswith("NAME")][0]
                want = dict(next(s[2] for s in (mp.PDC if "pdc" in b else mp.LISTEN) if s[0] == (name.split(" · ")[1] if "pdc" in b else name)))
                with tempfile.TemporaryDirectory() as d:
                    open(d + "/i", "wb").write(x[i:i + struct.unpack("<I", x[i - 4:i])[0]])
                    out = subprocess.run([a.probe, mp.PLUGINS[code]["au_type"], code, "48000", d + "/i", d + "/o"], capture_output=True, text=True).stdout
                    if "ERR" in out or "LAT" not in out: miss.append((name, out[:80])); continue
                    get = lambda s: {k: float(v) for k, v in re.findall(r'<PARAM id="([^"]+)" value="([^"]+)"', s)}
                    back, other, active = mp.split_sides(plistlib.load(open(d + "/o", "rb"))["jucePluginState"][8:].rstrip(b"\0").decode()); got = get(back); base = get(mp.PLUGINS[code]["state"])
                head = lambda s: sorted(re.search(r"<(?!\?)[^>]*>", s)[0].strip("<>").split())     # JUCE may reorder the attributes
                if head(back) != head(mp.state_xml(code, want)): miss.append((name, head(back)))
                for k in base:
                    w = float(want.get(k, base[k])); e = abs(got[k] - w) / max(1, abs(w)); worst = max(worst, e)
                    if e > 1e-4: miss.append((name, k, got[k], w))
                    if k in want and w != base[k]: changed += 1
                if bool(other) != ("_b" in want): miss8.append((name, "второй риг", bool(other)))
                elif other:
                    sides += 1; o = get(other); w = {k: float(want["_b"].get(k, base[k])) for k in base}
                    miss8 += [(name, "B", k, o.get(k), w[k]) for k in w if k not in o or abs(o[k] - w[k]) / max(1, abs(w[k])) > 1e-4]
                    if active != want["_active"] or head(other) != head(mp.state_xml(code, want["_b"])): miss8.append((name, active, head(other)))
                lat = float(re.search(r"LAT (\S+)", out)[1]); m = re.search(r"IMP (\S+) (\S+) (\S+)", out)
                if "pdc" in b:
                    ok = abs(int(m[1]) - lat) <= 1 and abs(float(m[2]) - 1) <= 1e-3 and float(m[3]) < 1e-3; bad6 += [name] * (not ok)
                    lines6.append(f"      {'PASS' if ok else 'FAIL'} {name:32s} заявлено {lat:7.1f}  измерено {m[1]:>6s}  усиление {m[2]}  остальное {m[3]}")
            say(not miss, "C5 " + b, f"{len(fx)} состояний загружено установленными AU, изменённых параметров {changed}, наибольшее отклонение {worst:.1e} {miss[:4]}")
            if sides or miss8: say(not miss8, "C8 " + b, f"состояний с двумя ригами {sides}, второй риг и играющая сторона сохранились {miss8[:4]}")
            if lines6: say(not bad6, "C6 " + b, f"{len(lines6) - len(bad6)} из {len(lines6)}"); print("\n".join(lines6))
    if a.probe:
        def impulse(code, params):
            with tempfile.TemporaryDirectory() as d:
                open(d + "/i", "wb").write(mp.au_plist(code, mp.state_xml(code, params)))
                out = subprocess.run([a.probe, mp.PLUGINS[code]["au_type"], code, "48000", d + "/i", "-"], capture_output=True, text=True).stdout
            lat = re.search(r"LAT (\S+)", out); pk = re.search(r"IMP (\S+)", out); return (float(lat[1]), int(pk[1])) if lat and pk else (-1, -1)
        for name, params, base, sat in mp.ACTIVE:
            lat, pk = impulse(mp.B, params); own = impulse("BzRd", sat)[1] if sat else 0
            say(lat == base and abs(pk - own - base) <= 1, "C7 " + name, f"без модуля {base}, заявлено {lat:g}, пик импульса {pk}" + (f", у сателлита {own}" if sat else ""))
    say(not more, "C2 grammar", f"{total - sum(map(len, unknown.values()))} из {total} сочетаний блок/ключ есть в рабочих проектах; лишние поля: {sorted(more)}")
    for k, v in sorted(unknown.items()): print(f"НЕ ПРОВЕРЕНО  нет образца: блок {k[0] or '-'}, строка {k[1]} ({len(v)} проекта)")
    print("НЕ ПРОВЕРЕНО  нет образца чанка от REAPER:", ", ".join(q["name"] for q in mp.PLUGINS.values() if q["name"] not in seen_chunk))
    print("НЕ ПРОВЕРЕНО  открытие проектов в REAPER, AU и VST3")
    sys.exit(1 if bad else 0)


def parse_chunk(kind, text):
    l = [x.strip() for x in text.strip().split("\n")]
    return decode((kind, [], l))


if __name__ == "__main__": main()
