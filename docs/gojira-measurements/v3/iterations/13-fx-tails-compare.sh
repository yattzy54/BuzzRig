#!/bin/zsh
# Usage: 13-fx-tails-compare.sh BUILD_DIR WORK_DIR [BASE_COMMIT [bench|freeze]]
# Takes the four cores of the base commit from Git, renames their namespace and compares them with this tree.
# BUILD_DIR: configured with Ninja, target buzzrig_shimmer_freeze_test built (its flags and libraries are used).
set -e
root=$(cd "$(dirname "$0")/../../../.." && pwd)
build=$(cd "$1" && pwd); mkdir -p "$2/base"; work=$(cd "$2" && pwd); base=${3:-b0bf315}
for f in BuzzRigEffects.h BuzzRigEffects.cpp ReverbEngine.h ReverbEngine.cpp ReverseDelay.h WetDucker.h TailLaw.h; do
    git -C "$root" cat-file -e "${base}:src/buzzrig/dsp/$f" 2>/dev/null || continue # no TailLaw.h before 13-fx-tails
    git -C "$root" show "${base}:src/buzzrig/dsp/$f" | sed -E 's/namespace buzzrig( |$)/namespace buzzbase\1/' > "$work/base/$f"
done
probe=$root/docs/gojira-measurements/v3/iterations/13-fx-tails-compare.cpp
t=buzzrig_shimmer_freeze_test
cd "$build"
compile=$(ninja -t commands $t | grep -- "-c .*/tests/$t.cpp" | tail -1)
for src in "$probe" "$work/base/BuzzRigEffects.cpp" "$work/base/ReverbEngine.cpp"; do
    obj=$work/$(basename "$src").o
    cmd=${compile/-o *$t.cpp.o/-o $obj}
    cmd=${cmd/-c *$t.cpp/-c $src}
    cmd=$(echo "$cmd" | sed -E 's/-MD -MT [^ ]+ -MF [^ ]+//')
    eval "${cmd/ -o / -I$work -I$root/src -o }"
done
link=$(ninja -t commands $t | tail -1)
link=${link/CMakeFiles\/$t.dir\/tests\/$t.cpp.o/$work/13-fx-tails-compare.cpp.o $work/BuzzRigEffects.cpp.o $work/ReverbEngine.cpp.o}
eval "${link/-o $t/-o $work/fx-compare}"
"$work/fx-compare" $4
