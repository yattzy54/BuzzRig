#include <metal_stdlib>
using namespace metal;
// Cabinets and microphones of the CAB tab. Light, tone and tracing follow scripts/amp-glass/render/scene.metal.
// 1 unit = 41 px at 100 % = 55 mm. Front edge of the cabinet at z = 0. Defines come from render.swift:
// CAB 0-4 (4: the neutral box of an own IR, R83), PAIR (two boxes side by side), CLOTH, MIC -1..5, SHADOW (0 none, 1 plane with mic, 2 plane only), DIST 0..1.
typedef float3 V3; typedef float2 V2;
struct U { uint frame, w, h, pad; float x0, y0, px, ox, oy; uint row; };

inline float hash1(float2 p){ p=fract(p*float2(123.34,456.21)); p+=dot(p,p+45.32); return fract(p.x*p.y); }
inline float2 hash2(float2 p){ return float2(hash1(p),hash1(p+17.31)); }
inline float vnoise(float2 p){ float2 i=floor(p),f=fract(p); f=f*f*(3-2*f); return mix(mix(hash1(i),hash1(i+float2(1,0)),f.x),mix(hash1(i+float2(0,1)),hash1(i+1),f.x),f.y); }
inline float fbm(float2 p){ return .5*vnoise(p)+.25*vnoise(p*2.03+3.1)+.125*vnoise(p*4.1+7.7)+.0625*vnoise(p*8.2+1.7); }
inline float voro(float2 p){ float2 i=floor(p),f=fract(p); float a=9,b=9; for(int y=-1;y<2;y++)for(int x=-1;x<2;x++){ float2 g(x,y); float2 r=g+hash2(i+g)*.85-f; float d=dot(r,r); if(d<a){b=a;a=d;}else if(d<b)b=d;} return sqrt(b)-sqrt(a); }
inline float box2(V2 p,V2 b){ V2 d=abs(p)-b; return length(max(d,0.))+min(max(d.x,d.y),0.); }
inline float rbox(V3 p,V3 b,float r){ V3 d=abs(p)-b+r; return length(max(d,0.))+min(max(d.x,max(d.y,d.z)),0.)-r; }
inline float ext(float d2,float z,float h,float r){ V2 w=V2(d2+r,abs(z)-h+r); return min(max(w.x,w.y),0.)+length(max(w,0.))-r; }
inline float smax(float a,float b,float k){ float h=max(k-abs(a-b),0.); return max(a,b)+h*h/(4*k); }
inline float smin(float a,float b,float k){ float h=max(k-abs(a-b),0.); return min(a,b)-h*h/(4*k); }
inline float hexd(V2 p,float r){ const V3 k(-.8660254,.5,.57735); p=abs(p); p-=2.*min(dot(k.xy,p),0.)*k.xy; p-=V2(clamp(p.x,-k.z*r,k.z*r),r); return length(p)*sign(p.y); }
inline V2 hexcell(V2 p,float s){ V2 r=V2(1,1.7320508)*s; V2 a=p-r*floor(p/r+.5); V2 q=p-r*.5; V2 b=q-r*floor(q/r+.5); return dot(a,a)<dot(b,b)?a:b; }
inline float seg3(V3 p,V3 a,V3 b){ V3 q=p-a,d=b-a; return length(q-d*clamp(dot(q,d)/dot(d,d),0.,1.)); }
inline float cylA(float r,float y,float R,float y0,float y1,float rd){ return ext(r-R,y-(y0+y1)*.5,(y1-y0)*.5,rd); } // round about the microphone axis

enum { M_TOLEX=1,M_PIPE,M_BAFFLE,M_CORNER,M_STEEL,M_GASKET,M_CONE,M_SURR,M_CAP,M_BOLT,M_NEON,M_DARK,M_PLANE,M_HEAD,
       M_BODY,M_BODY2,M_MESH,M_MESHF,M_RUBBER,M_CHROME,M_ARM,M_CABLE,M_SLOT,M_GLUE };
struct H { float d; int m; };
inline void u(thread H&h,float d,int m){ if(d<h.d){h.d=d;h.m=m;} }

// ------------------------------------------------------------------ cabinet
constant float HW=6.654, YC=-.3125, HH=4.0175, SPKX=2.906, SPKR=2.66, SPKY=-.091, BZ=-.42, DEEP=3.5;
constant float LIP = CAB==2?.42:CAB==3?.30:.32;
constant float LIN = .20; // the wall between two boxes
constant float CAPR = CAB==0?.70:CAB==1?.86:CAB==2?.62:.74;
// height of the cone, the surround and the cap over the baffle
inline float prof(float r){
  const float rc=CAPR, re=2.09;
  if(r<rc) return CAB==1? -.89+.27*(1-r*r/(rc*rc)) : CAB==0? -.90+.38*(sqrt(max(1.-pow(r/rc,2.)*.86,0.))-.374)/.626 : -.90+.32*(1-pow(r/rc,2.2));
  if(r<re){ float t=(r-rc)/(re-rc); float z=mix(-.93,-.05,pow(t,.80));
    const int n=CAB==0?2:CAB==1?6:CAB==2?4:5; float w=0; for(int i=0;i<n;i++){ float rr=rc+(re-rc)*(CAB==0?.62+.2*i:.22+.70*(float(i)+.3)/n); float q=(r-rr)/.026; w+=exp(-q*q); }
    return z+.020*w; }
  float t=(r-re)/.30; return -.045+.052*cos((t*3.)*6.2831853)*smoothstep(0.,.10,t)*smoothstep(1.02,.92,t); }

