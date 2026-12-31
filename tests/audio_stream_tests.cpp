// Host-only regression. See VALIDATION.md for the build command.
#include <xtl.h>
#include "../src/audio.cpp"
#include "../src/core/sxp.h"
#include <vector>
#include <cstdlib>
static const DSFrame *currentFrame;
static DSFrame saved;
static int rd(void *f,unsigned char *data,unsigned n){ return fread(data,1,n,(FILE*)f)==n; }
static unsigned controller(unsigned t){ return (t>=420 && t<960 && (t-420)%90<6)?DS_START:0; }
int main(int argc,char **argv){
    assert(argc==4);
    constexpr unsigned Length=1800;
    for(unsigned game=0;game<3;game++){
        FILE *f=fopen(argv[game+1],"rb");assert(f);fseek(f,0,SEEK_END);unsigned size=ftell(f);rewind(f);
        ds_unload();assert(sp_unpack(game,size,rd,f,ds_image(),SP_MAX));fclose(f);
        assert(ds_launch(game,1));
        std::vector<short> ref(Length*1600);
        std::vector<unsigned> width(Length);
        for(unsigned t=0;t<Length;++t) {
            width[t]=ds_step(controller(t),nullptr); assert(width[t]);
            ds_audio(&ref[t*1600]);
        }
        for(unsigned hz:{50u,60u}){
            assert(ds_launch(game,1));ticks=0;played=0;
            assert(xb::openAudio());assert(xb::startAudio(true,false)==xb::Live);
            xb::setChipTiming(hz==50);
            unsigned cursor=0, shown=0, nextPaint=0, paints=0, delayed=0;
            xb::SoundStats stats{};
            unsigned nextWake=2;
            currentFrame=nullptr;
            for(unsigned i=0;i<Length*1000/60;i++){
                // Read exactly what a 48 kHz stereo device would have consumed.
                for(unsigned c=0;c<96;++c){
                    short s=xb::stream->samples[cursor++];if(cursor==xb::AudioRing::Size/2)cursor=0;
                    if(s!=ref[i*96+c]){printf("Mismatch at %u ms %u\n",i,c);abort();}
                }
                ++ticks;
                if(ticks==nextWake){
                    // Use the same tick-indexed input as the reference.
                    xb::input=controller(xb::counters.ticks);
                    assert(xb::pump());
#if STRIKE_CORE_TIMING
                    assert(!ds_trace && xb::event.detailed==(hz==50));
                    if (xb::event.blocks) {
                        assert(xb::event.samples>=888*xb::event.blocks);
                        assert(xb::event.samples<=890*xb::event.blocks);
                    }
#endif
                    nextWake+=ticks%997==0 ? 14 : ticks%79==0 ? 5 : 2;
                }
                if(ticks>=nextPaint){
                    if(currentFrame) assert(!memcmp(&saved,currentFrame,sizeof saved));
                    assert(xb::readFrame(0,currentFrame,shown,stats)==xb::Live);
                    if(shown<=Length)assert(width[shown-1]==currentFrame->width);
                    saved=*currentFrame;
                    ++paints;
                    nextPaint=paints*1000/hz+delayed;
                    if(paints%41==0) {delayed+=125;nextPaint+=125;}
                }
            }
            assert(currentFrame);
            xb::stopAudio(stats);
            assert(played==1 && !stats.gaps && !stats.errors);
            printf("%s %u Hz: %u pictures, %u ticks, %u stereo samples identical, max poll %u ms, gaps %u, errors %u\n",
                sp_games[game].name,hz,paints,stats.ticks,Length*800,stats.peakPollMs,stats.gaps,stats.errors);
            unsigned before=stats.ticks, position=xb::lastCursor;
            ticks+=3000;
            assert(xb::startAudio(false,false)==xb::Live);
            assert(xb::counters.ticks==before && xb::stream->offset==position);
            assert(xb::pump());
            // A whole lap of the buffer can alias the previous cursor.
            // Count the late poll, without inventing new game updates.
            constexpr unsigned Lap=xb::AudioRing::Size/192;
            ticks+=Lap;
            assert(xb::pump());
            xb::stopAudio(stats);
            assert(stats.peakPollMs==Lap && stats.gaps==1 && stats.ticks==before);
            assert(stats.blocks==before);
            bench::AudioHistory log{};
            xb::getAudioHistory(log);
            assert(log.events==1 && log.incident.clockLate==1);
            assert(log.incident.idle==Lap && log.incident.blocks==0);
            assert(log.recent.count==1 && log.slow.window()==Lap);
            xb::resetAudioStats(stats);
            xb::getAudioHistory(log);
            assert(log.events==0 && log.recent.count==0 && !log.slow.window());
            assert(stats.ticks==before && !stats.blocks && !stats.gaps && !stats.peakPollMs);
            assert(xb::startAudio(false,false)==xb::Live);
            assert(xb::stream->offset==position && xb::counters.ticks==before);
            ticks+=18;
            assert(xb::pump());
            assert(xb::readFrame(0,currentFrame,shown,stats)==xb::Live);
            assert(stats.blocks==1 && stats.ticks==before+1 && !stats.gaps);
            xb::closeAudio();
        }
    }
}
