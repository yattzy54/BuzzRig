"""Compare current built Pitch CLI with reference on identical synthetic tones."""
from analyze import *
import tempfile

def main():
    cli=D.parents[1]/'build'/'pitch_cli'
    with tempfile.TemporaryDirectory() as temp,(D/'pitch-comparison.csv').open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['mode','semitones','input_hz','expected_hz','reference_peak_hz','candidate_peak_hz','reference_cents_error','candidate_cents_error','reference_residual_db','candidate_residual_db','reference_rms_dbfs','candidate_rms_dbfs','candidate_minus_reference_db'])
        for sem in [-12,-7,-5,-3,-2,2,5,7,12]:
            ref=D/'raw'/f'transpose_{sem:+03d}.wav'; ref=ref if ref.exists() else ref.with_suffix('.flac'); l,_=decode(ref)
            for mode in ('tight','balanced','ultra'):
                out=Path(temp)/'candidate.wav'
                subprocess.run([str(cli),str(D/'probe.wav'),str(out),str(sem),mode,'65','100','0'],check=True,capture_output=True)
                x,_=decode(out)
                for j,hz in enumerate([82,110,220,440,880,1760,3520]):
                    start=1+j*.5+.1; expected=hz*2**(sem/12)
                    rf,_,rr=peak_metrics(l,start); cf,_,cr=peak_metrics(x,start)
                    a=db(rms(segment(l,start,start+.3))); b=db(rms(segment(x,start,start+.3)))
                    w.writerow(map(fmt,[mode,sem,hz,expected,rf,cf,1200*math.log2(rf/expected),1200*math.log2(cf/expected),rr,cr,a,b,b-a]))
if __name__=='__main__': main()