inline void speaker(thread H&h,V3 p,float side){
  V3 q=p-V3(side*SPKX,SPKY,BZ); float r=length(q.xy); { float bb=max(r-SPKR-.05,q.z-.2); if(bb>.12){ u(h,bb,0); return; } }
  float f=prof(min(r,2.40)); float k=r>2.07&&r<2.41?.34:.66; float d=(q.z-f)*k; if(r>2.40) d=max(d,(r-2.40));
  u(h,d, r<CAPR?M_CAP:r<2.09?M_CONE:M_SURR);
  // drops of glue where the leads of the coil pass through the cone, a glue line round the cap
  for(int i=-1;i<2;i+=2){ float g=(side<0?-2.62:-.52)+.17*i, gr=CAPR+.42; V3 e=q-V3(cos(g)*gr,sin(g)*gr,prof(gr)); u(h,(length(e*V3(1,1,1.7))-.060)*.6,M_GLUE); u(h,seg3(q,V3(cos(g)*gr,sin(g)*gr,prof(gr)+.03),V3(cos(g)*(CAPR+.03),sin(g)*(CAPR+.03),prof(CAPR+.03)+.02))-.014,M_GLUE); }
  u(h,(length(V2(r-CAPR,q.z-prof(CAPR+.001)-.012))-.022)*.7,M_GLUE);
  // pressed steel rim of the basket, a gasket on it, eight bolts
  u(h,ext(abs(r-2.525)-.134,q.z-.030,.030,.022),M_STEEL);
  u(h,ext(abs(r-2.445)-(CAB==0?.050:.062),q.z-.070,.028,.016),M_GASKET);
  float s=6.2831853/8, id=round((atan2(q.y,q.x)-.3927)/s), an=id*s+.3927; V2 c=q.xy-V2(cos(an),sin(an))*2.555;
  float br=length(c); u(h,ext(br-.100,q.z-.066,.012,.006),M_STEEL);
  float tw=hash1(V2(id+9,side*3.+5.))*1.047; V2 e=V2(c.x*cos(tw)-c.y*sin(tw),c.x*sin(tw)+c.y*cos(tw));
  float hd=CAB==2? ext(hexd(e,.070),q.z-.118,.044,.014) : max(ext(br-.076,q.z-.112,.040,.018),-ext(hexd(e,.036),q.z-.150,.030,0)); u(h,hd,M_BOLT);
}

inline H cabinet(V3 p,bool prim){
  H h; h.d=1e5; h.m=0; V3 z0=V3(0,YC,-DEEP);
#if PAIR
  float sd=p.x<0?-1.:1.; const float hw=HW*.5-.012; V3 b=p-z0; b.x=(abs(p.x)-HW*.5); // b.x > 0: outer side
  V2 oc=V2((LIN-LIP)*-.5*-1.,0); oc.x=(LIN-LIP)*.5; V2 oh=V2(hw-(LIP+LIN)*.5,HH-LIP);
#else
  const float hw=HW; V3 b=p-z0; V2 oc=V2(0); V2 oh=V2(hw-LIP,HH-LIP); float sd=1.;
#endif
  float o;
#if CAB==3
  { V2 e=abs(b.xy)-V2(hw,HH); float c=max(max(e.x,e.y),(e.x+e.y+.30)*.70711); o=ext(c,b.z,DEEP,.05); }
#else
  const float RD=CAB==0?.20:.13; o=rbox(b,V3(hw,HH,DEEP),RD);
#endif
  if(o>.5){ h.d=o; h.m=0; }
  else {
    float fr=box2(b.xy-oc,oh-.05)-.05; // the opening of the frame
    float face=smax(o,-max(fr,-2.6-p.z),CAB==3?.02:.07);
    u(h,face,M_TOLEX);
    { float hole=min(length(p.xy-V2(-SPKX,SPKY)),length(p.xy-V2(SPKX,SPKY)))-2.50; u(h,max(max(max(fr-.02,p.z-BZ),BZ-.2-p.z),-hole),M_BAFFLE); }
#if CAB==0
    u(h,length(V2(fr-.035,p.z-.012))-.040,M_PIPE);
#elif CAB==2
    u(h,length(V2(fr-.02,p.z+.045))-.042,M_PIPE);
#elif CAB==3
    u(h,length(V2(fr+.030,p.z+.10))-.017,M_NEON);
    u(h,ext(abs(fr+.030)-.050,p.z+.150,.05,.01),M_DARK);
#endif
#if CAB!=3 // metal corners with rivets
    { V2 k=V2(hw,HH)-abs(b.xy); const float S=CAB==2?1.05:CAB==0?.74:.86; float cut=max(max(k.x,k.y)-S,-(length(k-V2(S*1.04))-S*.72));
      float t=CAB==2?.042:.026; float c=max(o-t,cut); c=max(c,-(fr-.08)); c=max(c,-p.z-1.1); u(h,smax(c,cut+.012,.02),M_CORNER);
      V2 r1=k-V2(.155,.155), r2=k-V2(S-.17,.15), r3=k-V2(.15,S-.17); float rv=min(length(r1),min(length(r2),length(r3)));
      if(!(PAIR&&b.x<0.)) u(h,(length(V3(rv,(p.z-t)*1.5,0))-.050)*.7,M_BOLT); }
#endif
    speaker(h,p,-1.); speaker(h,p,1.);
  }
  // the amplifier on the lid: only its shadow and occlusion
  if(!prim){ float hd=rbox(p-V3(0,3.705+.13+1.85,-4.8),V3(5.07,1.85,1.5),.1); V3 q=p; q.x=abs(q.x)-4.2; q.z=abs(q.z+4.6)-1.; hd=min(hd,max(length(q.xz)-.26,abs(p.y-3.77)-.1)); u(h,hd,M_HEAD); u(h,p.y+4.5,M_HEAD); }
  return h;
}

