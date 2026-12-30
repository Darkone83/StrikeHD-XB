#pragma once
#include "bench.h"
#include "core/sxp.h"
namespace ui {
enum Page { Select, Loading, Playing, Pause, Options, Telemetry, Confirm, Problem };
enum Status { Missing, Invalid, Installed };
enum Command { None, Scan, Launch, Resume, Suspend, Leave, Configure, Report, Test, ResetStats };
enum { OptionRows=5 };
struct Launcher {
    Page page;
    Status files[SP_COUNT];
    unsigned selected, row, last;
    bool running, muted, gate, backTap;
    const char *problem;
    void show(Page p);
    Command update(unsigned held,unsigned pad,bool back,bool valid,bench::Panel& panel);
};
enum { ArtBytes=128*128*3*SP_COUNT };
void draw(bench::Canvas& canvas,const bench::Panel& panel,const Launcher& menu,
          bool haveArt);
}
