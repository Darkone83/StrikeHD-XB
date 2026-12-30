// Strike HD XB r0.3.7. DirectSound setup based on PokeRBXB, GPL-3.0.
// The sound worker owns the running machine. It never calls D3D. The
// display thread only reads completed VBlank snapshots under the lock.
#include <xtl.h>
#include <dsound.h>
#include <string.h>
#include "platform.h"
#include "playback.h"
#include "core/tick_trace.h"
namespace xb {
static_assert(DS_SAMPLES*60 == bench::kRate, "One tick must be 800 stereo frames");
static LPDIRECTSOUND ds;
static LPDIRECTSOUNDBUFFER buffer, stream;
static HANDLE quit, worker;
// guard serializes the sound device with start, stop and suspend. The
// renderer takes handoff only. No device or core call holds handoff.
static CRITICAL_SECTION guard, handoff;
static bool initialized, playing, failed, fault, suspended;
static unsigned input, slotTick[AudioRing::Blocks];
static DWORD lastMove, lastPoll, lastCursor, queryStart;
static AudioRing ring;
// The renderer owns one snapshot until it asks for another. Exchanging
// pointers avoids a full VRAM copy inside the shared lock every refresh.
// One staging snapshot lets the DSP cursor move during synthesis without
// borrowing any published slot.
static DSFrame storage[AudioRing::Blocks+2];
static DSFrame *staging;
static bool pending;
// The speaker passed every queued block. Until the next commit, the queue
// position is stale and only the playing slot is safe to publish.
static bool drained;
static DSFrame *frames[AudioRing::Blocks], *visible;
static unsigned visibleTick;
static SoundStats counters;
static SoundStats published;
// Kept off the hot handoff path. The main thread reads this while paused.
static bench::AudioHistory history;
static bench::AudioEvent event;
static DWORD previousEnd;
static bool chipTiming;
#if STRIKE_CORE_TIMING
static unsigned traceNow() { return GetTickCount(); }
#endif
static PlayResult state;
static unsigned activeSlot;
static short pcm[DS_SAMPLES*2];

// Publish the latest cursor before exchanging a retired slot with staging.
// Only the reader exchanges the published slot with visible. That slot is
// playing or queued, so the worker writes elsewhere until the next call.
static unsigned publish() {
    EnterCriticalSection(&handoff);
    activeSlot=drained ? ring.current(lastCursor) : ring.picture(lastCursor);
    published=counters;
    state=fault ? CoreFault : playing ? Live : Offline;
    unsigned buttons=input;
    LeaveCriticalSection(&handoff);
    return buttons;
}

static void failDevice() {
    ++counters.errors;
    stream->Stop();
    playing=suspended=false;
    failed=true;
    publish();
}

static bool generate(unsigned buttons) {
    const DWORD begin=GetTickCount();
    if (!ds_capture(buttons,staging)) {
        fault=true;
        return false;
    }
    const DWORD captured=GetTickCount();
    ds_audio(pcm);
    event.capture+=captured-begin;
    event.pcm+=GetTickCount()-captured;
    ++counters.ticks;
    pending=true;
    return true;
}

static bool commit(unsigned slot, bool *expired=NULL, unsigned safeBytes=0) {
    void *a=NULL, *b=NULL;
    DWORD n=0, m=0;
    if (FAILED(stream->Lock(slot*AudioRing::Bytes,AudioRing::Bytes,&a,&n,&b,&m,0))) return false;
    const bool valid=a && (!m || b) && n<=AudioRing::Bytes && m==AudioRing::Bytes-n;
    if (valid && expired) {
        // The sampled cursor may have aged in the driver, on preemption,
        // or during Lock. Never copy if that delay used the write margin.
        const DWORD elapsed=GetTickCount()-queryStart;
        if (elapsed && elapsed>=(safeBytes+191u)/192u) {
            stream->Unlock(a,0,b,0);
            *expired=true;
            return true;
        }
    }
    if (valid) {
        memcpy(a,pcm,n);
        if (m) memcpy(b,(const unsigned char*)pcm+n,m);
    }
    stream->Unlock(a,n,b,m);
    if (valid) {
        DSFrame *old=frames[slot];
        frames[slot]=staging;
        staging=old;
        slotTick[slot]=counters.ticks;
        pending=false;
        drained=false;
    }
    return valid;
}

static void account(DWORD begin) {
    DWORD elapsed=GetTickCount()-begin;
    counters.mixMs+=elapsed;
    ++counters.blocks;
    if (elapsed>counters.peakTickMs) counters.peakTickMs=elapsed;
}

static bool prefill(unsigned slot) {
    DWORD begin=GetTickCount();
    if (!generate(0) || !commit(slot)) return false;
    account(begin);
    return true;
}

static unsigned distanceTo(unsigned target, unsigned cursor) {
    return (target + AudioRing::Size - cursor)%AudioRing::Size;
}

// Use the old deadline before advancing the queue. A late mix can run
// past that deadline even when the next cursor has wrapped to the same
// slot. A modulo offset alone cannot distinguish full revolutions.
static bool sampleCursor(unsigned& guardBytes, bool& missed) {
    DWORD cursor=0, write=0;
    queryStart=GetTickCount();
    if (FAILED(stream->GetCurrentPosition(&cursor,&write)) || cursor>=AudioRing::Size)
        return false;
    const DWORD now=GetTickCount();
    const DWORD elapsed=now-lastPoll;
    event.query+=now-queryStart;
    if (elapsed>event.poll) event.poll=elapsed;
    if (elapsed>counters.peakPollMs) counters.peakPollMs=elapsed;
    lastPoll=now;
    const unsigned budget=ring.lead(lastCursor);
    // A timer estimate can report a possible gap but must never displace
    // a still-queued block on its own. Use cursor movement to retire it.
    // A full lap and a paused device can leave the same cursor. Preserve
    // every queued block unless cursor motion proves the deadline passed.
    missed=distanceTo(cursor,lastCursor)>=budget;
    if (missed) { event.cursorLate++; drained=true; }
    else if (elapsed>=(budget+191u)/192u) event.clockLate++;
    if (missed || elapsed>=(budget+191u)/192u) ++counters.gaps;
    if (cursor!=lastCursor) lastMove=now;
    else if (now-lastMove>300) return false;
    lastCursor=cursor;
    const unsigned left=(missed || elapsed>=AudioRing::Size/192u) ? 0 : ring.lead(cursor);
    if (left<event.minLead) event.minLead=left;
    if (left<counters.minLeadBytes) counters.minLeadBytes=left;
    // Ignore a malformed or unusable write cursor. If the device says
    // there is less than one whole block in the ring, no complete commit
    // could ever pass the lead check. Never touch the playing block.
    guardBytes=write<AudioRing::Size ? distanceTo(write,cursor) : 0;
    if (guardBytes>=AudioRing::Size-AudioRing::Bytes) guardBytes=0;
    return true;
}

static bool refill() {
    const DWORD previous=lastCursor;
    unsigned guardBytes;
    bool missed;
    if (!sampleCursor(guardBytes,missed)) return false;
    if (lastCursor==previous && !pending) return true;
    if (!pending && !missed && !ring.released(lastCursor)) return true;
    unsigned buttons=publish();
    unsigned retries=0;
    for (unsigned count=0;count<AudioRing::Blocks-1;) {
        unsigned slot=ring.next;
        const DWORD begin=GetTickCount();
        const bool generated=!pending;
        if (generated) {
            if (!generate(buttons)) return false;
            bool duringMix;
            if (!sampleCursor(guardBytes,duringMix)) return false;
            missed=missed || duringMix;
            buttons=publish();
        }
        // The hardware may have consumed every queued block while mixing.
        // Keep the exact generated pair and put it in the first safe slot.
        const unsigned active=ring.current(lastCursor);
        if (missed || active==slot || distanceTo(slot*AudioRing::Bytes,lastCursor)<guardBytes) {
            if (!missed && generated) { ++counters.gaps; ++event.guardLate; }
            slot=(active+1)%AudioRing::Blocks;
            if (distanceTo(slot*AudioRing::Bytes,lastCursor)<guardBytes)
                slot=(slot+1)%AudioRing::Blocks;
            if (distanceTo(slot*AudioRing::Bytes,lastCursor)<guardBytes) {
                // A long write lead can leave less than a single aligned
                // block available. Retry the exact pending pair next poll.
                if (generated) account(begin);
                publish();
                return true;
            }
        }
        bool expired=false;
        const unsigned safeBytes=distanceTo(slot*AudioRing::Bytes,lastCursor)-guardBytes;
        const DWORD writeStart=GetTickCount();
        const bool committed=commit(slot,&expired,safeBytes);
        event.write+=GetTickCount()-writeStart;
        if (!committed) return false;
        if (generated) account(begin);
        ring.next=slot;
        if (expired) {
            ++event.retries;
            // Keep the staged block intact. Retry once with a fresh cursor.
            const unsigned before=counters.gaps;
            if (!sampleCursor(guardBytes,missed)) return false;
            if (before==counters.gaps && distanceTo(slot*AudioRing::Bytes,lastCursor)<guardBytes) {
                ++counters.gaps;
                ++event.guardLate;
            }
            buttons=publish();
            if (++retries>1) return true;
            continue;
        }
        ++count;
        ring.advance();
        buttons=publish();
        if (!ring.released(lastCursor)) break;
        missed=false;
    }
    return true;
}

static bool pump() {
    event=bench::AudioEvent{};
    event.at=previousEnd;
    const DWORD begin=GetTickCount();
    event.idle=begin-previousEnd;
    event.tick=counters.ticks;
    event.lead=event.minLead=ring.lead(lastCursor);
    const unsigned before=counters.gaps;
#if STRIKE_CORE_TIMING
    DSCoreTrace trace={};
    trace.now=traceNow;
    trace.detailed=chipTiming ? 1 : 0;
    ds_trace=&trace;
#endif
    const bool ok=refill();
#if STRIKE_CORE_TIMING
    ds_trace=NULL;
    event.detailed=trace.detailed;
    event.snapshot=trace.snapshotMs;
    event.sound=trace.soundMs;
    event.mix=trace.mixMs;
    event.samples=trace.samples;
    event.cycles=trace.cycles;
#endif
    previousEnd=GetTickCount();
    event.span=previousEnd-begin;
    event.blocks=counters.ticks-event.tick;
    event.gaps=counters.gaps-before;
    event.deferred=pending ? 1u : 0u;
    history.add(event);
    return ok;
}

void getAudioHistory(bench::AudioHistory& out) {
    if (!initialized) return;
    EnterCriticalSection(&guard);
    out=history;
    LeaveCriticalSection(&guard);
}
void setChipTiming(bool enabled) {
    if (!initialized) return;
    EnterCriticalSection(&guard);
    chipTiming=enabled;
    LeaveCriticalSection(&guard);
}

static DWORD WINAPI audioWorker(LPVOID) {
    DWORD wait=2;
    while (WaitForSingleObject(quit,wait)==WAIT_TIMEOUT) {
        EnterCriticalSection(&guard);
        const DWORD begin=GetTickCount();
        const unsigned before=counters.blocks;
        if (playing && !pump()) {
            if (fault) { stream->Stop(); playing=false; publish(); }
            else failDevice();
        }
        // A long fill already used the poll period. Inspect the device
        // again immediately. Bound these passes under sustained overload.
        wait=wait && before!=counters.blocks && GetTickCount()-begin>=2 ? 0 : 2;
        LeaveCriticalSection(&guard);
    }
    return 0;
}

PlayResult startAudio(bool fresh,bool muted) {
    if (!initialized) return Offline;
    EnterCriticalSection(&guard);
    if (fresh) {
        counters=SoundStats{};
        counters.minLeadBytes=AudioRing::Size;
        fault=suspended=false;
        history=bench::AudioHistory{};
        for (unsigned i=0;i<AudioRing::Blocks;++i) frames[i]=storage+i;
        visible=storage+AudioRing::Blocks;
        staging=visible+1;
        pending=drained=false;
        visibleTick=0;
    }
    input=0;
    buffer->Stop();
    if (!failed && !fault) {
        bool ok=SUCCEEDED(stream->SetVolume(muted ? -10000 : 0));
        if (!suspended) {
            ring.next=0;
            lastCursor=0;
            // Generate immediately, without waiting for display refreshes.
            for (unsigned i=0; ok && i<AudioRing::Blocks; ++i) ok=prefill(i);
        }
        if (ok) ok=SUCCEEDED(stream->SetCurrentPosition(lastCursor));
        if (ok) ok=SUCCEEDED(stream->Play(0,0,DSBPLAY_LOOPING));
        if (ok) {
            previousEnd=lastMove=lastPoll=GetTickCount();
            playing=true; suspended=false;
        } else if (!fault) failDevice();
    }
    publish();
    PlayResult result=state;
    LeaveCriticalSection(&guard);
    return result;
}

PlayResult readFrame(unsigned buttons, const DSFrame*& current, unsigned& shown, SoundStats& stats) {
    EnterCriticalSection(&handoff);
    input=buttons;
    PlayResult result=state;
    if (result==Live) {
        unsigned slot=activeSlot;
        // A missed deadline can expose stale hardware slots. Never swap a
        // previously consumed slot back onto the display.
        if (!visibleTick || (int)(slotTick[slot]-visibleTick)>0) {
            DSFrame *old=visible;
            visible=frames[slot];
            frames[slot]=old;
            visibleTick=slotTick[slot];
        }
        current=visible;
        shown=visibleTick;
    }
    stats=published;
    LeaveCriticalSection(&handoff);
    return result;
}

void resetAudioStats(SoundStats &stats) {
    if (!initialized) return;
    EnterCriticalSection(&guard);
    // Keep the sequence and all queued audio intact across a paused reset.
    history=bench::AudioHistory{};
    previousEnd=GetTickCount();
    unsigned ticks=counters.ticks;
    counters=SoundStats{};
    counters.ticks=ticks;
    counters.minLeadBytes=AudioRing::Size;
    stats=counters;
    publish();
    LeaveCriticalSection(&guard);
}

void stopAudio(SoundStats &stats) {
    if (!initialized) return;
    EnterCriticalSection(&guard);
    if (buffer) buffer->Stop();
    if (playing) {
        // Latch the current block before pausing. Resume reuses the same
        // buffer and snapshot sequence, without generating another prefill.
        if (worker && !pump() && !fault) failDevice();
        stream->Stop();
        playing=false;
        suspended=!failed && !fault;
    }
    stats=counters;
    publish();
    LeaveCriticalSection(&guard);
}
void closeAudio() {
    if (quit) SetEvent(quit);
    if (worker) {
        WaitForSingleObject(worker,INFINITE);
        CloseHandle(worker); worker=NULL;
    }
    SoundStats finalStats={};
    stopAudio(finalStats);
    if (quit) { CloseHandle(quit); quit=NULL; }
    if (stream) { stream->Release(); stream=NULL; }
    if (buffer) { buffer->Release(); buffer=NULL; }
    if (ds) { ds->Release(); ds=NULL; }
    if (initialized) {
        DeleteCriticalSection(&guard);
        DeleteCriticalSection(&handoff);
        initialized=false;
    }
}
bool openAudio() {
    InitializeCriticalSection(&guard);
    InitializeCriticalSection(&handoff);
    state=Offline;
    initialized=true; failed=false; playing=false;
    suspended=fault=false;
    HRESULT hr=DirectSoundCreate(NULL,&ds,NULL);
    if (FAILED(hr) || !ds) { closeAudio(); return false; }
    WAVEFORMATEX w;
    ZeroMemory(&w,sizeof(w));
    w.wFormatTag=WAVE_FORMAT_PCM;
    w.nChannels=2;
    w.nSamplesPerSec=bench::kRate;
    w.wBitsPerSample=16;
    w.nBlockAlign=4;
    w.nAvgBytesPerSec=w.nSamplesPerSec*4;
    DSBUFFERDESC d;
    ZeroMemory(&d,sizeof(d));
    d.dwSize=sizeof(d);
    d.dwBufferBytes=bench::kPCMBytes;
    d.lpwfxFormat=&w;
    hr=ds->CreateSoundBuffer(&d,&buffer,NULL);
    if (FAILED(hr) || !buffer) { closeAudio(); return false; }
    void *first=NULL,*second=NULL;
    DWORD n=0,m=0;
    hr=buffer->Lock(0,bench::kPCMBytes,&first,&n,&second,&m,0);
    if (FAILED(hr)) { closeAudio(); return false; }
    bool ok=first && (m==0 || second) && n+m==bench::kPCMBytes && !(n%4) && !(m%4);
    if (ok) {
        bench::makePCM((short*)first,0,n/4);
        if (m) bench::makePCM((short*)second,n/4,m/4);
    }
    buffer->Unlock(first,n,second,m);
    if (!ok) { closeAudio(); return false; }
    d.dwBufferBytes=AudioRing::Size;
    hr=ds->CreateSoundBuffer(&d,&stream,NULL);
    if (FAILED(hr) || !stream) { closeAudio(); return false; }
    quit=CreateEvent(NULL,TRUE,FALSE,NULL);
    if (quit) worker=CreateThread(NULL,0,audioWorker,NULL,0,NULL);
    if (!worker) { closeAudio(); return false; }
    SetThreadPriority(worker,THREAD_PRIORITY_ABOVE_NORMAL);
    return true;
}
bool stereoTest() {
    if (!buffer) return false;
    buffer->Stop();
    if (FAILED(buffer->SetCurrentPosition(0))) return false;
    return SUCCEEDED(buffer->Play(0,0,0));
}
} // namespace xb
