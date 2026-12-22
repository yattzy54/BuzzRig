#!/usr/bin/env python3
"""24-notices: the third-party notices in the built or installed bundles.

  24-notices.py BUILD_DIR [--signed]    bundles of a build directory (<target>_artefacts/Release/<format>/)
  24-notices.py --flat DIR [--signed]   bundles put by `scripts/install_plugins.sh --dest DIR` (AU and VST3, BuzzRig also Standalone)

Expected bundles come from every juce_add_plugin in CMake, so a missing format is a FAIL. For each bundle: the file in
Contents/Resources equals THIRD_PARTY_NOTICES.md, the binary holds the same text, and codesign --verify --deep --strict
(a FAIL only with --signed: the build leaves the final signature to install_plugins.sh).
"""
import pathlib, re, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parents[4]
EXT = {"AU": "component", "VST3": "vst3", "Standalone": "app"}
FLAT = {"AU": "Components", "VST3": "VST3", "Standalone": "."}

def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    flat, signed = "--flat" in sys.argv, "--signed" in sys.argv
    if len(args) != 1: sys.exit(__doc__)
    base = pathlib.Path(args[0])
    want = (ROOT / "THIRD_PARTY_NOTICES.md").read_bytes()
    cmake = "\n".join(p.read_text() for p in [ROOT / "CMakeLists.txt", *sorted((ROOT / "cmake").rglob("*.cmake"))])
    cmake = re.sub(r"#.*", "", cmake)
    bad = count = 0
    for target, body in re.findall(r"juce_add_plugin\((\w+)(.*?)\n\)", cmake, re.S):
        product = re.search(r'PRODUCT_NAME "([^"]+)"', body)[1]
        for fmt in re.search(r"FORMATS ([^\n]+)", body)[1].split():
            if flat and fmt == "Standalone" and target != "BuzzRig": continue
            b = (base / FLAT[fmt] if flat else base / f"{target}_artefacts/Release" / fmt) / f"{product}.{EXT[fmt]}"
            count += 1
            f, exe = b / "Contents/Resources/THIRD_PARTY_NOTICES.md", b / "Contents/MacOS" / product
            file_ok = f.is_file() and not f.is_symlink() and f.read_bytes() == want
            text_ok = exe.is_file() and want in exe.read_bytes()
            sign = subprocess.run(["codesign", "--verify", "--deep", "--strict", b], capture_output=True, text=True)
            sealed = b"Resources/THIRD_PARTY_NOTICES.md" in (b / "Contents/_CodeSignature/CodeResources").read_bytes() \
                if (b / "Contents/_CodeSignature/CodeResources").is_file() else False
            ok = file_ok and text_ok and (not signed or (sign.returncode == 0 and sealed))
            bad += not ok
            why = "valid" if sign.returncode == 0 else sign.stderr.strip().splitlines()[0].split(": ", 1)[-1]
            print(f"{'PASS' if ok else 'FAIL'} {target} {fmt}: file {'ok' if file_ok else 'NO'}, embedded {'ok' if text_ok else 'NO'}, "
                  f"in the seal {'yes' if sealed else 'no'}, signature: {why}")
    print(f"{count} bundles, {bad} FAIL")
    return 1 if bad or not count else 0

if __name__ == "__main__":
    sys.exit(main())
