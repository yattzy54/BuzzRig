#include <metal_stdlib>
using namespace metal;
// AMP, KNOBS and the positions KX0 KS KY LAMPX JACKX BADGE BADGEH come from render.swift, which reads them from geometry.json.
struct U { uint frame, w, h, nl; float y0; float px; float pad0, pad1; };
struct Light { float4 a; float4 b; float4 c; }; // a.xyz,radius | b.xyz,cdf | rgb radiance, pdf per length
typedef float3 V3; typedef float2 V2;

inline float hash1(float2 p){ p=fract(p*float2(123.34,456.21)); p+=dot(p,p+45.32); return fract(p.x*p.y); }
inline float2 hash2(float2 p){ return float2(hash1(p),hash1(p+17.31)); }
inline float vnoise(float2 p){ float2 i=floor(p),f=fract(p); f=f*f*(3-2*f);
  return mix(mix(hash1(i),hash1(i+float2(1,0)),f.x),mix(hash1(i+float2(0,1)),hash1(i+1),f.x),f.y); }
inline float fbm(float2 p){ return .5*vnoise(p)+.25*vnoise(p*2.03+3.1)+.125*vnoise(p*4.1+7.7)+.0625*vnoise(p*8.2+1.7); }
inline float voro(float2 p){ float2 i=floor(p),f=fract(p); float a=9,b=9; for(int y=-1;y<2;y++)for(int x=-1;x<2;x++){ float2 g(x,y); float2 r=g+hash2(i+g)*.85-f; float d=dot(r,r); if(d<a){b=a;a=d;}else if(d<b)b=d;} return sqrt(b)-sqrt(a); }

inline float box2(V2 p,V2 b){ V2 d=abs(p)-b; return length(max(d,0.))+min(max(d.x,d.y),0.); }
inline float cham2(V2 p,V2 b,float c){ p=abs(p)-b; float d=max(p.x,p.y); return max(d,(p.x+p.y+c)*.70711); }
inline float rbox(V3 p,V3 b,float r){ V3 d=abs(p)-b+r; return length(max(d,0.))+min(max(d.x,max(d.y,d.z)),0.)-r; }
inline float ext(float d2,float z,float h,float r){ V2 w=V2(d2+r,abs(z)-h+r); return min(max(w.x,w.y),0.)+length(max(w,0.))-r; }
inline float smax(float a,float b,float k){ float h=max(k-abs(a-b),0.); return max(a,b)+h*h/(4*k); }
inline float smin(float a,float b,float k){ float h=max(k-abs(a-b),0.); return min(a,b)-h*h/(4*k); }
inline float cylZ(V3 p,float r,float h,float rd){ return ext(length(p.xy)-r,p.z,h,rd); }
inline float cylY(V3 p,float r,float h,float rd){ return ext(length(p.xz)-r,p.y,h,rd); }
inline float hexd(V2 p,float r){ const V3 k(-.8660254,.5,.57735); p=abs(p); p-=2.*min(dot(k.xy,p),0.)*k.xy; p-=V2(clamp(p.x,-k.z*r,k.z*r),r); return length(p)*sign(p.y); }
inline V2 hexcell(V2 p,float s){ V2 r=V2(1,1.7320508)*s; V2 a=p-r*floor(p/r+.5); V2 q=p-r*.5; V2 b=q-r*floor(q/r+.5); return dot(a,a)<dot(b,b)?a:b; }

enum { M_SHELL=1,M_PANEL,M_CHASSIS,M_KNOB,M_CAP,M_CHROME,M_RUBBER,M_EMIT,M_BASE,M_PLATE,M_TRAFO,M_CAB,M_CABGR,M_WALL,M_GRILLE,M_BLADE,M_BACKL,M_TRIM,M_JEWEL,M_FIL,M_BLACK,M_TRAFOC,M_SEAM,M_MICA,M_PANEL2,M_WIRE,M_COPPER };
struct H { float d; int m; };
inline void u(thread H&h,float d,int m){ if(d<h.d){h.d=d;h.m=m;} }

