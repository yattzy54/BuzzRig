// slotan wav slots.csv -> CSV: slot,fund_db,h2_db,f_over_h2_db,e40_120_db,rms_db,f0_found
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
using namespace std;
static const double PI = 3.14159265358979323846;
static bool readWav(const char* p, vector<double>& out, int& sr) {
  ifstream f(p, ios::binary); if (!f) return false;
  vector<uint8_t> b((istreambuf_iterator<char>(f)), {});
  size_t pos = 12; int af = 0, ch = 0, bits = 0, ba = 0; const uint8_t* d = nullptr; size_t dn = 0;
  while (pos + 8 <= b.size()) {
    uint32_t sz; memcpy(&sz, &b[pos+4], 4);
    if (!memcmp(&b[pos], "fmt ", 4)) { uint16_t a, c, bl, bt; memcpy(&a,&b[pos+8],2); memcpy(&c,&b[pos+10],2); uint32_t s; memcpy(&s,&b[pos+12],4); memcpy(&bl,&b[pos+20],2); memcpy(&bt,&b[pos+22],2); af=a; ch=c; sr=s; ba=bl; bits=bt; }
    else if (!memcmp(&b[pos], "data", 4)) { d = &b[pos+8]; dn = min<size_t>(sz, b.size()-pos-8); }
    pos += 8 + sz + (sz & 1);
  }
  size_t n = dn / ba; out.resize(n); int bps = bits/8;
  for (size_t i = 0; i < n; i++) { const uint8_t* q = d + i*ba; double v;
    if (af == 3) { float t; memcpy(&t,q,4); v=t; }
    else if (bits == 16) { int16_t t; memcpy(&t,q,2); v=t/32768.0; }
    else if (bits == 24) { int32_t t = (q[0]|(q[1]<<8)|(q[2]<<16)); if (t & 0x800000) t |= ~0xffffff; v=t/8388608.0; }
    else { int32_t t; memcpy(&t,q,4); v=t/2147483648.0; }
    out[i] = v; }
  (void)bps; return true;
}
int main(int argc, char** argv) {
  vector<double> x; int sr = 0; if (!readWav(argv[1], x, sr)) return 1;
  double w0 = argc > 3 ? atof(argv[3]) : 0.3, w1 = argc > 4 ? atof(argv[4]) : 1.8;
  ifstream sf(argv[2]); string line; getline(sf, line);
  puts("slot,fund_db,h2_db,f_over_h2_db,e40_120_db,rms_db,f0_found");
  while (getline(sf, line)) {
    stringstream ss(line); string slot, s1, s2; getline(ss, slot, ','); getline(ss, s1, ','); getline(ss, s2, ',');
    double st = atof(s1.c_str()), f0 = atof(s2.c_str());
    long i0 = lround((st + w0) * sr), i1 = lround((st + w1) * sr); long n = i1 - i0;
    if (i0 < 0 || i1 > (long)x.size()) { printf("%s,nan,nan,nan,nan,nan,0\n", slot.c_str()); continue; }
    vector<double> w(n), y(n); double ws = 0, rms = 0;
    for (long i = 0; i < n; i++) { w[i] = 0.5 - 0.5*cos(2*PI*(i+0.5)/n); y[i] = x[i0+i]*w[i]; ws += w[i]; rms += x[i0+i]*x[i0+i]; }
    rms = sqrt(rms / n);
    auto amp = [&](double f) { double re=0, im=0, wd = 2*PI*f/sr; for (long i=0;i<n;i++){ re+=y[i]*cos(wd*i); im-=y[i]*sin(wd*i);} return 2*sqrt(re*re+im*im)/ws; };
    double bf = f0, ba = 0;
    for (double f = f0*0.97; f <= f0*1.03; f += f0*0.0015) { double a = amp(f); if (a > ba) { ba = a; bf = f; } }
    double a2 = 0; for (double f = 2*bf*0.99; f <= 2*bf*1.01; f += bf*0.002) a2 = max(a2, amp(f));
    double e = 0; for (double f = 40; f <= 120; f += 0.5) { double a = amp(f); e += a*a/2; }
    auto db = [](double v){ return 20*log10(max(v,1e-12)); };
    printf("%s,%.4f,%.4f,%.4f,%.4f,%.4f,%.3f\n", slot.c_str(), db(ba), db(a2), db(ba)-db(a2), 10*log10(max(e,1e-24)), db(rms), bf);
  }
}
