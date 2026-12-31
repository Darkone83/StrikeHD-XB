// Host tests for input transitions, screen bounds and the DirectSound ring.
#include "launcher.h"
#include "playback.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>
static bench::Canvas canvas;

static void audio(unsigned hz) {
    xb::AudioRing ring={};
    unsigned released=0;
    for (unsigned ms=0;ms<=60000;ms+=2) {
        unsigned cursor=ms*192%xb::AudioRing::Size;
        while(ring.released(cursor)) {
            assert(ring.next!=ring.current(cursor));
            assert(ring.next==released%xb::AudioRing::Blocks);
            ring.advance();
            ++released;
        }
        assert(ring.lead(cursor)>(xb::AudioRing::Blocks-1)*xb::AudioRing::Bytes);
    }
    assert(released==3600 && ring.next==0);
    // The picture runs a fixed distance in front of a full queue and never
    // selects the slot being filled, however far behind the worker is.
    for (unsigned next=0;next<xb::AudioRing::Blocks;++next)
        for (unsigned slot=0;slot<xb::AudioRing::Blocks;++slot) {
            ring.next=next;
            unsigned queued=(next+xb::AudioRing::Blocks-slot-1)%xb::AudioRing::Blocks;
            unsigned ahead=(ring.picture(slot*xb::AudioRing::Bytes)+xb::AudioRing::Blocks-slot)%xb::AudioRing::Blocks;
            assert(ahead==(queued<xb::AudioRing::Ahead ? queued : (unsigned)xb::AudioRing::Ahead));
            if (next!=slot) assert((slot+ahead)%xb::AudioRing::Blocks!=next);
        }
    xb::GameClock clock={};
    unsigned ticks=0;
    for(unsigned i=0;i<hz*60;++i) ticks+=clock.due(i*1000/hz);
    assert(ticks==3600);
    clock.reset();
    assert(clock.due(0xfffffff0u)==1 && clock.due(1)==1);
    assert(clock.due(201)==12);
}
int main() {
    audio(50); audio(60);
    bench::Panel p={}; p.port=1; p.audio=true;
    ui::Launcher m={};
    m.show(ui::Select);
    auto send=[&](unsigned held=0,unsigned pad=0,bool back=false,bool valid=true){
        return m.update(held,pad,back,valid,p);
    };
    assert(send(bench::Aspect)==ui::None);
    send();send(0,DS_LEFT);send(0,DS_LEFT);
    assert(m.selected==SP_URBAN);
    send();send(0,DS_RIGHT);send();send(0,DS_RIGHT);
    assert(m.selected==SP_JUNGLE);
    send(); assert(send(bench::Aspect)==ui::Launch);
    m.running=true; m.show(ui::Playing);
    send();send(bench::Save|bench::Exit,0,true);send(0,0,true);send();
    assert(m.page==ui::Playing);
    send(0,0,true); assert(send()==ui::Suspend);
    send();assert(send(bench::Reset)==ui::Resume);
    assert(send(0,0,false,false)==ui::Suspend);
    send();send(0,DS_UP);send();send(bench::Aspect);
    assert(m.page==ui::Confirm);
    send();assert(send(bench::Aspect)==ui::Leave && !m.running && m.page==ui::Select);
    // Every option steps both ways and returns to its starting value.
    m.show(ui::Options);send();
    const bool wide=p.wide;
    assert(send(0,DS_RIGHT)==ui::Configure && p.wide!=wide);send();
    send(0,DS_LEFT);send();assert(p.wide==wide);
    for(int row=1;row<=2;++row) {
        send(0,DS_DOWN);send();
        const int count=row==1?(int)bench::SizeCount:(int)bench::FilterCount;
        auto value=[&]{return row==1?(int)p.view.size:(int)p.view.filter;};
        assert(m.row==(unsigned)row && !value());
        send(0,DS_LEFT);send();assert(value()==count-1);
        send(0,DS_RIGHT);send();assert(!value());
        for(int i=0;i<count;++i) {send(bench::Aspect);send();}
        assert(!value() && m.page==ui::Options);
    }
    send(0,DS_DOWN);send();
    assert(send(bench::Aspect)==ui::Configure && m.muted);send();
    send(bench::Aspect);send();assert(!m.muted);
    send(0,DS_DOWN);send();send(0,DS_RIGHT);send();assert(m.page==ui::Options);
    send(bench::Aspect);assert(m.page==ui::Select);
    m.show(ui::Telemetry);
    send();send(0,DS_RIGHT);send();
    assert(p.stalls && !p.chipTiming);
    for(unsigned i=0;i<41;++i) {
        bench::AudioEvent e={};e.tick=i;e.idle=i==5 ? 105 : 12;e.gaps=1;
        p.worker.add(e);
        bench::FrameEvent v={};v.tick=i;v.span=30+i;p.display.add(v,60);
    }
    assert(p.worker.events==41 && p.worker.focus().tick==5);
    bench::FrameHistory frames={};
    bench::FrameEvent late={};late.at=0xfffffff0u;late.span=40;
    frames.add(late,60);
    bench::AudioEvent probe={};probe.at=23;probe.idle=5;
    assert(frames.overlap(probe) && frames.overlap(probe)->span==40);
    ++probe.at;
    assert(!frames.overlap(probe));
    probe.at=late.at-5;
    assert(!frames.overlap(probe));
    ++probe.idle;
    assert(frames.overlap(probe));
    assert(p.worker.recent.count==16 && p.worker.recent.get(0).tick==25);
    assert(p.display.slow.tick==40 && p.display.recent.get(15).span==70);
    bench::draw(canvas,p);
    assert(!canvas.overflow);
    assert(send(0,DS_UP)==ui::ResetStats);
    assert(p.chipTiming && p.stalls && !p.worker.events && !p.display.slow.span);
    send();send(0,DS_LEFT);send();
    assert(!p.stalls && p.chipTiming);
    assert(send(bench::Reset)==ui::ResetStats);
    assert(p.chipTiming && !p.worker.recent.count);
    for(int i=0;i<4;++i) for(unsigned game=0;game<SP_COUNT;++game){
        p.screenWide=(i&1)!=0; p.hd=i>1;
        p.view.size=(bench::Size)(i%bench::SizeCount); p.view.filter=(bench::Filter)i;
        m.selected=game;
        m.problem="GAME DATA MISSING";
        for(ui::Page page : {ui::Select,ui::Loading,ui::Options,ui::Confirm,ui::Problem,ui::Pause}) {
            m.show(page);
            for(int artwork=0;artwork<=1;++artwork) {
                ui::draw(canvas,p,m,artwork!=0);
                assert(!canvas.overflow && canvas.count>10);
                for(int j=0;j<canvas.count;++j) {
                    const bench::Quad& q=canvas.items[j];
                    assert(q.u>=0 && q.u+q.du<=512 && q.v>=0 && q.v+q.dv<=bench::kAtlasRows);
                    assert(q.x>=0 && q.x+q.w<=canvas.w && q.y>=0 && q.y+q.h<=canvas.h);
                }
            }
        }
    }
    puts("Launcher, pacing and audio ring passed");
}
