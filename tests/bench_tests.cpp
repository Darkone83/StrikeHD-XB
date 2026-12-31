// Test the same code used by the console. No SDK or ROMs required.
#include "bench.h"
#include <initializer_list>
using namespace bench;
#define CHECK(x) do { if (!(x)) return __LINE__; } while(0)
static Surface image;
static Canvas canvas;
static short pcm[kRate*2];
static short split[kRate*2];
int main() {
    CHECK(sizeof(Surface)==1048576);
    Box b=fit(640,480,false,432);
    CHECK(b.x==0 && b.y==60 && b.w==640 && b.h==360);
    b=fit(640,576,false,432);
    CHECK(b.y==72 && b.h==432);
    b=fit(1280,720,true,320);
    CHECK(b.x==160 && b.w==960 && b.h==720);
    b=fit(640,480,true,432);
    CHECK(b.x==0 && b.w==640 && b.h==480);
    // Integer uses 3x on 720 line output and 2x on 480 line output.
    b=fit(1280,720,true,432,Integer);
    CHECK(b.x==-8 && b.y==24 && b.w==1296 && b.h==672);
    b=fit(1280,720,true,320,Integer);
    CHECK(b.x==160 && b.y==24 && b.w==960 && b.h==672);
    b=fit(640,480,false,320,Integer);
    CHECK(b.x==0 && b.y==16 && b.w==640 && b.h==448);
    // An anamorphic screen has no matching whole column scale.
    b=fit(640,480,true,320,Integer);
    CHECK(b.w==448 && b.h==448);
    b=fit(1280,720,true,432,SafeArea);
    CHECK(b.x==64 && b.y==36 && b.w==1152 && b.h==648);
    for(int mode=0;mode<8;++mode) for(int size=0;size<SizeCount;++size) for(int src : {256,320,432}) {
        const int w=mode<2?1280:640,h=mode<2?720:mode<5?480:576;
        b=fit(w,h,mode<2||mode&1,src,(Size)size);
        CHECK(b.h<=h && b.w<=w*1.02f && b.w>=w*.4f);
        if(size) CHECK(b.x==(int)b.x && b.y==(int)b.y);
        for(int twice=1;twice<=2;++twice) {
            const int lx=w>640?1792:1088, kx=prescale(b.w,src*twice,lx), ky=prescale(b.h,kHeight*twice,904);
            CHECK(kx*src*twice<lx && ky*kHeight*twice<904);
            CHECK(kx*src*twice>=b.w && ky*kHeight*twice>=b.h);
            // A linear resize reads two texels, so never shrink past half.
            CHECK(kx*src*twice<=2*b.w && ky*kHeight*twice<=2*b.h);
        }
    }

    Panel p={};
    p.mode="480P"; p.port=1; p.hz=60; p.audio=true;
    p.sample(65536,50000);
    p.reset();
    p.sample(65536,49523); p.sample(65536,49601);
    CHECK(p.lowKiB==49523 && p.freeKiB==49601);
    Timing& t=p.timing;
    for (U32 i=0;i<=300;i++) t.present(i*1000/60,60);
    CHECK(t.frames==300 && t.fps10==600 && t.late==0 && t.maxMs==17);
    t.present(5033,60);
    CHECK(t.late==1 && t.maxMs==33 && t.next==61);
    t.running=false; t.present(6142,60);
    CHECK(t.late==1 && t.frames==301);
    p.reset();
    CHECK(!t.frames && !t.late && p.lowKiB==49601);
    t.present(0xfffffff0u,60); t.present(1,60);
    CHECK(t.maxMs==17 && t.late==0);
    t.reset();
    for(U32 i=0;i<=50;i++) t.present(i*20,50);
    CHECK(t.late==0 && t.fps10==500);
    t.present(1030,50); CHECK(t.late==0);
    t.present(1061,50); CHECK(t.late==1);

    // Distinguish a 30 Hz display from a 30 Hz game. Three prefilled
    // audio blocks and the forced first picture are outside the window.
    t.reset();
    for(U32 i=0;i<=30;++i) t.present(i*1000/30,60,3+2*i,true);
    CHECK(t.fps10==300 && t.ticks10==600 && t.pictures10==300);
    CHECK(t.tickDelta==60 && t.activeMs==1000);
    for(U32 i=1;i<=60;++i) t.present(1000+i*1000/60,60,63+i/2,!(i%2));
    CHECK(t.fps10==600 && t.ticks10==300 && t.pictures10==300);
    CHECK(t.tickDelta==90 && t.activeMs==2000);
    t.running=false;
    for(U32 i=0;i<=50;++i) t.present(9401+i*20,50,100+i*6/5,true);
    CHECK(t.fps10==500 && t.ticks10==600 && t.pictures10==500);
    CHECK(t.tickDelta==150 && t.activeMs==3000);
    t.reset();
    for(U32 i=0;i<=60;++i) t.present(0xffffff00u+i*1000/60,60,0xffffffe0u+i,false);
    CHECK(t.fps10==600 && t.ticks10==600 && !t.pictures10);
    CHECK(t.tickDelta==60 && t.activeMs==1000);

    Keys k={};
    CHECK(!k.update(Aspect,true,0));
    CHECK(!k.update(0,true,1));
    CHECK(k.update(Aspect,true,2)==Aspect);
    CHECK(k.update(Aspect,true,3)==0);
    CHECK(!k.update(0,false,4));
    CHECK(!k.update(Sound,true,5)); CHECK(!k.update(0,true,6));
    CHECK(k.update(Sound,true,7)==Sound);
    CHECK(!k.update(Save,true,8)); CHECK(k.update(0,true,9)==Save);
    CHECK(!k.update(Save,true,10)); CHECK(!k.update(Save|Exit,true,11));
    CHECK(!k.update(Save,true,12)); CHECK(!k.update(0,true,13));
    CHECK(!k.update(Save|Exit,true,14)); CHECK(!k.update(0,true,15));
    CHECK(!k.update(Save|Exit,true,16)); CHECK(!k.update(Save|Exit,true,915));
    CHECK(k.update(Save|Exit,true,916)==Exit);

    CHECK(k.update(Save,true,917)==0);
    CHECK(k.update(Save|Exit,true,2000)==0);
    CHECK(k.update(0,true,2001)==0);

    makePCM(pcm,0,kRate);
    makePCM(split,0,8171); makePCM(split+2*8171,8171,kRate-8171);
    unsigned left=0,right=0;
    for(int i=0;i<kRate;i++) {
        int l=pcm[i*2], r=pcm[i*2+1];
        CHECK(l==split[2*i] && r==split[2*i+1]);
        CHECK(l>=-2048 && l<=2048 && r>=-2048 && r<=2048);
        if (i>=18000) CHECK(!l);
        if (i<24000 || i>=42000) CHECK(!r);
        if (l) ++left;
        if (r) ++right;
    }
    CHECK(left==right && left>17000);

    buildAtlas(image,nullptr);
    unsigned soft=0;
    for(int y=128;y<kAtlasRows;++y) for(int x=0;x<kPitch;++x) {
        unsigned alpha=image.pixels[y*kPitch+x]>>24;
        if (alpha>0 && alpha<255) ++soft;
    }
    CHECK(soft>2000);
    for (int i=0;i<16;i++) {
        p.wide=(i&1)!=0; p.pattern=(i&2)!=0; p.screenWide=(i&4)!=0; p.hd=(i&8)!=0;
        p.frame=4294967295u; p.message=i==2?"STEREO TEST  /  LEFT THEN RIGHT":nullptr;
        for(U32& n:p.timing.samples) n=17;
        draw(canvas,p);
        CHECK(!canvas.overflow && canvas.count>10);
        for(int j=0;j<canvas.count;++j) {
            const Quad& q=canvas.items[j];
            CHECK(q.x>=0 && q.x+q.w<=canvas.w && q.y>=0 && q.y+q.h<=canvas.h);
            CHECK(q.u>=0 && q.u+q.du<=kPitch && q.v>=0 && q.v+q.dv<=kAtlasRows);
        }
    }
    return 0;
}