// ------------------------------------------------------------------ microphones. Local frame: y runs from the front end to the tail
constant float MS=.77; // of life size, so that six types take about the same room
constant bool SIDE = MIC==1||MIC==2||MIC==5;
constant V3 AX = SIDE? V3(.12,-.97,.24) : V3(.34,-.76,.56);
struct Fr{ V3 s,a,f; };
inline Fr frm(){ Fr r; r.a=normalize(AX); r.s=-normalize(cross(r.a,V3(0,0,1))); if(r.s.x<0) r.s=-r.s; r.f=cross(r.s,r.a); if(r.f.z<0) r.f=-r.f; return r; }
constant V3 TIP0=V3(.03,MIC==4?-.31:-.17,.42); // front end at DISTANCE 0, the aimed point is the origin
constant V3 GO=V3(0,-.76,1.6);     // way to DISTANCE 1
inline V3 loc(V3 p){ Fr r=frm(); V3 q=(p-TIP0-GO*DIST)/MS; return V3(dot(q,r.s),dot(q,r.a),dot(q,r.f)); }
inline float bez(V3 p,V3 A,V3 B,V3 C){ float d=1e5; V3 a=A; for(int i=1;i<=10;i++){ float t=i/10.; V3 b=mix(mix(A,B,t),mix(B,C,t),t); d=min(d,seg3(p,a,b)); a=b; } return d; }
inline void xlr(thread H&h,V3 q,float y){ float r=length(q.xz); u(h,cylA(r,q.y,.170,y,y+.52,.02),M_ARM); u(h,cylA(r,q.y,.176,y+.10,y+.13,.008),M_CHROME); u(h,cylA(r,q.y,.176,y+.40,y+.46,.008),M_CHROME);
  float R=mix(.13,.075,clamp((q.y-y-.52)/.38,0.,1.)); float g=.010*smoothstep(-.2,.6,sin((q.y-y)*75.)); u(h,cylA(r,q.y,R-g,y+.50,y+.90,.02)*.8,M_RUBBER); }
