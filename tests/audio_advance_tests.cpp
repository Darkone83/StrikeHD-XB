// Host test. Advance the DirectSound cursor while a tick is being mixed.
// Slot numbers in PCM and VRAM make partial writes and reversals visible.
#include <xtl.h>
#include "../src/audio.cpp"

enum Fault { Normal, DelayedQuery, DelayedLock, PausedClock };
static Fault fault;
// Every deadline below was written for a 50 ms queue. Extra depth adds
// exactly this much slack to the first poll.
constexpr unsigned Extra=xb::AudioRing::Size/192-50;
// Only the first tick after the prefill takes duration. Others take 15 ms.
static unsigned sequence, duration, last, repeated, phase;
static void advance(unsigned ms) {
    for (unsigned i=0;i<ms;++i) {
        for (unsigned j=0;j<48;++j) {
            unsigned pos=(((ticks-xb::stream->start)*48+j)%(xb::AudioRing::Size/4))*2;
            const short *pair=xb::stream->samples+pos;
            unsigned id=(unsigned)pair[0];
            assert(id && pair[0]==pair[1]);
            if (!(pos%1600)) {
                if (id<=last) ++repeated;
                else { assert(id==last+1); last=id; }
                phase=id;
            }
            assert(phase==id);
        }
        ++ticks;
    }
}

extern "C" unsigned ds_capture(unsigned,DSFrame *frame) {
    ++sequence;
    memcpy(frame->vram,&sequence,sizeof sequence);
    return frame->width=320;
}
extern "C" void ds_audio(short *out) {
    if (xb::stream->active) advance(sequence==xb::AudioRing::Blocks+1 ? duration : 15);
    if (sequence==xb::AudioRing::Blocks+1) {
        if (fault==DelayedQuery) xb::stream->afterQuery=[] {
            xb::stream->afterQuery=nullptr;
            advance(8);
        };
        if (fault==DelayedLock) xb::stream->beforeLock=[] {
            xb::stream->beforeLock=nullptr;
            advance(8);
        };
    }
    for (int i=0;i<DS_SAMPLES*2;++i) out[i]=(short)sequence;
}

static void test(unsigned firstPoll,unsigned firstMix,bool late,Fault inject=Normal) {
    fault=inject;
    sequence=ticks=played=last=repeated=phase=0;
    assert(xb::openAudio());
    assert(xb::startAudio(true,false)==xb::Live);
    const DSFrame *view=nullptr;
    unsigned shown=0;
    xb::SoundStats stats{};
    assert(xb::readFrame(0,view,shown,stats)==xb::Live && shown==1+xb::AudioRing::Ahead);
    while(ticks<10000) {
        duration=firstMix;
        advance(ticks?2:firstPoll);
        if (ticks==firstPoll && inject==PausedClock) {
            ticks+=45+Extra;
            xb::stream->start+=45+Extra;
        }
        assert(xb::pump());
        const unsigned prev=shown;
        assert(xb::readFrame(0,view,shown,stats)==xb::Live);
        unsigned stamp=0;
        memcpy(&stamp,view->vram,sizeof stamp);
        assert(stamp==shown && shown>=prev);
    }
    bench::AudioHistory log{};
    xb::getAudioHistory(log);
    if (inject==DelayedQuery || inject==DelayedLock) {
        const auto& e=log.incident;
        assert(e.blocks && e.retries==1 && log.retries==1);
        assert(e.query==(inject==DelayedQuery?8u:0u));
        assert(e.write==(inject==DelayedLock?8u:0u));
        assert(e.idle==18+Extra && e.minLead==0 && e.tick==xb::AudioRing::Blocks);
    }
    if (inject==PausedClock) assert(log.incident.clockLate && !log.incident.cursorLate);
    if (!late && inject==Normal) assert(!log.events && !log.recent.count);
    assert(played==1 && !stats.errors && last+xb::AudioRing::Blocks>=sequence);
    assert((repeated!=0)==late && (stats.gaps!=0)==(late || inject==PausedClock));
    printf("case %u, first poll %u ms, first mix %u ms, ticks %u, repeated blocks %u, deadline warnings %u\n",
            (unsigned)inject, firstPoll, firstMix, sequence, repeated, stats.gaps);
    xb::closeAudio();
}
int main() {
    // A 50 ms queue repeats audio in all four of these.
    test(42,15,false);
    test(44,40,false);
    test(18,70,false);
    test(50,15,false);
    test(18+Extra,15,false);
    test(42+Extra,15,true);
    test(44+Extra,60,true);
    test(2*(50+Extra)+3,15,true);
    test(50+Extra,15,true);
    test(18+Extra,26,true,DelayedQuery);
    test(18+Extra,26,true,DelayedLock);
    test(18,10,false,PausedClock);
}
