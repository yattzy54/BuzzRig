#!/usr/bin/env python3
"""22-host-prep · read-only check of the installed BuzzRig, PolyShift and satellite bundles.

    python3 -I check_bundles.py --repo /path/to/main/checkout [--auval] [--timeout 180] [--only BzRg,PShf] > table.md

Nothing is installed, built, signed or changed; build-install/ is only read (ninja runs on a copy of its logs).
The list of plug-ins comes from juce_add_plugin() in CMakeLists.txt and cmake/satellites/*.cmake.

Criteria, fixed before the first run:
  signature     codesign --verify --deep --strict returns 0
  architecture  arm64 is present
  same binary   SHA-256 of the installed executable == the one in build-install/ (= output of scripts/install_plugins.sh)
  auval         exit code 0 and "AU VALIDATION SUCCEEDED"; a timeout is a FAIL (only our own process group is killed)

Which commit? No bundle records it. It is derived instead:
  1. installed executable == build-install executable (SHA-256);
  2. the compiler's dependency log (.ninja_deps) lists every project file that went into that executable;
  3. git blob of each of these files on disk == blob in a commit, and the file is not newer than its object file,
     so the object was compiled from exactly this content.
  Every commit of main's first-parent history whose listed files are identical is "the same code": the table gives the
  oldest and the newest. If a file was edited after the build, the row says so and the commit is NOT CONFIRMED.
"""
import argparse, collections, glob, hashlib, os, plistlib, re, shutil, signal, subprocess, sys, tempfile, time

HOME = os.path.expanduser("~")
DEST = {"AU": HOME + "/Library/Audio/Plug-Ins/Components", "VST3": HOME + "/Library/Audio/Plug-Ins/VST3", "Standalone": "/Applications"}
EXT = {"AU": "component", "VST3": "vst3", "Standalone": "app"}


def run(cmd, cwd=None):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
    return h.hexdigest()


def plugins(repo):
    out = []
    for f in [repo + "/CMakeLists.txt"] + sorted(glob.glob(repo + "/cmake/satellites/*.cmake")):
        for part in re.split(r"^juce_add_plugin\(", open(f).read(), flags=re.M)[1:]:
            target, body = re.match(r"\w+", part)[0], part
            g = lambda k: re.search(r"\b" + k + r'\s+(?:"([^"]+)"|(\w+))', body).expand(r"\1\2")
            au = {"kAudioUnitType_Effect": "aufx", "kAudioUnitType_MusicEffect": "aumf"}[g("AU_MAIN_TYPE")]
            out.append(dict(target=target, name=g("PRODUCT_NAME"), code=g("PLUGIN_CODE"), manu=g("PLUGIN_MANUFACTURER_CODE"), type=au))
    return out


class Provenance:
    def __init__(self, repo, ref):
        self.repo, self.deps, self.why = repo, None, ""
        b = repo + "/build-install"
        ninja = shutil.which("ninja") or "/opt/homebrew/bin/ninja"
        try:
            with tempfile.TemporaryDirectory() as t:
                for f in (".ninja_deps", ".ninja_log", "build.ninja"): shutil.copy2(f"{b}/{f}", t)
                os.symlink(b + "/CMakeFiles", t + "/CMakeFiles")
                rc, txt = run([ninja, "-C", t, "-t", "deps"])
        except OSError as e: self.why = str(e); return
        if rc: self.why = txt.strip()[:200]; return
        self.deps, cur = collections.defaultdict(dict), None      # target -> {repo file: oldest object built from it}
        for line in txt.splitlines():
            m = re.match(r"(CMakeFiles/([^/]+)\.dir/\S.*): #deps \d+, deps mtime (\d+)", line)
            if m: cur, t0 = m[2], int(m[3]) / 1e9
            elif cur and line.startswith("    "):
                p = os.path.normpath(os.path.join(b, line.strip()))
                if p.startswith(repo + "/src/"):
                    k = os.path.relpath(p, repo); self.deps[cur][k] = min(t0, self.deps[cur].get(k, 1e18))
        lib = b + "/libBuzzRigAssets.a"                              # images and fonts: compared with the time of their library
        for k in run(["git", "ls-files", "src/buzzrig/assets"], repo)[1].split("\n"):
            if k and os.path.exists(lib): self.deps["BuzzRigAssets"][k] = os.path.getmtime(lib)
        rc, txt = run(["git", "rev-list", "--first-parent", "-60", ref], repo); self.commits = txt.split()
        self.trees = {}

    def tree(self, c):
        if c not in self.trees:
            _, txt = run(["git", "ls-tree", "-r", c, "src"], self.repo)
            self.trees[c] = {l.split("\t", 1)[1]: l.split()[2] for l in txt.splitlines()}
        return self.trees[c]

    def files(self, target, fmt):
        d = {}
        for t in (target, f"{target}_{fmt}", "polypitch_dsp") + (() if target == "PolyShift" else ("buzzrig_card", "buzzrig_card_params", "BuzzRigAssets")):
            for k, v in self.deps.get(t, {}).items(): d[k] = min(v, d.get(k, 1e18))
        return d

    def commit(self, target, fmt):
        """-> (text, oldest, newest)"""
        if self.deps is None: return f"НЕ ПРОВЕРЕНО: {self.why}", None, None
        d = self.files(target, fmt)
        if not d: return "НЕ ПРОВЕРЕНО: нет записей сборки", None, None
        late = [k for k, t0 in d.items() if not os.path.exists(f"{self.repo}/{k}") or os.path.getmtime(f"{self.repo}/{k}") > t0 + 1]
        paths = sorted(k for k in d if k not in late)
        _, txt = run(["git", "hash-object", *paths], self.repo); disk = dict(zip(paths, txt.split("\n")))
        same = [c for c in self.commits if all(self.tree(c).get(k) == h for k, h in disk.items())]
        if not same: return f"НЕ ПОДТВЕРЖДЁН: исходники на диске не совпали ни с одним из {len(self.commits)} коммитов", None, None
        new, old = same[0][:7], same[-1][:7]
        s = f"{old}…{new} ({len(d)} файлов)"
        if late: s = f"НЕ ПОДТВЕРЖДЁН: {len(late)} файлов новее сборки ({', '.join(late[:3])}); остальные как {old}…{new}"
        return s, old, new


