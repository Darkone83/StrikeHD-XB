#pragma once
#include "core/desert_game.h"

namespace xb {
// One hardware block equals one complete game tick. The sound device is
// the clock. There is no second software queue or rate adjustment.
//
// Six blocks hold 100 ms, enough for the 70 ms ticks seen in the r0.3.4
// capture. The display runs Ahead blocks in front of the speaker, so the
// extra depth adds no input lag. The sound follows the picture by 50 ms.
struct AudioRing {
    enum { Blocks=6, Ahead=Blocks-3, Bytes=4*DS_SAMPLES, Size=Blocks*Bytes };
    unsigned next;
    unsigned current(unsigned cursor) const { return cursor / Bytes; }
    bool released(unsigned cursor) const { return current(cursor)!=next; }
    // Slot to display. Never select a slot that is still waiting for its
    // block, so a late worker shortens the distance instead.
    unsigned picture(unsigned cursor) const {
        const unsigned playing=current(cursor);
        const unsigned later=(next+Blocks-playing-1)%Blocks;
        return (playing+(later<Ahead ? later : (unsigned)Ahead))%Blocks;
    }
    void advance() { next=(next+1)%Blocks; }
    unsigned lead(unsigned cursor) const {
        return (next*Bytes + Size - cursor - 1)%Size + 1;
    }
};

// Only used if DirectSound is unavailable. Fractional ticks carry across
// display intervals on both PAL and NTSC.
struct GameClock {
    unsigned previous, phase;
    bool running;
    void reset() { running=false; }
    unsigned due(unsigned now) {
        if (!running) {
            running=true; previous=now; phase=500;
            return 1;
        }
        unsigned elapsed=now-previous;
        previous=now;
        phase+=elapsed*60;
        unsigned ticks=phase/1000;
        phase%=1000;
        return ticks;
    }
};
}
