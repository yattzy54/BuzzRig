#!/usr/bin/env python3
"""24-rights: compares the rights registry with CMake and builds THIRD_PARTY_NOTICES.md from the license files.

  24-rights.py [--third-party DIR]           check (without DIR the submodule folder is used; if it is empty,
                                             the license texts are reported as NOT CHECKED)
  24-rights.py --third-party DIR --write     rebuild THIRD_PARTY_NOTICES.md
"""
import argparse, hashlib, pathlib, re, subprocess, sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[3]
REPORT = HERE / "24-rights.md"
NOTICES = ROOT / "THIRD_PARTY_NOTICES.md"
J = "JUCE/modules/"
V = J + "juce_audio_processors/format_types/VST3_SDK/"
N = "NeuralAmpModelerCore/"
E = N + "Dependencies/eigen/"
FONTS = ROOT / "scripts/amp-glass/fonts"
ALL = "All packages"
BR = "BuzzRig (AU, VST3, Standalone)"

# title, version, packages, note, [(caption, file, first line regex, last line regex)]
PARTS = [
 ("JUCE", "8.0.6, commit 51a8a6d7aeae7326956d747737ccf1575e61e209", ALL,
  "Copyright (c) Raw Material Software Limited. Dual-licensed: AGPLv3 or the commercial JUCE 8 licence "
  "(https://juce.com/legal/juce-8-licence/). JUCE's own statement:", [("LICENSE.md", "JUCE/LICENSE.md", None, r"^For more information, visit")]),
 ("VST 3 SDK", "3.7.12 (bundled with JUCE 8.0.6)", "All VST3 packages",
  "VST is a registered trademark of Steinberg Media Technologies GmbH.",
  [("SDK and pluginterfaces", V + "LICENSE.txt", None, None), ("base and public.sdk", V + "base/LICENSE.txt", None, None)]),
 ("PreSonus Plug-In Extensions", "ipslcontextinfo.h, 11/2016 (bundled with JUCE 8.0.6)", "All VST3 packages",
  "Placed in the public domain by its authors:",
  [("ipslcontextinfo.h", J + "juce_audio_processors/format_types/pslextensions/ipslcontextinfo.h", None, r"^\*/")]),
 ("AudioUnitSDK", "bundled with JUCE 8.0.6, the version is not stated in the files", "All AU packages",
  "Copyright © 2000-2021 Apple Inc. All rights reserved. Apache License 2.0 (full text at the end of this file). "
  "Changed by JUCE, as described in its file:",
  [("JUCE CHANGES.txt", J + "juce_audio_plugin_client/AU/AudioUnitSDK/JUCE CHANGES.txt", None, None)]),
 ("HarfBuzz", "10.1.0 (bundled with JUCE 8.0.6)", ALL, "", [("COPYING", J + "juce_graphics/fonts/harfbuzz/COPYING", None, None)]),
 ("SheenBidi", "bundled with JUCE 8.0.6, the version is not stated in the files", ALL,
  "Copyright (C) 2014-2018 Muhammad Tayyab Akram. Apache License 2.0 (full text at the end of this file). "
  "Changed by JUCE, as described in its file:",
  [("JUCE_CHANGES.txt", J + "juce_graphics/unicode/sheenbidi/JUCE_CHANGES.txt", None, None)]),
 ("libpng", "1.6.37 (bundled with JUCE 8.0.6)", ALL, "", [("LICENSE", J + "juce_graphics/image_formats/pnglib/LICENSE", None, None)]),
 ("Independent JPEG Group's software", "6b (bundled with JUCE 8.0.6)", ALL,
  "This software is based in part on the work of the Independent JPEG Group.",
  [("README, LEGAL ISSUES", J + "juce_graphics/image_formats/jpglib/README", r"^The authors make NO WARRANTY", r"^assumed by the product vendor")]),
 ("zlib", "1.2.3 (bundled with JUCE 8.0.6)", ALL, "",
  [("README, Copyright notice", J + "juce_core/zip/zlib/README", r"^Copyright notice:", r"madler@alumni")]),
 ("FLAC", "1.4.3 (bundled with JUCE 8.0.6)", "BuzzRig (AU, VST3, Standalone) and the Standalone satellites", "",
  [("Flac Licence.txt", J + "juce_audio_formats/codecs/flac/Flac Licence.txt", r"^libFLAC - ", None)]),
 ("Ogg Vorbis", "libvorbis 1.3.7 (bundled with JUCE 8.0.6)", "BuzzRig (AU, VST3, Standalone) and the Standalone satellites", "",
  [("Ogg Vorbis Licence.txt", J + "juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt", r"^Copyright \(c\) 2002", None)]),
 ("NeuralAmpModelerCore", "commit 98e6836298529c130241c3a54fc990a2c841f3ec", BR, "", [("LICENSE", N + "LICENSE", None, None)]),
 ("Eigen", "5.0.1, commit bc3b39870ecb690a623a3f49149a358b95c5781d", BR,
  "Eigen is used unmodified under the Mozilla Public License 2.0 (full text at the end of this file). The source code of "
  "this exact version is available at https://gitlab.com/libeigen/eigen/-/tree/bc3b39870ecb690a623a3f49149a358b95c5781d. "
  "The FFT module is derived from kissfft, Copyright 2003-2009 Mark Borgerding. BFloat16.h is Copyright 2017 The TensorFlow "
  "Authors, Apache License 2.0. The compiled headers also contain these notices:",
  [("Eigen/src/Core/arch/Default/Half.h", E + "Eigen/src/Core/arch/Default/Half.h", r"^// The conversion routines", r"^// OF THIS SOFTWARE"),
   ("Eigen/src/Geometry/AlignedBox.h", E + "Eigen/src/Geometry/AlignedBox.h", r"^// Function void Eigen", r"^// POSSIBILITY OF SUCH"),
   ("Eigen/src/LU/arch/InverseSize4.h", E + "Eigen/src/LU/arch/InverseSize4.h", r"^//   Copyright \(c\) 2001 Intel", r"^// See LEGAL.TXT")]),
 ("JSON for Modern C++", "3.12.0", BR,
  "Contains the Grisu2 implementation, Copyright (c) 2009 Florian Loitsch (MIT), Hedley, Copyright 2016-2021 Evan Nemerson, and "
  "code Copyright 2018 The Abseil Authors, all marked in json.hpp. The bundled copy has no license file: the text below is "
  "LICENSE.MIT of the upstream tag v3.12.0.", []),
 ("Barlow Condensed", "1.408, Medium and SemiBold", ALL, "Unmodified fonts under the SIL Open Font License 1.1.",
  [("OFL-BarlowCondensed.txt", FONTS / "OFL-BarlowCondensed.txt", None, None)]),
 ("JetBrains Mono", "2.211, variable file and a static Bold", ALL,
  "Fonts under the SIL Open Font License 1.1. The static Bold is made from the variable file with fontTools.",
  [("OFL-JetBrainsMono.txt", FONTS / "OFL-JetBrainsMono.txt", None, None)]),
]
# 24-names: the interface uses neutral names; the devices are named only here.
MARKS = """## Trademarks

Some modules follow the behaviour of well-known devices. The devices are named only to say what the modules are modelled on:

| Module | Device |
|---|---|
| American EQ | API 550B |
| British Console, types E and G | Solid State Logic SL 4000 series, equaliser cards 242 and 292 |
| British Vintage | Neve 1073 |
| Saw | BOSS HM-2 |
| Grit | Fortin Grind |
| Octave Blend (PolyShift preset) | Electro-Harmonix POG |

All product names and trademarks belong to their respective owners. BuzzOuter is not affiliated with, sponsored by or endorsed by any of them.
"""
APACHE = J + "juce_graphics/unicode/sheenbidi/LICENSE"
MPL = E + "COPYING.MPL2"
JSON_MIT = """MIT License

Copyright (c) 2013-2025 Niels Lohmann

""" # the permission text is the same as in NeuralAmpModelerCore/LICENSE