def auval(p, timeout, logdir):
    cmd = ["nice", "-n", "10", "auval", "-v", p["type"], p["code"], p["manu"]]
    t0 = time.time()
    pr = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", start_new_session=True)
    try: out, _ = pr.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(pr.pid, signal.SIGKILL); out, _ = pr.communicate(); out += f"\nTIMEOUT {timeout} s, killed pid {pr.pid}"
        pr.returncode = -9
    if logdir: open(f"{logdir}/auval_{p['code']}.txt", "w").write(out)
    ok = pr.returncode == 0 and "AU VALIDATION SUCCEEDED" in out
    warn = len(re.findall(r"^\s*(?:#+\s*)?WARNING", out, re.M))
    return f"{'PASS' if ok else 'FAIL'} ({time.time() - t0:.0f} с, предупреждений {warn})", ok


def main():
    a = argparse.ArgumentParser(); a.add_argument("--repo", required=True); a.add_argument("--ref", default="main")
    a.add_argument("--auval", action="store_true"); a.add_argument("--timeout", type=int, default=180); a.add_argument("--log-dir")
    a.add_argument("--only", default=""); a = a.parse_args()
    repo = os.path.realpath(a.repo); ps = plugins(repo); bad = 0
    if a.only: ps = [p for p in ps if p["code"] in a.only.split(",")]
    if a.log_dir: os.makedirs(a.log_dir, exist_ok=True)
    prov = Provenance(repo, a.ref); _, head = run(["git", "rev-parse", "--short", a.ref], repo)
    print(f"Снято {time.strftime('%Y-%m-%d %H:%M:%S')}, `{a.ref}` = `{head.strip()}`, плагинов в CMake: {len(ps)}\n")
    print("| Бандл | Версия | Архитектура | Собран | SHA-256 | Подпись | = build-install | Код совпадает с коммитами main |\n|---|---|---|---|---|---|---|---|")
    for fmt in ("AU", "VST3", "Standalone"):
        for p in ps:
            if fmt == "Standalone" and p["target"] != "BuzzRig": continue
            b = f"{DEST[fmt]}/{p['name']}.{EXT[fmt]}"; exe = f"{b}/Contents/MacOS/{p['name']}"
            if not os.path.exists(exe): print(f"| {p['name']} {fmt} | НЕ УСТАНОВЛЕН | | | | | | |"); bad += 1; continue
            info = plistlib.load(open(b + "/Contents/Info.plist", "rb")); h = sha(exe)
            sig = run(["codesign", "--verify", "--deep", "--strict", b]); arch = run(["lipo", "-archs", exe])[1].strip()
            src = f"{repo}/build-install/{p['target']}_artefacts/Release/{fmt}/{p['name']}.{EXT[fmt]}/Contents/MacOS/{p['name']}"
            same = os.path.exists(src) and sha(src) == h
            txt = prov.commit(p["target"], fmt)[0] if same else "НЕ ПОДТВЕРЖДЁН: бинарник не из build-install"
            bad += sig[0] != 0 or "arm64" not in arch or not same
            print(f"| {p['name']} {fmt} | {info.get('CFBundleShortVersionString', '?')} | {arch} | {time.strftime('%d.%m %H:%M:%S', time.localtime(os.path.getmtime(exe)))} | `{h[:12]}` | "
                  f"{'PASS' if sig[0] == 0 else 'FAIL ' + sig[1].strip()[:80]} | {'PASS' if same else 'FAIL'} | {txt} |")
    if a.auval:
        print("\n| AU | Код | auval |\n|---|---|---|"); n = 0
        for p in ps:
            t, ok = auval(p, a.timeout, a.log_dir); n += ok
            print(f"| {p['name']} | `{p['type']} {p['code']} {p['manu']}` | {t} |", flush=True)
        print(f"\nauval: {n} из {len(ps)}"); bad += len(ps) - n
    sys.exit(1 if bad else 0)


if __name__ == "__main__": main()
