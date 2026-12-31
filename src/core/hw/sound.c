/* Genesis sound hardware. See sound.h. */
#include "rx_types.h"
#include "genesis.h"
#include "sound.h"
#include "ym2612.h"
#include "z80.h"
#include "tick_trace.h"
#if STRIKE_CORE_TIMING
DSCoreTrace *ds_trace;
#endif
#define YMW(src, p, v) ym_write(p, v)

#define Z80_MCLK  15u                 /* Z80 runs at master / 15 */
#define PSG_MCLK  240u                /* PSG counters tick at master / 15 / 16 */
#define Z80_INT_MCLK (228u * Z80_MCLK) /* /INT is held for about one scanline */

typedef struct {
    uint16_t tone[3];
    uint8_t vol[4], noise, latch;
    int16_t cnt[4];
    uint8_t pol[4];
    uint16_t lfsr;
    uint32_t frac;                    /* master clocks not yet turned into ticks */
} psg_t;

static struct {
    z80 z;
    uint64_t z80_mclk;               /* sound hardware time, master clocks */
    uint64_t ym_next;                /* time of next YM2612 sample */
    uint64_t int_end;                /* /INT deasserts at this time */
    int busreq, reset;               /* 68000 control of the Z80 */
    uint32_t bank;                   /* Z80 $8000 window = 68000 bank << 15 */
    psg_t psg;
    int32_t dc_x[2], dc_y[2];        /* DC blocker state, 16.16 */
} S;

/* Output mix levels (256 = 100%). Host-side only: not part of the
 * emulated state, so they never affect lockstep or save states. */
static int32_t fm_gain = 256, psg_gain = 256;

void snd_set_levels(int fm_pct, int psg_pct)
{
    fm_gain = fm_pct * 256 / 100;
    psg_gain = psg_pct * 256 / 100;
}

/* ---------------- output ring ---------------- */
#define RING 16384                   /* stereo frames, ~0.3 s */
static int16_t ring[RING * 2];
static unsigned ring_w, ring_r;

static void push(int32_t l, int32_t r)
{
    if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
    if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
    if (ring_w - ring_r >= RING) ring_r++;           /* nobody is reading: drop oldest */
    unsigned i = ring_w++ % RING;
    ring[2 * i] = (int16_t)l;
    ring[2 * i + 1] = (int16_t)r;
}

void snd_psg_regs(uint8_t vol[4], uint16_t tone[3], int *noise)
{
    for (int i = 0; i < 4; i++) vol[i] = S.psg.vol[i];
    for (int i = 0; i < 3; i++) tone[i] = S.psg.tone[i];
    *noise = S.psg.noise;
}

int snd_available(void) { return (int)(ring_w - ring_r); }

int snd_read(int16_t *out, int max)
{
    int n = 0;
    while (n < max && ring_r != ring_w) {
        unsigned i = ring_r++ % RING;
        out[2 * n] = ring[2 * i];
        out[2 * n + 1] = ring[2 * i + 1];
        n++;
    }
    return n;
}

/* ---------------- PSG (SN76489) ---------------- */
/* Original -2 dB table, precomputed to avoid an x87 conversion. */
static const int16_t psg_vol[16] = {2400, 1906, 1514, 1202, 955, 758, 602, 478, 380, 302, 239, 190, 151, 120, 95, 0};

static void psg_reset(psg_t *p)
{
    memset(p, 0, sizeof *p);
    for (int i = 0; i < 4; i++) p->vol[i] = 15;
    p->lfsr = 0x8000;
}

static void psg_write(psg_t *p, uint8_t v)
{
    if (v & 0x80) {
        p->latch = (v >> 4) & 7;
        int ch = p->latch >> 1;
        if (p->latch & 1) p->vol[ch] = v & 15;
        else if (ch < 3) p->tone[ch] = (uint16_t)((p->tone[ch] & 0x3F0) | (v & 15));
        else { p->noise = v & 7; p->lfsr = 0x8000; }
    } else {
        int ch = p->latch >> 1;
        if (p->latch & 1) p->vol[ch] = v & 15;
        else if (ch < 3) p->tone[ch] = (uint16_t)((p->tone[ch] & 15) | ((v & 0x3F) << 4));
        else { p->noise = v & 7; p->lfsr = 0x8000; }
    }
}

int g_psg_mute = 0;           /* host: bit per PSG channel (bit 3 = noise) left out of the mix */

/* The existing mixer uses one set of PSG registers per YM sample. Sum
 * each oscillator over those four or five PSG clocks. A reload toggles the
 * output BEFORE that clock is mixed. Keep running inaudible oscillators. */