def text(tp, name, first=None, last=None):
    lines = [l.rstrip().expandtabs(4) for l in (tp / name).read_text("utf-8", errors="replace").splitlines()]
    a = next(i for i, l in enumerate(lines) if re.search(first, l)) if first else 0
    b = next(i for i, l in enumerate(lines) if i >= a and re.search(last, l)) + 1 if last else len(lines)
    return "\n".join(lines[a:b]).strip("\n")

def build(tp):
    out = ["# Third-party notices", "",
           "BuzzRig, PolyShift and the BuzzRig satellite plugins contain the third-party components listed below. "
           "The license texts are taken from the files of each component.", "",
           "| Component | Version | Packages |", "|---|---|---|"]
    out += [f"| {t} | {v} | {p} |" for t, v, p, _, _ in PARTS]
    block = lambda cap, body: [f"**{cap}**", "", "```text", body, "```", ""]
    for title, version, pkgs, note, files in PARTS:
        out += ["", f"## {title}", "", f"Version: {version}. Packages: {pkgs}.", ""]
        if note: out += [note, ""]
        for cap, name, first, last in files: out += block(cap, text(tp, name, first, last))
        if title.startswith("JSON"):
            out += block("LICENSE.MIT", JSON_MIT + text(tp, N + "LICENSE", r"^Permission is hereby"))
        while out[-1] == "": out.pop()
    out += ["", *MARKS.splitlines()]
    out += ["", "## Full license texts", ""] + block("Apache License 2.0", text(tp, APACHE)) + block("Mozilla Public License 2.0", text(tp, MPL))
    return "\n".join(out).rstrip() + "\n"

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--third-party", type=pathlib.Path, default=ROOT / "third_party")
    ap.add_argument("--write", action="store_true")
    a = ap.parse_args()
    have = (a.third_party / APACHE).exists() and (a.third_party / MPL).exists()
    if a.write: NOTICES.write_text(build(a.third_party), "utf-8")
    report, bad = REPORT.read_text("utf-8"), []
    def check(name, errors, count):
        print("\n     ".join([f"{'FAIL' if errors else 'PASS'} {name}: {count}", *errors]))
        bad.extend(errors)

    cmake = "\n".join(p.read_text() for p in [ROOT / "CMakeLists.txt", *sorted((ROOT / "cmake").rglob("*.cmake"))])
    cmake = re.sub(r"#.*", "", cmake)
    # Every embedded resource has a registry row with the current SHA-256, and no row is left over.
    res = [f for b in re.findall(r"juce_add_binary_data\((.*?)\)", cmake, re.S) for f in b.split("SOURCES")[1].split()]
    rows = dict(re.findall(r"^\| `(src/[^`]+|THIRD_PARTY_NOTICES\.md)` \| `([0-9a-f]{12})`", report, re.M))
    sha = lambda f: hashlib.sha256((ROOT / f).read_bytes()).hexdigest()[:12] if (ROOT / f).exists() else "missing"
    check("embedded resources", [f"{f}: not in the registry or another SHA" for f in res if rows.get(f) != sha(f)]
          + [f"{f}: not in CMake" for f in rows if f not in res] + ([] if res else ["no resources found"]), len(res))
    # Files in assets/ that nobody embeds would be missed by the check above.
    extra = [str(p.relative_to(ROOT)) for p in (ROOT / "src/buzzrig/assets").iterdir() if p.is_file()]
    check("files in assets/ are embedded", [f"{f}: not embedded" for f in extra if f not in res], len(extra))
    # Every plugin target and format has a package row.
    plugins = {n: re.search(r"FORMATS ([^\n]+)", b)[1].split() for n, b in re.findall(r"juce_add_plugin\((\w+)(.*?)\n\)", cmake, re.S)}
    table = {n: set(f.split(", ")) for n, f in re.findall(r"^\| `(\w+)` \| ((?:AU|VST3|Standalone)[^|]*?) \|", report, re.M)}
    check("plugin targets and formats", [f"{n}: {f} against {sorted(table.get(n, []))}" for n, f in plugins.items() if table.get(n) != set(f)]
          + [f"{n}: not in CMake" for n in table if n not in plugins], len(plugins))
    # 24-notices: the text goes into every bundle and interface after all plugin targets, tests are registered last.
    steps = [cmake.find(x) for x in ("include(${satellite_file})", "include(cmake/Notices.cmake)", "include(cmake/Tests.cmake)")]
    check("notices are bundled and linked for every plugin", [] if -1 not in steps and steps == sorted(steps)
          and "juce_add_binary_data(BuzzRigNotices" in cmake and re.search(r"JUCE_ACTIVE_PLUGIN_TARGETS\).*buzzrig_bundle_notices\(", cmake, re.S)
          else ["cmake/Notices.cmake is not included after the plugin targets"], len(plugins))
    # Pinned submodules.
    pins = re.findall(r"^160000 (\w{40}) 0\t(\S+)", subprocess.run(["git", "-C", ROOT, "ls-files", "-s"], capture_output=True, text=True, check=True).stdout, re.M)
    notices = NOTICES.read_text("utf-8")
    check("pinned commits", [f"{p} {c}" for c, p in pins if c not in notices or c[:7] not in report] + ([] if pins else ["no submodules"]), len(pins))
    check("components of the notices in the registry", [t for t, *_ in PARTS if t not in report], len(PARTS))
    if have: check("notices equal the license files", [] if notices == build(a.third_party) else ["rebuild with --write"], len(PARTS))
    else: print("NOT CHECKED notices against the license files: submodules are empty, pass --third-party")
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
