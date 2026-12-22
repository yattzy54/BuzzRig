#include "probe.h"
#include "../../src/dsp/SplicePitchEngine.h"
#include <array>

using namespace x1;

// Windowed Hilbert FIR. The real path has the same delay as the quadrature path.
// Experimental, for band-limited inputs away from DC and Nyquist only.
class Shift {
public:
    static constexpr int delay = 512;
    Shift(double rate, double hz) : step(tau * hz / rate) {
        for (int k = 1; k < delay; k += 2) {
            double a = std::numbers::pi * k / delay;
            taps[k/2] = 4 / (tau * k) * (0.42 + 0.5 * cos(a) + 0.08 * cos(2*a));
        }
    }

    float tick(float x) {
        ring[pos] = x;
        int mid = pos - delay;
        double q = 0;
        for (int k = 1; k < delay; k += 2)
            q += taps[k/2] * (ring[(mid-k)&mask] - ring[(mid+k)&mask]);
        float y = ring[mid&mask] * cos(phase) - q * sin(phase);
        pos = (pos+1)&mask;
        phase = std::remainder(phase + step, tau);
        return y;
    }
private:
    static constexpr int mask = 2047;
    std::array<float, mask+1> ring{};
    std::array<double, delay/2> taps{};
    int pos = 0;
    double phase = 0, step;
};

// Integer-Hz DFT over the second second.
double magnitude(const Audio& y, int rate, int hz) {
    double c = 0, s = 0;
    for (int i = 0; i < rate; ++i) {
        double a = tau * hz * i / rate;
        c += y[rate+i] * cos(a);
        s += y[rate+i] * sin(a);
    }
    return hypot(c,s) * 2 / rate;
}

int main() {
    for (int sr : {44100,48000,96000}) {
        Shift impulse(sr, 0);
        for (int i = 0; i < 2048; ++i)
            check(impulse.tick(i == 0) == float(i == Shift::delay), "Impulse mismatch");
        for (int delta : {-55,55}) {
            Shift fx(sr, delta);
            Audio y(2*sr);
            for (int i = 0; i < 2*sr; ++i)
                y[i] = fx.tick(0.25 * (sin(tau*440*i/sr) + sin(tau*880*i/sr)));
            for (int f : {440,880}) {
                int best = 0;
                double peak = 0;
                for (int h = f+delta-3; h <= f+delta+3; ++h) {
                    double m = magnitude(y,sr,h);
                    if (m > peak) { peak = m; best = h; }
                }
                double db = 20 * log10(magnitude(y,sr,f-delta) / peak);
                std::printf("%d %d -> %d mirror %.1f dBc\n", sr,f,best,db);
                check(best == f+delta && fabs(peak-0.25)<0.001 && db < -65, "Shift failed");
            }
        }
        Shift bass(sr, 55);
        Audio y(2*sr);
        for (int i=0; i<2*sr; ++i) y[i] = bass.tick(sin(tau*82*i/sr));
        std::printf("82 Hz mirror %.1f dBc\n",20*log10(magnitude(y,sr,27)/magnitude(y,sr,137)));
    }
    auto x = input();
    Audio y(x.size());
    polypitch::SplicePitchEngine pitch;
    pitch.prepare(48000,1);
    pitch.setSemitones(12*log2(495./440));
    pitch.setMix(1);
    for (int i=0; i<int(x.size()); i+=256) {
        const float* in = x.data()+i;
        float* out = y.data()+i;
        pitch.process(&in,&out,1,std::min(256,int(x.size())-i));
    }
    std::printf("Live latency %d\n",pitch.getLatencySamples());
    save("live.raw",y);
    Shift fx(48000,55);
    auto run = [&](Audio& out) {
        std::transform(x.begin(),x.end(),out.begin(),[&](float v){ return fx.tick(v); });
    };
    run(y);
    save("shift.raw",y);
    measure(x,run);
}
