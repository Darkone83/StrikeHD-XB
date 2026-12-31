// PC-only stand-in for the Direct3D 8 calls used in video.cpp. It rasterizes
// axis-aligned quads with pixel centres at whole coordinates, the convention
// behind the -0.5 vertex offset, and checks object lifetimes.
#pragma once
#include <cassert>
#include <cmath>
#include <cstring>
#include <vector>
using DWORD=unsigned; using UINT=unsigned; using HRESULT=int; using D3DFORMAT=unsigned;
#define FAILED(x) ((x)<0)
#define SUCCEEDED(x) ((x)>=0)
#define ZeroMemory(p,n) std::memset(p,0,n)
enum { FALSE=0,TRUE=1 };
enum { XC_VIDEO_FLAGS_WIDESCREEN=1,XC_VIDEO_FLAGS_HDTV_720p=2,XC_VIDEO_FLAGS_HDTV_480p=8,XC_VIDEO_FLAGS_PAL_60Hz=64 };
enum { XC_VIDEO_STANDARD_NTSC_M=1,XC_VIDEO_STANDARD_PAL_I=3 };
enum { D3DFMT_A8R8G8B8=6,D3DFMT_X8R8G8B8=7 };
enum { D3DPOOL_DEFAULT,D3DPOOL_MANAGED };
enum { D3DUSAGE_RENDERTARGET=1,D3DCLEAR_TARGET=1,D3D_SDK_VERSION=0,D3DDEVTYPE_HAL=1,
       D3DCREATE_HARDWARE_VERTEXPROCESSING=1,D3DSWAPEFFECT_DISCARD=1,D3DMULTISAMPLE_NONE=0,
       D3DPRESENT_INTERVAL_ONE=1,D3DPRESENTFLAG_WIDESCREEN=16,D3DPRESENTFLAG_INTERLACED=32,
       D3DPRESENTFLAG_PROGRESSIVE=64,D3DPT_TRIANGLELIST=4 };
enum { D3DFVF_XYZRHW=1,D3DFVF_DIFFUSE=2,D3DFVF_TEX1=0x100,D3DFVF_TEX4=0x400 };
enum { D3DRS_CULLMODE,D3DRS_LIGHTING,D3DRS_ZENABLE,D3DRS_ALPHABLENDENABLE,D3DRS_SRCBLEND,D3DRS_DESTBLEND,
       D3DRS_ALPHATESTENABLE,D3DRS_ALPHAFUNC,D3DRS_ALPHAREF };
enum { D3DCMP_GREATEREQUAL=7 };
enum { D3DCULL_NONE,D3DBLEND_SRCALPHA,D3DBLEND_INVSRCALPHA };
enum { D3DTSS_COLOROP,D3DTSS_COLORARG1,D3DTSS_COLORARG2,D3DTSS_ALPHAOP,D3DTSS_ALPHAARG1,D3DTSS_ALPHAARG2,
       D3DTSS_ADDRESSU,D3DTSS_ADDRESSV,D3DTSS_MINFILTER,D3DTSS_MAGFILTER,D3DTSS_MIPFILTER };
