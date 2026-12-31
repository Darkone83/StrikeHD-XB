// Desktop-only test. Park the worker inside each slow operation and acquire a snapshot.
#include <xtl.h>
#include <cstdlib>
#include "../src/audio.cpp"
using namespace test;
static unsigned seq=0;
static void stamp(DSFrame *p,unsigned tick,bool pause=false) {
    // Stop halfway through the write to detect torn snapshots.
    unsigned char *b=reinterpret_cast<unsigned char*>(p);
    const unsigned half=sizeof(*p)/2;
    std::memset(b,tick,half);
    if(pause)gate(Capture);
    std::memset(b+half,tick+73,sizeof(*p)-half);
    p->width=tick%2 ? 320 : 432;
}
extern "C" unsigned ds_capture(unsigned,DSFrame *p) {
    stamp(p,++seq,true);
    return p->width;
}
extern "C" void ds_audio(short *out) {
    gate(Audio);
    std::memset(out,seq,2*DS_SAMPLES*sizeof(short));
}
static void coherent(const DSFrame *p,unsigned tick) {
    assert(p && tick);
    DSFrame reference;
    stamp(&reference,tick);
    if (std::memcmp(p,&reference,sizeof(reference))!=0) {
        std::fprintf(stderr,"frame bytes inconsistent with published tick %u\n",tick);
        std::abort();
    }
}
// The first picture sits this far in front of the speaker.
constexpr unsigned First=1+xb::AudioRing::Ahead;
static unsigned blocked=0, runs=0;
static void run(Hook hook,unsigned step,unsigned target,bool priorRead) {
    // Initialize a fresh stream and optionally acquire the first frame.
    const DSFrame *view=nullptr;
    unsigned shown=0;
    xb::SoundStats stats{};
    seq=0;
    assert(xb::startAudio(true,false)==xb::Live);
    assert(seq==xb::AudioRing::Blocks);
    if(priorRead) {
        assert(xb::readFrame(DS_UP,view,shown,stats)==xb::Live);
        assert(shown==First);
        coherent(view,shown);
    }
    unsigned parked;
    {
        std::unique_lock<std::mutex> g(s.mutex);
        parked=s.parked;
        s.seen=0;
        s.target=target;
        s.blocked=s.reached=s.release=s.finished=false;
        s.hook=hook;
        s.cursor=step*xb::AudioRing::Bytes+4;
        s.tick.fetch_add((step*1000+59)/60);
        ++s.credits;
        s.cv.notify_all();
        wait(g,[]{return s.reached;});
    }
    if(view)coherent(view,shown);
    std::thread draw([&]{
        reader=true;
        assert(xb::readFrame(DS_RIGHT,view,shown,stats)==xb::Live);
        coherent(view,shown);
        assert(shown==First || shown==First+step);
        std::lock_guard<std::mutex> g(s.mutex);
        s.finished=true;
        s.cv.notify_all();
    });
    {
        std::unique_lock<std::mutex> g(s.mutex);
        wait(g,[]{return s.blocked || s.finished;});
        ++runs;
        blocked+=s.blocked;
        std::printf("%-19s step %u pass %u %s : %s",label[hook],step,target,
                    priorRead?"held ":"first",s.blocked?"waited":"ready ");
        if(!s.blocked) std::printf(" tick %u",shown);
        std::puts("");
        s.release=true;
        s.cv.notify_all();
        wait(g,[&]{return s.parked>parked;});
    }
    draw.join();
    coherent(view,shown);
    assert(xb::readFrame(DS_RIGHT,view,shown,stats)==xb::Live);
    assert(shown==First+step && stats.ticks==step+xb::AudioRing::Blocks);
    coherent(view,shown);
    // Hold the returned frame through four complete laps of refills.
    for(unsigned i=1;i<=4*xb::AudioRing::Blocks;++i) {
        std::unique_lock<std::mutex> g(s.mutex);
        parked=s.parked;
        s.cursor=((step+i)%xb::AudioRing::Blocks)*xb::AudioRing::Bytes+4;
        s.tick.fetch_add(17);
        ++s.credits;
        s.cv.notify_all();
        wait(g,[&]{return s.parked>parked;});
        coherent(view,shown);
    }
    assert(xb::readFrame(DS_LEFT,view,shown,stats)==xb::Live);
    assert(shown==First+step+4*xb::AudioRing::Blocks);
    coherent(view,shown);
    xb::stopAudio(stats);
    assert(!stats.errors && !stats.gaps);
}
int main() {
    std::setbuf(stdout,nullptr);
    assert(xb::openAudio());
    {
        std::unique_lock<std::mutex> g(s.mutex);
        wait(g,[]{return s.parked;});
    }
    for(bool held:{false,true})
        for(unsigned step:{1u,2u})
            for(unsigned pass=1;pass<=step;pass++)
                for(auto hook:{Cursor,Capture,Audio,Lock,Unlock}) {
                    if(hook==Cursor && pass>1)continue;
                    run(hook,step,pass,held);
                }
    xb::closeAudio();
    std::printf("blocked %u/%u, coherent after release %u/%u\n",blocked,runs,runs,runs);
    return blocked==(0u)?0:1;
}
