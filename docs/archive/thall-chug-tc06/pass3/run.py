"""Run from pass3 with former renderer, current renderer and Thall AU host."""
import sys
import subprocess as sp
from pathlib import Path
out=Path(__file__).resolve().parent
sys.path.insert(0,str(out.parent))
import measure, recovery
measure.BASE=recovery.BASE=out
measure.run(*sys.argv[1:])
recovery.main(*sys.argv[1:])
sp.run([sys.executable,out.parent/'low_notes.py',sys.argv[2],out],check=True)
