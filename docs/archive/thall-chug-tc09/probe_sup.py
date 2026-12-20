import json, sys
sys.argv = ['fit2.py']
exec(open('fit2.py').read().split("if __name__ == '__main__':")[0])
base = json.load(open(str(HERE / 'fits' / 'm1c-accept-fit.json')))
for extra in [dict(mode=1), dict(mode=2, tsa2=0.015, tsr2=0.08, supth=-30, suprg=25, supfloor=0.1),
              dict(mode=2, tsa2=0.03, tsr2=0.15, supth=-30, suprg=25, supfloor=0.1),
              dict(mode=2, tsa2=0.015, tsr2=0.08, supth=-35, suprg=20, supfloor=0.2),
              dict(mode=2, tsa2=0.008, tsr2=0.05, supth=-25, suprg=30, supfloor=0.0)]:
    p = {**base, **extra}
    tot, det, g = score(p, True)
    print(extra, round(tot, 3), det[('di', 'w0_20', 'sub_20_60')], det[('di', 'w20_100', 'sub_20_60')], det[('low', 'w0_20', 'sub_20_60')], np.round(g, 2), flush=True)
