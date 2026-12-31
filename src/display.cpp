// Strike HD XB r0.3.8. Proportional glyph atlas and measured layout,
// following the EOS Updater approach. The game keeps its own pixel grid.
#include "launcher.h"

namespace {
using bench::U32;
using bench::Canvas;
using bench::Panel;
enum Face { Small, Body, Head, Brand };
struct Glyph { int code, u, v, w, h, left, top, advance; };
#include "glyphs.inc"
const U32 ink=0xff080f19, white=0xfff5f5ee, muted=0xffb0c1d0;
const U32 edge=0xff33465a, field=0xff111e2d, green=0xff5be6ac;
const U32 orange=0xffffb545, blue=0xff83b5ff, red=0xffff8474;
const U32 colors[]={orange,green,blue};
const char *const years[]={"1992","1993","1994"};

// The second half of the table holds the same faces for 720 line output.
enum { Faces=Brand+1 };
const Glyph& glyph(int face, char c) {
    for(unsigned i=first[face];i<first[face+1];++i)
        if(glyphs[i].code==c) return glyphs[i];
    return glyphs[first[face<Faces?Small:Small+Faces]+36]; // space
}
// Lay out every page on a 480 line grid. On 720 line output, place each edge
// and glyph on a real pixel so nothing goes through a second resize.
struct Pen {
    Canvas& canvas;
    int w,l,r;
    bool hd;
    Pen(Canvas& out, bool wide, bool fine) : canvas(out), hd(fine) {
        w=wide?854:640; l=wide?46:36; r=w-l;
        out.count=0; out.overflow=false; out.w=px(w); out.h=px(480);
    }
    int px(int n) const { return hd?n*3/2:n; }
    // Thin rules keep one thickness wherever they land on the grid.
    int size(int at,int n) const { return n<=4?px(n):px(at+n)-px(at); }
    void raw(int x,int y,int a,int b,int u,int v,int du,int dv,U32 c) {
        if(a<=0 || b<=0) return;
        if(canvas.count==Canvas::Capacity) { canvas.overflow=true; return; }
        canvas.items[canvas.count++]={x,y,a,b,u,v,du,dv,c};
    }
    void image(int x,int y,int a,int b,int u,int v,int du,int dv,U32 c) {
        if(a>0 && b>0) raw(px(x),px(y),size(x,a),size(y,b),u,v,du,dv,c);
    }
    int face(Face f) const { return hd?f+Faces:f; }
    int width(const char *s, Face f, int space=0) const {
        int n=0;
        for(;*s;++s) n+=glyph(face(f),*s).advance+(s[1]?px(space):0);
        return hd?(n*2+2)/3:n;
    }
    void rect(int x,int y,int a,int b,U32 c) {
        image(x,y,a,b,393,9,1,1,c);
    }
    void line(int y,U32 c) {
        rect(l,y,r-l,1,edge);
        rect(l,y,54,2,c);
    }
    void border(int x,int y,int a,int b,int t,U32 c) {
        // Work inward from the outer edges to meet the filled panel exactly.
        const int x0=px(x),y0=px(y),x1=px(x+a),y1=px(y+b),n=px(t);
        raw(x0,y0,x1-x0,n,393,9,1,1,c); raw(x0,y1-n,x1-x0,n,393,9,1,1,c);
        raw(x0,y0+n,n,y1-y0-2*n,393,9,1,1,c); raw(x1-n,y0+n,n,y1-y0-2*n,393,9,1,1,c);
    }
    int text(int x,int baseline,const char *s,U32 c,Face f=Body,int space=0) {
        int at=px(x);
        const int y=px(baseline);
        for(;*s;++s) {
            const Glyph& g=glyph(face(f),*s);
            raw(at+g.left,y+g.top,g.w,g.h,g.u,g.v,g.w,g.h,c);
            at+=g.advance+(s[1]?px(space):0);
        }
        return hd?(at*2+2)/3:at;
    }
    void center(int x,int y,const char *s,U32 c,Face f=Body,int tracking=0) {
        text(x-width(s,f,tracking)/2,y,s,c,f,tracking);
    }
    void right(int x,int y,const char *s,U32 c,Face f=Body,int tracking=0) {
        text(x-width(s,f,tracking),y,s,c,f,tracking);
    }
    int number(int x,int y,U32 n,U32 c,Face f=Body) {
        char buf[11]; buf[10]=0;
        int i=10;
        do {buf[--i]=(char)('0'+n%10); n/=10;} while(n);
        return text(x,y,buf+i,c,f);
    }
    void dot(int x,int y,int d,U32 c) {
        if(hd && d>16) image(x,y,d,d,448,8,48,48,c);
        else image(x,y,d,d,408,8,32,32,c);
    }
    void button(int x,int y,const char *key,const char *label,U32 tint) {
        if (*key=='+') {
            rect(x+1,y+10,24,8,muted); rect(x+9,y+2,8,24,muted);
            rect(x+11,y+12,4,4,edge);
        } else {
            dot(x,y,28,tint); center(x+14,y+20,key,ink);
        }
        text(x+36,y+20,label,white,Small,1);
    }
    void cover(int id,int x,int y,int a,int b,bool art,bool on) {
        rect(x,y,a,b,field);
        if (!art) {center(x+a/2,y+b/2+10,years[id],colors[id],Head);return;}
        // Sample inside the tile to keep bilinear filtering out of its neighbours.
        int h=126*b/a;
        if(h>126) h=126;
        image(x,y,a,b,id*128+1,64-h/2,126,h,on?0xffffffff:0xffc2ccda);
    }
    void header(const char *title,U32 c) {
        rect(0,0,w,480,ink);
        for(int i=w/2%40;i<w;i+=40) rect(i,0,1,480,0xff0f1a27);
        for(int i=12;i<480;i+=40) rect(0,i,w,1,0xff0f1a27);
        int x=text(l,71,"STRIKE",white,Brand);
        text(x+9,71,"HD",orange,Brand);
        right(r,63,title,white,Body,2);
        line(89,c);
    }
    void footer(const ui::Launcher& m,const Panel& a) {
        rect(l,391,r-l,1,edge);
        if(!a.port) {center(w/2,430,"CONNECT A CONTROLLER",orange);return;}
        if(m.page==ui::Select) {
            const char *keys[]={"+","A","X","Y"};
            const char *labels[]={"SELECT","PLAY","RESCAN","OPTIONS"};
            const U32 tints[]={muted,green,blue,orange};
            int span[4], available=r-l;
            for(int i=0;i<4;++i) {
                span[i]=36+width(labels[i],Small,1);
                available-=span[i];
            }
            int x=l;
            for(int i=0;i<4;++i) {
                button(x+available*i/3,409,keys[i],labels[i],tints[i]);
                x+=span[i];
            }
        } else if(m.page!=ui::Loading) {
            const char *aLabel=m.page==ui::Confirm?"RETURN":m.page==ui::Problem?"RETRY":"SELECT";
            const char *bLabel=m.page==ui::Confirm?"CANCEL":"BACK";
            int firstSize=36+width(aLabel,Small,1);
            int x=(w-firstSize-58-36-width(bLabel,Small,1))/2;
            button(x,409,"A",aLabel,green);
            button(x+firstSize+58,409,"B",bLabel,red);
        }
    }
    void slots(const ui::Launcher& m,bool art) {
        int gap=w==640?14:20, a=(r-l-2*gap)/3;
        int left=(w-3*a-2*gap)/2;
        for(int i=0;i<SP_COUNT;++i) {
            bool on=m.selected==(unsigned)i;
            U32 c=colors[i];
            int x=left+i*(a+gap),y=on?115:123;
            rect(x,y,a,242,on?0xff1a2b3c:field);
            cover(i,x+1,y+1,a-2,160,art,on);
            rect(x+10,y+128,55,23,0xef080f19);
            center(x+37,y+145,years[i],white,Small,1);
            rect(x+1,y+161,a-2,on?3:1,on?c:edge);
            center(x+a/2,y+197,sp_games[i].name,on?white:0xffd7e2ee,Head);
            const bool ok=m.files[i]==ui::Installed;
            const char *label=ok?"READY":m.files[i]==ui::Missing?"NO DATA":"INVALID";
            int start=x+(a-width(label,Small,2)-16)/2;
            dot(start,y+216,9,ok?c:red);
            text(start+16,y+226,label,ok?c:red,Small,2);
            border(x,y,a,242,1,on?c:edge);
            if(on) {
                border(x-4,y-4,a+8,250,2,c);
                rect(x+a/2-17,y-6,34,3,c);
            }
        }
    }
    void detail(const ui::Launcher& m,const Panel& a,bool art) {
        unsigned id=m.selected;
        U32 c=colors[id];
        int d=w==640?204:232, x=l+d+28, size=r-x;
        cover(id,l,119,d,d,art,true);
        border(l,119,d,d,2,c);
        center(l+d/2,119+d+27,sp_games[id].name,white,Head);
        if(m.page==ui::Loading || m.page==ui::Problem || m.page==ui::Confirm) {
            bool confirm=m.page==ui::Confirm, problem=m.page==ui::Problem;
            text(x,177,confirm?"RETURN TO LAUNCHER?":problem?m.problem:sp_games[id].name,c,Head);
            rect(x,194,size,1,edge);
            if(confirm) {
                text(x,229,"CURRENT PROGRESS WILL END.",white);
                text(x,259,"KEEP YOUR MISSION PASSWORD.",muted);
            } else if(problem && m.files[id]!=ui::Installed) {
                text(x,229,"RUN PREPARE.CMD IN TOOLS",white);
                text(x,259,"REBUILD AND COPY THE",muted);
                text(x,282,"FULL INSTALL FOLDER.",muted);
            } else text(x,229,problem?"RETRY OR CHOOSE A GAME":"CHECKING GAME DATA",white);
            return;
        }
        bool pause=m.page==ui::Pause;
        const char *const actions[]={"RESUME","OPTIONS","DIAGNOSTICS","RETURN TO LAUNCHER"};
        const char *const options[]={"PLAYFIELD","SCREEN SIZE","FILTER","GAME AUDIO","DONE"};
        const char *const sizes[]={"FULL","90% SAFE","INTEGER"};
        const char *const filters[]={"HD EDGES","SHARP","SMOOTH","PIXELS"};
        const char *const values[]={a.wide?"16:9":"4:3",sizes[a.view.size],filters[a.view.filter],
                                    !a.audio?"OFFLINE":m.muted?"OFF":"ON",""};
        const int step=pause?53:43;
        for(int i=0;i<(pause?4:ui::OptionRows);++i) {
            bool selected=(unsigned)i==m.row;
            int y=119+i*step, base=y+(pause?29:25);
            rect(x,y,size,step-(pause?8:6),selected?c:field);
            text(x+15,base,pause?actions[i]:options[i],selected?ink:white);
            if(!pause) right(r-16,base,values[i],selected?ink:c);
        }
        if(pause) {
            int end=text(x,353,"AUDIO GAPS  ",muted,Small);
            number(end,353,a.gaps,a.gaps?orange:c,Small);
            right(r,353,!a.audio?"AUDIO OFFLINE":m.muted?"MUTED":"48 KHZ STEREO",muted,Small);
        } else {
            text(x,351,"APPLIES TO ALL THREE GAMES",muted,Small);
            text(x,371,"UNTIL YOU EXIT.",muted,Small);
        }
    }
    void stalls(const Panel& a) {
        const bench::AudioEvent& e=a.worker.focus();
        const bench::FrameEvent *match=a.display.overlap(e);
        const bench::FrameEvent& f=match ? *match : a.display.slow;
        const int col=(r-l)/3;
        header("STALLS",orange);
        text(l,115,a.gameTitle?a.gameTitle:"STRIKE HD",white);
        right(r,115,a.worker.events?"AUDIO INCIDENT  /  MS":"LONGEST WORKER INTERVAL  /  MS",
              a.worker.events?orange:muted,Small);
        const char *const top[]={"BETWEEN CALLS","REFILL","CURSOR POLL"};
        const U32 time[]={e.idle,e.span,e.poll};
        for (int i=0;i<3;++i) {
            const int start=l+col*i;
            rect(start,128,i==2?r-start:col-8,57,field);
            text(start+10,147,top[i],muted,Small);
            if (e.window()) number(start+10,177,time[i],time[i]>=17?orange:green,Head);
            else text(start+10,177,"--",muted,Head);
        }
        const char *const keys[]={"GAME  ","SNAPSHOT  ","SOUND  ",
                                  "RESAMPLE  ","QUERY  ","WRITE  ",
                                  e.detailed?"Z80 BUS  ":"Z80 CYCLES  ",
                                  e.detailed?"FM PSG  ":"PAIRS  ","BLOCKS  "};
        const U32 values[]={e.gameMs(),e.snapshot,e.sound,e.pcm,e.query,e.write,
                            e.detailed?e.z80Ms():e.cycles,e.detailed?e.mix:e.samples,e.blocks};
        for(int i=0;i<9;++i) {
            const int y=207+i/3*22;
            int x=text(l+(i%3)*col,y,keys[i],muted,Small);
            if (e.window()) number(x,y,values[i],white,Small);
            else text(x,y,"--",muted,Small);
        }
        int x=text(l,274,"WARNINGS  ",muted,Small);
        number(x,274,e.gaps,e.gaps?orange:white,Small);
        x=text(l+col,274,"CANCELED LOCKS  ",muted,Small);
        number(x,274,e.retries,e.retries?orange:white,Small);
        x=text(l+2*col,274,"MIN LEAD MS  ",muted,Small);
        number(x,274,e.minLead/192,white,Small);
        rect(l,283,r-l,1,edge);
        text(l,304,match?"OVERLAPPING FRAME  /  MS":"LONGEST FRAME  /  MS",muted,Small);
        right(r,304,match?"SAME INTERVAL":"NO OVERLAP RECORDED",match?orange:muted,Small);
        x=text(l,328,"TOTAL  ",muted,Small);
        number(x,328,f.span,white,Small);
        x=text(l+col,328,"DRAW  ",muted,Small);
        number(x,328,f.draw,white,Small);
        x=text(l+2*col,328,"PRESENT  ",muted,Small);
        number(x,328,f.present,white,Small);
    }
    void telemetry(const Panel& a) {
        const bench::Timing& t=a.timing;
        const int m=w/2;
        if (a.pattern) {
            const U32 bars[]={white,0xffffdf62,green,0xff4bce68,0xffdb78df,red,blue,ink};
            for(int i=0;i<8;++i) rect(i*w/8,0,(i+1)*w/8-i*w/8,145,bars[i]);
            for(int y=145;y<480;y+=30) rect(0,y,w,1,edge);
            for(int x=m%30;x<w;x+=30) rect(x,145,1,335,edge);
            for(int i=0;i<16;++i) rect(m-256+i*32,292,32,36,0xff000000u+i*0x111111u);
            rect((int)(a.frame%(w-5)),150,5,121,green);
            rect(m-1,150,2,121,white); rect(m-40,210,80,2,white);
            border(0,0,w,480,2,white); border(25,25,w-50,430,2,orange);
            rect(m-172,62,344,32,ink);
            center(m,84,a.wide?"432 X 224   /   16:9":"320 X 224   /   4:3",white);
            rect(l-4,340,r-l+8,108,ink);
        } else if (a.stalls) {
            stalls(a);
        } else {
            header("DIAGNOSTICS",green);
            int x=text(l,116,a.gameTitle?a.gameTitle:"STRIKE HD",white);
            text(x+16,116,a.mode,muted,Small);
            const bench::Pipeline& v=a.costs;
            const char *tex=!v.presents?"":v.linear?"LINEAR":"SWIZZLED";
            if (a.sourceWidth) {
                x=number(x+82,116,a.sourceWidth,muted,Small);
                text(x,116," X 224",muted,Small);
            }
            const U32 total=v.reused+v.pictures;
            if (total) {
                x=text(r-224,116,"REUSE  ",muted,Small);
                x=number(x,116,(100u*v.reused+total/2)/total,white,Small);
                text(x,116,"%",white,Small);
            }
            right(r,116,tex,muted,Small);
            const int col=(r-l)/3;
            const char *const labels[]={"DISPLAY FPS","GAME TICKS/S","SNAPSHOTS/S"};
            const U32 rates[]={t.fps10,t.ticks10,t.pictures10};
            for (int i=0;i<3;++i) {
                const int start=l+i*col;
                rect(start,130,(i==2?r-start:col-8),68,field);
                text(start+12,151,labels[i],muted,Small);
                if (!t.fps10) text(start+12,186,"--",muted,Head);
                else {
                    const U32 goal=i==1?60u:a.hz;
                    const U32 c=rates[i]+15<goal*10?orange:green;
                    x=number(start+12,186,rates[i]/10,c,Head);
                    x=text(x,186,".",c,Head);
                    number(x,186,rates[i]%10,c,Head);
                }
            }
            x=text(l,221,"MAX MS  ",muted,Small); number(x,221,t.maxMs,white,Small);
            x=text(l+col,221,"FREE KIB  ",muted,Small); number(x,221,a.freeKiB,white,Small);
            x=text(l+2*col,221,"AUDIO GAPS  ",muted,Small); number(x,221,a.gaps,a.gaps?orange:green,Small);
            rect(l,230,r-l,29,field);
            for(int i=0;i<bench::kSamples;++i) {
                unsigned ms=t.samples[(t.next+i)%bench::kSamples];
                if (!ms) continue;
                int x0=l+i*(r-l)/bench::kSamples,x1=l+(i+1)*(r-l)/bench::kSamples;
                int h=ms>=56?28:(int)(ms+1)/2;
                rect(x0,258-h,x1-x0-1,h,ms*a.hz>1500?orange:green);
            }
            const char *const keys[]={"DRAW MS  ","LOCK MS  ","PRESENT MS  ",
                                      "WAIT MS  ","SUBMIT MS  ","AVG TICK MS  ",
                                      "PEAK TICK MS  ","POLL MS  ","LEAD MS  "};
            const U32 values[]={v.mean(v.renderMs,v.pictures),v.mean(v.lockMs,v.pictures),
                                v.mean(v.presentMs,v.presents),v.mean(v.waitMs,v.presents),
                                v.mean(v.submitMs,v.presents),a.mixMean,a.mixMax,a.pollMax,a.leadMin};
            for(int i=0;i<9;++i) {
                const int y=281+i/3*24;
                x=text(l+(i%3)*col,y,keys[i],muted,Small);
                number(x,y,values[i],white,Small);
            }
        }
        rect(l,346,r-l,1,edge);
        if (a.stalls && !a.pattern) {
            center(m,373,a.chipTiming?"UP  CHIP TIMING ON    /    TOGGLE RESETS STATS":
                                       "UP  CHIP TIMING OFF    /    TOGGLE RESETS STATS",white,Small);
            center(m,401,"LEFT  STATS      B  RESET      START  SAVE LOG      BACK  PAUSE",muted,Small);
        } else {
            center(m,373,"A  ASPECT      X  BARS      Y  STEREO TEST      B  RESET",white,Small);
            center(m,401,a.pattern?"START  SAVE LOG       BACK  PAUSE MENU":
                         "RIGHT  STALLS      START  SAVE LOG      BACK  PAUSE MENU",muted,Small);
        }
        const char *msg=a.port?a.message:"CONNECT A CONTROLLER";
        if(msg) center(m,431,msg,orange,Small);
        else center(m,431,"STRIKE HD XB  /  R0.3.8",green,Small,1);
    }
};
} // namespace

