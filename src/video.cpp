// Device setup, mode fallback, swizzle and quad submission adapted from
// Darkone83/PokeRBXB pbrb_video.cpp and pbrb_texture.cpp (GPL-3.0).
#include <xtl.h>
#include <xgraphics.h>
#include <string.h>
#include "platform.h"
#include "edge_shader.h"
// Same linear texture format as XbTyrian and OpenJazzXB.
#ifndef D3DFMT_LIN_X8R8G8B8
#define D3DFMT_LIN_X8R8G8B8 ((D3DFORMAT)0x0000001e)
#endif
#ifndef D3DFMT_LIN_A8R8G8B8
#define D3DFMT_LIN_A8R8G8B8 ((D3DFORMAT)0x00000012)
#endif
#ifndef STRIKE_ALLOW_720P
#define STRIKE_ALLOW_720P 1
#endif
namespace xb {
static IDirect3D8* g_d3d;
static IDirect3DDevice8* g_dev;
static IDirect3DTexture8* textures[2];
static IDirect3DTexture8* atlas;
// Holds the whole-number enlargement of the current picture. Only the linear
// path with a filter other than Pixels uses it.
static IDirect3DTexture8* scaler;
static int scalerW, scalerH;
// HD edges, entirely on the GPU. corners holds the four candidate corner
// images. doubled receives the finished picture at twice the resolution.
// stipple keeps one output pixel in every two by two block.
static IDirect3DTexture8 *corners, *doubled, *stipple;
static DWORD edgeShader;
static unsigned edgedPicture;
enum { SourceW=448, SourceH=232 }; // Leaves room for one repeated edge texel.
static unsigned indexNext;
// One key describes the currently displayed texture. A producer revision
// identifies VRAM only. Check every other source independently so palette
// fades, scroll changes, mode switches and width changes still redraw.
struct PictureKey {
    unsigned revision, width;
    unsigned char reg[32];
    unsigned short cram[64], vsram[40];
    bool matches(const DSFrame &f) const {
        return revision && revision==f.revision && width==f.width &&
               !memcmp(reg,f.reg,sizeof reg) && !memcmp(cram,f.cram,sizeof cram) &&
               !memcmp(vsram,f.vsram,sizeof vsram);
    }
    void save(const DSFrame &f) {
        revision=f.revision;
        width=f.width;
        memcpy(reg,f.reg,sizeof reg);
        memcpy(cram,f.cram,sizeof cram);
        memcpy(vsram,f.vsram,sizeof vsram);
    }
};
static PictureKey displayed;
// Identifies the enlargement already in the scaler. A repeated refresh with
// the same picture and geometry skips that pass.
struct ScaledKey {
    unsigned picture;
    bool edges;
    int kx, ky;
};
static ScaledKey scaled;
static unsigned pictureCount;
static bool linear;
static int g_sw, g_sh;
static const char* g_mode;
static bool widescreen;
struct V { float x, y, z, rhw; DWORD c; float u, v; };
#define STRIKE_FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

static HRESULT TryDevice(D3DPRESENT_PARAMETERS* pp) {
    HRESULT hr = g_d3d->CreateDevice(0, D3DDEVTYPE_HAL, NULL, D3DCREATE_HARDWARE_VERTEXPROCESSING, pp, &g_dev);
    if (FAILED(hr) && g_dev) { g_dev->Release(); g_dev = NULL; }
    return hr;
}
// Try the modes the dashboard allows, from best to safest. A cable or
// encoder that rejects one mode moves on to the next instead of failing.
static int setupDevice() {
    if (g_dev) return 1;
    const DWORD f = XGetVideoFlags(), s = XGetVideoStandard();
    const bool pal50 = s == XC_VIDEO_STANDARD_PAL_I && !(f & XC_VIDEO_FLAGS_PAL_60Hz);
    const DWORD shape = (f & XC_VIDEO_FLAGS_WIDESCREEN) ? D3DPRESENTFLAG_WIDESCREEN : 0;
    const struct { bool allowed; UINT w, h, hz; DWORD flags; const char *name; } modes[] = {
        { STRIKE_ALLOW_720P && (f & XC_VIDEO_FLAGS_HDTV_720p), 1280, 720, 60,
          D3DPRESENTFLAG_PROGRESSIVE | D3DPRESENTFLAG_WIDESCREEN, "720P" },
        { (f & XC_VIDEO_FLAGS_HDTV_480p) != 0, 640, 480, 60,
          D3DPRESENTFLAG_PROGRESSIVE | shape, "480P" },
        { pal50, 640, 576, 50, D3DPRESENTFLAG_INTERLACED | shape, "576I" },
        { !pal50, 640, 480, 60, D3DPRESENTFLAG_INTERLACED | shape, "480I" },
    };
    g_d3d = Direct3DCreate8(D3D_SDK_VERSION);
    if (!g_d3d) return 0;
    for (unsigned i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        if (!modes[i].allowed) continue;
        // CreateDevice can modify this structure, so rebuild it every time.
        D3DPRESENT_PARAMETERS pp;
        ZeroMemory(&pp, sizeof(pp));
        pp.BackBufferFormat = D3DFMT_X8R8G8B8;
        pp.BackBufferCount = 1;
        pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
        pp.EnableAutoDepthStencil = FALSE;
        pp.MultiSampleType = D3DMULTISAMPLE_NONE;
        pp.FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_ONE;
        pp.BackBufferWidth = modes[i].w; pp.BackBufferHeight = modes[i].h;
        pp.FullScreen_RefreshRateInHz = modes[i].hz;
        pp.Flags = modes[i].flags;
        if (FAILED(TryDevice(&pp))) continue;
        g_sw = (int)modes[i].w; g_sh = (int)modes[i].h;
        g_mode = modes[i].name;
        widescreen = (modes[i].flags & D3DPRESENTFLAG_WIDESCREEN) != 0;
        g_dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        g_dev->SetRenderState(D3DRS_LIGHTING, FALSE);
        return 1;
    }
    g_d3d->Release(); g_d3d = NULL;
    return 0;
}

static void releaseGameTextures() {
    for (unsigned i=0; i<2; ++i) {
        if (textures[i]) { textures[i]->Release(); textures[i]=NULL; }
    }
    indexNext=0;
    displayed.revision=0;
    scaled.picture=0;
    edgedPicture=0;
}

static bool gameTextures(bool useLinear) {
    releaseGameTextures();
    linear=useLinear;
    for (int i=0;i<2;++i) {
        HRESULT hr=g_dev->CreateTexture(linear?SourceW:bench::kPitch,
                         linear?SourceH:bench::kRows,1,0,
                         linear?D3DFMT_LIN_X8R8G8B8:D3DFMT_A8R8G8B8,
                         D3DPOOL_MANAGED,&textures[i]);
        if (FAILED(hr) || !textures[i]) { releaseGameTextures(); return false; }
    }
    return true;
}

// Optional. If the console cannot spare the memory, filters fall back to one
// direct linear or point pass.
static void openScaler() {
    const int w=g_sw>640 ? 1792 : 1088, h=904;
    if (FAILED(g_dev->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,
                                   D3DFMT_LIN_A8R8G8B8,D3DPOOL_DEFAULT,&scaler))) scaler=NULL;
    scalerW=w; scalerH=h;
}

