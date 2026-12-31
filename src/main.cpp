// Strike HD XB | r0.3.8 | Darkone83
#include "core/desert_game.h"
#include <xtl.h>
#include "platform.h"
#include "launcher.h"
#include "../generated/collection.h"
#include "playback.h"
namespace {
bench::Surface surface;
bench::Panel panel;
bench::Keys buttons;
DWORD messageTime;
ui::Launcher menu;
bench::Canvas canvas;
DSFrame offlineFrame;
const DSFrame *frame;
xb::SoundStats sound;
xb::PlayResult playback;
unsigned shown;
unsigned gameFrames, gameWidth;
short pcm[2*DS_SAMPLES];

void status(const char *msg) {
    messageTime=GetTickCount();
    panel.message=msg;
}
void sampleMemory() {
    MEMORYSTATUS s;
    ZeroMemory(&s,sizeof(s));
    s.dwLength=sizeof(s);
    GlobalMemoryStatus(&s);
    panel.sample(s.dwTotalPhys/1024u,s.dwAvailPhys/1024u);
}
// Modern MSVC inline printf wrappers require desktop CRT helpers missing in
// RXDK. Build this length-delimited record using only 32-bit arithmetic.
struct SnapshotLine {
    char data[1024];
    unsigned length = 0;
    bool ok = true;

