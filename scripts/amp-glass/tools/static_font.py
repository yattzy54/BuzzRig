"""Static Bold cut of the variable JetBrains Mono: JUCE would load the variable file as Regular."""
import sys
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
f = instantiateVariableFont(TTFont(sys.argv[1], recalcTimestamp=False), {'wght': 700}, inplace=True)
n = f['name']
for r in list(n.names):
    if r.nameID in (16, 17, 25): n.removeNames(nameID=r.nameID)
for i, s in ((1, 'JetBrains Mono'), (2, 'Bold'), (3, 'JetBrainsMono-Bold-static'), (4, 'JetBrains Mono Bold'), (6, 'JetBrainsMono-Bold')): n.setName(s, i, 3, 1, 0x409)
f['OS/2'].usWeightClass = 700
f['OS/2'].fsSelection = f['OS/2'].fsSelection & ~0x40 | 0x20
f['head'].macStyle |= 1
f.save(sys.argv[2])
