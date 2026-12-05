// Validation fixture: deterministic 8 x 4 target, time=2, dt=0.05, frame=7.
void mainImage(out vec4 c, in vec2 p) {
    bool ok = iResolution == vec3(8.,4.,1.) && iTime == 2. &&
        abs(iTimeDelta-0.05)<0.00001 && iFrame==7 && abs(iFrameRate-20.)<0.001 &&
        iDate==vec4(2026.,11.,4.,3600.) && iMouse==vec4(0.) &&
        iDisplay.whiteNits==200. && iDisplay.peakNits==1000. && iDisplay.headroom==5. &&
        iDisplay.hdr==1u && iDisplay.preview==0u && iSampleRate==0. && iChannelTime[2]==0. && iChannelResolution[3]==vec3(0.);
    c = ok ? vec4(p/iResolution.xy, 0.5, 1.) : vec4(1.,0.,1.,1.);
}