constant int TN = AMP==0?2:AMP==1?4:AMP==2?6:7;
constant float4 TB[7] = {
#if AMP==0
 float4(-1.15,-1.45,1.05,2),float4(1.15,-1.45,1.05,2),float4(9),float4(9),float4(9),float4(9),float4(9)
#elif AMP==1
 float4(-2.85,-1.4,.98,3),float4(-1.88,-1.4,.98,3),float4(-.91,-1.4,.98,3),float4(.06,-1.4,.98,3),float4(9),float4(9),float4(9)
#elif AMP==2
 float4(-2.95,-1.4,.50,0),float4(-2.10,-1.4,.57,0),float4(-1.15,-1.4,.65,0),float4(-.10,-1.4,.735,0),float4(1.08,-1.4,.825,0),float4(2.40,-1.4,.92,0),float4(9)
#else
 float4(-2.40,-2.0,.93,1),float4(-.80,-2.0,.93,1),float4(.80,-2.0,.93,1),float4(2.40,-2.0,.93,1),float4(-1.60,-1.0,.70,1),float4(0,-1.0,.70,1),float4(1.60,-1.0,.70,1)
#endif
};
// plate centre, plate half height, plate width factor, reach of the envelope
inline float4 kp(float k){ return k<.5?float4(.63,.29,1.05,.33):k<1.5?float4(.57,.22,1.42,.44):k<2.5?float4(.680,.200,1.95,.44):float4(.58,.29,1.75,.44); }
inline float tubeGlass(V3 p,float k){ float y=p.y, l=length(p.xz);
  if(k>1.5&&k<2.5){ float R=mix(.262,.385,smoothstep(.33,.64,y)); const float yc=.74; float d=y>yc?(pow(pow(l/.385,2.5)+pow((y-yc)/.350,2.5),.4)-1.)*.30:(l-R)*.80; return max(min(d,length(V3(p.x,(y-1.075)*1.2,p.z))-.07),.33-y); }
  float R=.27,top=1.13; if(k>2.5){ R=.375+.012*sin(clamp((y-.14)/.9,0.,1.)*3.14159); top=1.02; }
  if(k>.5&&k<1.5){ float yy=clamp(y,.14,1.2); R=mix(.205,.350,smoothstep(.16,.50,yy)); R=mix(R,.200,smoothstep(.70,.93,yy)); top=1.13; }
  float d=l-R; if(y>top){ float q=k>2.5?1.55:1.15; d=(length(V3(p.x,(y-top)*q,p.z))-R)*(1./q); }
  return max(d*.74,.13-y); }

inline float seg3(V3 p,V3 a,V3 b){ V3 q=p-a,d=b-a; return length(q-d*clamp(dot(q,d)/dot(d,d),0.,1.)); }

