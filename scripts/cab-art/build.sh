#!/bin/sh
# The pictures of the CAB tab (16-ui-cab-art, 16-ui-amp-cab): 10 cabinets, 6 microphones, 18 shadows, into src/buzzrig/assets/cab-art.
#   ./build.sh [samples]       default 400, about 6 minutes on a busy M4 Max. Needs macOS with Metal, swiftc and cjpeg. Installs nothing.
#   ONLY=<name> ./build.sh     just that cabinet or microphone, e.g. ONLY=broadcast, ONLY=cab-buzz
# Our own shapes and formulas, no outside pictures, models or textures (R35, R40).
set -eu
D=$(cd "$(dirname "$0")" && pwd); N=${1:-400}; OUT=$D/../../src/buzzrig/assets/cab-art; W=$(mktemp -d "${TMPDIR:-/tmp}/cab-art.XXXXXX"); trap 'rm -rf "$W"' EXIT
CJPEG=${CJPEG:-$(command -v cjpeg || echo /opt/homebrew/opt/jpeg-turbo/bin/cjpeg)}; export EXPO=.7
swiftc -O "$D/render.swift" -o "$W/render"; swiftc -O "$D/post.swift" -o "$W/post"; cd "$D"; mkdir -p "$OUT"
cab() { [ -z "${ONLY:-}" ] || [ "$ONLY" = "$1" ] || return 0; "$W/render" "$W/a.bin" "$N" 4 20 296 556 368 298.2 481.9 $2; "$W/post" cab "$W/a.bin" "$W/a"; "$CJPEG" -quality 88 -sample 1x1 -optimize -progressive -outfile "$OUT/$1.jpg" "$W/a.ppm"; }
i=0; for id in clean modern oversized buzz neutral; do cab "cab-$id" "CAB=$i"; cab "cab-$id-pair" "CAB=$i PAIR=1"; i=$((i+1)); done
"$W/render" "$W/p.bin" "$N" 4 -60 -30 180 240 0 0 SHADOW=2 KEY=5.0
i=0; for id in dynamic condenser supercardioid large broadcast ribbon; do
  if [ -n "${ONLY:-}" ] && [ "$ONLY" != "$id" ]; then i=$((i+1)); continue; fi
  "$W/render" "$W/a.bin" "$N" 4.5 -40 0 120 200 0 0 MIC=$i; "$W/post" mic "$W/a.bin" "$OUT/mic-$id.png"
  for d in 0 1 2; do "$W/render" "$W/a.bin" "$N" 4 -60 -30 180 240 0 0 MIC=$i SHADOW=1 KEY=5.0 DIST=$(echo "$d" | awk '{printf "%.1f",$1/2}'); "$W/post" shadow "$W/a.bin" "$W/p.bin" "$OUT/shadow-$id-$d.png"; done
  i=$((i+1)); done