static void closeEdges() {
    if (edgeShader) { g_dev->DeletePixelShader(edgeShader); edgeShader=0; }
    if (corners) { corners->Release(); corners=NULL; }
    if (doubled) { doubled->Release(); doubled=NULL; }
    if (stipple) { stipple->Release(); stipple=NULL; }
}
// Optional as well. HD edges behaves like Sharp if any part is missing.
static void openEdges() {
    const int w=2*bench::kWide, h=2*bench::kHeight;
    D3DLOCKED_RECT lock={};
    bool ok=SUCCEEDED(g_dev->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,
                          D3DFMT_LIN_A8R8G8B8,D3DPOOL_DEFAULT,&corners)) && corners &&
            SUCCEEDED(g_dev->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,
                          D3DFMT_LIN_A8R8G8B8,D3DPOOL_DEFAULT,&doubled)) && doubled &&
            SUCCEEDED(g_dev->CreateTexture(2,2,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&stipple)) && stipple &&
            SUCCEEDED(stipple->LockRect(0,&lock,NULL,0)) && lock.pBits;
    if (ok) {
        // A two by two swizzled texture is stored in plain row order.
        DWORD *p=(DWORD*)lock.pBits;
        p[0]=0xffffffff; p[1]=p[2]=p[3]=0;
        stipple->UnlockRect(0);
        D3DPIXELSHADERDEF def;
        ZeroMemory(&def,sizeof(def));
        for (int i=0;i<8;++i) {
            def.PSRGBInputs[i]=edge::stages[i].rgbIn;
            def.PSRGBOutputs[i]=edge::stages[i].rgbOut;
            def.PSAlphaInputs[i]=edge::stages[i].alphaIn;
            def.PSAlphaOutputs[i]=edge::stages[i].alphaOut;
        }
        def.PSCombinerCount=edge::StageCount;
        def.PSTextureModes=edge::TextureModes;
        def.PSFinalCombinerInputsABCD=edge::FinalABCD;
        def.PSFinalCombinerInputsEFG=edge::FinalEFG;
        def.PSC0Mapping=def.PSC1Mapping=0xffffffff;
        def.PSFinalCombinerConstants=0xff;
        ok=SUCCEEDED(g_dev->CreatePixelShader(&def,&edgeShader)) && edgeShader;
    }
    if (!ok) closeEdges();
}