H map(V3 p){
  H h; h.d=1e5; h.m=0;
  // stage wall and cabinet
  u(h,p.z+7.0,M_WALL);
  { float d=rbox(p-V3(0,-4.94,-1.0),V3(5.55,3.0,2.0),.05);
    float fr=box2(p.xy-V2(0,-3.9),V2(5.34,1.42)); d=smax(d,-max(fr,.90-p.z),.02);
    u(h,d,M_CAB); u(h,max(max(fr,p.z-.93),.6-p.z),M_CABGR); }
  float bb=rbox(p-V3(0,-.1,-1.3),V3(5.3,1.95,2.0),.1); if(bb>.25){ u(h,bb,h.m); if(h.d==bb) h.m=0; return h; }
  // feet
  { V3 q=p; q.x=abs(q.x)-4.2; q.z=abs(q.z+1.5)-1.0; u(h,cylY(q-V3(0,-1.86,0),.26,.08,.02),M_RUBBER); }
  int ki=clamp(int(round((p.x-KX0)/KS)),0,7); V3 k=p-V3(KX0+KS*ki,KY,0);
  V3 jp=p-V3(JACKX,KY,0); V3 lp=p-V3(LAMPX,KY,0);
  float zp=-.06;
  { float o=ext(cham2(p.xy-V2(0,-.11),V2(5.08,1.67),.30),p.z+1.5,1.5,.035);
    float in=ext(cham2(p.xy-V2(0,-.11),V2(4.90,1.49),.24),p.z+1.3,1.5,.01);
    float d=smax(o,-in,.02);
    // grooves on the side cheeks and top vents
    d=max(d,-ext(box2(V2(p.x,p.z+1.5),V2(4.2,1.0)),p.y-1.6,.03,.0)+.0*p.x);
    float vx=p.x-.22*clamp(round(p.x/.22),-18.,18.); d=max(d,-rbox(V3(vx,p.y-1.56,p.z+1.5),V3(.05,.2,.9),.05));
    u(h,d,M_SHELL); }
  u(h,ext(box2(p.xy-V2(0,-.96),V2(4.92,.62)),p.z+1.6,1.27,.02),M_PANEL);
  u(h,rbox(p-V3(0,-.36,-1.6),V3(4.92,.045,1.24),.012),M_CHASSIS);
  // back wall ribs
  { float lim=max(abs(p.x)-4.95,max(abs(p.y+.11)-1.52,-p.z-2.95)); float w=p.z+2.78;
  #if AMP==0
    float gy=p.y-.30*round(p.y/.30); w=smax(w,-(length(V2(gy,(p.z+2.78)*1.0))-.030),.02);
  #elif AMP==1
    float rx=p.x-.26*round(p.x/.26); w=min(w,rbox(V3(rx,0,p.z+2.74),V3(.075,1,.12),.03));
  #elif AMP==2
    float q=(p.x*.86-p.y*.5); q-=.24*round(q/.24); w=min(w,rbox(V3(q,0,p.z+2.75),V3(.045,1,.09),.02));
  #else
    float hx=hexd(hexcell(p.xy-V2(.0,.42),.34).yx,.170-.016); w=min(w,ext(-hx,p.z+2.78,.06,.014));
  #endif
    u(h,max(w*.9,lim),M_BLACK); }
  for(int i=0;i<TN;i++){ float4 t=TB[i]; float4 K=kp(t.w); V3 q=(p-V3(t.x,-.315,t.y))/t.z; float b=max(length(q.xz)-K.w,abs(q.y-.75)-.95); if(b*t.z>h.d||b>.15){ if(b*t.z<h.d){h.d=max(b*t.z,.02);h.m=0;} continue; }
    float s=t.z; V3 pq=q-V3(0,K.x,0); float pw=K.z, H=K.y;
    if(t.w>1.5&&t.w<2.5){ // CLEAN: power triode with a top cap. Pins, tall base with a metal collar, box plate, two filament strands
      u(h,s*cylY(q-V3(0,.012,0),.32,.022,.01),M_TRIM);
      u(h,s*cylY(V3(abs(q.x)-.125,q.y-.075,abs(q.z)-.105),.026,.06,.01),M_CHROME);
      u(h,s*cylY(q-V3(0,.225,0),.268,.105,.018),M_BASE); u(h,s*cylY(q-V3(0,.330,0),.280,.024,.008),M_CHROME); u(h,s*cylY(q-V3(0,.150,0),.277,.013,.006),M_CHROME);
      u(h,s*cylY(q-V3(0,1.150,0),.078,.045,.018),M_CHROME); u(h,s*cylY(q-V3(0,1.095,0),.092,.012,.005),M_CHROME); // anode cap
      float box=box2(pq.xz,V2(.195,.085))-.03; float rib=.008*smoothstep(.024,.006,abs(abs(pq.y)-H*.90)); float shell=max(abs(box-rib)-.008,abs(pq.y)-H);
      shell=max(shell,-max(box2(V2(abs(pq.x)-.088,pq.y),V2(.012,H*.68))-.022,-pq.z));
      float flange=rbox(V3(abs(pq.x)-.255,pq.y,pq.z),V3(.032,H,.008),.004); u(h,s*min(shell,flange)*.9,M_PLATE);
      V3 a=V3(abs(pq.x)-.088,pq.y,pq.z); u(h,s*(length(V3(a.x,a.y-clamp(a.y,-H-.06,H+.045),a.z))-.0105),M_WIRE);
      float mic=min(cylY(pq-V3(0,H+.065,0),.262,.006,.003),cylY(pq+V3(0,H+.045,0),.262,.006,.003)); u(h,s*mic,M_MICA);
      u(h,s*cylY(q-V3(0,1.01,0),.012,.09,.004),M_CHROME);
      u(h,s*cylY(V3(abs(pq.x)-.222,pq.y-.01,pq.z),.009,H+.07,.004),M_CHROME); u(h,s*cylY(V3(abs(q.x)-.07,q.y-.40,q.z),.007,.085,.003),M_CHROME);
    } else {
    float br=t.w>2.5?.36:t.w<.5?.255:.215;
    u(h,s*cylY(q-V3(0,.075,0),br,.075,.02),t.w>2.5?M_CHROME:M_BASE);
    u(h,s*cylY(q-V3(0,.005,0),br+.07,.018,.01),M_TRIM);
    float my=t.w<.5?.082:.045, mr=(t.w>.5)&&(t.w<1.5)?.17:.155*pw+.05;
    float mica=min(cylY(V3(pq.x,pq.y-H-my,pq.z),mr,.006,.003),cylY(V3(pq.x,pq.y+H+my,pq.z),mr,.006,.003)); u(h,s*(t.w<.5?mica:max(mica,-(length(q.xz)-.06))),M_MICA);
    { V3 lq=V3(abs(q.x)-.07,q.y-.21,abs(q.z)-.03); u(h,s*cylY(lq,.007,max(K.x-H-.21,.02),.003),M_CHROME); }
    if(t.w<.5){ // SOLO: twin triode. Two closed ribbed plates, the cathodes glow above and below them and in the gap
      V3 c=V3(abs(pq.x)-.098,pq.y,pq.z); float o=box2(c.xz,V2(.040,.046))-.028; float rib=.007*smoothstep(.010,.003,abs(abs(c.x)-.018)); u(h,s*max(o-rib,abs(pq.y)-H)*.8,M_PLATE);
      u(h,s*cylY(c,.021,H+.074,.008),M_FIL); u(h,s*cylY(V3(pq.x,pq.y,abs(pq.z)-.055),.007,H+.10,.003),M_CHROME);
    } else if(t.w<1.5){ // BUZZ: oval plate with side fins and one slot, a round cathode sleeve behind it
      float o=box2(pq.xz,V2(.125*pw,.070*pw))-.035; float rb=abs(abs(pq.x)-.085*pw-.012); float shell=max(abs(o-.006*smoothstep(.016,.004,rb))-.008,abs(pq.y)-H);
      shell=max(shell,-max(box2(pq.xy,V2(.020,H*.74))-.020,-pq.z)); float wing=rbox(V3(abs(pq.x)-(.125*pw+.062),pq.y,pq.z),V3(.030,H,.007),.004); u(h,s*min(shell,wing)*.9,M_PLATE);
      V3 rq=V3(abs(pq.x)-.105*pw,pq.y,pq.z); u(h,s*cylY(rq,.009,H+.10,.004),M_CHROME); u(h,s*cylY(pq,.036,H+.050,.018),M_FIL);
    } else { // RHYTHM: beam tetrode. Wide framed window, a flat cathode behind two grid rods, cooling fins on top
      float o=box2(pq.xz,V2(.205,.110))-.035; float shell=max(abs(o)-.009,abs(pq.y)-H);
      float win=box2(pq.xy,V2(.088,H*.66))-.020; shell=max(shell,-max(win,-pq.z)); float rim=max(abs(win-.012)-.010,abs(pq.z-.150)-.008);
      float wing=rbox(V3(abs(pq.x)-.272,pq.y,pq.z),V3(.030,H,.007),.004); u(h,s*min(min(shell,wing),rim)*.9,M_PLATE);
      u(h,s*max(box2(pq.xz,V2(.058,.004))-.016,abs(pq.y)-H-.040),M_FIL);
      u(h,s*cylY(V3(abs(pq.x)-.040,pq.y,pq.z-.062),.0085,H+.11,.003),M_CHROME); u(h,s*cylY(V3(abs(pq.x)-.180,pq.y,pq.z),.010,H+.10,.004),M_CHROME);
      u(h,s*rbox(V3(abs(pq.x)-.105,pq.y-H-.115,pq.z),V3(.060,.030,.006),.003),M_COPPER);
    } }
    // getter ring under the dome
    if(t.w!=1.) u(h,s*(length(V2(length(V2(q.x,q.z))-.075,pq.y-K.y-.17))-.008),M_CHROME);
  }
 #if AMP==0
  { V3 q=p; q.x=abs(q.x)-2.85; q-=V3(0,-.04,-1.55); u(h,cylY(q,.30,.27,.045),M_TRAFOC); u(h,cylY(q-V3(0,-.26,0),.34,.02,.01),M_CHROME); }
 #elif AMP==1
  { V3 q=p-V3(2.05,.20,-1.5); float lam=rbox(q,V3(.86,.42,.40),.02); u(h,lam,M_TRAFO); u(h,rbox(q,V3(.44,.50,.62),.09),M_TRAFOC); V3 e=V3(abs(q.x)-.76,abs(q.y)-.32,q.z-.41); u(h,cylZ(e,.055,.03,.01),M_CHROME); }
 #endif
  { V2 c=abs(p.xy-V2(0,-.11))-V2(4.62,1.24); float sc=cylZ(V3(c,p.z-.0),.075,.05,.015); sc=max(sc,-ext(hexd(c,.03),p.z-.05,.03,0)); u(h,sc,M_CHROME); }
  { V2 c=p.xy-BADGE; u(h,ext(cham2(c,BADGEH,.05),p.z+.005,.045,.012),M_PANEL2);
    V2 e=V2(abs(c.x)-.485,c.y); u(h,length(V3(e,(p.z-.035)*1.6))-.022,M_CHROME); }
#if KNOBS
  { float ang=atan2(k.y,k.x); float r=length(k.xy); float kn=.006*smoothstep(.0,1.,abs(sin(ang*18.)));
    u(h,ext(r-.275+kn,k.z-zp-.20,.17,.028),M_KNOB); u(h,ext(r-.205,k.z-zp-.36,.022,.012),M_CAP);
    u(h,ext(r-.325,k.z-zp-.03,.02,.008),M_TRIM); }
#endif

  // input jack: nut, washer, barrel, hole
  { float zz=jp.z-zp; float r=length(jp.xy); float n=ext(hexd(jp.xy,.135),zz-.05,.05,.015); float ring=ext(r-.175,zz-.01,.012,.006); float bar=ext(r-.095,zz-.08,.08,.012);
    float d=min(min(n,ring),bar); d=max(d,-(max(r-.062,-.4-zz))); u(h,d,M_CHROME); u(h,max(r-.063,abs(zz+.05)-.02),M_BLACK); }
  // pilot lamp
#if KNOBS
  { float zz=lp.z-zp; float r=length(lp.xy); u(h,max(ext(r-.17,zz-.04,.05,.02),-(r-.115)),M_CHROME); u(h,max(length(V3(lp.xy,zz+.02))-.135,-zz),M_JEWEL); }
#endif
  return h;
}

