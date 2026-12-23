#!/bin/bash
# Build and install BuzzRig, PolyShift and the satellites (AU, VST3; BuzzRig also Standalone) for this user.
#   scripts/install_plugins.sh                    build committed main in build-install/ and install what changed
#   scripts/install_plugins.sh --no-build         install what is already built
#   scripts/install_plugins.sh --dest DIR         install under DIR instead of the system folders (dry run)
set -euo pipefail
cd "$(dirname "$0")/.."
B=build-install; BUILD=1; DEST=""
while [ $# -gt 0 ]; do
    case "$1" in
        --no-build) BUILD=0 ;;
        --dest) DEST="${2:?--dest needs a directory}"; shift ;;
        *) sed -n '2,5p' "$0"; exit 2 ;;
    esac
    shift
done

if [ "$BUILD" = 1 ]; then
    # Another session may be editing this tree: never install half-finished or unmerged code.
    [ "$(git branch --show-current)" = main ] || { echo "Not on main: nothing installed"; exit 1; }
    dirty="$(git status --porcelain -- src cmake CMakeLists.txt)"
    [ -z "$dirty" ] || { echo "Uncommitted source changes, nothing installed:"; echo "$dirty"; exit 1; }
    if [ -f "$B/CMakeCache.txt" ] && ! grep -qx "CMAKE_HOME_DIRECTORY:INTERNAL=$PWD" "$B/CMakeCache.txt"; then
        echo "$B belongs to another project path, nothing installed"; exit 1
    fi
    cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release > /dev/null
    targets=(BuzzRig_Standalone)
    for t in $(grep -hoE 'juce_add_plugin\([A-Za-z]+' CMakeLists.txt cmake/satellites/*.cmake | sed 's/.*(//'); do
        targets+=("${t}_AU" "${t}_VST3")
    done
    cmake --build "$B" -j "${JOBS:-8}" --target "${targets[@]}"
fi

L="${DEST:-$HOME/Library/Audio/Plug-Ins}"
APPS="${DEST:-/Applications}"
failed=0
# Renamed plugins: old bundle name | new one | bundle id. Both have the same plug-in codes, so a host must not see the two.
RENAMED=("BuzzRig Grind|BuzzRig Grit|com.BuzzOuter.BuzzRigGrind")
has_old_name() { # bundle left in the build folder from before the renaming
    local r name
    name="$(basename "$1")"
    for r in "${RENAMED[@]}"; do if [ "${name%.*}" = "${r%%|*}" ]; then return 0; fi; done
    return 1
}
remove_old_name() { # installed and verified bundle, its folder
    local r old new id path ext="${1##*.}"
    for r in "${RENAMED[@]}"; do
        IFS='|' read -r old new id <<< "$r"
        path="$2/$old.$ext"
        if [ "${1%.*}" != "$new" ] || [ ! -d "$path" ] || [ -L "$path" ]; then continue; fi
        if [ "$(plutil -extract CFBundleIdentifier raw "$path/Contents/Info.plist" 2> /dev/null)" = "$id" ]; then
            rm -rf "${2:?}/${old:?}.${ext:?}"
            echo "removed   $old.$ext (now $new)"
        else
            echo "KEPT      $old.$ext: not our bundle id"
        fi
    done
}
install_bundle() { # bundle, destination folder
    local src="$1" dir="$2" name new
    name="$(basename "$src")"
    new="$dir/$name"
    if has_old_name "$src"; then return; fi
    if diff -rq "$src/Contents/MacOS" "$new/Contents/MacOS" > /dev/null 2>&1 \
       && codesign --verify "$new" 2> /dev/null; then
        echo "same      $name"; remove_old_name "$name" "$dir"; return
    fi
    mkdir -p "$dir"
    codesign --force --deep --sign - "$src" 2> /dev/null
    # Remove, then copy: an open host keeps the old file mapped, it is never overwritten in place.
    if [ -e "$new" ]; then rm -rf "${dir:?}/${name:?}"; fi
    ditto "$src" "$new"
    if codesign --verify --deep --strict "$new" 2> /dev/null; then echo "installed $name"; remove_old_name "$name" "$dir"
    else echo "BAD SIGNATURE $name"; failed=1; fi
}
shopt -s nullglob
for b in "$B"/*_artefacts/Release/AU/*.component;   do install_bundle "$b" "$L/Components"; done
for b in "$B"/*_artefacts/Release/VST3/*.vst3;      do install_bundle "$b" "$L/VST3"; done
for b in "$B"/BuzzRig_artefacts/Release/Standalone/*.app; do install_bundle "$b" "$APPS"; done
if pgrep -xq REAPER; then echo "REAPER is running: restart it to load the new versions"; fi
exit $failed
