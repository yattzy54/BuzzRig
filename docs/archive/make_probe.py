import math, random, struct, wave
from pathlib import Path
D=Path(__file__).parent
sr=48000
rng=random.Random(571)
with wave.open(str(D/'probe.wav'),'wb') as w:
    w.setparams((2,2,sr,0,'NONE','not compressed'))
    out=bytearray()
    for i in range(sr*10):
        t=i/sr; x=0.0
        if i==sr//2: x=.5
        if 1<=t<4.5:
            j=int((t-1)/.5); u=(t-1)-j*.5
            f=[82,110,220,440,880,1760,3520][j]
            x=.15*math.sin(2*math.pi*f*u)*min(1,u/.01,(.5-u)/.01)
        if 4.5<=t<5.5:
            u=t-4.5; x=sum(.035*math.sin(2*math.pi*f*u) for f in [82.4069,123.4708,164.8138,246.9417,329.6276])*min(1,u/.01,(1-u)/.01)
        if 5.5<=t<6.5:
            u=t-5.5; x=.08*rng.uniform(-1,1)*min(1,u/.01,(1-u)/.01)
        if 6.5<=t<7.5:
            u=t-6.5; x=.12*math.sin(2*math.pi*220*u)*min(1,u/.01,(1-u)/.01)*10**(-3*u)
        v=round(x*32767); out+=struct.pack('<hh',v,v)
    w.writeframes(out)
# Independent spectral and channel-routing signal: 31 equal-amplitude logarithmic tones.
freqs=[20*2**(j/3) for j in range(31)]
with wave.open(str(D/'spectrum.wav'),'wb') as w:
    w.setparams((2,2,sr,0,'NONE','not compressed')); out=bytearray()
    for i in range(sr*20):
        t=i/sr; l=r=0.
        if i==sr//2: l=.5
        if i==3*sr//4: r=.5
        if 1<=t<16.5:
            j=int((t-1)/.5); u=t-1-j*.5
            l=r=.1*math.sin(2*math.pi*freqs[j]*u)*min(1,u/.01,(.5-u)/.01)
        if 16.5<=t<19.5:
            j=int(t-16.5); u=t-16.5-j; l=r=[.01,.1,.7][j]*math.sin(2*math.pi*220*u)*min(1,u/.01,(1-u)/.01)
        out+=struct.pack('<hh',round(l*32767),round(r*32767))
    w.writeframes(out)
# Dynamic stimulus: gated levels, plucked six-string chord, dense transients and glide.
with wave.open(str(D/'dynamic.wav'),'wb') as w:
    w.setparams((2,2,sr,0,'NONE','not compressed')); out=bytearray()
    for i in range(sr*16):
        t=i/sr; x=0.
        if .5<=t<6.5:
            j=int(t-.5); u=t-.5-j
            if u<.6: x=10**([-80,-65,-50,-35,-20,-6][j]/20)*math.sin(2*math.pi*220*u)*min(1,u/.002,(.6-u)/.002)
        if 7<=t<10:
            for k,f in enumerate([82.4069,110,146.8324,196,246.9417,329.6276]):
                u=t-7-k*.012
                if u>=0: x+=sum(.035/h*math.sin(2*math.pi*f*h*u)*math.exp(-u*(2+h*.8)) for h in range(1,9))*min(1,u/.003)
        if 10<=t<12:
            u=(t-10)%0.18; x=.32*math.exp(-u*35)*sum(math.sin(2*math.pi*82.4069*h*u)/h for h in range(1,5))*min(1,u/.001)
        if 12<=t<14:
            u=t-12; x=.14*math.sin(2*math.pi*(110*u+82.5*u*u))*min(1,u/.005,(2-u)/.005)
        out+=struct.pack('<hh',round(max(-1,min(1,x))*32767),round(max(-1,min(1,x))*32767))
    w.writeframes(out)
# Long, isolated impulse to measure delay taps and late reverb energy.
with wave.open(str(D/'tail.wav'),'wb') as w:
    w.setparams((2,2,sr,0,'NONE','not compressed'))
    out=bytearray(sr*18*4)
    struct.pack_into('<hh',out,sr//2*4,16384,16384)
    w.writeframes(out)
