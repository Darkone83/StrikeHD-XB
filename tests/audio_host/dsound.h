// Simulated looping PCM device for the PC regression test only.
#pragma once
enum {DSBPLAY_LOOPING=1,WAVE_FORMAT_PCM=1};
struct WAVEFORMATEX {
    unsigned wFormatTag,nChannels,nSamplesPerSec,wBitsPerSample,nBlockAlign,nAvgBytesPerSec;
};
struct DSBUFFERDESC {unsigned dwSize,dwBufferBytes;WAVEFORMATEX *lpwfxFormat;};
struct TestBuffer {
    short samples[96000];
    unsigned start=0,offset=0,bytes=0;
    bool active=false;
    void (*afterQuery)()=nullptr;
    void (*beforeLock)()=nullptr;
    void Release(){delete this;}
    void Stop(){active=false;}
    HRESULT SetVolume(int){return 0;}
    HRESULT SetCurrentPosition(DWORD p){offset=p;return 0;}
    HRESULT GetCurrentPosition(DWORD *p,DWORD *w){
        *p=(offset+(ticks-start)*192)%bytes;
        *w=(*p+960)%bytes;
        if (active && afterQuery) afterQuery();
        return 0;
    }
    HRESULT Play(int,int,int){++played;start=ticks;active=true;return 0;}
    HRESULT Lock(unsigned off,DWORD n,void **a,DWORD *lenA,void **b,DWORD *lenB,int) {
        assert(off+n<=bytes && n>=1200);
        if (active && beforeLock) beforeLock();
        *a=samples+off/2;
        *b=samples+off/2+600;
        *lenA=1200; *lenB=n-1200;
        return 0;
    }
    void Unlock(void *a,DWORD n,void*,DWORD m){
        // A canceled lock writes zero bytes and may point at a stale slot.
        if (active && (n || m)) {
            const unsigned off=(unsigned)((short*)a-samples)*2;
            const unsigned pos=(offset+(ticks-start)*192)%bytes;
            assert(pos<off || pos>=off+n+m);
            assert((off+bytes-pos)%bytes>=960);
        }
    }
};
struct TestSound {
    void Release(){delete this;}
    int CreateSoundBuffer(DSBUFFERDESC *d,TestBuffer **b,void*) {
        assert(d->lpwfxFormat->nSamplesPerSec==48000);
        *b=new TestBuffer;
        (*b)->bytes=d->dwBufferBytes;
        assert((*b)->bytes<=sizeof (*b)->samples);
        return 0;
    }
};
using LPDIRECTSOUNDBUFFER=TestBuffer*;
using LPDIRECTSOUND=TestSound*;
inline HRESULT DirectSoundCreate(void*,TestSound **d,void*){*d=new TestSound;return 0;}
