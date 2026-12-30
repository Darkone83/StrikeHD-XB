#include "launcher.h"
#include "core/desert_game.h"

namespace ui {
void Launcher::show(Page p) {
    page=p; row=0; gate=true; last=0; backTap=false;
}

// Held buttons may cross page boundaries, actions must not. Start and Back
// retain their original gameplay and dashboard functions in the host.
Command Launcher::update(unsigned held,unsigned pad,bool back,bool valid,bench::Panel& panel) {
    if (!valid || (held&bench::Exit)) {
        gate=true; backTap=false; last=0;
        if (!valid && page==Playing) { show(Pause); return Suspend; }
        return None;
    }
    const unsigned keys=held | (pad<<8);
    if (gate) {
        if (!back && !keys) gate=false;
        return None;
    }
    if (back) { backTap=true; last=keys; return None; }
    bool tap=backTap; backTap=false;
    unsigned edge=keys&~last;
    bool releasedStart=(last&bench::Save) && !(keys&bench::Save);
    last=keys;
    bool accept=(edge&(bench::Aspect|bench::Save))!=0;
    bool cancel=tap || (edge&bench::Reset);
    int side=!!(edge&(DS_RIGHT<<8))-!!(edge&(DS_LEFT<<8));
    int vertical=!!(edge&(DS_DOWN<<8))-!!(edge&(DS_UP<<8));
    int step=side?side:vertical;
    switch(page) {
    case Select:
        if (step) selected=(selected+SP_COUNT+step)%SP_COUNT;
        if (edge&bench::Sound) { show(Options); break; }
        if (edge&bench::Pattern) return Scan;
        if (accept) { show(Loading); return Launch; }
        break;
    case Problem:
        if (cancel) { show(Select); return None; }
        if (accept) { show(Loading); return Launch; }
        if (edge&bench::Pattern) { show(Select); return Scan; }
        break;
    case Playing:
        if (tap) { show(Pause); return Suspend; }
        break;
    case Pause:
        if (step) row=(row+4+step)%4;
        if (cancel || (accept && !row)) { show(Playing); return Resume; }
        if (accept) {
            if (row==1) show(Options);
            else if (row==2) { panel.message=nullptr; panel.pattern=panel.stalls=false; show(Telemetry); }
            else show(Confirm);
        }
        break;
    case Confirm:
        if (cancel) { show(Pause); break; }
        if (accept) { running=false; show(Select); return Leave; }
        break;
    case Options:
        if (cancel) { show(running?Pause:Select); break; }
        if (vertical) row=(row+OptionRows+vertical)%OptionRows;
        if (accept || side) {
            const int change=side<0?-1:1;
            switch(row) {
            case 0: panel.wide=!panel.wide; return Configure;
            case 1: panel.view.size=(bench::Size)((panel.view.size+bench::SizeCount+change)%bench::SizeCount); break;
            case 2: panel.view.filter=(bench::Filter)((panel.view.filter+bench::FilterCount+change)%bench::FilterCount); break;
            case 3: muted=!muted; return Configure;
            default: if (accept) show(running?Pause:Select); break;
            }
        }
        break;
    case Telemetry:
        if (tap) { panel.pattern=false; show(Pause); break; }
        if (side && !panel.pattern) panel.stalls=!panel.stalls;
        if (panel.stalls && !panel.pattern && (edge&(DS_UP<<8))) {
            // A new timing mode starts a clean capture on resume.
            panel.chipTiming=!panel.chipTiming;
            panel.reset();
            return ResetStats;
        }
        if (edge&bench::Pattern) panel.pattern=!panel.pattern;
        if (edge&bench::Aspect) { panel.wide=!panel.wide; return Configure; }
        if (edge&bench::Reset) { panel.reset(); return ResetStats; }
        if (edge&bench::Sound) return Test;
        if (releasedStart) return Report;
        break;
    default: break;
    }
    return None;
}
}