static int32_t psg_sample(psg_t *p)
{
    p->frac += SND_SAMPLE_MCLK;
    const int n = p->frac / PSG_MCLK;
    p->frac -= n * PSG_MCLK;
    int32_t sum = 0;
    for (int ch = 0; ch < 3; ++ch) {
        int cnt = p->cnt[ch] ? p->cnt[ch] : 1;
        int level = (g_psg_mute & (1 << ch)) ? 0 : psg_vol[p->vol[ch]];
        int period = p->tone[ch];
        if (period <= 1) {
            /* Direct level playback. A previous divider can still be live. */
            sum += n * level;
            if (cnt <= n) {
                p->pol[ch] ^= (n - cnt + 1) & 1;
                cnt = n + 1;
            }
        } else {
            int sign = p->pol[ch] ? 1 : -1;
            int area = sign * n;
            while (cnt <= n) {
                sign = -sign;
                area += 2 * sign * (n - cnt + 1);
                cnt += period;
            }
            p->pol[ch] = (uint8_t)(sign > 0);
            sum += area * level;
        }
        p->cnt[ch] = (int16_t)(cnt - n);
    }
    int cnt = p->cnt[3] ? p->cnt[3] : 1;
    int sign = (p->lfsr & 1) ? 1 : -1;
    int area = sign * n;
    while (cnt <= n) {
        int r = p->noise & 3;
        p->pol[3] ^= 1;
        if (p->pol[3]) {
            unsigned fb = (p->noise & 4) ? ((p->lfsr ^ (p->lfsr >> 3)) & 1) : (p->lfsr & 1);
            p->lfsr = (uint16_t)((p->lfsr >> 1) | (fb << 15));
            int next = (p->lfsr & 1) ? 1 : -1;
            area += (next - sign) * (n - cnt + 1);
            sign = next;
        }
        cnt += r == 3 ? (p->tone[2] ? p->tone[2] : 1) : (0x10 << r);
    }
    p->cnt[3] = (int16_t)(cnt - n);
    if (!(g_psg_mute & 8)) sum += area * psg_vol[p->vol[3]];
    return sum / n;
}

/* ---------------- Z80 bus ---------------- */
static uint8_t z_read(void *ud, uint16_t a)
{
    (void)ud;
    if (a < 0x4000) return g_zram[a & 0x1FFF];
    if (a < 0x6000) return ym_status();
    if (a < 0x8000) return 0xFF;
    uint32_t ma = (S.bank << 15) | (a & 0x7FFF);
    if (ma >= 0xA00000 && ma < 0xA10000) return 0xFF;
    /* Hardware registers can react to a read or change with time. */
    if (ma >= 0x400000 && ma < 0xE00000) z80_disturb();
    return (uint8_t)gen_read8(ma);
}

static void bank_write(uint8_t v)
{
    S.bank = ((S.bank >> 1) | ((uint32_t)(v & 1) << 8)) & 0x1FF;
}

static void z_write(void *ud, uint16_t a, uint8_t v)
{
    (void)ud;
    if (a < 0x4000) { g_zram[a & 0x1FFF] = v; return; }
    if (a < 0x6000) { YMW("z80", a & 3, v); return; }
    if (a < 0x6100) { bank_write(v); return; }
    if (a >= 0x7F10 && a < 0x7F18) { if (a & 1) psg_write(&S.psg, v); return; }
    if (a >= 0x8000) {
        uint32_t ma = (S.bank << 15) | (a & 0x7FFF);
        if (ma >= 0xE00000) gen_write8(ma, v);          /* 68000 RAM only */
    }
}

static uint8_t z_in(z80 *z, uint8_t port) { (void)z; (void)port; return 0xFF; }
static void z_out(z80 *z, uint8_t port, uint8_t v) { (void)z; (void)port; (void)v; }

static void z80_hook(void)
{
    S.z.read_byte = z_read;
    S.z.write_byte = z_write;
    S.z.port_in = z_in;
    S.z.port_out = z_out;
    S.z.userdata = 0;
}

static void z80_power(void)
{
    z80_init(&S.z);
    z80_hook();
}

/* ---------------- time ---------------- */
static inline uint64_t now_mclk(void)
{
    /* Fixed 20,000 instruction clock. Divide both terms by 40 to keep
     * the fractional frame within 32 bits on Pentium III. */
    return g_frame * SND_FRAME_MCLK +
           (uint32_t)(gen_icount() - g_frame_start) * (SND_FRAME_MCLK/40) / (GEN_FRAME_INSNS/40);
}

static int gen_sample(void)
{
    int32_t fm[2];
    int fired = ym_sample(fm);
    int32_t ps = psg_sample(&S.psg);
    int32_t in[2] = { fm[0] * 3 / 4 * fm_gain / 256 + ps * psg_gain / 256,
                      fm[1] * 3 / 4 * fm_gain / 256 + ps * psg_gain / 256 };
    for (int c = 0; c < 2; c++) {
        /* one-pole high-pass at ~5 Hz removes the DAC's DC offset */
        int32_t x = in[c] * 256;
        S.dc_y[c] = x - S.dc_x[c] + (int32_t)(((int64_t)S.dc_y[c] * 65225) >> 16);
        S.dc_x[c] = x;
        in[c] = S.dc_y[c] >> 8;
    }
    push(in[0], in[1]);
    S.ym_next += SND_SAMPLE_MCLK;
    return fired;
}