enum { D3DTOP_DISABLE,D3DTOP_MODULATE,D3DTOP_SELECTARG1,D3DTOP_SELECTARG2 };
enum { D3DTA_TEXTURE,D3DTA_DIFFUSE,D3DTA_CURRENT };
enum { D3DTADDRESS_CLAMP,D3DTADDRESS_WRAP };
enum { D3DTEXF_NONE,D3DTEXF_POINT,D3DTEXF_LINEAR };
struct D3DPRESENT_PARAMETERS {
    unsigned BackBufferWidth,BackBufferHeight,BackBufferFormat,BackBufferCount,MultiSampleType,SwapEffect;
    unsigned EnableAutoDepthStencil,Flags,FullScreen_RefreshRateInHz,FullScreen_PresentationInterval;
};
struct D3DPIXELSHADERDEF {
    DWORD PSAlphaInputs[8],PSFinalCombinerInputsABCD,PSFinalCombinerInputsEFG,PSConstant0[8],PSConstant1[8];
    DWORD PSAlphaOutputs[8],PSRGBInputs[8],PSCompareMode,PSFinalCombinerConstant0,PSFinalCombinerConstant1;
    DWORD PSRGBOutputs[8],PSCombinerCount,PSTextureModes,PSDotMapping,PSInputTexture;
    DWORD PSC0Mapping,PSC1Mapping,PSFinalCombinerConstants;
};
struct D3DLOCKED_RECT { int Pitch; void *pBits; };
namespace host {
inline DWORD flags,standard,reject; // reject: bit 0 720p, 1 480p, 2 all interlaced
inline bool noScaler,noLinear,badPitch,noShader;
inline double leastMargin=1; // Smallest nonzero alpha written by a shader.
inline int live,draws,targetSwitches;
inline unsigned clock;
}
inline DWORD XGetVideoFlags(){return host::flags;}
inline DWORD XGetVideoStandard(){return host::standard;}
inline DWORD GetTickCount(){return host::clock;}
struct IDirect3DSurface8 {
    int w,h,pitch,refs=1; std::vector<unsigned> px;
    IDirect3DSurface8(int a,int b,int p,unsigned c):w(a),h(b),pitch(p),px(p*b,c){++host::live;}
    void Release(){assert(refs>0);if(!--refs){--host::live;delete this;}}
};
struct IDirect3DTexture8 {
    IDirect3DSurface8 *s; bool linear,target,locked=false; int refs=1;
    IDirect3DTexture8(int w,int h,bool l,bool t):linear(l),target(t) {
        // Poison every texel. Any read outside the picture shows up magenta.
        s=new IDirect3DSurface8(w,h,l?(w+15)/16*16:w,0xffff00ff);
    }
    HRESULT LockRect(int,D3DLOCKED_RECT *r,void*,int){
        assert(!locked);locked=true;r->pBits=s->px.data();
        r->Pitch=host::badPitch&&linear?64:s->pitch*4;return 0;}
    void UnlockRect(int){assert(locked);locked=false;}
    HRESULT GetSurfaceLevel(int,IDirect3DSurface8 **o){++s->refs;*o=s;return 0;}
    void Release(){if(!--refs){s->Release();delete this;}}
};
// Register combiner interpreter. Input mappings, output scaling, the order of
// reads and writes, and final combiner defaults follow Xemu's psh.c. Values
// keep eight fractional bits plus sign, like the hardware registers.
struct Combiners {
    double reg[16][4];
    static double keep(double v){v=v<-1?-1:v>1?1:v;return std::floor(v*256+.5)/256;}
    double read(unsigned code,int channel,bool alpha) const {
        const double *r=reg[code&15];
        double x=code&16?r[3]:alpha?r[2]:r[channel], p=x<0?0:x;
        assert((code&15)!=14&&(code&15)!=15&&(code&15)!=6&&(code&15)!=7);
        switch(code&0xe0){case 0:return p;case 0x20:return 1-p;case 0x40:return 2*p-1;case 0x60:return 1-2*p;
            case 0x80:return p-.5;case 0xa0:return .5-p;case 0xc0:return x;default:return -x;}}
    void write(unsigned r,int c,double v){if(r&15){assert((r&15)>=4);reg[r&15][c]=keep(v);}}
    void run(const D3DPIXELSHADERDEF& d,const double tex[4][4],double out[4]) {
        std::memset(reg,0,sizeof reg);
        for(int t=0;t<4;++t)for(int c=0;c<4;++c)reg[8+t][c]=tex[t][c]/255;
        reg[12][3]=reg[8][3];
        const int n=d.PSCombinerCount&255;assert(n>0&&n<=8);
        for(int s=0;s<n;++s){
            // The color and alpha halves of a stage read before either writes.
            const DWORD ci=d.PSRGBInputs[s],co=d.PSRGBOutputs[s],ai=d.PSAlphaInputs[s],ao=d.PSAlphaOutputs[s];
            double ab[4],cd[4];
            for(int c=0;c<3;++c){ab[c]=read(ci>>24,c,false)*read(ci>>16&255,c,false);cd[c]=read(ci>>8&255,c,false)*read(ci&255,c,false);}
            ab[3]=read(ai>>24,2,true)*read(ai>>16&255,2,true);cd[3]=read(ai>>8&255,2,true)*read(ai&255,2,true);
            const unsigned f=co>>12;
            if(f&3)assert(!(co>>8&15)); // A dot product has no valid sum.
            if(f&2)ab[0]=ab[1]=ab[2]=ab[0]+ab[1]+ab[2];
            if(f&1)cd[0]=cd[1]=cd[2]=cd[0]+cd[1]+cd[2];
            auto scale=[](unsigned m){assert(!(m&8)&&!(m&4));return (m&0x30)==0x10?2.:(m&0x30)==0x20?4.:(m&0x30)==0x30?.5:1.;};
            const double k=scale(f),ka=scale(ao>>12);
            for(int c=0;c<3;++c){write(co>>4&15,c,ab[c]*k);write(co&15,c,cd[c]*k);write(co>>8&15,c,(ab[c]+cd[c])*k);}
            if(f&0x80)write(co>>4&15,3,ab[2]*k);
            if(f&0x40)write(co&15,3,cd[2]*k);
            write(ao>>4&15,3,ab[3]*ka);write(ao&15,3,cd[3]*ka);write(ao>>8&15,3,(ab[3]+cd[3])*ka);}
        const DWORD m=d.PSFinalCombinerInputsABCD,e=d.PSFinalCombinerInputsEFG;
        for(int c=0;c<3;++c){double a=read(m>>24,c,false);out[c]=(a*read(m>>16&255,c,false)+(1-a)*read(m>>8&255,c,false)+read(m&255,c,false))*255;}
        out[3]=read(e>>8&255,2,true)*255;
        for(int c=0;c<4;++c)out[c]=out[c]<0?0:out[c]>255?255:out[c];}
};
struct IDirect3DDevice8 {
    IDirect3DSurface8 *back,*rt; IDirect3DTexture8 *tex[4]={};
    unsigned tss[4][16]={},rs[16]={},fvf=0,shader=0; D3DPIXELSHADERDEF def; bool scene=false;
    IDirect3DDevice8(int w,int h){back=new IDirect3DSurface8(w,h,w,0xffff00ff);rt=back;}
    void Release(){assert(!shader||shader==~0u);back->Release();delete this;}
    void SetRenderState(int n,unsigned v){rs[n]=v;}
    void SetTextureStageState(int t,int n,unsigned v){tss[t][n]=v;}
    void SetVertexShader(unsigned v){fvf=v;}
    void SetTexture(int t,IDirect3DTexture8 *p){tex[t]=p;}
    HRESULT CreatePixelShader(const D3DPIXELSHADERDEF *p,DWORD *h){
        if(host::noShader){*h=0;return -1;}def=*p;*h=77;++host::live;return 0;}
    void DeletePixelShader(DWORD h){assert(h==77&&!shader);--host::live;}
    void SetPixelShader(DWORD h){assert(!h||h==77);shader=h;}
    void BeginScene(){assert(!scene);scene=true;}
    void EndScene(){assert(scene);scene=false;}
    void Present(void*,void*,void*,void*){
        assert(!scene&&rt==back&&!shader&&!rs[D3DRS_ALPHATESTENABLE]&&!tss[1][D3DTSS_COLOROP]);
        for(auto *t:tex)assert(!t);}
    HRESULT CreateTexture(int w,int h,int,int usage,unsigned f,int,IDirect3DTexture8 **o){
        const bool lin=f==0x1e||f==0x12;
        if((usage&&host::noScaler)||(lin&&!usage&&host::noLinear)){*o=nullptr;return -1;}
        assert(lin||(!(w&(w-1))&&!(h&(h-1)))); assert(w<=4096&&h<=4096);
        *o=new IDirect3DTexture8(w,h,lin,usage!=0);return 0;}
    HRESULT GetRenderTarget(IDirect3DSurface8 **o){++rt->refs;*o=rt;return 0;}
    HRESULT SetRenderTarget(IDirect3DSurface8 *s,void*){++host::targetSwitches;rt=s;return 0;}
    void Clear(int,void*,int,unsigned c,float,int){for(auto& p:rt->px)p=c;}
    unsigned fetch(int t,int x,int y) const {
        const IDirect3DSurface8& s=*tex[t]->s;
        auto fold=[&](int v,int n,int mode){
            if(tss[t][mode]==D3DTADDRESS_WRAP){assert(!tex[t]->linear);return (v%n+n)%n;}
            return v<0?0:v>=n?n-1:v;};
        return s.px[fold(y,s.h,D3DTSS_ADDRESSV)*s.pitch+fold(x,s.w,D3DTSS_ADDRESSU)];}
    void sample(int t,double u,double v,double out[4]) const {
        if(!tex[t]->linear){u*=tex[t]->s->w;v*=tex[t]->s->h;}
        if(tss[t][D3DTSS_MAGFILTER]==D3DTEXF_POINT){
            unsigned c=fetch(t,(int)std::floor(u+1e-4),(int)std::floor(v+1e-4));
            for(int i=0;i<3;++i)out[i]=c>>(16-8*i)&255;out[3]=c>>24;return;}
        u-=.5;v-=.5;int x=(int)std::floor(u),y=(int)std::floor(v);double a=u-x,b=v-y;
        // Real hardware has 8 fractional bits. Drop weights below that.
        a=std::floor(a*256+.5)/256;b=std::floor(b*256+.5)/256;
        for(int i=0;i<4;++i)out[i]=0;
        for(int j=0;j<2;++j)for(int k=0;k<2;++k){double w=(k?a:1-a)*(j?b:1-b);if(!w)continue;
            unsigned c=fetch(t,x+k,y+j);for(int i=0;i<3;++i)out[i]+=w*(c>>(16-8*i)&255);out[3]+=w*(c>>24);}}
    static double op(unsigned o,double a,double b){return o==D3DTOP_SELECTARG1?a:o==D3DTOP_SELECTARG2?b:a*b/255;}
    void DrawPrimitiveUP(int,int n,const void *data,int stride){
        struct Head{float x,y,z,rhw;DWORD c;};
        const int sets=fvf&D3DFVF_TEX4?4:1;
        assert(scene&&tex[0]&&stride==(int)sizeof(Head)+8*sets&&!(n&1));++host::draws;
        for(auto *t:tex)assert(!t||(t->s!=rt&&!t->locked));
        auto at=[&](int i){return (const Head*)((const char*)data+i*stride);};
        for(int t=0;t<n/2*6;t+=6){const Head& a=*at(t);const Head& d=*at(t+5);
            const float *ta=(const float*)(&a+1),*td=(const float*)(&d+1);
            int x0=(int)std::ceil(a.x),x1=(int)std::ceil(d.x),y0=(int)std::ceil(a.y),y1=(int)std::ceil(d.y);
            if(x0<0)x0=0;if(y0<0)y0=0;if(x1>rt->w)x1=rt->w;if(y1>rt->h)y1=rt->h;
            for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
                double c[4][4]={},o[4];
                for(int i=0;i<4;++i)if(tex[i]&&i<sets)
                    sample(i,ta[2*i]+(td[2*i]-ta[2*i])*(x-a.x)/(d.x-a.x),ta[2*i+1]+(td[2*i+1]-ta[2*i+1])*(y-a.y)/(d.y-a.y),c[i]);
                if(shader){Combiners k;k.run(def,c,o);
                    if(o[3]>.5&&o[3]/255<host::leastMargin&&o[3]/255>.3)host::leastMargin=o[3]/255;}
                else {
                    for(int i=0;i<4;++i){double df=i<3?a.c>>(16-8*i)&255:a.c>>24;
                        o[i]=op(tss[0][i<3?D3DTSS_COLOROP:D3DTSS_ALPHAOP],c[0][i],df);}
                    if(tss[1][D3DTSS_COLOROP])for(int i=0;i<4;++i)
                        o[i]=op(tss[1][i<3?D3DTSS_COLOROP:D3DTSS_ALPHAOP],c[1][i],o[i]);}
                if(rs[D3DRS_ALPHATESTENABLE]&&o[3]<rs[D3DRS_ALPHAREF])continue;
                unsigned& p=rt->px[y*rt->pitch+x];double al=rs[D3DRS_ALPHABLENDENABLE]?o[3]/255:1;
                unsigned r=(unsigned)(o[3]+.5)<<24;
                for(int i=0;i<3;++i){int b=16-8*i;r|=(unsigned)(o[i]*al+(p>>b&255)*(1-al)+.5)<<b;}
                if(rt==back)r|=0xff000000u;
                p=r;}}}
};
struct IDirect3D8 {
    HRESULT CreateDevice(int,int,void*,int,D3DPRESENT_PARAMETERS *p,IDirect3DDevice8 **o){
        const bool prog=(p->Flags&D3DPRESENTFLAG_PROGRESSIVE)!=0;
        const unsigned bit=!prog?4:p->BackBufferHeight==720?1:2;
        assert(prog!=((p->Flags&D3DPRESENTFLAG_INTERLACED)!=0));
        if(host::reject&bit){p->BackBufferWidth=0;return -1;}
        *o=new IDirect3DDevice8(p->BackBufferWidth,p->BackBufferHeight);return 0;}
    void Release(){delete this;}
};
inline IDirect3D8 *Direct3DCreate8(int){return new IDirect3D8;}