inline H mic(V3 p){
  H h; h.d=1e5; h.m=0;
#if MIC>=0
  V3 q=loc(p); float r=length(q.xz), an=atan2(q.z,q.x), y=q.y;
#if MIC==0 // instrument dynamic: slotted cap with a mesh end, tapering body
  float s=6.2831853/14, sa=an-s*round(an/s); float cap=cylA(r,y,.262,.05,.60,.045), slot=max(max(abs(sa)*r-.024,.20-r),abs(y-.30)-.155);
  u(h,smax(cap,-slot,.012)*.9,M_BODY2); u(h,cylA(r,y,.205,.03,.60,.03),M_SLOT); u(h,(length(V3(q.x,(y-.12)*1.4,q.z))-.225)*.75,M_MESH);
  u(h,cylA(r,y,.235,.58,.70,.02),M_RUBBER); u(h,cylA(r,y,.287,.655,.76,.02),M_CHROME);
  { float R=mix(.283,.205,smoothstep(.75,2.35,y)); u(h,cylA(r,y,R,.74,2.36,.03)*.95,M_BODY); }
  u(h,cylA(r,y,.212,2.28,2.36,.015),M_CHROME); xlr(h,q,2.34); const float CY=1.72, CR=.245, TAIL=3.2;
#elif MIC==1 // studio condenser: tall mesh head, straight body
  { float w=box2(q.xz,V2(.25,.10))-.24; w=mix(w,r-.475,smoothstep(.95,1.3,y)); float top=ext(w,y-.66,.66,.13); u(h,top*.85,M_MESHF);
    float band=max(abs(ext(w-.012,y-.66,.672,.13))-.012,abs(q.x)-.035); band=min(band,ext(w-.016,y-1.24,.055,.012)); u(h,min(band,ext(w-.014,y-.035,.03,.01))*.9,M_CHROME); }
  u(h,cylA(r,y,.485,1.30,2.86,.035),M_BODY); u(h,cylA(r,y,.440,2.80,3.05,.05),M_BODY); u(h,cylA(r,y,.492,1.33,1.375,.008),M_CHROME); u(h,cylA(r,y,.300,3.0,3.22,.03),M_CHROME);
  xlr(h,q,3.18); const float CY=2.45, CR=.49, TAIL=4.0;
#elif MIC==2 // flat instrument supercardioid
  { float w=box2(q.xz,V2(.25,.045))-.17; float hd=ext(w,y-.55,.55,.10), g=ext(w-.018,y-.55,.56,.10); u(h,hd*.9,M_MESH); float fr=max(g,-(box2(V2(q.x,y-.56),V2(.27,.36))-.09)); u(h,fr*.9,M_BODY2);
    float t=smoothstep(1.05,2.3,y), w2=box2(q.xz,V2(mix(.25,.10,t),mix(.045,.05,t)))-mix(.185,.15,t); u(h,ext(w2,y-1.66,.60,.05)*.85,M_BODY); u(h,ext(w2-.006,y-1.10,.028,.01),M_CHROME); }
  u(h,cylA(r,y,.205,2.2,2.34,.02),M_CHROME); xlr(h,q,2.30); const float CY=1.78, CR=.25, TAIL=3.2;
#elif MIC==3 // large dynamic: long basket with steel bars on an oval body
  { float w=length(q.xz*V2(1.,.90))-mix(.33,.40,smoothstep(0.,.45,y)); float hd=ext(w,y-.62,.62,.16); u(h,(hd+.035)*.85,M_MESH);
    float bars=6.2831853/16, ba=an-bars*round(an/bars); float bd=max(abs(hd)-.022,abs(ba)*r-.022), hoops=max(abs(hd)-.024,min(abs(y-.42),min(abs(y-.80),abs(y-.14)))-.020); u(h,min(bd,hoops)*.8,M_CORNER);
    float R=mix(.425,.30,smoothstep(1.2,2.9,y)), w2=length(q.xz*V2(1.,.93))-R; float gr=.014*smoothstep(.3,.8,sin(y*42.))*smoothstep(1.62,1.66,y)*smoothstep(2.40,2.36,y); u(h,ext(w2+gr,y-2.05,.83,.05)*.85,M_BODY); u(h,ext(w2-.012,y-1.28,.05,.015),M_CHROME); }
  u(h,cylA(r,y,.30,2.84,3.02,.02),M_BODY2); xlr(h,q,2.98); const float CY=2.15, CR=.37, TAIL=3.8;
#elif MIC==4 // broadcast: thick tube, slotted front, long vents along the body
  { float s=6.2831853/18, sa=an-s*round(an/s); float hd=cylA(r,y,.455,.0,.62,.06), sl=max(max(abs(sa)*r-.036,.36-r),abs(y-.34)-.18); u(h,smax(hd,-sl,.012)*.9,M_BODY2); u(h,cylA(r,y,.375,.05,.6,.02),M_MESH);
    u(h,cylA(r,y,.38,-.005,.05,.01),M_MESH); u(h,cylA(r,y,.44,.60,.66,.01),M_RUBBER); float bd=cylA(r,y,.450,.655,3.0,.05), s2=6.2831853/8, s3=an-s2*round(an/s2), yy=y-1.62; float v=max(max(abs(s3)*r-.040,.37-r),abs(yy)-.72); v=max(v,.05-abs(abs(yy)-.25)); u(h,smax(bd,-v,.02)*.9,M_BODY); u(h,cylA(r,y,.385,.7,2.9,.02),M_SLOT);
    u(h,cylA(r,y,.33,2.96,3.12,.05),M_BODY); }
  xlr(h,q,3.08); const float CY=2.72, CR=.45, TAIL=3.9;
#else // ribbon: pill with horizontal louvres
  { float w=box2(q.xz,V2(.20,.06))-.25; float hd=ext(w,y-1.0,1.0,.24); float lv=y-.115*round(y/.115); float cut=max(max(abs(lv)-.030,abs(y-.98)-.66),abs(q.x)-.33); u(h,smax(hd,-max(cut,-(hd+.07)),.015)*.75,M_BODY); u(h,hd+.055,M_MESH);
    u(h,max(abs(hd)-.016,abs(q.z)-.028)*.9,M_CHROME);
    u(h,cylA(r,y,.30,1.96,2.16,.03),M_CHROME); u(h,cylA(r,y,.36,2.12,2.72,.05),M_BODY); u(h,cylA(r,y,.366,2.20,2.235,.008),M_CHROME); }
  xlr(h,q,2.70); const float CY=2.45, CR=.37, TAIL=3.6;
#endif
  // clip round the body, swivel, boom, cable
  { u(h,ext(abs(r-CR-.045)-.035,y-CY,.13,.02),M_ARM);
    V3 j=V3(CR+.26,CY+.02,.0); u(h,seg3(q,V3(CR+.06,CY,0),j)-.07,M_ARM); V3 k=q-j; float kr=length(k.xy); u(h,ext(kr-.135,k.z,.10,.02),M_ARM); u(h,ext(hexd(k.xy,.060),abs(k.z)-.12,.03,.01),M_BODY2);
    Fr fr=frm(); V3 wd=V3(.075,-1,.10); V3 e=j+7.5*V3(dot(wd,fr.s),dot(wd,fr.a),dot(wd,fr.f)); u(h,seg3(q,j+V3(0,.10,0),e)-.082,M_ARM); u(h,seg3(q,mix(j,e,.124),mix(j,e,.160))-.125,M_RUBBER);
    u(h,bez(q,V3(0,TAIL,0),V3(0,TAIL+.9,0),mix(j,e,.62)+V3(-.02,0,.15))-.050,M_CABLE); u(h,seg3(q,mix(j,e,.62)+V3(-.02,0,.15),e+V3(-.02,0,.15))-.050,M_CABLE); u(h,seg3(q,mix(j,e,.640),mix(j,e,.648))-.150,M_RUBBER); }
#endif
  h.d*=MS; return h;
}

