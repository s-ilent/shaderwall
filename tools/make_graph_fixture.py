"""Generate deterministic local fixture assets and an intentionally unordered Shadertoy export."""
import json
import struct
import zlib
from pathlib import Path
import sys

def png(path,w,h,rows):
    def chunk(typ,data):return struct.pack('>I',len(data))+typ+data+struct.pack('>I',zlib.crc32(typ+data)&0xffffffff)
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(b''.join(b'\0'+bytes(r) for r in rows)))+chunk(b'IEND',b''))

def generate(d):
    d.mkdir(parents=True,exist_ok=True)
    # Top row red, bottom row black. vflip makes logical y=0 black.
    png(d/'stripe.png',2,2,[[255,0,0,255]*2,[0,0,0,255]*2])
    faces=[]
    for i in range(6):
        name=f'face{i}.png';faces.append(name);png(d/name,2,2,[[32*(i+1),16,64,255]*2]*2)
    def buf(ch,id):return {'channel':ch,'ctype':'buffer','id':id,'sampler':{'filter':'nearest','wrap':'clamp'}}
    def asset(ch,typ,src,**sampler):return {'channel':ch,'ctype':typ,'src':src,'sampler':sampler}
    def p(typ,name,code,inputs=(),id=None):return dict(type=typ,name=name,code=code,inputs=list(inputs),outputs=[] if id is None else [{'id':id,'channel':0}])
    a=p('buffer','Buffer A','''void mainImage(out vec4 c, vec2 p) {
    vec4 old=texelFetch(iChannel0,ivec2(p),0);
    c=vec4(old.r+0.125,p.x/iResolution.x,p.y/iResolution.y,2.0);
}''',[buf(0,10)],10)
    b=p('buffer','Buffer B','''void mainImage(out vec4 c, vec2 p) {
    vec4 a=texture(iChannel0,p/iResolution.xy);
    vec4 previous=texelFetch(iChannel1,ivec2(0),0);
    float prior=previous.r;
    float ok=(iDisplay.preview==1u && iDisplay.hdr==0u && iDisplay.whiteNits==80.0 && iDisplay.peakNits==80.0 && iDisplay.headroom==1.0 && iChannelResolution[0]==vec3(4,2,1) && iChannelResolution[1]==vec3(1,1,1) && previous.gba==vec3(0,0,1)) ? 1.0 : 0.0;
    c=vec4(a.r*ok,a.g,a.b,prior+0.25*a.a+0.125*iChannelTime[1]);
}''',[buf(0,10),buf(1,12)],11)
    cc=p('buffer','Buffer C','// @shaderwall format r16f\n// @shaderwall size 1 1\nvoid mainImage(out vec4 c, vec2 p){c=vec4(float(iFrame+1)*0.125,3,4,5);}',[],12)
    # D checks float-target mipmaps; its red value is the average of A's horizontal gradient.
    png(d/'srgb.png',1,1,[[128,128,128,255]])
    dd=p('buffer','Buffer D','// @shaderwall format rg16f\n// @shaderwall channel1 linear\nvoid mainImage(out vec4 c,vec2 p){c=vec4(textureLod(iChannel0,vec2(0.5),2.0).g,texelFetch(iChannel1,ivec2(0),0).r,0,1);}',[buf(0,10),asset(1,'texture','/fixture/srgb.png',filter='nearest',wrap='clamp')],13)
    dd['inputs'][0]['sampler']['filter']='mipmap'
    img=p('image','Image','''void mainImage(out vec4 c, vec2 p) {
    vec4 b=texelFetch(iChannel0,ivec2(p),0);
    int x=int(p.x),y=int(p.y);
    if(x<2) c=vec4(b.r,b.a,b.b,1);
    else if(x<4) {
        float stripe=texelFetch(iChannel1,ivec2(0,y%2),0).r;
        float mip=textureLod(iChannel1,vec2(0.25,1.25),1.0).r;
        float repeated=textureLod(iChannel1,vec2(0.25,1.75),0.0).r;
        bool ok=iDisplay.preview==1u&&iDisplay.headroom==1.0&&iChannelResolution[0]==vec3(8,4,1)&&iChannelResolution[1]==vec3(2,2,1)&&iChannelResolution[2]==vec3(2,2,1)&&iChannelResolution[3]==vec3(8,4,1)&&abs(iChannelTime[0]-iTime)<0.0001&&abs(texelFetch(iChannel3,ivec2(0),0).r-0.5)<0.001&&abs(texelFetch(iChannel3,ivec2(0),0).g-0.21586)<0.002;
        c=vec4(stripe,mip,ok?repeated:0.25,1);
    } else {
        int face=(x-4+4*y)%6;
        vec3 dirs[6]=vec3[6](vec3(1,0,0),vec3(-1,0,0),vec3(0,1,0),vec3(0,-1,0),vec3(0,0,1),vec3(0,0,-1));
        c=texture(iChannel2,dirs[face]);
    }
}''',[buf(0,11),asset(1,'texture','/fixture/stripe.png',filter='mipmap',wrap='repeat',vflip='true'),asset(2,'cubemap','/fixture/cube.png',filter='linear',wrap='clamp'),buf(3,13)])
    (d/'graph.json').write_text(json.dumps({'Shader':{'renderpass':[img,dd,cc,b,a]}},indent=2),encoding='utf-8')
    (d/'assets.json').write_text(json.dumps({'/fixture/stripe.png':'stripe.png','/fixture/cube.png':faces,'/fixture/srgb.png':'srgb.png'},indent=2),encoding='utf-8')
if __name__=='__main__':generate(Path(sys.argv[1]))