void bench::buildAtlas(Surface& out,const unsigned char *art) {
    U32 *p=out.pixels;
    for(int i=0;i<kPitch*kAtlasRows;++i) p[i]=0x00ffffff;
    if(art) for(int tile=0;tile<SP_COUNT;++tile) {
        for(int y=0;y<128;++y) for(int x=0;x<128;++x,art+=3)
            p[y*kPitch+tile*128+x]=0xff000000u|(art[0]<<16)|(art[1]<<8)|art[2];
    }
    for(int y=6;y<=12;++y) for(int x=390;x<=396;++x) p[y*kPitch+x]=0xffffffff;
    for(int d=32,left=408;d<=48;d+=16,left+=40) for(int y=0;y<d;++y) for(int x=0;x<d;++x) {
        int dx=x*2-d+1,dy=y*2-d+1;
        int a=(d*d-dx*dx-dy*dy)*2;
        p[(8+y)*kPitch+left+x]=(U32)(a<0?0:a>255?255:a)<<24|0xffffff;
    }
    const unsigned char *alpha=coverage;
    for(const auto& g:glyphs)
        for(int y=0;y<g.h;++y) for(int x=0;x<g.w;++x)
            p[(g.v+y)*kPitch+g.u+x]=((U32)*alpha++<<24)|0x00ffffff;
}

void bench::draw(Canvas& canvas,const Panel& panel) {
    Pen p(canvas,panel.screenWide,panel.hd);
    p.telemetry(panel);
}

void ui::draw(Canvas& canvas,const Panel& a,const Launcher& m,bool art) {
    Pen p(canvas,a.screenWide,a.hd);
    const char *title=m.page==Select?"SELECT GAME":m.page==Options?"OPTIONS":m.page==Pause?"PAUSED":
                      m.page==Problem?"GAME DATA":m.page==Confirm?"END SESSION":"LAUNCHING";
    p.header(title,colors[m.selected]);
    if(m.page==Select) p.slots(m,art); else p.detail(m,a,art);
    p.footer(m,a);
}
