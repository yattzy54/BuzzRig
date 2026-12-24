"""Build the 04-chug-idle probe in a fresh private directory from the repo root."""
from pathlib import Path
from subprocess import check_output, run
import sys


def instrument(source):
    dsp = source / "src/buzzrig/dsp/ChugShaper.cpp"
    old = "if (subVoiceEnabled_)"
    code = dsp.read_text()
    assert code.count(old) == 1
    dsp.write_text("extern bool skipZeroMixVoice;\n" + code.replace(
        old, "if (subVoiceEnabled_ && !(skipZeroMixVoice && advanced_.subMix01 == 0.0f))"))
    test = source / "tests/buzzrig_chug_shell_test.cpp"
    harness = test.read_text().split("// --bench in.wav")[0]
    test.write_text(harness + Path(__file__).with_suffix(".cpp").read_text())


def build_probe(build):
    source = build / "source"
    source.mkdir(parents=True, exist_ok=False)
    archive = check_output(["git", "archive", "be72ca7", "CMakeLists.txt",
                            "THIRD_PARTY_NOTICES.md", "src", "cmake", "tests"])
    run(["tar", "-xf", "-", "-C", source], input=archive, check=True)
    for name in ("third_party", "scripts", "docs"):
        (source / name).symlink_to(Path.cwd() / name, target_is_directory=True)
    instrument(source)
    run(["cmake", "-S", source, "-B", build, "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release"], check=True)
    run(["cmake", "--build", build, "--target", "buzzrig_chug_shell_test",
         "-j", "6"], check=True)


if __name__ == "__main__":
    build_probe(Path(sys.argv[1]))
