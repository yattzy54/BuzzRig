#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>
extern "C" void fft_real(const double* input, double* output, int n) {
    std::vector<std::complex<double>> z(n);
    for (int i=0; i<n; ++i) z[i]=input[i];
    for (int i=1,j=0; i<n; ++i) {
        int bit=n>>1;
        while (j&bit) { j^=bit; bit>>=1; }
        j^=bit;
        if(i<j) std::swap(z[i],z[j]);
    }
    for(int m=2; m<=n; m*=2) {
        std::vector<std::complex<double>> roots(m/2);
        for(int k=0;k<m/2;++k) roots[k]=std::polar(1.0,-2.0*std::acos(-1.0)*k/m);
        for(int start=0;start<n;start+=m) for(int k=0;k<m/2;++k) {
            auto a=z[start+k], b=z[start+k+m/2]*roots[k];
            z[start+k]=a+b; z[start+k+m/2]=a-b;
        }
    }
    for(int i=0;i<n;++i) {output[2*i]=z[i].real();output[2*i+1]=z[i].imag();}
}
extern "C" double tone_amplitude(const float* x, int n, double omega) {
    double re=0.,im=0.;
    for(int i=0;i<n;++i) {
        double w=.5-.5*std::cos(2*std::acos(-1.0)*i/(n-1));
        re+=x[i]*w*std::cos(omega*i); im-=x[i]*w*std::sin(omega*i);
    }
    return 4*std::hypot(re,im)/(n-1);
}
