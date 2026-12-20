import json, sys
sys.argv = ['fit2.py']
exec(open('fit2.py').read().split("if __name__ == '__main__':")[0])
base = json.load(open(str(HERE / 'fits' / 'm1c-accept-fit.json')))
for tsr, thr in [(0.019, 9.12), (0.06, 6), (0.06, 9), (0.15, 4), (0.15, 7), (0.4, 3), (0.4, 6)]:
    p = {**base, 'tsr': tsr, 'thr': thr}
    tot, det, g = score(p, True)
    di = det[('di', 'w0_20', 'sub_20_60')], det[('di', 'w20_100', 'sub_20_60')], det[('low', 'w0_20', 'sub_20_60')]
    print(tsr, thr, round(tot, 3), di, np.round(g, 2), flush=True)