void closeVideo() {
    releaseGameTextures();
    closeEdges();
    if (scaler) { scaler->Release(); scaler=NULL; }
    if (atlas) { atlas->Release(); atlas=NULL; }
    if (g_dev) { g_dev->Release(); g_dev=NULL; }
    if (g_d3d) { g_d3d->Release(); g_d3d=NULL; }
}

bool openVideo(bench::Panel& p) {
    if (!setupDevice()) return false;
    p.mode = g_mode;
    p.hz = g_sh==576 ? 50u : 60u;
    p.wide = p.screenWide = widescreen;
    p.hd = g_sh==720;
    p.view.size = bench::FullScreen;
    p.view.filter = p.hd ? bench::HdEdges : bench::Sharp;
    if (!gameTextures(true) && !gameTextures(false)) { closeVideo(); return false; }
    if (linear) {
        openScaler();
        if (scaler) openEdges();
    }
    return true;
}

static void MakeQuad(V* v, float x, float y, float w, float h, DWORD tint, float u0, float v0, float u1, float v1) {
    V a = { x - .5f,y - .5f,0,1,tint,u0,v0 };
    V b = { x + w - .5f,y - .5f,0,1,tint,u1,v0 };
    V c = { x - .5f,y + h - .5f,0,1,tint,u0,v1 };
    V d = { x + w - .5f,y + h - .5f,0,1,tint,u1,v1 };
    v[0] = a; v[1] = b; v[2] = c; v[3] = c; v[4] = b; v[5] = d;
}

static bool uploadSurface(IDirect3DTexture8 *tex,const bench::Surface& s,int rows) {
    D3DLOCKED_RECT lock;
    if (FAILED(tex->LockRect(0,&lock,NULL,0))) return false;
    XGSwizzleRect(s.pixels,bench::kPitch*4,NULL,lock.pBits,bench::kPitch,rows,NULL,4);
    tex->UnlockRect(0);
    return true;
}

bool openMenu(const bench::Surface& s) {
    HRESULT hr=g_dev->CreateTexture(bench::kPitch,bench::kAtlasRows,1,0,
                                   D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&atlas);
    return SUCCEEDED(hr) && atlas && uploadSurface(atlas,s,bench::kAtlasRows);
}

static void setFilter(bool smooth) {
    const DWORD f=smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    g_dev->SetTextureStageState(0, D3DTSS_MINFILTER, f);
    g_dev->SetTextureStageState(0, D3DTSS_MAGFILTER, f);
}

static void beginDraw(IDirect3DTexture8 *tex,bool menu,bool clear=true) {
    if (clear) g_dev->Clear(0,NULL,D3DCLEAR_TARGET,menu ? 0xff080f19 : 0xff000000,1.0f,0);
    g_dev->BeginScene();
    g_dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    g_dev->SetRenderState(D3DRS_ALPHABLENDENABLE, menu ? TRUE : FALSE);
    g_dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    g_dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    g_dev->SetTexture(0, tex);
    g_dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    g_dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    g_dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    g_dev->SetTextureStageState(0, D3DTSS_ALPHAOP, menu ? D3DTOP_MODULATE : D3DTOP_SELECTARG2);
    g_dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    g_dev->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    g_dev->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    g_dev->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    setFilter(menu);
    g_dev->SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    g_dev->SetVertexShader(STRIKE_FVF);
}