inline float glassMap(V3 p){
  float d=1e5; if(p.y<-.4) return max(.03,-.36-p.y); for(int i=0;i<TN;i++){ float4 t=TB[i]; V3 q=(p-V3(t.x,-.315,t.y))/t.z; float b=length(q.xz)-kp(t.w).w-.02; float g=b>.12? b : abs(tubeGlass(q,t.w)); d=min(d,g*t.z);} return d;
}
V3 nrm(V3 p){ const float e=.0016; const V2 k(1,-1);
  return normalize(k.xyy*map(p+k.xyy*e).d+k.yyx*map(p+k.yyx*e).d+k.yxy*map(p+k.yxy*e).d+k.xxx*map(p+k.xxx*e).d+1e-9); }
V3 nrmG(V3 p){
  int k=0; float bd=1e5; for(int i=0;i<TN;i++){ float4 t=TB[i]; V3 q=(p-V3(t.x,-.315,t.y))/t.z; float b=length(q.xz)-kp(t.w).w; float g=b>.1?b:abs(tubeGlass(q,t.w)); if(g*t.z<bd){bd=g*t.z;k=i;} }
  float4 t=TB[k]; V3 q=(p-V3(t.x,-.315,t.y))/t.z; const float e=.004; // signed field: the shell's abs() would corrupt the gradient
  return normalize(V3(tubeGlass(q+V3(e,0,0),t.w)-tubeGlass(q-V3(e,0,0),t.w),tubeGlass(q+V3(0,e,0),t.w)-tubeGlass(q-V3(0,e,0),t.w),tubeGlass(q+V3(0,0,e),t.w)-tubeGlass(q-V3(0,0,e),t.w)));
}