inline H map(V3 p,bool prim){
#if MIC>=0 || SHADOW
  H h; h.d=1e5; h.m=0;
 #if SHADOW==1 // the camera sees only the shadow, the microphone itself is another layer
  if(!prim) h=mic(p);
 #elif SHADOW==0
  h=mic(p);
 #endif
 #if SHADOW
  u(h,p.z,M_PLANE);
 #else
  if(!prim) u(h,p.z,M_PLANE);
 #endif
  return h;
#else
  return cabinet(p,prim);
#endif
}
V3 nrm(V3 p,bool pr){ const float e=.0016; const V2 k(1,-1); return normalize(k.xyy*map(p+k.xyy*e,pr).d+k.yyx*map(p+k.yyx*e,pr).d+k.yxy*map(p+k.yxy*e,pr).d+k.xxx*map(p+k.xxx*e,pr).d+1e-9); }

struct Rng{ uint s; float f(){ s=s*747796405u+2891336453u; uint w=((s>>((s>>28u)+4u))^s)*277803737u; return float((w>>22u)^w)*(1./4294967296.);} };
inline void basis(V3 n,thread V3&t,thread V3&b){ float s=n.z>=0?1:-1; float a=-1/(s+n.z); float c=n.x*n.y*a; t=V3(1+s*n.x*n.x*a,s*c,-s*n.x); b=V3(c,s+n.y*n.y*a,-n.y); }
constant V3 KEYD=V3(-.40,.66,.635); constant float KEYR=.085; constant V3 KEYC=V3(1.0,1.02,1.06)*KEY;
// the studio of the amplifier page: overhead soft box, two side strips, a wide front card
V3 env(V3 o,V3 d){
  V3 c=V3(.010,.011,.014); c+=V3(.10,.108,.125)*smoothstep(-.1,1.,d.z)*smoothstep(-.5,.7,d.y);
  if(d.y>.02){ float t=(13.-o.y)/d.y; V3 q=o+d*t; float bx=max(abs(q.x)-10.,abs(q.z-6.)-4.5); c+=V3(1.0,1.03,1.10)*3.6*smoothstep(.8,-.8,bx); }
  for(int s=-1;s<2;s+=2){ if(d.x*s>.02){ float t=(15.*s-o.x)/d.x; V3 q=o+d*t; float bx=max(abs(q.y-3.)-5.,abs(q.z-3.)-1.6); c+=(s<0?V3(.75,.95,1.15):V3(.95,.85,1.2))*2.2*smoothstep(.6,-.6,bx);} }
  if(d.z>.05){ float t=(24.-o.z)/d.z; V3 q=o+d*t; float bx=max(abs(q.x)-15.,abs(q.y-11.)-4.5); c+=V3(.92,.96,1.05)*2.3*smoothstep(2.5,-2.5,bx); }
  return c;
}
struct Mat{ V3 alb; float rough; V3 f0; V3 em; };
inline V3 bump(V3 n,V2 g,float k){ V3 t,b; basis(n,t,b); return normalize(n+(t*g.x+b*g.y)*k); }
template<typename F> inline V2 grad(F f,V2 p,float e){ float a=f(p); return V2(f(p+V2(e,0))-a,f(p+V2(0,e))-a)/e; }

