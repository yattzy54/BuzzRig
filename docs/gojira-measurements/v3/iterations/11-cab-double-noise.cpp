// 11-cab-double: roundoff noise of single filters in float against double, dB re the filter output.
// clang++ -std=c++20 -O3 11-cab-double-noise.cpp -o noise && ./noise di_44100.f32 di_48000.f32 di_96000.f32
// The inputs are raw mono float32 files of the same DI at the three rates (not in Git).
#include <cmath>
#include <cstdio>
#include <vector>
#include <string>
#include <algorithm>
struct C{double b0,b1,b2,a1,a2;}; const double PI=M_PI;
C hpf(double s,double f,double q){double w=2*PI*f/s,c=cos(w),a=sin(w)/2/q,z=1+a;return{(1+c)/2/z,-(1+c)/z,(1+c)/2/z,-2*c/z,(1-a)/z};}
C hpf1(double s,double f){double k=tan(PI*f/s),z=1+k;return{1/z,-1/z,0,(k-1)/z,0};}
C pk(double s,double f,double q,double g){double A=pow(10,g/40),w=2*PI*f/s,c=cos(w),a=sin(w)/2/q,z=1+a/A;return{(1+a*A)/z,-2*c/z,(1-a*A)/z,-2*c/z,(1-a/A)/z};}
C ls(double s,double f,double q,double g){double A=pow(10,g/40),w=2*PI*f/s,c=cos(w),a=sin(w)/2/q,k=2*sqrt(A)*a,z=A+1+(A-1)*c+k;return{A*(A+1-(A-1)*c+k)/z,2*A*(A-1-(A+1)*c)/z,A*(A+1-(A-1)*c-k)/z,-2*(A-1+(A+1)*c)/z,(A+1+(A-1)*c-k)/z};}
template<class T>struct B{T b0,b1,b2,a1,a2,z1=0,z2=0;B(C c):b0(T(c.b0)),b1(T(c.b1)),b2(T(c.b2)),a1(T(c.a1)),a2(T(c.a2)){} T p(T x){T y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;}};
template<class T>struct S{T g,k,a1,a2,a3,i1=0,i2=0;S(double s,double f,double q){g=T(tan(PI*f/s));k=T(1/q);a1=1/(1+g*(g+k));a2=g*a1;a3=g*a2;} T p(T v0){T v3=v0-i2,v1=a1*i1+a2*v3,v2=i2+a2*i1+a3*v3;i1=2*v1-i1;i2=2*v2-i2;return v0-k*v1-v2;}};
template<class F,class D>double run(F f,D d,const std::vector<float>&x){double n=0,s=0;for(float v:x){double y=d.p(v),e=double(f.p(v))-y;n+=e*e;s+=y*y;}return 10*log10(n/s+1e-30);}
int main(int c,char**v){double R[]={44100,48000,96000};std::vector<float>x[3];for(int i=0;i<3;++i){FILE*f=fopen(v[i+1],"rb");fseek(f,0,2);x[i].resize(ftell(f)/4);rewind(f);if(fread(x[i].data(),4,x[i].size(),f)!=x[i].size())return 1;fclose(f);}
 struct E{const char*n;C(*m)(double);};
 #define M(e) [](double s)->C{(void)s;return e;}
 E t[]={{"Cab HPF 20 (control)",M(hpf(s,20,.707))},{"Cab HPF 75 (control)",M(hpf(s,75,.707))},{"Amp preTightHpf NAM 14",M(hpf(s,14,.707))},{"Amp dcBlock 18",M(hpf(s,18,.707))},{"Amp preTightHpf CLN 28",M(hpf(s,28,.707))},{"Amp preTightHpf RST 30",M(hpf(s,30,.707))},{"Amp preTightHpf HOT 78",M(hpf(s,78,.707))},{"Amp stage1Hpf RST 40",M(hpf(s,40,.707))},{"Amp stage1Hpf 95",M(hpf(s,95,.707))},{"Amp stage2Hpf 135",M(hpf(s,135,.707))},{"Amp depthShelf 92 +6",M(ls(s,92,.8,6))},{"Amp depthShelf 92 0",M(ls(s,92,.8,0))},{"Amp bassShelf 115 +6.5",M(ls(s,115,.75,6.5))},{"Amp bassShelf 115 0",M(ls(s,115,.75,0))},{"Amp voicingLow RST pk100 +7.5",M(pk(s,100,.7,7.5))},{"Amp voicingLow HOT ls115",M(ls(s,115,.75,2.5))},{"Amp rstPreHpf 600",M(hpf(s,600,.7))},
 {"Reverb HPF 20",M(hpf(s,20,.7071))},{"Reverb HPF 180 (default)",M(hpf(s,180,.7071))},{"Delay fbHpf 100",M(hpf(s,100,.7071))},{"Delay fbHpf 137 (tone .5)",M(hpf(s,137,.7071))},{"DRT preHpf Legacy 80",M(hpf(s,80,.707))},{"DRT preHpf 1st 10",M(hpf1(s,10))},{"OD wetDcBlock 1st 7",M(hpf1(s,7))},{"OD driveLf 1st 27",M(hpf1(s,27))},{"OD dryHp 1st 52.6",M(hpf1(s,52.55))},{"OD preHpf 1st 239",M(hpf1(s,239.14))},{"OD tone 150 +6",M(pk(s,150,1,6))},{"OD preBell 219 q3",M(pk(s,218.7,2.999,1))},{"OD dryBell 227",M(pk(s,227.4,.7,.83))}};
 for(auto&e:t){printf("%-32s",e.n);for(int i=0;i<3;++i)printf("%8.1f",run(B<float>(e.m(R[i])),B<double>(e.m(R[i])),x[i]));puts("");}
 struct Q{const char*n;double f,q;}u[]={{"SVF Chug tightHpf 2",2,.78},{"SVF Chug tightHpf 20",20,.78},{"SVF Chug adv LowCut 80",80,.707}};
 for(auto&e:u){printf("%-32s",e.n);for(int i=0;i<3;++i)printf("%8.1f",run(S<float>(R[i],e.f,e.q),S<double>(R[i],e.f,e.q),x[i]));puts("");}
 (void)c;}
