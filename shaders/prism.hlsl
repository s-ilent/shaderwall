// @shaderwall encoding linear
// @shaderwall param float speed .045 0 .25 "Drift speed"
// @shaderwall param float spread 1 .45 1.65 "Spectral spread"
// @shaderwall param float size .76 .45 .95 "Composition size"
// @shaderwall param float brightness 1 .35 1.25 "Brightness"
// @shaderwall param enum palette 0 "Glass" "Spectral" "Glacier" "Copper"
// @shaderwall preset "Spectral"
// @shaderwall preset "Glacier" palette 1 spread .65 brightness .85
// @shaderwall preset "Copper" palette 2 spread 1.2 speed .025
// Optical demonstration: an equilateral triangular glass prism, extruded in Z.
// Rays are traced in its central XY plane, with artistic dispersion exaggerated
// for legibility. Oblique projection exposes the end face and side face.
float sq(float x){return x*x;}
float cross2(float2 a,float2 b){return a.x*b.y-a.y*b.x;}
float2 rotate2(float2 p,float a){float s=sin(a),co=cos(a);return float2(co*p.x-s*p.y,s*p.x+co*p.y);}
float segmentDistance(float2 p,float2 a,float2 b){float2 d=b-a;return length(p-a-d*saturate(dot(p-a,d)/max(dot(d,d),1e-8)));}
float beamLine(float d,float width,float aa){return 1.0-smoothstep(max(0.0,width-aa),width+aa,d);}
float triangleSDF(float2 p){return max(-p.y-.32,max(dot(p,float2(.8660254,.5)),dot(p,float2(-.8660254,.5)))-.32);}
float rayHit(float2 o,float2 d,float2 n){return (.32-dot(o,n))/dot(d,n);}
void trace(float2 entry,float2 incoming,float index,out float2 exitPoint,out float2 outgoing){
 float2 leftN=float2(-.8660254,.5),rightN=float2(.8660254,.5);
 float2 inside=refract(incoming,leftN,1.0/index);
 exitPoint=entry+inside*rayHit(entry,inside,rightN);
 outgoing=refract(inside,-rightN,index);
}
float3 spectrum(float x){
 // Top to bottom: red, orange, yellow, green, cyan, blue, violet.
 float3 r=float3(1.0,.035,.008),o=float3(1.0,.31,.018),y=float3(.94,.88,.025),g=float3(.07,.85,.14),cy=float3(.035,.62,.9),b=float3(.055,.17,1.0),v=float3(.43,.035,.85);
 float z=saturate(x)*6.0;
 if(z<1.0)return lerp(r,o,z);
 if(z<2.0)return lerp(o,y,z-1.0);
 if(z<3.0)return lerp(y,g,z-2.0);
 if(z<4.0)return lerp(g,cy,z-3.0);
 if(z<5.0)return lerp(cy,b,z-4.0);
 return lerp(b,v,z-5.0);
}
void mainImage(out float4 c,float2 p){
 float aspect=iResolution.x/iResolution.y;
 float fit=min(1.0,aspect/1.55);
 float scale=swParam_size*.80*fit;
 float2 q=(p-.5*iResolution.xy)/iResolution.y;
 float2 v=(q+float2(.055,.055)*fit)/scale;
 float t=iTime*swParam_speed;
 // Small roll only, so the apex and light path always read clearly.
 v=rotate2(v,-.045*sin(t*.64));
 float aa=max(1.0/(iResolution.y*scale),.0002);
 float3 bg=float3(.0035,.005,.009),glassTint=float3(.25,.42,.62);
 if(swParam_palette==1){bg=float3(.004,.012,.02);glassTint=float3(.30,.68,.83);}
 if(swParam_palette==2){bg=float3(.018,.008,.005);glassTint=float3(.8,.47,.25);}
 float3 rgb=bg*(.65+.75*exp(-dot(v,v)*1.1));
 float2 A=float2(0,.64),B=float2(-.554256,-.32),C=float2(.554256,-.32);
 float2 shift=float2(-.072,.027);
 float2 af=A+shift,bf=B+shift,cf=C+shift,ab=A-shift,bb=B-shift,cb=C-shift;
 float front=1.0-smoothstep(-aa,aa,triangleSDF(v-shift));
 float back=1.0-smoothstep(-aa,aa,triangleSDF(v+shift));
 // Back face visible through glass; right connecting face as a thin quadrilateral.
 float side=max(max(cross2(ab-af,v-af),cross2(cb-ab,v-ab)),max(cross2(cf-cb,v-cb),cross2(af-cf,v-cf)));
 // Signed distances to the clockwise projected side face.
 float sideMask=1.0-smoothstep(-aa,aa,side);
 float silhouette=max(front,max(back,sideMask));
 float reflectedStrip=exp(-sq((v.x+.52*v.y-.335)/.10));
 rgb+=glassTint*(.008*back+.012*front+sideMask*(.024+.075*reflectedStrip))*(1.0+.8*saturate(v.y+.3));
 rgb+=float3(.52,.67,.79)*front*exp(-sq((v.y-.42*v.x-.31)/.16))*.014;
 // All visible lines are generated from the actual prism vertices.
 float rear=min(segmentDistance(v,ab,bb),min(segmentDistance(v,bb,cb),segmentDistance(v,cb,ab)));
 float joins=min(segmentDistance(v,af,ab),min(segmentDistance(v,bf,bb),segmentDistance(v,cf,cb)));
 float face=min(segmentDistance(v,af,bf),min(segmentDistance(v,bf,cf),segmentDistance(v,cf,af)));
 rgb+=glassTint*beamLine(rear,.0016,aa)*.105;
 rgb+=glassTint*beamLine(joins,.002,aa)*.18;
 rgb+=lerp(glassTint,float3(.78,.86,.95),.6)*beamLine(face,.0026,aa)*.65;
 rgb+=glassTint*exp(-face*face/.00013)*.025;
 // The incident ray enters the left face, then crosses the prism and refracts
 // out of the right face. The index range is intentionally exaggerated.
 float2 incoming=normalize(float2(1,.20));
 float2 entry=float2((.5*.035-.32)/.8660254,.035);
 float n0=1.49-.036*swParam_spread,n1=1.49+.036*swParam_spread;
 float2 er,dr,ev,dv;trace(entry,incoming,n0,er,dr);trace(entry,incoming,n1,ev,dv);
 // In this geometry both exit rays travel to the right; interpolate the fan
 // between their physically traced boundary lines at this screen X.
 float x=v.x;
 float yR=er.y+(x-er.x)*dr.y/max(dr.x,.01),yV=ev.y+(x-ev.x)*dv.y/max(dv.x,.01);
 float yHi=max(yR,yV),yLo=min(yR,yV),span=max(yHi-yLo,.001);
 float u=saturate((yHi-v.y)/span);
 float fanWidth=.006;
 float fan= smoothstep(yLo-fanWidth-aa,yLo-fanWidth+aa,v.y)*(1.0-smoothstep(yHi+fanWidth-aa,yHi+fanWidth+aa,v.y));
 float gate=smoothstep(min(er.x,ev.x)-aa,max(er.x,ev.x)+aa,x);
 float3 spectral=spectrum(u);
 // Keep the full visible spectrum in every preset; palettes affect glass and backdrop.
 float falloff=exp(-.43*max(x-er.x,0.0));
 rgb+=spectral*fan*gate*falloff*(.49+.24*exp(-span*3.0));
 rgb+=spectral*exp(-sq((v.y-(yLo+yHi)*.5)/max(span*.76+.022,.025)))*gate*falloff*.034;
 float incidentDist=abs(cross2(v-entry,incoming));
 float incidentGate=1.0-smoothstep(-aa,aa,dot(v-entry,incoming));
 float incident=beamLine(incidentDist,.0055,aa)*.88+exp(-sq(incidentDist/.016))*.12;
 rgb+=float3(.91,.96,1.0)*incident*incidentGate;
 float2 em,dm;trace(entry,incoming,1.49,em,dm);
 float internal=segmentDistance(v,entry,em);
 rgb+=float3(.84,.93,1.0)*(beamLine(internal,.0045,aa)*.60+exp(-sq(internal/.018))*.10);
 // Modest spectral glow inside the glass, without obscuring the edges.
 float insideFan=segmentDistance(v,entry,er)+segmentDistance(v,entry,ev);
 rgb+=glassTint*exp(-sq(insideFan/.065))*silhouette*.025;
 c=float4(saturate(rgb*swParam_brightness),1);
}
