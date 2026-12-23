#!/bin/sh
# Rebuilds the 18 pictures of the Glass Core amp page (2x) and the static JetBrains Mono Bold from source, then compares
# them with SHA256SUMS (16-amp-glass).
#   scripts/amp-glass/build.sh [--pictures] [output directory]     default: src/buzzrig/assets
#   --pictures   without the font, so fontTools is not needed
# Needs macOS with a Metal GPU, swiftc, cjpeg (libjpeg-turbo) and, for the font, python3 with fontTools. Installs nothing.
# Another GPU or another cjpeg may give other bytes for the same look: the last step then reports the differing files.
set -eu
SRC=$(cd "$(dirname "$0")" && pwd)
ASSETS=$SRC/../../src/buzzrig/assets
FONT=1
if [ "${1:-}" = --pictures ]; then FONT=0; shift; fi
OUT=${1:-$ASSETS}
SAMPLES=${SAMPLES:-250}
CJPEG=${CJPEG:-$(command -v cjpeg || echo /opt/homebrew/opt/jpeg-turbo/bin/cjpeg)}
PYTHON=${PYTHON:-python3}

missing=
[ "$(uname)" = Darwin ] || missing="$missing
  macOS with Metal"
xcrun --find swiftc >/dev/null 2>&1 || missing="$missing
  swiftc: Xcode command line tools (xcode-select --install)"
[ -x "$CJPEG" ] || missing="$missing
  cjpeg: libjpeg-turbo, 3.2.2 was used; or set CJPEG=<path>"
if [ $FONT = 1 ]; then
  "$PYTHON" -c 'import fontTools' 2>/dev/null || missing="$missing
  fontTools for $PYTHON, 4.69.1 was used; or set PYTHON=<python with it>, or run with --pictures"
fi
if [ -n "$missing" ]; then echo "Nothing was built. Missing:$missing" >&2; exit 1; fi

mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/amp-glass.XXXXXX"); trap 'rm -rf "$W"' EXIT
mkdir "$W/raw" "$W/new"
swiftc -O "$SRC/render/render.swift" -o "$W/render"
swiftc -O "$SRC/render/post.swift" -o "$W/post"
cd "$SRC/render" # the programs read ../geometry.json and the .metal files here
n=0
for id in clean rhythm solo buzz; do
  echo "$id"
  "$W/render" $n "$SAMPLES" 4 0 "$W/body.bin"
  "$W/render" $n "$SAMPLES" 4 1 "$W/knobs.bin" 266 160 # only the rows with the knobs and the pilot lamp
  "$W/post" $n "$W/body.bin" "$W/knobs.bin" "$W/raw"
  for st in on off; do
    "$CJPEG" -quality 92 -sample 1x1 -optimize -progressive -outfile "$W/new/amp-body-$id-$st.jpg" "$W/raw/body-$id-$st@2x.ppm"
  done
  for l in knobs lamp; do
    cp "$W/raw/$l-$id-on@2x.png" "$W/new/amp-$l-$id-on.png"
    if [ $id = clean ]; then cp "$W/raw/$l-$id-off@2x.png" "$W/new/amp-$l-off.png"; fi # off, all four look the same
  done
  n=$((n+1))
done
if [ $FONT = 1 ]; then "$PYTHON" "$SRC/tools/static_font.py" "$ASSETS/JetBrainsMono-wght.ttf" "$W/new/JetBrainsMono-Bold.ttf"; fi
cp "$W"/new/* "$OUT/"
cd "$OUT"
if [ $FONT = 1 ]; then cat "$SRC/SHA256SUMS"; else grep ' amp-' "$SRC/SHA256SUMS"; fi | shasum -a 256 -c -
