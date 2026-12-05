"""Execute the shared shader mathematics as scalar float32 C++, not a GPU test."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import compile_shader as c

PRELUDE = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
using std::min; using std::max; using std::pow; using std::exp;
struct float3 {
    float r,g,b;
    float3(float r_,float g_,float b_):r(r_),g(g_),b(b_){}
};
float3 operator+(float3 a,float3 b){return {a.r+b.r,a.g+b.g,a.b+b.b};}
float3 operator-(float3 a,float3 b){return {a.r-b.r,a.g-b.g,a.b-b.b};}
float3 operator*(float3 a,float b){return {a.r*b,a.g*b,a.b*b};}
float3 operator/(float3 a,float b){return a*(1.f/b);}
float dot(float3 a,float3 b){return a.r*b.r+a.g*b.g+a.b*b.b;}
float clamp(float a,float lo,float hi){return std::clamp(a,lo,hi);}
float3 clamp(float3 a,float lo,float hi){return {clamp(a.r,lo,hi),clamp(a.g,lo,hi),clamp(a.b,lo,hi)};}
float smoothstep(float a,float b,float x){float t=clamp((x-a)/(b-a),0.f,1.f);return t*t*(3.f-2.f*t);}
float srgb(float x){return x<=.0031308f?12.92f*x:1.055f*pow(x,1.f/2.4f)-.055f;}
float3 swLinearToSRGB(float3 c){return {srgb(c.r),srgb(c.g),srgb(c.b)};}
struct {float whiteNits,peakNits;unsigned hdr;} iDisplay;
'''
TEST = r'''
static bool near(float a,float b,float e=.002f){return std::abs(a-b)<=e;}
static void bounds(float3 c,float peak){
    for(float x:{c.r,c.g,c.b}) assert(std::isfinite(x)&&x>=-.002f&&x<=peak+.002f);
}
static void check_pixel(float3 actual,float3 expected){
    assert(near(actual.r,expected.r,.01f)&&near(actual.g,expected.g,.01f)&&near(actual.b,expected.b,.01f));
}
int main(){
    // PQ reference points (ST 2084), matrix roundtrip and luminance preservation.
    assert(near(swGT7PQ(100),.508078f, .00001f));
    assert(near(swGT7PQ(1000),.751827f,.00001f));
    assert(near(swGT7InversePQ(swGT7PQ(100)),100,.015f));
    auto rt=swGT7To709(swGT7To2020({.1f,1.f,.3f}));
    assert(near(rt.r,.1f)&&near(rt.g,1.f)&&near(rt.b,.3f));
    unsigned count=0;
    for(float white:{1.f,80.f,100.f,200.f,400.f}) for(float h:{1.f,1.5f,2.5f,5.f,20.f}){
        iDisplay={white,white*h,1};
        float prev=0;
        for(unsigned n=0;n<=2048;++n){
            float x=n*.02f;
            auto m=swMapHDR({x,x,x});
            assert(near(m.r,m.g)&&near(m.g,m.b));
            assert(m.r>=prev-.0001f&&m.r<=h+.002f);
            if(n==0) assert(near(m.r,0));
            if(n==50&&h>=2.5f) assert(near(m.r,1));
            prev=m.r;++count;
        }
        for(float r:{0.f,.01f,.2f,1.f,4.f,16.f,100.f})
        for(float g:{0.f,.01f,.2f,1.f,4.f,16.f,100.f})
        for(float b:{0.f,.01f,.2f,1.f,4.f,16.f,100.f}){
            auto m=swGT7To2020(swMapHDR({r,g,b}));bounds(m,h);++count;
        }
    }
    iDisplay={80,80,0};
    for(float r:{-1.f,0.f,.01f,.2f,1.f,4.f,16.f,100.f})
    for(float g:{-1.f,0.f,.01f,.2f,1.f,4.f,16.f,100.f})
    for(float b:{-1.f,0.f,.01f,.2f,1.f,4.f,16.f,100.f}){
        auto m=swPresentHDR({r,g,b});bounds(m,1);++count;
        iDisplay={200,200,0}; auto n=swPresentHDR({r,g,b});
        assert(near(m.r,n.r)&&near(m.g,n.g)&&near(m.b,n.b));iDisplay={80,80,0};
    }
    check_pixel(swPresentHDR({.25f,.5f,.1f}),{.537052f,.734703f,.345358f});
    check_pixel(swPresentHDR({1,4,-.25f}),{1,1,1});
    iDisplay={200,1000,1};
    check_pixel(swPresentHDR({2.5f,-.25f,1}),{6.23667f,-.005279f,2.49392f});
    check_pixel(swPresentHDR({2.5f,-.25f,.5f}),{6.23236f,-.006094f,1.24609f});
    check_pixel(swPresentHDR({12.5f,-.25f,1}),{19.1914f,1.05396f,2.59058f});
    check_pixel(swPresentHDR({12.5f,-.25f,.5f}),{19.2823f,1.00375f,1.65553f});
    iDisplay={100,1000,1};
    check_pixel(swPresentHDR({5,-.5f,1}),{6.23236f,-.006094f,1.24609f});
    std::cout<<"PASS: "<<count<<" neutral/colour cases; PQ, matrices, peak, reference white, virtual SDR\n";
}
'''

def main():
    # Remove the GLSL type macro and use float literals as in GPU arithmetic.
    body=c.gt7_library().replace('#define float3 vec3','').replace('#undef float3','')
    body=re.sub(r'(?<![\w.])(?:\d+\.\d*|\.\d+)(?:[eE][+-]?\d+)?(?![\w.])',lambda m:m.group()+'f',body)
    # Shader swizzles are also aliases of the RGB components.
    body=re.sub(r'\b([uv])\.([xyz])\b',lambda m:m[1]+'.'+dict(x='r',y='g',z='b')[m[2]],body)
    with tempfile.TemporaryDirectory() as temp:
        source=Path(temp)/'test.cpp'; source.write_text(PRELUDE+body+TEST)
        exe=Path(temp)/('test.exe' if os.name=='nt' else 'test')
        if os.name=='nt':
            subprocess.run(['cl','/nologo','/std:c++17','/EHsc','/O2',str(source),'/Fe:'+str(exe)],cwd=temp,check=True)
        else:
            subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-fsanitize=undefined',str(source),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)

if __name__=='__main__':main()