    void put(char c) {
        if (length < sizeof(data)) data[length++] = c;
        else ok = false;
    }
    void text(const char* value) {
        while (ok && *value) put(*value++);
    }
    void field(const char* key, unsigned value) {
        text(key);
        char digits[10];
        unsigned count = 0;
        do {
            digits[count++] = (char)('0' + value % 10u);
            value /= 10u;
        } while (value);
        while (count) put(digits[--count]);
    }
};

// All I/O is explicit and runs on the main thread with playback stopped.
// "at" is a wrapping millisecond timestamp on the same clock for both threads.
static bool saveLine(HANDLE f,SnapshotLine& line) {
    DWORD written=0;
    return line.ok && WriteFile(f,line.data,line.length,&written,NULL) && written==line.length;
}

static bool saveAudio(HANDLE f,const char *label,const bench::AudioEvent& e) {
    SnapshotLine l;
    l.text(label);
    l.field(" at=",e.at);
    l.field(" tick=",e.tick);
    l.field(" windowMs=",e.window());
    l.field(" idleMs=",e.idle);
    l.field(" refillMs=",e.span);
    l.field(" pollMs=",e.poll);
    l.field(" blocks=",e.blocks);
    l.field(" queryMs=",e.query);
    l.field(" writeMs=",e.write);
    l.field(" gameMs=",e.gameMs());
    l.field(" snapshotMs=",e.snapshot);
    l.field(" soundMs=",e.sound);
    l.field(" resampleMs=",e.pcm);
    l.field(" chipTiming=",e.detailed);
    if (e.detailed) {
        l.field(" z80BusMs=",e.z80Ms());
        l.field(" fmPsgMs=",e.mix);
    }
    l.field(" z80Cycles=",e.cycles);
    l.field(" nativePairs=",e.samples);
    l.field(" startLeadBytes=",e.lead);
    l.field(" minLeadBytes=",e.minLead);
    l.field(" warnings=",e.gaps);
    l.field(" cursorLate=",e.cursorLate);
    l.field(" clockLate=",e.clockLate);
    l.field(" guardLate=",e.guardLate);
    l.field(" canceledLocks=",e.retries);
    l.field(" pending=",e.deferred);
    if (const bench::FrameEvent *match=panel.display.overlap(e)) {
        l.field(" overlapAt=",match->at);
        l.field(" frameMs=",match->span);
        l.field(" drawMs=",match->draw);
        l.field(" presentMs=",match->present);
    }
    l.text("\r\n");
    return saveLine(f,l);
}
static bool saveFrame(HANDLE f,const char *label,const bench::FrameEvent& e) {
    SnapshotLine l;
    l.text(label);
    l.field(" at=",e.at);
    l.field(" shown=",e.tick);
    l.field(" spanMs=",e.span);
    l.field(" handoffMs=",e.wait);
    l.field(" lockMs=",e.lock);
    l.field(" drawMs=",e.draw);
    l.field(" submitMs=",e.submit);
    l.field(" presentMs=",e.present);
    l.field(" otherMs=",e.other);
    l.text("\r\n");
    return saveLine(f,l);
}

bool logSnapshot() {
    SnapshotLine line;
    const bench::Timing& t=panel.timing;
    line.field("r0.3.8 tick=",GetTickCount());
    line.text(" mode=");
    line.text(panel.mode);
    line.text(panel.screenWide ? " output=16:9" : " output=4:3");
    line.field(" hz=",panel.hz);
    line.field(" source=",panel.wide ? bench::kWide : bench::kNarrow);
    line.text(panel.pattern ? "x224 view=bars" : panel.stalls ? "x224 view=stalls" : "x224 view=stats");
    line.field(" size=",(unsigned)panel.view.size);
    line.field(" filter=",(unsigned)panel.view.filter);
    line.field(" queueMs=",xb::AudioRing::Size/192);
    line.field(" totalKiB=",panel.totalKiB);
    line.field(" freeKiB=",panel.freeKiB);
    line.field(" lowKiB=",panel.lowKiB);
    line.field(" gameTicks=",gameFrames);
    line.field(" gameWidth=",gameWidth);
    line.field(" faultPC=",ds_fault_pc());
    line.text(" game=");
    line.text(sp_games[menu.selected].file);
    line.field(" audioGaps=",panel.gaps);
    line.field(" audioErrors=",panel.audioErrors);
    line.field(" tickMaxMs=",panel.mixMax);
    line.field(" mixMs=",sound.mixMs);
    line.field(" blocks=",sound.blocks);
    line.field(" pollMaxMs=",panel.pollMax);
    line.field(" minLeadMs=",panel.leadMin);
    const bench::Pipeline& v=panel.costs;
    line.text(v.linear?" tex=linear":" tex=swizzled");
    line.field(" pictures=",v.pictures);
    line.field(" reused=",v.reused);
    line.field(" presents=",v.presents);
    line.field(" waitMs=",v.waitMs);
    line.field(" lockMs=",v.lockMs);
    line.field(" renderMs=",v.renderMs);
    line.field(" submitMs=",v.submitMs);
    line.field(" presentMs=",v.presentMs);
    line.field(" muted=",menu.muted?1u:0u);
    line.field(" dsound=",panel.audio ? 1u : 0u);
    line.field(" pad=",(unsigned)panel.port);
    line.field(" intervals=",t.frames);
    line.field(" fps10=",t.fps10);
    line.field(" ticks10=",t.ticks10);
    line.field(" pictures10=",t.pictures10);
    line.field(" activeMs=",t.activeMs);
    line.field(" tickDelta=",t.tickDelta);
    line.field(" maxMs=",t.maxMs);
    line.field(" late=",t.late);
    const bench::AudioHistory& a=panel.worker;
    const bench::FrameHistory& d=panel.display;
    line.field(" incidents=",a.events);
    line.field(" canceledLocks=",a.retries);
    line.field(" deferred=",a.deferred);
    line.text("\r\n");
    if (!line.ok) return false;
    HANDLE f=CreateFileA("D:\\strike-r038.log",GENERIC_WRITE,FILE_SHARE_READ,NULL,
                         OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) return false;
    bool ok=SetFilePointer(f,0,NULL,FILE_END)!=0xffffffffUL && saveLine(f,line);
    if (ok && a.slow.window()) ok=saveAudio(f,"maxWorker",a.slow);
    if (ok && a.events) ok=saveAudio(f,"focusAudio",a.incident);
    if (ok && d.slow.span) ok=saveFrame(f,"maxFrame",d.slow);
    for (unsigned i=0;ok && i<a.recent.count;++i) ok=saveAudio(f,"audio",a.recent.get(i));
    for (unsigned i=0;ok && i<d.recent.count;++i) ok=saveFrame(f,"frame",d.recent.get(i));
    CloseHandle(f);
    return ok;
}
static_assert(bench::kPitch==DS_PITCH && bench::kWide==432 && bench::kHeight==224,
              "Strike VDP and Xbox texture layout must agree");

static const char *const paths[SP_COUNT]={
    "D:\\data\\desert.sxp","D:\\data\\jungle.sxp","D:\\data\\urban.sxp"
};
unsigned char art[ui::ArtBytes];
bool haveArt;
xb::GameClock clock60;
HANDLE openInput(const char *name) {
    return CreateFileA(name,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
}
int readBytes(void *f,unsigned char *p,unsigned n) {
    DWORD got=0;
    return ReadFile((HANDLE)f,p,n,&got,NULL) && got==n;
}

void scan() {
    for (unsigned i=0;i<SP_COUNT;++i) {
        menu.files[i]=ui::Missing;
        if (!strikeCompiled[i]) continue;
        HANDLE f=openInput(paths[i]);
        if (f==INVALID_HANDLE_VALUE) continue;
        unsigned char header[SP_HEADER];
        DWORD size=GetFileSize(f,NULL);
        menu.files[i]=readBytes(f,header,SP_HEADER) && sp_check(i,size,header) ?
                      ui::Installed : ui::Invalid;
        CloseHandle(f);
    }
}

void startGame() {
    const unsigned i=menu.selected;
    ds_unload();
    if (!strikeCompiled[i]) {
        menu.problem="REBUILD WITH THIS GAME";
        menu.show(ui::Problem);
        return;
    }
    HANDLE f=openInput(paths[i]);
    if (f==INVALID_HANDLE_VALUE) {
        menu.files[i]=ui::Missing;
        menu.problem="GAME DATA MISSING";
        menu.show(ui::Problem);
        return;
    }
    bool ok=sp_unpack(i,GetFileSize(f,NULL),readBytes,f,ds_image(),SP_MAX)!=0;
    CloseHandle(f);
    if (!ok || !ds_launch(i,panel.wide)) {
        ds_unload();
        menu.files[i]=ui::Invalid;
        menu.problem="INVALID GAME DATA";
        menu.show(ui::Problem);
        return;
    }
    menu.files[i]=ui::Installed;
    menu.running=true;
    panel.gameTitle=sp_games[i].name;
    panel.stalls=panel.chipTiming=false;
    xb::setChipTiming(false);
    menu.show(ui::Playing);
    panel.message=NULL;
    panel.pattern=false;
    clock60.reset();
    sampleMemory();
    panel.reset();
    gameFrames=gameWidth=panel.sourceWidth=0;
    shown=0; frame=NULL;
    sound=xb::SoundStats{};
    playback=panel.audio ? xb::startAudio(true,menu.muted) : xb::Offline;
}

void updateStats() {
    panel.gaps=sound.gaps;
    panel.audioErrors=sound.errors;
    panel.mixMax=sound.peakTickMs;
    panel.mixMean=panel.costs.mean(sound.mixMs,sound.blocks);
    panel.sourceWidth=gameWidth;
    panel.pollMax=sound.peakPollMs;
    panel.leadMin=sound.minLeadBytes<xb::AudioRing::Size ? sound.minLeadBytes/192 : 0;
}

bool drawMenu() {
    if (menu.page==ui::Telemetry) bench::draw(canvas,panel);
    else ui::draw(canvas,panel,menu,haveArt);
    return xb::presentMenu(canvas);
}

void run() {
    xb::initInput();
    if (!xb::openVideo(panel)) { xb::closeInput(); return; }
    panel.audio=xb::openAudio();
    HANDLE f=openInput("D:\\ui\\launch.rgb");
    if (f!=INVALID_HANDLE_VALUE) {
        haveArt=GetFileSize(f,NULL)==sizeof art && readBytes(f,art,sizeof art);
        CloseHandle(f);
    }
    bench::buildAtlas(surface, haveArt ? art : NULL);
    if (!xb::openMenu(surface)) {
        xb::closeAudio(); xb::closeVideo(); xb::closeInput();
        return;
    }
    scan();
    for(unsigned i=0;i<SP_COUNT;++i) if(menu.files[i]==ui::Installed) { menu.selected=i; break; }
    menu.show(ui::Select);
    sampleMemory();
    panel.reset();
    DWORD sampled=GetTickCount();
    for (;;) {
        const DWORD now=GetTickCount();
        if ((DWORD)(now-messageTime)>=2200) panel.message=NULL;
        if ((DWORD)(now-sampled)>=500) { sampleMemory(); sampled=now; }
        bool changed=false, back=false;
        unsigned pad=0;
        const unsigned held=xb::poll(panel.port,changed,pad,back);
        const bool valid=panel.port!=0 && !changed;
        if (buttons.update(held,valid,now)&bench::Exit) break;
        ui::Command cmd=menu.update(held,pad,back,valid,panel);
        switch(cmd) {
        case ui::Scan: scan(); break;
        case ui::Launch:
            if (!drawMenu()) goto done;
            startGame();
            break;
        case ui::Suspend:
            xb::stopAudio(sound);
            if (playback==xb::Live) gameFrames=sound.ticks;
            xb::getAudioHistory(panel.worker);
            panel.timing.running=false;
            updateStats(); sampleMemory();
            break;
        case ui::Resume:
            clock60.reset(); shown=0;
            xb::setChipTiming(panel.chipTiming);
            playback=panel.audio ? xb::startAudio(false,menu.muted) : xb::Offline;
            break;
        case ui::Leave:
            xb::stopAudio(sound); ds_unload(); scan();
            panel.pattern=false;
            break;
        case ui::Configure:
            if (menu.running) ds_wide(panel.wide);
            break;
        case ui::ResetStats:
            if (panel.audio) xb::resetAudioStats(sound);
            updateStats();
            break;
        case ui::Report:
            sampleMemory(); updateStats();
            status(logSnapshot()?"SAVED  /  STRIKE-R038.LOG":"LOG FAILED  /  CHECK WRITE ACCESS");
            break;
        case ui::Test:
            xb::pulse();
            status(xb::stereoTest()?"STEREO TEST  /  LEFT THEN RIGHT":"AUDIO UNAVAILABLE");
            break;
        default: break;
        }
        const bench::Pipeline before=panel.costs;
        bool upload=false;
        if (menu.page==ui::Playing) {
            const unsigned input=(valid && !menu.gate && !back)?pad:0;
            if (playback==xb::Live) {
                const unsigned previous=shown;
                DWORD begin=GetTickCount();
                playback=xb::readFrame(input,frame,shown,sound);
                panel.costs.waitMs+=GetTickCount()-begin;
                gameFrames=sound.ticks;
                if (playback==xb::Live && previous!=shown) {
                    gameWidth=frame->width;
                    upload=true;
                }
            }
            if (playback==xb::Offline) {
                panel.audio=false;
                unsigned ticks=clock60.due(GetTickCount());
                while (ticks--) {
                    frame=&offlineFrame;
                    gameWidth=ds_capture(input,&offlineFrame);
                    if (!gameWidth) { playback=xb::CoreFault; break; }
                    ds_audio(pcm);
                    ++gameFrames;
                    upload=true;
                }
            }
            if (playback==xb::CoreFault) {
                xb::stopAudio(sound); panel.timing.running=false;
                xb::getAudioHistory(panel.worker);
                menu.problem="GAME STOPPED";
                updateStats(); sampleMemory();
                logSnapshot();
                menu.running=false;
                menu.show(ui::Problem);
            }
        }
        if (menu.page==ui::Playing) {
            if (!frame || !xb::present(*frame,surface,panel.view,upload,panel.costs)) break;
            const DWORD end=GetTickCount();
            if (panel.timing.running) {
                const bench::Pipeline& v=panel.costs;
                bench::FrameEvent e={};
                e.at=panel.timing.previous;
                e.tick=playback==xb::Live ? shown : gameFrames;
                e.span=end-e.at;
                e.wait=v.waitMs-before.waitMs;
                e.lock=v.lockMs-before.lockMs;
                e.draw=v.renderMs-before.renderMs;
                e.submit=v.submitMs-before.submitMs;
                e.present=v.presentMs-before.presentMs;
                const unsigned accounted=e.wait+e.lock+e.draw+e.submit+e.present;
                e.other=e.span>accounted ? e.span-accounted : 0;
                panel.display.add(e,panel.hz);
            }
            panel.timing.present(end,panel.hz,gameFrames,upload);
        } else if (!drawMenu()) break;
        ++panel.frame;
    }
done:
    xb::closeInput();
    xb::closeAudio();
    xb::closeVideo();
}
}
void __cdecl main() {
    run();
    XLaunchNewImage(NULL,NULL);
}