static void finishDraw() {
    g_dev->SetTexture(0,NULL);
    g_dev->EndScene();
    g_dev->Present(NULL,NULL,NULL,NULL);
}

bool presentMenu(const bench::Canvas& canvas) {
    if (!atlas || canvas.overflow) return false;
    // The 720 line layout already uses output pixels. It is one column wider
    // than the screen, so clip that column instead of resizing the page.
    const float sx=canvas.h==720 ? 1.0f : (float)g_sw/canvas.w, sy=(float)g_sh/canvas.h;
    const float du=1.0f/bench::kPitch, dv=1.0f/bench::kAtlasRows;
    // Draw artwork, lettering and controls from one static GPU texture.
    // Keep quad storage off the Xbox thread stack.
    enum { Batch=32 };
    static V vertices[Batch*6];
    int used=0;
    beginDraw(atlas,true);
    for(int i=0;i<canvas.count;++i) {
        const bench::Quad& q=canvas.items[i];
        MakeQuad(vertices+used*6,q.x*sx,q.y*sy,q.w*sx,q.h*sy,q.color,
                 q.u*du,q.v*dv,(q.u+q.du)*du,(q.v+q.dv)*dv);
        if (++used==Batch || i+1==canvas.count) {
            g_dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,2*used,vertices,sizeof(V));
            used=0;
        }
    }
    finishDraw();
    return true;
}

// Linear textures take texel coordinates. The renderer writes the visible
// scanlines straight into the device surface, respecting its actual pitch.
static bool renderLinear(const DSFrame& frame,bench::Pipeline& stats) {
    DWORD start=GetTickCount();
    IDirect3DTexture8 *texture=textures[indexNext];
    D3DLOCKED_RECT lock={};
    if (FAILED(texture->LockRect(0,&lock,NULL,0))) return false;
    const DWORD locked=GetTickCount();
    const bool valid=lock.pBits && lock.Pitch>=SourceW*4 && !(lock.Pitch&3);
    if (valid) {
        const unsigned pitch=(unsigned)lock.Pitch/4, w=frame.width;
        unsigned *p=(unsigned*)lock.pBits;
        ds_render_pitch(&frame,p,pitch);
        // Repeat the last column and row. HD edges reads one texel beyond the
        // picture, and the rest of the texture holds older images.
        for (int y=0;y<bench::kHeight;++y) p[y*pitch+w]=p[y*pitch+w-1];
        memcpy(p+bench::kHeight*pitch,p+(bench::kHeight-1)*pitch,w*4);
    }
    const DWORD painted=GetTickCount();
    texture->UnlockRect(0);
    if (valid) {
        stats.lockMs+=locked-start+GetTickCount()-painted;
        stats.renderMs+=painted-locked;
    }
    return valid;
}

struct V4 { float x, y, z, rhw; DWORD c; float t[4][2]; };
static void quad4(float x,float y,float w,float h,const float from[4][2],const float to[4][2]) {
    static V4 v[6];
    for (int i=0;i<6;++i) {
        const int right=i==1 || i==4 || i==5, low=i==2 || i==3 || i==5;
        V4& p=v[i];
        p.x=x+(right?w:0)-.5f; p.y=y+(low?h:0)-.5f;
        p.z=0; p.rhw=1; p.c=0xffffffff;
        for (int t=0;t<4;++t) {
            p.t[t][0]=right?to[t][0]:from[t][0];
            p.t[t][1]=low?to[t][1]:from[t][1];
        }
    }
    g_dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,2,v,sizeof(V4));
}

