// Platform-independent diagnostics. No ROM or target SDK dependency.
#include "bench.h"
namespace bench {
Box fit(int w, int h, bool wideOutput, int sourceWidth, Size size) {
    const bool wideSource = sourceWidth == kWide;
    float dw = (float)w, dh = (float)h;
    if (wideOutput && !wideSource) dw *= .75f;
    if (!wideOutput && wideSource) dh *= .75f;
    if (size == SafeArea) { dw *= .9f; dh *= .9f; }
    // A letterboxed playfield on 480 lines only has room for 1x. Fill the
    // screen there instead of showing a quarter-size picture.
    if (size == Integer && dh < 2*kHeight) size = FullScreen;
    if (size == Integer) {
        // Whole lines first. Use whole columns too if that stays within a
        // tenth of the correct shape. The 432 pixel playfield at 3x loses
        // under three source columns per side on a 1280 pixel screen.
        const int rows = (int)dh / kHeight;
        dw *= (float)(rows * kHeight) / dh;
        dh = (float)(rows * kHeight);
        const int columns = (int)(dw / sourceWidth + .5f);
        const float exact = (float)(columns * sourceWidth);
        const float error = exact > dw ? exact-dw : dw-exact;
        if (error <= dw * .1f) dw = exact;
    }
    if (size != FullScreen) {
        // Start on a whole output pixel so repeated pixels stay even.
        dw = (float)(((int)(dw + .5f) - w) / 2 * 2 + w);
        dh = (float)(((int)(dh + .5f) - h) / 2 * 2 + h);
    }
    return { (w-dw)*.5f, (h-dh)*.5f, dw, dh };
}

int prescale(float output, int source, int limit) {
    int n = (int)(output / source);
    if (n * source < output) ++n;
    if (n < 1) n = 1;
    while (n > 1 && n * source + 1 > limit) --n;
    return n;
}

void Timing::reset() { *this = Timing{}; }
void Timing::present(U32 now, unsigned hz, U32 ticks, bool fresh) {
    // Unsigned subtraction also handles a wrapping millisecond counter.
    const U32 ms = now - previous;
    const U32 steps = ticks - previousTicks;
    previous = now;
    previousTicks = ticks;
    // A launch or resume establishes the baseline. Count no prefill blocks,
    // forced texture refresh, paused time or partial window from the last run.
    if (!running) {
        running = true;
        windowMs = windowCount = windowTicks = windowPictures = 0;
        return;
    }
    activeMs += ms;
    tickDelta += steps;
    windowTicks += steps;
    windowPictures += fresh ? 1u : 0u;
    ++frames;
    if (ms > maxMs) maxMs = ms;
    if (ms > 1000 || ms * hz > 1500) ++late;
    samples[next] = ms;
    next = (next + 1) % kSamples;
    windowMs += ms;
    ++windowCount;
    if (windowMs >= 1000 || ms >= 1000) {
        fps10 = windowMs ? (10000u * windowCount + windowMs/2) / windowMs : 0;
        ticks10 = windowMs ? (10000u * windowTicks + windowMs/2) / windowMs : 0;
        pictures10 = windowMs ? (10000u * windowPictures + windowMs/2) / windowMs : 0;
        windowMs = windowCount = windowTicks = windowPictures = 0;
    }
}
U32 Keys::update(U32 held, bool valid, U32 now) {
    // Don't replay buttons that were held during insertion or a pad change.
    if (!valid) { *this = Keys{}; return 0; }
    if (!armed) { if (!held) armed = true; return 0; }
    // Log only on release. Adding Back to an already-held Start must
    // never append a spurious diagnostic line during an exit chord.
    U32 edge = (held & ~last) & ~Save;
    if (!(held & Save) && (last & Save) && !timing) edge |= Save;
    last = held;
    if (held & Exit) {
        if (!timing) { timing = true; chordStart = now; }
        return (now - chordStart >= 900) ? (U32)Exit : 0u;
    }
    if (timing && (held & Save)) {
        // Breaking the exit chord cancels the hold and inhibits its release.
        *this=Keys{};
        return 0;
    }
    timing = false;
    return edge;
}
void Panel::sample(U32 total, U32 available) {
    totalKiB = total; freeKiB = available;
    if (available < lowKiB) lowKiB = available;
}
void Panel::reset() {
    timing.reset();
    costs=Pipeline{};
    worker=AudioHistory{};
    display=FrameHistory{};
    lowKiB = freeKiB;
}
void makePCM(short* dst, unsigned first, unsigned frames) {
    // One quiet instrument test. 375 Hz triangle, 375 ms per side, 125 ms gaps.
    for (unsigned i = 0; i < frames; ++i) {
        unsigned f = first+i, pos = f % (kRate/2), phase = pos % 128;
        int wave = (phase < 64 ? (int)phase : 128-(int)phase) - 32;
        unsigned gain = 0;
        if (pos < 18000 && f < (unsigned)kRate) {
            gain = pos < 256 ? pos : (18000-pos < 256 ? 18000-pos : 256);
        }
        short value = (short)(wave * (int)gain / 4);
        *dst++ = f < kRate/2 ? value : 0;
        *dst++ = f < kRate/2 ? 0 : value;
    }
}
}
