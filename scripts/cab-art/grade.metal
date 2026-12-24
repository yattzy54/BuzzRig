#include <metal_stdlib>
using namespace metal;
struct G{ uint w,h; float ka,ke,bloom,exposure; uint pass; float r; };
inline float3 rd(device const float4*b,int2 p,uint w,uint h){ p=clamp(p,int2(0),int2(w-1,h-1)); float4 v=b[p.y*w+p.x]; return v.xyz; }
kernel void dn(constant G&g[[buffer(0)]],device const float4*in[[buffer(1)]],device const float4*aux[[buffer(2)]],device float4*out[[buffer(3)]],uint2 id[[thread_position_in_grid]]){
  int2 p=int2(id); float4 ax=aux[p.y*g.w+p.x]; float3 s=0; float ws=0; const int R=4; 
  for(int y=-R;y<=R;y++)for(int x=-R;x<=R;x++){ int2 q=clamp(p+int2(x,y),int2(0),int2(g.w-1,g.h-1)); float4 aq=aux[q.y*g.w+q.x]; float3 dn=aq.xyz-ax.xyz; float da=(aq.w-ax.w)/(ax.w+.02);
    float pd=0; for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){ float3 a=log(1+8*rd(in,p+int2(i,j),g.w,g.h)),b=log(1+8*rd(in,q+int2(i,j),g.w,g.h)); float3 d=a-b; pd+=dot(d,d);} 
    float wt=exp(-dot(dn,dn)*260-da*da*30-pd/(9*g.r*g.r)-(x*x+y*y)*.045); s+=rd(in,q,g.w,g.h)*wt; ws+=wt; }
  out[p.y*g.w+p.x]=float4(s/ws,1); }
kernel void blur(constant G&g[[buffer(0)]],device const float4*in[[buffer(1)]],device float4*out[[buffer(3)]],uint2 id[[thread_position_in_grid]]){
  int2 p=int2(id); float3 s=0; float ws=0; int R=int(g.r*2.6); int st=1; int2 d=g.pass==0?int2(1,0):int2(0,1);
  for(int i=-R;i<=R;i+=st){ float w=exp(-float(i*i)/(2*g.r*g.r)); int2 q=p+d*i; if(q.x<0||q.y<0||q.x>=int(g.w)||q.y>=int(g.h)) {ws+=w;continue;} s+=in[q.y*g.w+q.x].xyz*w; ws+=w; } out[p.y*g.w+p.x]=float4(s/ws,1); }
inline float3 tm(float3 c){ float m=max(c.x,max(c.y,c.z)); float t=1-exp(-m); float3 r=c/max(m,1e-5)*t; float w=smoothstep(.9,6.,m)*.75; return mix(r,float3(t),w*float3(.9,.95,.6)); }
kernel void comp(constant G&g[[buffer(0)]],device const float4*A[[buffer(1)]],device const float4*E[[buffer(2)]],device const float4*b1[[buffer(4)]],device const float4*b2[[buffer(5)]],device const float4*b3[[buffer(6)]],device uchar4*out[[buffer(3)]],uint2 id[[thread_position_in_grid]]){
  uint i=id.y*g.w+id.x; float3 c=A[i].xyz*g.ka+g.ke*(E[i].xyz+g.bloom*(b1[i].xyz*.10+b2[i].xyz*.10+b3[i].xyz*.12));
  c=tm(c*g.exposure); c=pow(c,1.04); c=select(1.055*pow(c,1/2.4)-.055,12.92*c,c<.0031308);
  float n=fract(52.9829189*fract(dot(float2(id),float2(.06711056,.00583715)))); out[i]=uchar4(uchar3(clamp(c*255+n,0.f,255.f)),255); }