static int z80_running(void) { return !S.reset && !S.busreq; }

/* Whole Z80 cycles until the sound hardware reaches a later time. Every
 * event is less than a second away, so 32 bits hold the difference. */
static uint32_t cycles_to(uint64_t when)
{
    if (when <= S.z80_mclk) return 0;
    uint64_t d = when - S.z80_mclk;
    return d > 0xf0000000u ? 0x10000000u : ((uint32_t)d + Z80_MCLK - 1) / Z80_MCLK;
}

/* First cycle at which a timer can change the YM status. */
static uint32_t status_room(void)
{
    uint32_t n = ym_quiet();
    return n > 100000u ? 0x10000000u : cycles_to(S.ym_next + (uint64_t)(n - 1) * SND_SAMPLE_MCLK);
}

static void run_to(uint64_t target)
{
    if (S.z80_mclk >= target) return;
    /* The 68000 ran since the last call and can have changed sound RAM. */
    z80_disturb();
    do {
        if (z80_running()) {
            /* Stop at the next sample or at the end of /INT. A skipped wait
             * can pass several samples. No register changed in between, so
             * the loop below produces them all with the same result. */
            uint32_t horizon = cycles_to(target), stop = cycles_to(S.ym_next);
            if (S.z.int_pending) {
                uint32_t end = cycles_to(S.int_end);
                if (end < horizon) horizon = end;
            }
            if (horizon < stop) stop = horizon;
            if (!stop) stop = 1;
            S.z80_mclk += (uint64_t)z80_run(&S.z, stop, horizon, status_room) * Z80_MCLK;
        } else {
            S.z80_mclk = target;
        }
        if (S.z.int_pending && S.z80_mclk >= S.int_end) S.z.int_pending = 0;
        if (S.ym_next <= S.z80_mclk) {
            int fired = 0;
#if STRIKE_CORE_TIMING
            /* Opt-in only. Normal mode never reads a clock per sample. */
            DSCoreTrace *p = ds_trace;
            unsigned begin = p && p->detailed ? p->now() : 0;
#endif
            do { fired |= gen_sample(); } while (S.ym_next <= S.z80_mclk);
#if STRIKE_CORE_TIMING
            if (p && p->detailed) p->mixMs += p->now() - begin;
#endif
            if (fired) z80_disturb();
        }
    } while (S.z80_mclk < target);
}

void snd_sync(void)
{
    uint64_t target = now_mclk();
#if STRIKE_CORE_TIMING
    DSCoreTrace *p = ds_trace;
    if (p && S.z80_mclk < target) {
        /* Sample only batches due to produce audio unless detailed timing
         * is selected. Short bus accesses still contribute work counts. */
        int timed = p->detailed || S.ym_next <= target;
        unsigned begin = timed ? p->now() : 0;
        unsigned cycles = (unsigned)S.z.cyc, samples = ring_w;
        run_to(target);
        p->cycles += (unsigned)S.z.cyc - cycles;
        p->samples += ring_w - samples;
        if (timed) p->soundMs += p->now() - begin;
        return;
    }
#endif
    run_to(target);
}

void snd_vblank(void)
{
    snd_sync();
    if (z80_running()) {
        z80_gen_int(&S.z, 0xFF);
        S.int_end = S.z80_mclk + Z80_INT_MCLK;
    }
}

/* ---------------- setup ---------------- */
void snd_init(void)
{
    ym_init();
}

void snd_reset(void)
{
    /* Reset the YM operators on each cartridge boot. */
    snd_init();
    memset(&S, 0, sizeof S);
    z80_power();
    psg_reset(&S.psg);
    ym_reset();
    S.reset = 1;
    S.ym_next = SND_SAMPLE_MCLK;
    ring_w = ring_r = 0;
}

/* ---------------- 68000 side ---------------- */
uint8_t snd_68k_read8(uint32_t a)
{
    snd_sync();
    a &= 0xFFFF;
    if (a < 0x4000) return g_zram[a & 0x1FFF];
    if (a < 0x6000) return ym_status();
    return 0xFF;
}

void snd_68k_write8(uint32_t a, uint8_t v)
{
    snd_sync();
    a &= 0xFFFF;
    if (a < 0x4000) { g_zram[a & 0x1FFF] = v; return; }
    if (a < 0x6000) { YMW("68k", a & 3, v); return; }
    if (a < 0x6100) { bank_write(v); return; }
    if (a >= 0x7F10 && a < 0x7F18 && (a & 1)) psg_write(&S.psg, v);
}

void snd_psg_write(uint8_t v)
{
    snd_sync();
    psg_write(&S.psg, v);
}

void snd_set_busreq(int on)
{
    snd_sync();
    S.busreq = on;
}

void snd_set_reset(int asserted)
{
    snd_sync();
    if (asserted && !S.reset) {
        z80_power();
        ym_reset();
    }
    S.reset = asserted;
}

int snd_bus_granted(void) { return S.busreq && !S.reset; }

/* ---------------- save states ---------------- */
