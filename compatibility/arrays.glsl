float helper(float x){return sin(x)*.5+.5;}
void mainImage(out vec4 c,in vec2 p){
    float v[4]=float[4](.01,.025,.04,.08);
    int n=int(mod(floor(p.x/16.),4.));
    float s=0.; for(int j=0;j<4;++j)s+=v[(n+j)%4]*helper(float(j)+iTime);
    c=vec4(vec3(s),1.);
}
