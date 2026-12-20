set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
for id in postFxSecOn dlyOn; do
build/buzzrig_render --all-off --in "$PWD/docs/archive/v2/inputs/synthetic/S1.wav" --out "$tmp/$id.wav" --set postFxSecOn=1 --set dlyOn=1 --set dlyMix=100 --set dlyTime=400 --set dlyFb=50 --set dlyPingPong=0 --set dlySync=Free --automate-env "$id=0:1:1,1.1:0:1,2.1:1"
python3 - "$tmp/$id.wav" <<'PY'
import sys
sys.path.insert(0,'docs/archive')
import analyze as a
x=a.decode(sys.argv[1])[0]
i=max(range(100800,len(x)),key=lambda i:abs(x[i]))
print(sys.argv[1],i/48000,a.db(x[i]))
PY
done
