// Replay 12,000 ticks per game. Compare a rolling hash of the main 68000
// registers, memory checksums, frame width and stereo output with r0.3.5.
// Arguments: the desert, jungle and urban packages.
#include "desert_game.h"
#include "sxp.h"
#include "cpu.h"
#include <stdio.h>
static const unsigned long long expected[]={
    0x061fec513512d86dull, 0xe5257938dd074aefull, 0xc4c48e9a48eec68aull };
static int rd(void *f,unsigned char *d,unsigned n) { return fread(d,1,n,(FILE*)f)==n; }
static unsigned seed;
static unsigned next(void) { seed^=seed<<13; seed^=seed>>17; seed^=seed<<5; return seed>>4; }
static DSFrame frame;
static short pcm[2*DS_SAMPLES];
int main(int argc,char **argv) {
    if(argc!=4) return 1;
    int bad=0;
    for(int game=0;game<3;++game) {
        FILE *f=fopen(argv[game+1],"rb"); if(!f) return 1;
        fseek(f,0,SEEK_END); unsigned size=(unsigned)ftell(f); rewind(f);
        if(!sp_unpack(game,size,rd,f,ds_image(),SP_MAX)) return 1;
        fclose(f);
        unsigned long long h=1;
        for(int s=1;s<=2;++s) {
            seed=s*77; if(!ds_launch(game,s&1)) return 1;
            unsigned b=0; int hold=0;
            for(int t=0;t<6000;++t) {
                if(!hold--) {
                    if(t<1500) b=next()%3?0:DS_START;
                    else { b=next()&127; b&=next(); }
                    if(next()%60==0) b|=DS_START;
                    hold=next()%40;
                }
                if(!ds_capture(b,&frame)) return 1;
                ds_audio(pcm);
                uint32_t k[4]; gen_state_crcs(k);
                for(int i=0;i<4;++i) h=h*1000003+k[i];
                for(int i=0;i<2*DS_SAMPLES;++i) h=h*1000003+(unsigned short)pcm[i];
                for(int i=0;i<8;++i) h=h*1000003+(R.d[i]+31*R.a[i]);
                h=h*1000003+(R.pc+frame.width);
            }
        }
        printf("Game %d: %016llx %s\n",game,h,h==expected[game]?"matches r0.3.5":"DIFFERENT");
        bad|=h!=expected[game];
    }
    return bad;
}