Mat mat(int m,V3 p,thread V3&n){
  Mat r; r.alb=V3(.05); r.rough=.5; r.f0=V3(.04); r.em=V3(0);
  V2 uv= abs(n.y)>.7? p.xz : abs(n.x)>.7? p.zy : p.xy; float side=p.x<0?-1.:1.; V2 sp=p.xy-V2(side*SPKX,SPKY); float rr=length(sp), th=atan2(sp.y,sp.x);
  V3 lq(0);
#if MIC>=0
  lq=loc(p);
#endif
  float la=atan2(lq.z,lq.x);
  switch(m){
  case M_TOLEX: {
   #if CAB==0
    r.alb=V3(.105,.118,.132); r.rough=.50; V2 g=grad([](V2 q){ return smoothstep(.0,.35,voro(q*26.)); },uv,.006); n=bump(n,g,-.012); r.alb*=.80+.35*fbm(uv*7.);
   #elif CAB==1
    r.alb=V3(.024,.025,.028); r.rough=.40; V2 g=grad([](V2 q){ return smoothstep(.0,.35,voro(q*22.)); },uv,.007); n=bump(n,g,-.018);
   #elif CAB==2
    r.alb=V3(.040,.033,.029); r.rough=.36; V2 g=grad([](V2 q){ q+=.10*V2(vnoise(q*5.),vnoise(q*5.+9.)); return smoothstep(.0,.42,voro(q*V2(15.,24.))); },uv,.006); n=bump(n,g,-.017);
   #else
    r.alb=V3(.030,.032,.037); r.rough=.42; n=bump(n,V2(vnoise(uv*70.)-.5,vnoise(uv*70.+9.)-.5),.16);
   #endif
   #if CAB==4
    r.alb=V3(.050,.051,.054); r.rough=.55; n=bump(n,V2(vnoise(uv*45.)-.5,vnoise(uv*45.+4.)-.5),.22);
   #endif
    // light wear (R83): scuffs where the box is carried, a little dust, a few scratches
    { V2 k=V2(HW-abs(p.x),HH-abs(p.y-YC)); float corner=smoothstep(2.6,.5,length(k)), foot=smoothstep(.55,.05,p.y-(YC-HH));
      float where=clamp(corner+.8*foot,0.,1.); float sc=smoothstep(.50,.78,fbm(uv*V2(2.3,4.1)+side*4.))*where;
      float scratch=smoothstep(.93,.99,vnoise(V2(uv.x*1.3+uv.y*.7,uv.y*19.-uv.x*6.)))*smoothstep(.55,.75,fbm(uv*1.3+11.))*(.25+.75*where);
      r.alb=mix(r.alb,V3(.17,.158,.140),clamp(sc*.65+scratch*.30,0.,1.)); r.rough=mix(r.rough,.78,sc); r.alb*=1.+.14*smoothstep(.55,.82,fbm(uv*1.1+3.)); }
  } break;
  case M_PIPE: { float tw=sin((p.x+p.y+p.z)*70.); if(CAB==0){ r.alb=V3(.50,.50,.47)*(.85+.15*tw); r.rough=.55; } else { r.alb=V3(.33,.245,.13)*(.72+.28*tw); r.rough=.7; } } break;
  case M_BAFFLE: {
   #if CAB==0
    V2 q=uv*13.; float w=.5+.25*sin(q.x*6.2831853)*sign(sin(q.y*3.14159))+.25*sin(q.y*6.2831853); r.alb=V3(.020,.022,.025)*(.55+.75*w)*(.8+.4*vnoise(uv*30.)); r.rough=.9; r.f0=V3(.02);
   #elif CAB==3
    V2 c=hexcell(p.xy,.150); float e=hexd(c.yx,.075*.76); bool hole=e<0.; r.alb=V3(hole?.002:.014); r.f0=V3(hole?0.:.060); r.rough=.44; if(!hole){ V2 g=normalize(c+1e-4)*smoothstep(.022,0.,e); n=normalize(n-V3(g,0)*.55); }
   #else
    r.alb=V3(.008)*(.7+.6*fbm(uv*V2(3.,40.))); r.rough=.62; V2 g=grad([](V2 q){ return vnoise(q*60.)+.7*vnoise(q*V2(5.,55.)); },uv,.008); n=bump(n,g,.006);
   #endif
  } break;
  case M_CORNER: { if(CAB==1){ r.alb=V3(.012); r.f0=V3(.10,.105,.115); r.rough=.36; } else if(CAB==0){ r.alb=V3(0); r.f0=V3(.55,.56,.58); r.rough=.26; } else { r.alb=V3(0); r.f0=V3(.34,.345,.36); r.rough=.34; }
     float sc=vnoise(uv*V2(240.,9.)+3.); r.rough+=.10*(fbm(uv*9.)-.4); if(n.y>.8){ r.alb=V3(CAB==1?.020:.055); r.f0*=.35; r.rough=.55; } n=bump(n,V2((sc-.5),(vnoise(uv*V2(9.,240.))-.5)),.05); } break;
  case M_STEEL: { r.alb=V3(.0); r.f0=CAB==3?V3(.13,.14,.155):CAB==0?V3(.40,.41,.43):V3(.24,.25,.27); r.rough=.34; n=normalize(n+V3(sp/max(rr,1e-3)*(vnoise(V2(rr*300.,th*2.))-.5)*.08,0)); } break;
  case M_GASKET: { float f=fbm(V2(rr*30.,th*60.)); r.alb=(CAB==2?V3(.085,.062,.040):V3(.030,.030,.032))*(.6+.9*f); r.rough=.85; r.f0=V3(.025); n=bump(n,V2(vnoise(uv*60.)-.5,vnoise(uv*60.+5.)-.5),.35); } break;
  case M_CONE: { // pulp: fibres, a few light flecks, darker towards the voice coil
    V2 o=sp+side*31.; float f=fbm(o*16.), fl=vnoise(o*V2(95.,38.))*vnoise(o.yx*V2(80.,44.)+7.); float fleck=smoothstep(.60,.78,fl);
    V3 a=CAB==0?V3(.115,.100,.082):CAB==1||CAB==4?V3(.036,.037,.040):CAB==2?V3(.070,.056,.045):V3(.040,.043,.050); r.alb=a*(.70+.75*f)*mix(.72,1.08,smoothstep(CAPR,2.0,rr))+a*fleck*1.0; r.rough=.62; r.f0=V3(.035);
   #if CAB==3
    { V2 w=V2(o.x+o.y,o.x-o.y)*6.; bool k=fmod(floor(w.x)+floor(w.y)+400.,2.)<1.; V2 l=fract(w)-.5; n=normalize(n+V3((k?V2(l.x,l.x):V2(l.y,-l.y))*.26,0)); r.alb=V3(.024,.026,.031)*(k?1.25:.85); r.f0=V3(.045); r.rough=.44; }
   #else
    n=bump(n,V2(vnoise(o*62.)-.5,vnoise(o*62.+11.)-.5)+.8*V2(vnoise(o*21.)-.5,vnoise(o*21.+4.)-.5),.26);
   #endif
  } break;
  case M_SURR: { r.alb=(CAB==0?V3(.060,.052,.044):V3(.022,.022,.024))*(.8+.4*fbm(sp*20.)); r.rough=.38; r.f0=V3(.045); n=bump(n,V2(vnoise(sp*70.)-.5,vnoise(sp*70.+5.)-.5),.10); } break;
  case M_CAP: {
   #if CAB==0
    r.alb=V3(0); r.f0=V3(.52,.53,.55); r.rough=.27; n=normalize(n+V3(sp/max(rr,1e-3)*(vnoise(V2(rr*170.,2.))-.5)*.05,0));
   #elif CAB==3
    r.alb=V3(.010); r.f0=V3(.06); r.rough=.16;
   #else
    float f=fbm((sp+side*17.)*20.); r.alb=(CAB==1||CAB==4?V3(.030,.031,.034):V3(.058,.046,.037))*(.7+.7*f); r.rough=.55; r.f0=V3(.04); n=bump(n,V2(vnoise(sp*50.)-.5,vnoise(sp*50.+3.)-.5),.20);
   #endif
  } break;
  case M_BOLT: r.alb=V3(0); r.f0=CAB==1||CAB==3?V3(.20,.21,.23):V3(.50,.51,.53); r.rough=.26; break;
  case M_NEON: r.em=V3(.02,.80,1.0)*.85; break;
  case M_DARK: r.alb=V3(.008); r.rough=.5; break;
  case M_PLANE: r.alb=V3(SHADOW?.5:.035); r.rough=1; r.f0=V3(0); break;
  case M_HEAD: r.alb=V3(.03); r.rough=.6; break;
  case M_BODY: { r.alb=V3(0); r.f0=V3(.2); r.rough=.34;
    if(MIC==0){ r.alb=V3(.050,.053,.060); r.f0=V3(.07); r.rough=.36; } else if(MIC==1){ r.f0=V3(.40,.385,.36); r.rough=.33; n=normalize(n+frm().a*(vnoise(V2(lq.y*260.,la*2.))-.5)*.10); }
    else if(MIC==2){ r.alb=V3(.020,.022,.026); r.f0=V3(.12,.125,.14); r.rough=.38; } else if(MIC==3){ r.alb=V3(.014); r.f0=V3(.055); r.rough=.30; }
    else if(MIC==4){ r.alb=V3(.165,.150,.125); r.f0=V3(.05); r.rough=.42; } else { r.alb=V3(.013,.013,.015); r.f0=V3(.09); r.rough=.30; }
    if(MIC!=1) n=bump(n,V2(vnoise(V2(la*30.,lq.y*75.))-.5,vnoise(V2(la*30.+7.,lq.y*75.))-.5),.05); } break;
  case M_BODY2: { r.alb=V3(.020,.021,.024); r.f0=V3(.055); r.rough=.40; if(MIC==4){ r.alb=V3(.150,.136,.113); r.rough=.42; } if(MIC==2){ r.alb=V3(0); r.f0=V3(.30,.31,.33); r.rough=.32; } } break;
  case M_MESH: case M_MESHF: { // woven wire over a dark inside
    V2 w=V2(la*(MIC==0?.24:.42),lq.y); if(MIC==1||MIC==2||MIC==5) w=V2(lq.x+lq.z*.6,lq.y); if((MIC==0||MIC==4)&&lq.y<.12) w=lq.xz; w*= MIC==1?15.:18.; V2 f=abs(fract(w)-.5); bool on=max(f.x,f.y)>.27;
    r.alb=V3(0); r.f0=!on?V3(0):MIC==1?V3(.60,.52,.40):MIC==3?V3(.10,.103,.11):V3(.36,.37,.39); r.rough=.30; if(!on){ r.alb=V3(.006); r.rough=.8; } else { V2 g=f.x>f.y?V2((fract(w.x)>.5?-1:1)*(.5-f.x)*4.,0):V2(0,(fract(w.y)>.5?-1:1)*(.5-f.y)*4.); Fr fr=frm(); n=normalize(n+(fr.s*g.x+fr.a*g.y)*.45); } } break;
  case M_RUBBER: r.alb=V3(.014); r.rough=.55; break;
  case M_CHROME: r.alb=V3(0); r.f0=V3(.55,.57,.60); r.rough=.20; break;
  case M_ARM: r.alb=V3(.013); r.f0=V3(.055); r.rough=.36; break;
  case M_CABLE: r.alb=V3(.011); r.f0=V3(.04); r.rough=.46; break;
  case M_GLUE: r.alb=V3(.010,.009,.008); r.f0=V3(.045); r.rough=.27; break;
  case M_SLOT: r.alb=V3(.004); r.rough=.8; r.f0=V3(.01); break;
  }
  return r;
}
inline bool seen(V3 o,V3 w){ float t=.004; for(int i=0;i<110&&t<16.;i++){ H q=map(o+w*t,false); if(q.d<.0009&&q.m!=0) return false; t+=max(q.d*.95,.003); } return true; }

