// Host test of the real video.cpp against a small software Direct3D stand-in.
// Pass a directory to also write each result as a binary PPM file.
#include <xtl.h>
#include "../src/video.cpp"
#include "launcher.h"
#include <cstdio>
#include <cstdlib>
#include <string>
static bench::Surface surface;
static bench::Canvas canvas;
static DSFrame frame;
static std::string folder;
static void save(const char *name) {
    if(folder.empty()) return;
    FILE *f=fopen((folder+"/"+name+".ppm").c_str(),"wb");assert(f);
    const IDirect3DSurface8& b=*xb::g_dev->back;
    fprintf(f,"P6 %d %d 255\n",b.w,b.h);
    for(unsigned p:b.px){putc(p>>16&255,f);putc(p>>8&255,f);putc(p&255,f);}
    fclose(f);
}
static unsigned at(int x,int y){const IDirect3DSurface8& b=*xb::g_dev->back;return b.px[y*b.w+x];}
// Synthetic art: diagonals, text-like blocks and dither in four palettes.
static void scene(unsigned width) {
    memset(&frame,0,sizeof frame);
    frame.width=width; frame.revision=0;
    frame.reg[1]=0x40; frame.reg[2]=0x30; frame.reg[4]=7; frame.reg[5]=0x7c; frame.reg[7]=1;
    frame.reg[12]=width==256?0:0x81; frame.reg[13]=0x2c; frame.reg[16]=1;
    for(int i=0;i<64;++i) frame.cram[i]=(unsigned short)((i*7&7)<<1|(i*3&7)<<5|(i&7)<<9);
    frame.cram[1]=0x0e0;
    for(int tile=1;tile<64;++tile) for(int y=0;y<8;++y) for(int x=0;x<8;++x) {
        int c=tile&1 ? (x+y<8?2+tile%13:4) : ((x^y)&1?3+tile%11:6);
        frame.vram[tile*32+y*4+x/2]|=c<<(x&1?0:4);
    }
    for(int i=0;i<64*32;++i) {
        unsigned t=1+(i*5+i/64)%63;
        frame.vram[0xe000+2*i]=(unsigned char)(i%4<<5);frame.vram[0xe001+2*i]=(unsigned char)t;
    }
}
static bench::Panel panel;
static void open(DWORD flags,DWORD standard,DWORD reject,const char *mode,unsigned hz) {
    host::flags=flags;host::standard=standard;host::reject=reject;
    panel=bench::Panel{};
    assert(xb::openVideo(panel) && !strcmp(panel.mode,mode) && panel.hz==hz);
    bench::buildAtlas(surface,nullptr);
    assert(xb::openMenu(surface));
}
static void close(){xb::closeVideo();assert(!host::live);}
// Every output pixel inside the picture must come from the current frame, and
// everything outside it must be black.
static void check(const bench::Box& b) {
    for(int y=0;y<xb::g_sh;++y) for(int x=0;x<xb::g_sw;++x) {
        const bool in=x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h;
        const unsigned p=at(x,y);
        if(!in) assert(p==0xff000000u);
        else assert((p&0xffffff)!=0xff00ff);
    }
}
// Run the console's shader words on every color relationship and compare the
// finished picture with the published Scale2x rules.
static void edgeRules() {
    open(XC_VIDEO_FLAGS_HDTV_720p,1,0,"720P",60);
    static const int levels[]={0,29,52,70,87,101,116,130,144,158,172,187,206,228,255};
    unsigned long corners=0,changed=0;
    srand(36);
    for(int pass=0;pass<60;++pass) {
        const int w=pass%3==0?432:pass%3==1?320:256,h=224,colors=2+pass%4;
        unsigned pal[6];
        for(auto& p:pal) p=0xff000000u|levels[rand()%15]<<16|levels[rand()%15]<<8|levels[rand()%15];
        // Half of the passes use the hardest case: neighbouring levels in blue.
        if(pass&1) for(int i=0;i<6;++i) pal[i]=0xff000000u|levels[(pass/2+i)%15];
        auto& px=xb::textures[0]->s->px;const int q=xb::textures[0]->s->pitch;
        for(auto& p:px) p=0xffff00ff;
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) px[y*q+x]=pal[rand()%colors];
        for(int y=0;y<h;++y) px[y*q+w]=px[y*q+w-1];
        for(int x=0;x<w;++x) px[h*q+x]=px[(h-1)*q+x];
        ++xb::pictureCount;
        assert(xb::redrawEdges(xb::textures[0],w));
        const auto& out=xb::doubled->s->px;const int o=xb::doubled->s->pitch;
        auto at=[&](int x,int y){x=x<0?0:x>=w?w-1:x;y=y<0?0:y>=h?h-1:y;return px[y*q+x];};
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) for(int c=0;c<4;++c) {
            const unsigned B=at(x,y-1),D=at(x-1,y),E=at(x,y),F=at(x+1,y),H=at(x,y+1);
            const unsigned side=c&1?F:D, end=c&2?H:B;
            const unsigned want=B!=H && D!=F && side==end ? side : E;
            const unsigned got=out[(2*y+(c>>1))*o+2*x+(c&1)];
            if((got^want)&0xffffff) {printf("Corner %d of %d,%d: %06x, expected %06x\n",c,x,y,got&0xffffff,want&0xffffff);printf("E %06x D %06x B %06x F %06x H %06x corner image %08x\n",E&0xffffff,D&0xffffff,B&0xffffff,F&0xffffff,H&0xffffff,xb::corners->s->px[(c>>1)*224*xb::corners->s->pitch+(c&1)*432+x+y*xb::corners->s->pitch]);abort();}
            ++corners; changed+=want!=E;
        }
    }
    printf("Edge shader matched Scale2x on %lu corners, %lu changed, least alpha %.2f against %.2f\n",
           corners,changed,host::leastMargin,edge::AlphaRef/255.);
    assert(host::leastMargin>edge::AlphaRef/255.+.15);
    close();
}
int main(int argc,char **argv) {
    if(argc>1) folder=argv[1];
    setbuf(stdout,NULL);
    edgeRules();
    using namespace bench;
    const DWORD HD=XC_VIDEO_FLAGS_HDTV_720p,ED=XC_VIDEO_FLAGS_HDTV_480p,W=XC_VIDEO_FLAGS_WIDESCREEN;
    // The mode ladder, including rejected modes and PAL.
    open(HD|ED,1,0,"720P",60);assert(panel.hd && panel.view.filter==HdEdges && panel.screenWide);close();
    open(HD|ED,1,1,"480P",60);assert(!panel.hd && panel.view.filter==Sharp && !panel.screenWide);close();
    open(HD|ED|W,1,3,"480I",60);assert(panel.screenWide);close();
    open(HD,1,1,"480I",60);close();
    open(0,XC_VIDEO_STANDARD_PAL_I,0,"576I",50);close();
    open(XC_VIDEO_FLAGS_PAL_60Hz,XC_VIDEO_STANDARD_PAL_I,0,"480I",60);close();
    open(HD|ED,XC_VIDEO_STANDARD_PAL_I,3,"576I",50);close();
    host::reject=7;assert(!xb::openVideo(panel) && !host::live);
    unsigned count=0;
    for(int fault=0;fault<5;++fault) for(int out=0;out<4;++out) {
        host::noScaler=fault==1;host::noLinear=fault==2;host::badPitch=fault==3;host::noShader=fault==4;
        const DWORD modes[]={HD,ED,ED|W,0};
        open(modes[out],out==3?3:1,0,out==0?"720P":out==3?"576I":"480P",out==3?50:60);
        Pipeline stats={};
        for(unsigned width : {432u,320u,256u}) for(int size=0;size<SizeCount;++size)
            for(int filter=0;filter<FilterCount;++filter) {
                scene(width);
                // Fill leftovers with two different colors. Any read past the
                // picture, even a faint blend, makes the results differ.
                View view={(Size)size,(Filter)filter};
                std::vector<unsigned> clean;
                for(unsigned poison : {0xff00ff00u,0xffff00ffu}) {
                    for(auto *t:xb::textures) if(t) for(auto& p:t->s->px) p=poison;
                    if(xb::scaler) for(auto& p:xb::scaler->s->px) p=poison;
                    for(auto& p:surface.pixels) p=poison;
                    assert(xb::present(frame,surface,view,true,stats));
                    if(clean.empty()) clean=xb::g_dev->back->px;
                }
                assert(clean==xb::g_dev->back->px);
                check(fit(xb::g_sw,xb::g_sh,panel.screenWide,(int)width,view.size));
                const auto first=xb::g_dev->back->px;
                const int before=host::targetSwitches;
                // A repeated refresh is identical and skips the enlargement.
                assert(xb::present(frame,surface,view,false,stats));
                assert(first==xb::g_dev->back->px && before==host::targetSwitches);
                ++count;
                if(!fault && width!=256) save((std::string(panel.mode)+(panel.screenWide?"w":"")+"_"+
                    std::to_string(width)+"_s"+std::to_string(size)+"_f"+std::to_string(filter)).c_str());
            }
        assert(stats.linear==(fault<2||fault==4) && stats.pictures==72 && stats.presents==108);
        // Pixels at 3x copies each source pixel to exactly nine outputs.
        if(!fault && !out) {
            scene(320);
            assert(xb::present(frame,surface,View{Integer,Pixels},true,stats));
            for(int y=0;y<672;++y) for(int x=0;x<960;++x)
                assert(at(160+x,24+y)==at(160+x/3*3,24+y/3*3));
        }
        // Keep a tracked picture until something that affects it changes.
        frame.revision=7;
        const unsigned done=stats.pictures, same=stats.reused;
        View v={FullScreen,Sharp};
        assert(xb::present(frame,surface,v,true,stats) && xb::present(frame,surface,v,true,stats));
        assert(stats.pictures==done+1 && stats.reused==same+1);
        v.filter=HdEdges;
        assert(xb::present(frame,surface,v,true,stats));
        // The filter runs on the GPU, so changing it repaints nothing.
        assert(stats.pictures==done+1);
        close();
    }
    host::noScaler=host::noLinear=host::badPitch=host::noShader=false;
    for(int out=0;out<2;++out) {
        open(out?ED:HD,1,0,out?"480P":"720P",60);
        static unsigned char art[ui::ArtBytes];
        if(argc>2){FILE *f=fopen(argv[2],"rb");assert(f&&fread(art,1,sizeof art,f)==sizeof art);fclose(f);}
        bench::buildAtlas(surface,argc>2?art:nullptr);
        assert(xb::uploadSurface(xb::atlas,surface,kAtlasRows));
        ui::Launcher m={};panel.port=1;panel.audio=true;panel.gameTitle="DESERT STRIKE";
        for(auto& f:m.files)f=ui::Installed;
        int n=0;
        for(ui::Page page:{ui::Select,ui::Options,ui::Pause}) {
            m.show(page);m.row=page==ui::Options?2:0;
            ui::draw(canvas,panel,m,argc>2);
            assert(xb::presentMenu(canvas));
            for(int y=0;y<xb::g_sh;++y) assert(at(xb::g_sw-1,y)==at(xb::g_sw-2,y) || page==ui::Loading);
            save((std::string("menu")+std::to_string(out)+std::to_string(n++)).c_str());
        }
        bench::draw(canvas,panel);assert(xb::presentMenu(canvas));
        save((std::string("menu")+std::to_string(out)+"3").c_str());
        close();
    }
    printf("Video modes, fallbacks and %u scaling combinations passed\n",count);
}