struct Rng{ uint s; float f(){ s=s*747796405u+2891336453u; uint w=((s>>((s>>28u)+4u))^s)*277803737u; return float((w>>22u)^w)*(1./4294967296.);} };
inline void basis(V3 n,thread V3&t,thread V3&b){ float s=n.z>=0?1:-1; float a=-1/(s+n.z); float c=n.x*n.y*a; t=V3(1+s*n.x*n.x*a,s*c,-s*n.x); b=V3(c,s+n.y*n.y*a,-n.y); }

// studio: overhead soft box, two cool side strips, weak frontal gradient
V3 env(V3 o,V3 d){
  V3 c=V3(.010,.011,.014);
  c+=V3(.10,.108,.125)*smoothstep(-.1,1.,d.z)*smoothstep(-.5,.7,d.y);
  if(d.y>.02){ float t=(13.-o.y)/d.y; V3 q=o+d*t; float bx=max(abs(q.x)-10.,abs(q.z-6.)-4.5); c+=V3(1.0,1.03,1.10)*3.6*smoothstep(.8,-.8,bx); }
  for(int s=-1;s<2;s+=2){ if(d.x*s>.02){ float t=(15.*s-o.x)/d.x; V3 q=o+d*t; float bx=max(abs(q.y-3.)-5.,abs(q.z-3.)-1.6); c+=(s<0?V3(.75,.95,1.15):V3(.95,.85,1.2))*2.2*smoothstep(.6,-.6,bx);} }
  if(d.z>.05){ float t=(24.-o.z)/d.z; V3 q=o+d*t; float bx=max(abs(q.x)-15.,abs(q.y-11.)-4.5); c+=V3(.92,.96,1.05)*2.3*smoothstep(2.5,-2.5,bx);
    { float k=.26; float s1=q.x+q.y*.9; float bands=smoothstep(-13.,-6.,s1)*smoothstep(-1.5,-5.5,s1)+.55*smoothstep(2.,4.,s1)*smoothstep(8.5,6.,s1);
      c+=V3(.90,.96,1.06)*k*bands*smoothstep(-10.,-3.2,q.y)*smoothstep(4.,1.,q.y); } }
  return c;
}
struct Mat{ V3 alb; float rough; V3 f0; V3 em; bool fil; };
inline V3 bump(V3 n,V2 g,float k){ V3 t,b; basis(n,t,b); return normalize(n+(t*g.x+b*g.y)*k); }
template<typename F> inline V2 grad(F f,V2 p,float e){ float a=f(p); return V2(f(p+V2(e,0))-a,f(p+V2(0,e))-a)/e; }

constant V3 CH = AMP==0?V3(.02,.80,1.0):AMP==1?V3(.012,.20,1.0):AMP==2?V3(.40,.025,1.0):V3(.02,.80,1.0);
constant V3 CH2 = V3(.42,.02,1.0);
inline V3 neon(V3 p){
#if AMP==3
  float t=smoothstep(-1.6,3.6,p.x); return mix(CH,CH2,t);
#else
  return CH;
#endif
}

