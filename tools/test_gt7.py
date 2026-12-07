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
#include <vector>
#include <random>
#include <utility>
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
struct TestDisplay {
    float whiteNits=0,peakNits=0; unsigned hdr=0, _encoding=0;
    TestDisplay()=default;
    TestDisplay(float w,float p,unsigned h,unsigned encoding=0):whiteNits(w),peakNits(p),hdr(h),_encoding(h?2u:encoding){}
} iDisplay;
'''
TEST = r'''
static bool near(float a,float b,float e=.002f){return std::abs(a-b)<=e;}
static void bounds(float3 c,float peak){
    for(float x:{c.r,c.g,c.b}) assert(std::isfinite(x)&&x>=-.002f&&x<=peak+.002f);
}
static void check_pixel(float3 actual,float3 expected){
    assert(near(actual.r,expected.r,.01f)&&near(actual.g,expected.g,.01f)&&near(actual.b,expected.b,.01f));
}
// Model half-float texture storage and trilinear interpolation on the CPU.
// GPU sampler precision and shader transcendentals still require WARP validation.
static float half_round(float x) {
    if(x==0) return 0;
    int exponent; std::frexp(std::abs(x), &exponent);
    float step=std::ldexp(1.f,std::max(-24,exponent-11));
    return std::nearbyint(x/step)*step;
}
// Independent fixed sampling domain, not biased by the LUT's chosen shaper.
static float sample_input(float q,float white) {
    return (std::exp2(q*std::log2(1.f+10000.f/(white*.01f)))-1.f)*.01f;
}
static void test_lut(bool wide) {
    constexpr int N=SW_LUT_SIZE;
    unsigned total=0;
    for(auto target:{decltype(iDisplay){80,80,0}, {200,1000,1}, {80,400,1}, {400,400,1}, {80,10000,1}}) {
        iDisplay=target;
        const float white=swLutWhite(),peak=swLutPeak();
        std::vector<float3> table;
        table.reserve(N*N*N);
        for(int z=0;z<N;++z) for(int y=0;y<N;++y) for(int x=0;x<N;++x) {
            auto c=swGT7PreMapDomain({swLutUnshape(x/float(N-1),white),swLutUnshape(y/float(N-1),white),swLutUnshape(z/float(N-1),white)},white,peak,wide)/peak;
            table.emplace_back(half_round(c.r),half_round(c.g),half_round(c.b));
        }
        auto lookup=[&](float3 c) {
            float a=swLutShape(c.r,white)*(N-1),b=swLutShape(c.g,white)*(N-1),e=swLutShape(c.b,white)*(N-1);
            int x=std::min(int(a),N-2),y=std::min(int(b),N-2),z=std::min(int(e),N-2);
            float3 out{0,0,0};
            for(int k=0;k<2;++k) for(int j=0;j<2;++j) for(int l=0;l<2;++l)
                out=out+table[((z+k)*N+y+j)*N+x+l]*((l?a-x:1-a+x)*(j?b-y:1-b+y)*(k?e-z:1-e+z));
            return swGT7Finish(out*peak,white,peak);
        };
        auto metric=[&](float3 c) { return target.hdr?swGT7To2020(c)/(peak/white):swGT7Encode(c); };
        std::mt19937 rng(42);
        std::uniform_real_distribution<float> u(0,1);
        std::vector<float> errors;
        for(int i=0;i<60000;++i) {
            float3 c{sample_input(u(rng),white),sample_input(u(rng),white),sample_input(u(rng),white)};
            if(i<2000) { float v=sample_input(i/1999.f,white); c={v,v,v}; }
            auto out=metric(lookup(c)),ref=metric(wide ? swGT7Finish(swGT7PreMapDomain(c,white,peak,true),white,peak) : swMapHDR(c));
            bounds(out,1.f);
            errors.push_back(std::max({std::abs(out.r-ref.r),std::abs(out.g-ref.g),std::abs(out.b-ref.b)}));
        }
        std::sort(errors.begin(),errors.end());
        const float p99=errors[errors.size()*99/100];
        std::cout<<"previous 97-cube error budget: "<<(errors.back()<.012f && p99<.0045f?"PASS":"NOT MET")<<"; ";
        // Compact-LUT regression budget, not a visual acceptance threshold.
        // Retain the tighter high-resolution comparison above to make the
        // approximation cost visible rather than hiding it.
        if (!wide) assert(errors.back()<.035f && p99<.015f);
        else if (target.hdr) assert(errors.back()<.04f && p99<.012f);
        else assert(errors.back()<.11f && p99<.02f); // provisional wide-gamut SDR regression bound, not visual acceptance
        auto black=lookup({0,0,0});assert(near(black.r,0,.000001f)&&near(black.g,0,.000001f)&&near(black.b,0,.000001f));
        if(target.hdr && target.peakNits/target.whiteNits>=2.5f) {
            auto w=lookup({1,1,1});assert(near(w.r,1,.004f)&&near(w.g,1,.004f)&&near(w.b,1,.004f));
        }
        std::cout<<(wide?"Rec.2020":"Rec.709")<<" LUT "<<white<<"/"<<peak<<" nits: max="<<errors.back()<<" p99="<<p99<<"\n";
        total+=static_cast<unsigned>(errors.size());
    }
    std::cout<<"PASS: "<<total<<" LUT comparisons (FP16 storage model)\n";
}
int main(){
    // PQ reference points (ST 2084), matrix roundtrip and luminance preservation.
    assert(near(swGT7PQ(100),.508078f, .00001f));
    assert(near(swGT7PQ(1000),.751827f,.00001f));
    assert(near(swGT7InversePQ(swGT7PQ(100)),100,.015f));
    auto p3White=swP3To2020({1,1,1});
    assert(near(p3White.r,1)&&near(p3White.g,1)&&near(p3White.b,1));
    auto p3Red=swP3LutInput({1,0,0},1); bounds(p3Red,1);
    assert(near(p3Red.r,.753833f,.005f));
    // A saturated Rec.2020 primary must not be interpreted as Rec.709.
    iDisplay={200,1000,1};
    auto wideRed=swGT7Finish(swGT7PreMapDomain({1,0,0},200,1000,true),200,1000);
    assert(wideRed.r>1.5f && wideRed.g<0 && wideRed.b<0);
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
    // WCG maps to SDR luminance, but keeps signed Rec.709 components for DWM.
    iDisplay={80,80,0,1};
    assert(swLutWhite()==250.f && swLutPeak()==250.f);
    auto wcg=swGT7Finish(swGT7PreMapDomain({1,0,0},250,250,true),250,250);
    auto enc=swGT7Encode(wcg);
    assert(enc.r>1 && enc.g<0 && enc.b<0);
    bounds(swGT7To2020(enc),1.f);
    check_pixel(swGT7Encode({.214041f,.5f,.0f}),{.214041f,.5f,.0f});
    iDisplay={80,80,0};
    auto narrow=swGT7Encode(swGT7Finish(swGT7PreMapDomain({1,0,0},250,250,true),250,250));
    bounds(narrow,1.f);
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
    // Same mapped values, different transport: compare decoded PQ to linear
    // Rec.2020 nits (including signed Rec.709 wide-gamut colours).
    unsigned pqCases=0;
    for(float white:{80.f,100.f,200.f,400.f}) {
        iDisplay={white,1000,1};
        iDisplay._encoding=3;
        auto neutral=swPresentPQ({1,1,1});
        assert(near(neutral.r,swGT7PQ(white),.00001f));
        if(white==200.f) assert(near(neutral.r,.579133f,.00002f));
        for(float r:{0.f,.01f,.2f,1.f,4.f,16.f,100.f})
        for(float g:{0.f,.01f,.2f,1.f,4.f,16.f,100.f})
        for(float b:{0.f,.01f,.2f,1.f,4.f,16.f,100.f}) {
            const auto mapped=swMapHDR({r,g,b});
            const auto code=swGT7Encode(mapped);
            const auto nits=clamp(swGT7To2020(mapped)*white,0,10000);
            bounds(code,1);
            // Independent ST 2084 inverse, with the quantized RGB10 code.
            for(auto pair:{std::pair<float,float>{code.r,nits.r},{code.g,nits.g},{code.b,nits.b}}) {
                double q=std::round(pair.first*1023.0)/1023.0;
                double v=std::pow(q,1.0/(2523.0/32.0));
                double decoded=10000.0*std::pow(std::max(v-3424.0/4096.0,0.0)/(2413.0/128.0-2392.0/128.0*v),1.0/(2610.0/16384.0));
                assert(std::abs(decoded-pair.second)<=.012*pair.second+.01);
                ++pqCases;
            }
        }
    }
    std::cout<<"PASS: "<<pqCases<<" packed 10-bit PQ channel comparisons\n";
    // Check inverse shaper, endpoints and the reference-white lattice anchor.
    for(float w:{1.f,80.f,200.f,400.f,10000.f}) for(float h:{1.f,2.5f,5.f,125.f}) {
        iDisplay={w,std::min(w*h,10000.f),1};
        for(int j=0;j<=1024;++j) {
            float q=j/1024.f;
            assert(near(swLutShape(swLutUnshape(q,w),w),q,.00005f));
            assert(near(swLutShapeQuartic(swLutUnshapeQuartic(q,w),w),q,.00005f));
        }
        float grid=swLutShape(1,w)*(SW_LUT_SIZE-1);
        assert(near(grid,std::round(grid),.0001f));
        grid=swLutShapeQuartic(1,w)*(SW_LUT_SIZE-1);
        assert(near(grid,std::round(grid),.0001f));
    }
    test_lut(false);
    test_lut(true);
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