kernel void pt(constant U&un[[buffer(0)]], device float4*accA[[buffer(2)]], device float4*accE[[buffer(3)]], device float4*aux[[buffer(4)]], uint2 id0[[thread_position_in_grid]]){
  uint2 id=id0+uint2(0,un.row); uint ix=id.y*un.w+id.x; Rng g; { uint v=(id.y*un.w+id.x)*747796405u+2891336453u; v=((v>>((v>>28u)+4u))^v)*277803737u; v=(v>>22u)^v; v+=un.frame*2654435769u; v^=v>>16; v*=0x85ebca6bu; v^=v>>13; v*=0xc2b2ae35u; v^=v>>16; g.s=v; }
  V2 px=(V2(id)+V2(g.f(),g.f()))*un.px+V2(un.x0,un.y0);
  V3 P0=V3((px.x-un.ox)/41.,(un.oy-px.y)/41.,0), ro=V3(0,7.5,30), rd=normalize(P0-ro); ro+=rd*18.;
  V3 thr(1),A(0),E(0),an(0),aa(0); float alpha=0; bool countK=true; V3 kd=normalize(KEYD);
  for(int b=0;b<6;b++){
    bool pr=b==0; float t=0; H h; h.m=0; bool hit=false;
    for(int i=0;i<260&&t<60;i++){ h=map(ro+rd*t,pr); if(h.d<.0010+t*.00001){ if(h.m!=0){hit=true;break;} h.d=.02; } t+=max(h.d*.92,.0007); }
#if CLOTH
    if(pr&&hit){ float tc=(-.05-ro.z)/rd.z; V3 q=ro+rd*tc; if(tc<t&&box2(q.xy-V2(0,YC),V2(HW-LIP,HH-LIP))<0.){ V2 w=q.xy*12.; V2 f=abs(fract(w)-.5); float ov=step(.5,fract((floor(w.x)+floor(w.y))*.5+.25));
      if(max(f.x,f.y)>.30){ alpha=1; V3 al=V3(.055,.057,.062)*(.62+.5*ov+.5*hash1(floor(w))); V3 n=V3(0,0,1); an=n; aa=al; ro=q+n*.004; if(seen(ro,kd)) A+=thr*al*KEYC*max(kd.z,0.); float u1=g.f(),u2=g.f()*6.2831853,rq=sqrt(u1); rd=V3(rq*cos(u2),rq*sin(u2),sqrt(1-u1)); thr*=al; continue; } } }
#endif
    if(!hit){ if(b==0) break; V3 e=env(ro,rd); if(countK&&dot(rd,kd)>1-KEYR*KEYR*.5) e+=KEYC/(3.14159*KEYR*KEYR)*.35; A+=thr*e; break; }
    if(b==0) alpha=1;
    V3 p=ro+rd*t; V3 n=nrm(p,pr); V3 gn=n; Mat m=mat(h.m,p,n); if(!countK) m.rough=max(m.rough,.5); if(dot(n,rd)>0) n=normalize(n-rd*dot(n,rd)*1.05);
    if(b==0){ an=n; aa=m.alb+m.f0; }
    if(any(m.em>0)){ E+=thr*m.em; break; }
    V3 F=m.f0+(1-m.f0)*pow(clamp(1+dot(n,rd),0.,1.),5.)*(1-m.rough*.8)*(any(m.f0>0.)?1.:0.);
    float ps=clamp(max(F.x,max(F.y,F.z))/(max(F.x,max(F.y,F.z))+max(m.alb.x,max(m.alb.y,m.alb.z))+1e-4),.08,1.); if(all(m.alb<=0)) ps=1; if(all(m.f0<=0)) ps=0;
    float al=max(m.rough*m.rough,.002); ro=p+gn*.0035;
    { float u1=g.f()*6.2831853,u2=sqrt(g.f())*KEYR; V3 tt,bt; basis(kd,tt,bt); V3 w=normalize(kd+tt*cos(u1)*u2+bt*sin(u1)*u2); float cs=dot(n,w); if(cs>0&&dot(gn,w)>0){ V3 f=m.alb*(1.-F); // key light
        { V3 hv=normalize(w-rd); float nh=max(dot(n,hv),0.),nv=max(-dot(n,rd),.02),a2=al*al; float D=a2/(3.14159*pow(nh*nh*(a2-1)+1,2.)); float kk=al*.5; float G=1/((nv*(1-kk)+kk)*(cs*(1-kk)+kk)*4); if(m.rough>.24) f+=F*D*G*3.14159; }
        V3 c=thr*KEYC*f*cs; float mx=max(c.x,max(c.y,c.z)); if(mx>1e-5&&seen(ro,w)) A+=c*min(1.,6./mx); } }
    if(g.f()<ps){ float u1=g.f(),u2=g.f()*6.2831853; float ct=sqrt((1-u1)/(1+(al*al-1)*u1)); float st=sqrt(max(0.,1-ct*ct)); V3 tt,bt; basis(n,tt,bt); V3 hv=normalize(tt*st*cos(u2)+bt*st*sin(u2)+n*ct);
      V3 o=reflect(rd,hv); if(dot(o,gn)<=0){ o=reflect(rd,n); if(dot(o,gn)<=0) break; } rd=o; thr*=F/ps; countK=m.rough<=.24;
    } else { float u1=g.f(),u2=g.f()*6.2831853; V3 tt,bt; basis(n,tt,bt); float q=sqrt(u1); rd=normalize(tt*q*cos(u2)+bt*q*sin(u2)+n*sqrt(1-u1)); if(dot(rd,gn)<=0) break; thr*=m.alb*(1.-F)/(1-ps); countK=false; }
    if(b>1){ float q=clamp(max(thr.x,max(thr.y,thr.z)),.05,.98); if(g.f()>q) break; thr/=q; }
  }
  A=min(A,V3(16)); if(any(isnan(A))||any(isinf(A))) A=0; if(any(isnan(E))||any(isinf(E))) E=0;
  accA[ix]+=float4(A,alpha); accE[ix]+=float4(E,1); aux[ix]+=float4(an*.5+.5,dot(aa,V3(.33)));
}