Mat mat(int m,V3 p,thread V3&n){
  Mat r; r.alb=V3(.05); r.rough=.5; r.f0=V3(.04); r.em=V3(0); r.fil=false;
  V2 uv= abs(n.y)>.7? p.xz : abs(n.x)>.7? p.zy : p.xy;
  float gr=hash1(floor(uv*260.));
  switch(m){
  case M_SHELL:
    r.alb=V3(.030,.032,.037); r.rough=.42+.1*gr; n=bump(n,V2(vnoise(uv*70.)-.5,vnoise(uv*70.+9.)-.5),.16);
    break;
  case M_PANEL:
    r.alb=V3(.010,.011,.014); r.rough=.30; 
    break;
  case M_PANEL2: r.alb=V3(0); r.f0=V3(.19,.20,.225); r.rough=.33; n=normalize(n+V3(0,(vnoise(V2(p.x*2.,p.y*420.))-.5)*.2,0)); break;
  case M_CHASSIS: r.alb=V3(0); r.f0=V3(.42,.44,.48); r.rough=.28; n=normalize(n+V3((vnoise(V2(p.x*200.,p.z*3.))-.5)*.12,0,0)); break;
  case M_KNOB:
    r.alb=V3(.012,.013,.016); r.f0=V3(.05); r.rough=.20;
    break;
  case M_CAP: { V2 c=V2(p.x-KX0-KS*clamp(round((p.x-KX0)/KS),0.,7.),p.y-KY); float rr=length(c); r.alb=V3(0); r.f0=V3(.13,.135,.15); r.rough=.30; V2 d=c/max(rr,1e-3); n=normalize(n+V3(d*(vnoise(V2(rr*420.,1.))-.5)*.05,0)); } break;
  case M_CHROME: r.alb=V3(0); r.f0=V3(.55,.57,.60); r.rough=.17; break;
  case M_TRIM: r.alb=V3(0); r.f0=V3(.20,.21,.23); r.rough=.22; break;
  case M_RUBBER: r.alb=V3(.018); r.rough=.6; break;
  case M_BLACK: r.alb=V3(.030,.032,.036)*(AMP==0?.30:1.); r.f0=V3(AMP==0?.025:.05); r.rough=.42; break;
  case M_BASE: r.alb=V3(.02,.018,.017); r.f0=V3(.05); r.rough=.22; break;
  case M_PLATE: r.alb=V3(.065,.066,.070); r.f0=V3(.25,.255,.265); r.rough=.40; break;
  case M_WIRE: { float f=pow(max(n.z,0.),2.); r.em=V3(1.15,.24,.030)*(.35+.65*f)+V3(1.6,.75,.20)*f*f; } r.fil=true; r.alb=V3(.02); r.f0=V3(.10); break;
  case M_COPPER: r.alb=V3(0); r.f0=V3(.42,.235,.15); r.rough=.36; break;
  case M_MICA: r.alb=V3(.30,.31,.33); r.rough=.35; break;
  case M_TRAFO: { r.alb=V3(0); r.f0=V3(.26,.28,.32); r.rough=.34; float l=vnoise(V2(1.,(AMP==1?p.y:p.x)*95.)); r.f0*=.55+.9*l; } break;
  case M_TRAFOC: { V3 t[4]={V3(.40,.43,.48),V3(.02,.022,.028),V3(.02),V3(.02)}; if(AMP==0){r.alb=V3(0);r.f0=t[0]*.8;r.rough=.24;} else {r.alb=t[AMP];r.rough=.32;} } break;
  case M_CAB:
    r.alb=V3(.018,.019,.022); r.f0=V3(.05); r.rough=.20+.05*gr;
    break;
  case M_CABGR: { V2 c=hexcell(p.xy,.085); float e=hexd(c.yx,.0425*.8); r.alb=V3(e<0.?.004:.045); r.rough=.5; if(e<0.) r.f0=V3(0); n=V3(0,0,1);} break;
  case M_WALL: r.alb=V3(.022,.024,.029); r.rough=1; r.f0=V3(0); break;

  case M_JEWEL: { float f=pow(max(n.z,0.),2.); r.em=neon(p)*(2.2+5.*f)+f*1.2; r.alb=V3(.05); r.f0=V3(.05); r.rough=.08; } break;
  case M_FIL: { float q=1.,x=0.,kd=1.; for(int i=0;i<TN;i++){ float4 t=TB[i]; V3 l=(p-V3(t.x,-.315,t.y))/t.z; if(length(l.xz)<.16){ q=(l.y-kp(t.w).x)/(kp(t.w).y+.055); x=l.x; kd=t.w; } }
    float hot=pow(max(1.-q*q,0.),.7), f=max(n.z,0.);
    if(kd>2.5){ float e=1.-smoothstep(.035,.076,abs(x)); r.em=(V3(.20,.022,.002)+V3(.80,.205,.028)*pow(hot,2.4)*e)*(.3+.7*f); }
    else if(kd<.5) r.em=V3(.50,.075,.008)*(.3+.7*f)+V3(1.9,.70,.15)*pow(f,5.);
    else r.em=V3(.42,.060,.006)*(.25+.75*f)*(.4+.6*hot)+V3(2.3,.92,.22)*pow(hot,2.2)*pow(f,7.); }
    r.fil=true; r.alb=V3(0); r.f0=V3(0); break;
  }
  return r;
}

