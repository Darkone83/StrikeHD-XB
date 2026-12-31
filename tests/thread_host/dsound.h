#pragma once
enum {DSBPLAY_LOOPING=1,WAVE_FORMAT_PCM=1};
struct WAVEFORMATEX {
    unsigned wFormatTag,nChannels,nSamplesPerSec,wBitsPerSample,nBlockAlign,nAvgBytesPerSec;
};
struct DSBUFFERDESC {unsigned dwSize,dwBufferBytes;WAVEFORMATEX *lpwfxFormat;};
struct TestBuffer {
    short samples[96000];
    unsigned bytes=0;
    bool active=false;
    void Release(){delete this;}
    void Stop(){active=false;}
    HRESULT SetVolume(int){return 0;}
    HRESULT SetCurrentPosition(DWORD p){test::s.cursor=p;return 0;}
    HRESULT GetCurrentPosition(DWORD *p,DWORD *w) {
        test::gate(test::Cursor);
        *p=test::s.cursor;
        *w=(*p+960)%bytes;
        return 0;
    }
    HRESULT Play(int,int,int){active=true;return 0;}
    HRESULT Lock(unsigned off,DWORD n,void **a,DWORD *lenA,void **b,DWORD *lenB,int) {
        assert(off+n<=bytes && n>=1200);
        if(active){
            auto cursor=test::s.cursor.load();
            assert(cursor<off || cursor>=off+n);
            test::gate(test::Lock);
        }
        *a=samples+off/2;
        *b=samples+off/2+600;
        *lenA=1200;
        *lenB=n-1200;
        return 0;
    }
    void Unlock(void*,DWORD,void*,DWORD){if(active)test::gate(test::Unlock);}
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
