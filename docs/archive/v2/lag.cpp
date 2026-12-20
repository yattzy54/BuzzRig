#include <Accelerate/Accelerate.h>
#include <algorithm>
#include <cmath>
#include <vector>
extern "C" int lag_series(const float* x, const float* y, int frames, float* delay, float* confidence) {
    constexpr int decimation=4, window=600, lag=600, step=60;
    int n=frames/decimation;
    std::vector<float> a(n),b(n);
    for(int i=0;i<n;++i) {
        for(int j=0;j<decimation;++j) { a[i]+=x[i*decimation+j]/decimation; b[i]+=y[i*decimation+j]/decimation; }
    }
    std::vector<float> correlation(2*lag+1);
    std::vector<double> energy(n+1,0);
    for(int i=0;i<n;++i) energy[i+1]=energy[i]+double(b[i])*b[i];
    int count=0;
    for(int i=12000+lag;i+window+lag<n-24000;i+=step){
        float inputEnergy=0;
        vDSP_svesq(a.data()+i,1,&inputEnergy,window);
        vDSP_conv(b.data()+i-lag,1,a.data()+i,1,correlation.data(),1,correlation.size(),window);
        float best=0;int bestIndex=lag;
        for(int k=0;k<int(correlation.size());++k){
            double e=energy[i-lag+k+window]-energy[i-lag+k];
            if(e<=0||inputEnergy<=0)continue;
            float c=correlation[k]/std::sqrt(e*inputEnergy);
            if(std::abs(c)>std::abs(best)){best=c;bestIndex=k;}
        }
        delay[count]=float(bestIndex-lag)/12;confidence[count]=best;++count;
    }
    return count;
}
