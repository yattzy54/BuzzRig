#include "probe.h"
#include "../../src/buzzrig/dsp/PreEq.h"

using namespace x1;
using buzzrig::PreEq;

// Illustrative A and I targets. Move in log frequency, letting PreEq
// smooth block-rate updates. Deliberately use maximum Q and gain.
PreEq::Parameters vowel(double t) {
    constexpr double a[] = {800, 1200, 2600};
    constexpr double i[] = {300, 2200, 3100};
    PreEq::Parameters p;
    for (int k=0; k<3; ++k)
        p.band[k] = {float(a[k]*pow(i[k]/a[k],t)), PreEq::kMaxQ, PreEq::kMaxGainDb};
    return p;
}

void sweep(int sr, int t) {
    auto params = vowel(t);
    PreEq eq;
    eq.setParameters(params);
    eq.prepare(sr);
    // Stepped sine, 5 Hz spacing. Allow 100 ms settling at each step.
    Audio buf(sr/5);
    float* channel = buf.data();
    for (auto band : params.band) {
        double peak = 0;
        int best = 0;
        for (int f=int(band.freqHz)-150; f<=band.freqHz+150; f+=5) {
            for (int n=0; n<int(buf.size()); ++n)
                buf[n] = 0.1*sin(tau*f*n/sr);
            eq.reset();
            eq.process(&channel,1,int(buf.size()));
            double energy = 0;
            for (int n=sr/10; n<sr/5; ++n) energy += buf[n]*buf[n];
            double gain = 10*log10(energy*2000/sr);
            if (gain>peak) { peak=gain; best=f; }
        }
        std::printf("%d %d %d Hz %.2f dB\n",sr,t,best,peak);
        check(fabs(best-band.freqHz)<=10 && peak>11.9 && peak<13.5,"Unexpected peak");
    }
}

void stress(int sr) {
    PreEq eq;
    eq.setParameters(vowel(0));
    eq.prepare(sr);
    float peak=0, jump=0, prev=0;
    for (int n=0; n<sr*3; ++n) {
        if (n%(sr/4)==0) eq.setParameters(vowel((n/(sr/4))%2));
        float v=0.1*sin(tau*800*n/sr);
        float* p=&v;
        eq.process(&p,1,1);
        check(std::isfinite(v),"Nonfinite");
        peak=std::max(peak,std::abs(v));
        jump=std::max(jump,std::abs(v-prev));
        prev=v;
    }
    std::printf("%d peak %.4f jump %.4f\n",sr,peak,jump);
    check(peak<0.6 && jump<1.6*0.4*tau*800/sr,"Transient");
}

int main() {
    for (int sr : {44100,48000,96000}) {
        sweep(sr,0);
        sweep(sr,1);
        stress(sr);
    }
    auto x=input();
    Audio y(x.size());
    for (bool moving : {false,true}) {
        auto run = [&](Audio& out) {
            PreEq eq;
            eq.setParameters(vowel(0));
            eq.prepare(48000);
            out=x;
            for (int n=0; n<int(out.size()); n+=256) {
                if (moving) eq.setParameters(vowel(0.5-0.5*cos(tau*n/96000)));
                float* p=out.data()+n;
                eq.process(&p,1,std::min(256,int(out.size())-n));
            }
        };
        run(y);
        save(moving ? "morph.raw" : "fixed.raw",y);
        auto peak=std::max_element(y.begin(),y.end(),[](float a,float b){return fabs(a)<fabs(b);});
        std::printf("moving %d DI peak %.4f at %.4f s\n",moving,fabs(*peak),(peak-y.begin())/48000.);
        measure(x,run);
    }
}