// Apply the Scale2x rules (https://www.scale2x.it/algorithm). For each corner,
// the shader compares the four neighbours and returns the replacement color,
// with alpha set where the corner must change. Then paint the picture at
// twice the size and drop the changed corners on top.
static bool redrawEdges(IDirect3DTexture8 *source,int width) {
    if (!edgeShader) return false;
    if (edgedPicture==pictureCount) return true;
    IDirect3DSurface8 *screen=NULL, *first=NULL, *second=NULL;
    g_dev->GetRenderTarget(&screen);
    corners->GetSurfaceLevel(0,&first);
    doubled->GetSurfaceLevel(0,&second);
    const bool ok=screen && first && second;
    if (ok) {
        const float w=(float)width, h=(float)bench::kHeight;
        g_dev->SetRenderTarget(first,NULL);
        beginDraw(source,false,false);
        g_dev->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX4);
        for (int t=1;t<4;++t) {
            g_dev->SetTexture(t,source);
            g_dev->SetTextureStageState(t,D3DTSS_ADDRESSU,D3DTADDRESS_CLAMP);
            g_dev->SetTextureStageState(t,D3DTSS_ADDRESSV,D3DTADDRESS_CLAMP);
            g_dev->SetTextureStageState(t,D3DTSS_MINFILTER,D3DTEXF_POINT);
            g_dev->SetTextureStageState(t,D3DTSS_MAGFILTER,D3DTEXF_POINT);
            g_dev->SetTextureStageState(t,D3DTSS_MIPFILTER,D3DTEXF_NONE);
        }
        g_dev->SetPixelShader(edgeShader);
        for (int q=0;q<4;++q) {
            const float dx=q&1?1.f:-1.f, dy=q&2?1.f:-1.f;
            // Beside the corner, above or below it, then the opposite pair.
            const float from[4][2]={{dx,0},{0,dy},{-dx,0},{0,-dy}};
            float to[4][2];
            for (int t=0;t<4;++t) { to[t][0]=from[t][0]+w; to[t][1]=from[t][1]+h; }
            quad4((float)((q&1)*bench::kWide),(float)((q>>1)*bench::kHeight),w,h,from,to);
        }
        g_dev->SetPixelShader(0);
        for (int t=1;t<4;++t) g_dev->SetTexture(t,NULL);
        g_dev->EndScene();

        g_dev->SetRenderTarget(second,NULL);
        beginDraw(source,false,false);
        static V v[6];
        MakeQuad(v,0,0,2*w,2*h,0xffffffff,0,0,w,h);
        g_dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,2,v,sizeof(V));
        g_dev->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX4);
        g_dev->SetTexture(0,corners);
        g_dev->SetTexture(1,stipple);
        g_dev->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
        g_dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_SELECTARG2);
        g_dev->SetTextureStageState(1,D3DTSS_COLORARG2,D3DTA_CURRENT);
        g_dev->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_MODULATE);
        g_dev->SetTextureStageState(1,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
        g_dev->SetTextureStageState(1,D3DTSS_ALPHAARG2,D3DTA_CURRENT);
        g_dev->SetTextureStageState(1,D3DTSS_ADDRESSU,D3DTADDRESS_WRAP);
        g_dev->SetTextureStageState(1,D3DTSS_ADDRESSV,D3DTADDRESS_WRAP);
        g_dev->SetRenderState(D3DRS_ALPHATESTENABLE,TRUE);
        g_dev->SetRenderState(D3DRS_ALPHAFUNC,D3DCMP_GREATEREQUAL);
        g_dev->SetRenderState(D3DRS_ALPHAREF,edge::AlphaRef);
        for (int q=0;q<4;++q) {
            const float x=(float)((q&1)*bench::kWide), y=(float)((q>>1)*bench::kHeight);
            // The stipple repeats every two output pixels. Shift it so that
            // its opaque texel lands on the current corner.
            const float sx=(q&1)*.5f, sy=(q>>1)*.5f;
            const float from[4][2]={{x,y},{sx,sy},{0,0},{0,0}};
            const float to[4][2]={{x+w,y+h},{sx+w,sy+h},{0,0},{0,0}};
            quad4(0,0,2*w,2*h,from,to);
        }
        g_dev->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
        g_dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
        g_dev->SetTextureStageState(1,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
        g_dev->SetTexture(0,NULL);
        g_dev->SetTexture(1,NULL);
        g_dev->EndScene();
        g_dev->SetRenderTarget(screen,NULL);
        edgedPicture=pictureCount;
    }
    if (first) first->Release();
    if (second) second->Release();
    if (screen) screen->Release();
    return ok;
}