kernel void pt(constant U&un[[buffer(0)]], constant Light*L[[buffer(1)]],
  device float4*accA[[buffer(2)]], device float4*accE[[buffer(3)]], device float4*aux[[buffer(4)]], uint2 id0[[thread_position_in_grid]]){ uint2 id=id0+uint2(0,uint(un.pad0));
  uint ix=(id.y-uint(un.pad1))*un.w+id.x; Rng g; { uint v=(id.y*un.w+id.x)*747796405u+2891336453u; v=((v>>((v>>28u)+4u))^v)*277803737u; v=(v>>22u)^v; v+=un.frame*2654435769u; v^=v>>16; v*=0x85ebca6bu; v^=v>>13; v*=0xc2b2ae35u; v^=v>>16; g.s=v; }
  V2 px=(V2(id)+V2(g.f(),g.f()))*un.px; px.y+=un.y0;
  V3 P0=V3((px.x-570)/100,(400-px.y)/100,0), ro=V3(0,5,30), rd=normalize(P0-ro);
  ro=ro+rd*22.;
  int ng=0; V3 thr(1), A(0), E(0); bool countE=true; V3 an(0),aa(0); 
  for(int b=0;b<7;b++){
    float t=0; H h; h.m=0; bool hit=false,gl=false; bool inG=false; 
    float tp=1e9; if(abs(rd.z)>1e-4){ tp=(-.06-ro.z)/rd.z; if(tp<1e-3) tp=1e9; }
    for(int i=0;i<220&&t<60;i++){
      V3 p=ro+rd*t; h=map(p); float d=h.d;
      float dg=1e5; if(p.z<-.1&&p.z>-2.6&&abs(p.x)<4.6){ dg=glassMap(p); if(inG){ if(dg>.012) inG=false; else dg=.012; } }
      if(!inG&&dg<.0015){ gl=true; hit=true; break; }
      d=min(d,dg);
      if(t<tp&&t+d>=tp){ // front acrylic sheet, thin
        V3 q=ro+rd*tp; float e=cham2(q.xy-V2(0,-.11),V2(4.84,1.43),.22);
        if(e<0.&&h.d>.0){ 
          V3 nc=neon(q), em(0);
          float edge=smoothstep(-.015,-.008,e); em+=edge*(nc*2.6+.12);
          float haze=.035*exp(-(q.y+1.54)/.30)+.035*exp(-(1.32-q.y)/.35); em+=nc*haze*.8;
          if(countE) E+=thr*em; 
          thr*=1.-edge*.8;
          float c=abs(rd.z); float F=.04+.96*pow(1.-c,5.); F=min(1.,F*1.8);
          if(g.f()<F){ ro=q; rd=V3(rd.x,rd.y,-rd.z); ro+=rd*.004; t=0; tp=1e9; countE=true; if(ro.z< -.06 && rd.z>0){} continue; }
        }
        t=tp+.002; tp=1e9; continue; }
      if(d<.0010+t*.00001){ if(h.m!=0){hit=true;break;} d=.02; }
      t+=max(d*.92,.0006);
    }
    if(!hit){ A+=thr*env(ro,rd); break; }
    V3 p=ro+rd*t;
    if(gl){ V3 n=nrmG(p); if(dot(n,rd)>0) n=-n; float c=-dot(n,rd); float F=ng>0?0.:min(.014+1.5*pow(1.-c,5.),1.); bool first=ng==0; ng++;
      if(b==0&&first){ V3 R=reflect(rd,n); float st=smoothstep(.52,.57,R.x)*smoothstep(.76,.70,R.x)+.40*smoothstep(-.55,-.60,R.x)*smoothstep(-.72,-.67,R.x); st*=smoothstep(-.35,.0,R.y+.25)*smoothstep(.75,.35,R.y);
        A+=thr*V3(.85,.93,1.05)*st*.17+thr*V3(.50,.55,.62)*pow(1.-c,3.)*.20; E+=thr*neon(p)*(pow(1.-c,4.)*.50+st*.07);
        for(int i=0;i<TN;i++){ float4 q=TB[i]; float4 K=kp(q.w); V3 ax=V3(q.x,-.315,q.y); V2 o=(p.xz-ax.xz); if(length(o)>K.w*q.z+.02) continue;
          V2 d2=normalize(rd.xz); float tc=-dot(o,d2); if(tc<0.) break; float dist=length(o+d2*tc)/q.z; float yy=(p.y+rd.y/length(rd.xz)*tc-ax.y)/q.z-K.x;
          float endg=exp(-pow((abs(yy)-K.y-.07)/.085,2.)); float mid=smoothstep(K.y+.3,0.,abs(yy));
          V3 gw=q.w<.5?V3(.24,.016,.014):q.w<1.5?V3(.26,.060,.018):q.w<2.5?V3(.17,.050,.022):V3(.24,.060,.020); float wd=q.w>2.5?.028:q.w>1.5?.030:.012;
          E+=thr*V3(1.,.30,.055)*1.7*(gw.x*endg*exp(-dist*dist/.020)+gw.y*mid*exp(-dist*dist/wd)+gw.z*mid*exp(-dist*dist/.10)); break; } }
      // getter flash: mirror cap on top of the bulb
      float top=0; for(int i=0;i<TN;i++){ float4 q=TB[i]; V3 l=(p-V3(q.x,-.315,q.y))/q.z; if(length(l.xz)<.5&&l.y<1.6) top=((q.w>1.5&&q.w<2.5)?smoothstep(.945,.975,l.y+.012*sin(atan2(l.z,l.x)*3.)):q.w>2.5?smoothstep(1.12,1.19,l.y):smoothstep(1.13,1.21,l.y)); }
      if(g.f()<top){ if(AMP==0&&b==0){ float sh=.25+.75*pow(max(dot(n,normalize(V3(-.45,.55,.70))),0.),3.); A+=thr*V3(.21,.22,.24)*sh; E+=thr*neon(p)*.07*sh; } thr*=AMP==0?V3(.74,.76,.80):V3(.52,.54,.58); rd=normalize(reflect(rd,n)+.06*(V3(g.f(),g.f(),g.f())-.5)); ro=p+n*.004; countE=true; continue; }
      if(g.f()<F){ rd=reflect(rd,n); ro=p+n*.004; countE=true; } else { thr*=V3(.955,.965,.975); ro=p+rd*max(.005,.006/max(c,.12)); }
      b-= (b>0&&g.f()<.7)?1:0; continue; }
    V3 n=nrm(p); V3 gn=n; Mat m=mat(h.m,p,n); if(dot(n,rd)>0) n=normalize(n-rd*dot(n,rd)*1.05);
    if(b==0){ an=n; aa=m.alb+m.f0; }
    if(any(m.em>0)){ if(countE) E+=thr*m.em; if(h.m!=M_JEWEL&&h.m!=M_EMIT&&h.m!=M_BACKL) break; }
    V3 F=m.f0+(1-m.f0)*pow(clamp(1+dot(n,rd),0.,1.),5.)*(1-m.rough*.8);
    float ps=clamp(max(F.x,max(F.y,F.z))/(max(F.x,max(F.y,F.z))+max(m.alb.x,max(m.alb.y,m.alb.z))+1e-4),.08,1.); if(all(m.alb<=0)) ps=1; if(all(m.f0<=0)) ps=0;
    float al=max(m.rough*m.rough,.002);
    ro=p+gn*.0035;
    // next event: neon / filament line lights
    if(un.nl>0){ float x=g.f(); uint lo=0,hi=un.nl-1; while(lo<hi){ uint mi=(lo+hi)/2; if(L[mi].b.w<x) lo=mi+1; else hi=mi; }
      Light l=L[lo]; V3 lpnt=mix(l.a.xyz,l.b.xyz,g.f()); V3 dl=normalize(l.b.xyz-l.a.xyz+1e-6); V3 w=lpnt-ro; float d2=dot(w,w); float d=sqrt(d2); w/=d; float cs=dot(n,w);
      if(cs>0&&dot(gn,w)>0){ float sn=sqrt(max(0.,1-pow(dot(w,dl),2.))); V3 Le=l.c.xyz*2*l.a.w*sn/(max(d2,l.a.w*l.a.w*1.5)*l.c.w)*cs;
        V3 f=m.alb/3.14159*(1.-F); bool useS=m.rough>.24; if(useS){ V3 hv=normalize(w-rd); float nh=max(dot(n,hv),0.),nv=max(-dot(n,rd),.02),a2=al*al; float D=a2/(3.14159*pow(nh*nh*(a2-1)+1,2.)); float kk=al*.5; float G=1/((nv*(1-kk)+kk)*(cs*(1-kk)+kk)*4); f+=F*D*G; }
        V3 c=thr*Le*f; if(max(c.x,max(c.y,c.z))>1e-5){ float tt=.002; bool vis=true; float lim=d-l.a.w*1.8-.004; for(int i=0;i<90&&tt<lim;i++){ H q=map(ro+w*tt); if(q.d<.0008&&q.m!=0){ vis=(q.m==M_EMIT||q.m==M_FIL||q.m==M_WIRE||q.m==M_SEAM); break;} tt+=max(q.d,.002);} if(vis){ float mx=max(c.x,max(c.y,c.z)); E+=c*min(1.,4./mx);} } } }
    if(g.f()<ps){ // GGX half vector
      float u1=g.f(),u2=g.f()*6.2831853; float ct=sqrt((1-u1)/(1+(al*al-1)*u1)); float st=sqrt(max(0.,1-ct*ct)); V3 tt,bt; basis(n,tt,bt); V3 hv=normalize(tt*st*cos(u2)+bt*st*sin(u2)+n*ct);
      V3 o=reflect(rd,hv); if(dot(o,gn)<=0){ o=reflect(rd,n); if(dot(o,gn)<=0) break; } rd=o; thr*=F/ps; countE= m.rough<=.24||un.nl==0;
    } else { float u1=g.f(),u2=g.f()*6.2831853; V3 tt,bt; basis(n,tt,bt); float r=sqrt(u1); rd=normalize(tt*r*cos(u2)+bt*r*sin(u2)+n*sqrt(1-u1)); if(dot(rd,gn)<=0) break; thr*=m.alb*(1.-F)/(1-ps); countE=un.nl==0; }
    if(b>1){ float q=clamp(max(thr.x,max(thr.y,thr.z)),.05,.98); if(g.f()>q) break; thr/=q; }
  }
  A=min(A,V3(24)); { float mx=max(E.x,max(E.y,E.z)); E*=min(1.,24./max(mx,1e-3)); }
  if(any(isnan(A))||any(isinf(A))) A=0; if(any(isnan(E))||any(isinf(E))) E=0;
  accA[ix]+=float4(A,1); accE[ix]+=float4(E,1); aux[ix]+=float4(an*.5+.5,dot(aa,V3(.33)));
}
