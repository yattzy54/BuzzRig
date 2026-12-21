#!/usr/bin/env python3
"""06-modern-fit2 · writes the fitted tables of a model JSON (06-modern-fit2-model.json) into the kModern initializer of FuzzVintage.h:
  python3 docs/gojira-measurements/v3/iterations/06-modern-fit2-export.py <model.json> [FuzzVintage.h]   (from the repo root)"""
import json,sys,re
m=json.load(open(sys.argv[1])); p=sys.argv[2] if len(sys.argv)>2 else 'src/buzzrig/dsp/FuzzVintage.h'
s=open(p).read()
def a(v): return '{'+', '.join('%.6g'%x for x in v)+'}'
def t(v): return '{{'+',\n          '.join(a(r) for r in v)+'}}'
i=s.index("        0.03,\n        {-21.1095") if "        0.03,\n        {-21.1095" in s else s.index("        0.03,\n        {")
j=s.index("}}};",s.index("{{{",s.index("true,",i)))+4
fa=', '.join('{%.6g, %.6g, %.6g}'%(g,h,q) for g,h,q in zip(m['fuzz_g'],m['fuzz_hp'],m['fuzz_q']))
new=("        0.03,\n        %s, %s,\n        %s,\n        %s,\n        %s,\n        %s,\n"%(a(m['bass_d']),a(m['bass_fc']),a(m['corr_c']),t(m['corr_f']),t(m['corr_b']),t(m['corr_t']))
     +"        %.6g,\n        %s, %s, true,\n        {{%s}}};"%(m['c'][18],a(m['cb_d']),a(m['cb_fc']),fa))
s=s[:i]+new+s[j:]
open(p,'w').write(s)