// Enlarge the picture by whole numbers into the scaler, without blending.
// Repeat the last column and row once more so the linear resize that follows
// never reads an unrelated texel beyond the picture.
static bool enlarge(IDirect3DTexture8 *source,bool edges,int w,int h,int kx,int ky) {
    if (scaled.picture==pictureCount && scaled.edges==edges && scaled.kx==kx && scaled.ky==ky) return true;
    IDirect3DSurface8 *screen=NULL, *target=NULL;
    // Check pointers only. Some XDK revisions declare these calls void.
    g_dev->GetRenderTarget(&screen);
    scaler->GetSurfaceLevel(0,&target);
    const bool ok=screen && target;
    if (ok) {
        g_dev->SetRenderTarget(target,NULL);
        static V v[4*6];
        const float W=(float)(w*kx), H=(float)(h*ky), u=(float)w, t=(float)h;
        const float lastU=u-.5f, lastT=t-.5f;
        MakeQuad(v,0,0,W,H,0xffffffff,0,0,u,t);
        MakeQuad(v+6,W,0,1,H,0xffffffff,lastU,0,lastU,t);
        MakeQuad(v+12,0,H,W,1,0xffffffff,0,lastT,u,lastT);
        MakeQuad(v+18,W,H,1,1,0xffffffff,lastU,lastT,lastU,lastT);
        beginDraw(source,false,false);
        g_dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,8,v,sizeof(V));
        g_dev->SetTexture(0,NULL);
        g_dev->EndScene();
        g_dev->SetRenderTarget(screen,NULL);
        scaled.picture=pictureCount; scaled.edges=edges; scaled.kx=kx; scaled.ky=ky;
    }
    if (target) target->Release();
    if (screen) screen->Release();
    return ok;
}

bool present(const DSFrame& frame,bench::Surface& scratch,const bench::View& view,
             bool upload,bench::Pipeline& stats) {
    if (upload && displayed.matches(frame)) {
        // Keep submitting the last exact texture. A new game snapshot
        // still counts even if its visible contents have not changed.
        ++stats.reused;
    } else if (upload) {
        // If the runtime does not support this layout, use the original
        // path for the remainder of the session. Never write a bad pitch.
        if (linear && !renderLinear(frame,stats) && !gameTextures(false)) return false;
        if (!linear) {
            DWORD start=GetTickCount();
            ds_render(&frame,scratch.pixels);
            DWORD painted=GetTickCount();
            if (!uploadSurface(textures[indexNext],scratch,bench::kRows)) return false;
            stats.lockMs+=GetTickCount()-painted;
            stats.renderMs+=painted-start;
        }
        displayed.save(frame);
        ++stats.pictures;
        if (!++pictureCount) pictureCount=1;
        indexNext^=1;
    }
    stats.linear=linear;
    const DWORD start=GetTickCount();
    const bench::Box box=bench::fit(g_sw,g_sh,widescreen,(int)frame.width,view.size);
    IDirect3DTexture8 *texture=textures[indexNext^1];
    int w=(int)frame.width, h=bench::kHeight;
    // Stop half a texel short on a direct linear pass. The texture is larger
    // than the picture, and texels past the edge hold older images.
    const bool filtered=view.filter!=bench::Pixels;
    bool direct=filtered;
    if (linear && scaler && filtered) {
        const bool edges=view.filter==bench::HdEdges && redrawEdges(texture,w);
        if (edges) { texture=doubled; w*=2; h*=2; }
        const bool soft=view.filter==bench::Smooth;
        const int kx=soft ? 1 : bench::prescale(box.w,w,scalerW);
        const int ky=soft ? 1 : bench::prescale(box.h,h,scalerH);
        if (enlarge(texture,edges,w,h,kx,ky)) {
            texture=scaler;
            w*=kx; h*=ky;
            direct=false;
        }
    }
    float u=(float)w, v=(float)h;
    if (direct) { u-=.5f; v-=.5f; }
    if (!linear) { u/=bench::kPitch; v/=bench::kRows; }
    V vertices[6];
    MakeQuad(vertices,box.x,box.y,box.w,box.h,0xffffffff,0,0,u,v);
    beginDraw(texture,false,box.x>0 || box.y>0);
    // Without the scaler, Sharp keeps hard pixels instead of blurring them.
    setFilter(filtered && !(direct && view.filter!=bench::Smooth));
    g_dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,2,vertices,sizeof(V));
    g_dev->SetTexture(0,NULL);
    g_dev->EndScene();
    DWORD submitted=GetTickCount();
    g_dev->Present(NULL,NULL,NULL,NULL);
    stats.submitMs+=submitted-start;
    stats.presentMs+=GetTickCount()-submitted;
    ++stats.presents;
    return true;
}
} // namespace xb
