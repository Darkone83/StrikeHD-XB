/*
 * Shared Genesis hardware model used by both the Musashi reference harness
 * and the recompiled build. Keeping one implementation guarantees both see
 * identical hardware behaviour, which is what makes lockstep testing work.
 *
 * Timing is measured in executed 68000 instructions, not cycles. Each side
 * counts exactly one tick before every instruction it executes. See TICK in
 * runtime/cpu.h.
 */
#ifndef GENESIS_H
#define GENESIS_H
#include "rx_types.h"

#define GEN_FRAME_INSNS   20000u   /* instructions per frame (default) */
#define GEN_VBLANK_START  17000u   /* vblank begins at this point in a frame */
extern uint64_t g_frame_start;

/* pad buttons, bit set = pressed */
enum { GB_UP = 1, GB_DOWN = 2, GB_LEFT = 4, GB_RIGHT = 8,
       GB_B = 16, GB_C = 32, GB_A = 64, GB_START = 128 };

extern uint8_t  g_rom[0x200000];
extern uint32_t g_rom_size;
extern uint8_t  g_ram[0x10000];
extern uint8_t  g_zram[0x2000];
extern uint8_t  g_vram[0x10000];
extern uint16_t g_cram[64];
extern uint16_t g_vsram[40];
extern uint8_t  g_vreg[32];
extern uint16_t g_pad_buttons[2];

extern uint64_t g_frame;       /* frames completed */

void gen_reset(void);

/* Complete bus, any address. */
uint32_t gen_bus_read8(uint32_t a);
uint32_t gen_bus_read16(uint32_t a);
uint32_t gen_bus_read32(uint32_t a);
void gen_bus_write8(uint32_t a, uint32_t v);
void gen_bus_write16(uint32_t a, uint32_t v);
void gen_bus_write32(uint32_t a, uint32_t v);

/* Same results with work RAM handled in place. For the constant addresses in
 * generated code, the compiler reduces these to plain loads and stores. */
#define GEN_IS_RAM(a) (((a) & 0xFFFFFF) >= 0xE00000)
static inline uint32_t gen_read8(uint32_t a)
{
    return GEN_IS_RAM(a) ? g_ram[a & 0xFFFF] : gen_bus_read8(a);
}
static inline uint32_t gen_read16(uint32_t a)
{
    if (!GEN_IS_RAM(a)) return gen_bus_read16(a);
    const uint8_t *p = g_ram + (a & 0xFFFE);
    return (uint32_t)p[0] << 8 | p[1];
}
static inline void gen_write8(uint32_t a, uint32_t v)
{
    if (GEN_IS_RAM(a)) g_ram[a & 0xFFFF] = (uint8_t)v;
    else gen_bus_write8(a, v);
}
static inline void gen_write16(uint32_t a, uint32_t v)
{
    if (!GEN_IS_RAM(a)) { gen_bus_write16(a, v); return; }
    uint8_t *p = g_ram + (a & 0xFFFE);
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
/* The last long word of a RAM image runs into the next one, or into ROM. */
#define GEN_IS_RAM32(a) (GEN_IS_RAM(a) && ((a) & 0xFFFF) < 0xFFFE)
static inline uint32_t gen_read32(uint32_t a)
{
    if (!GEN_IS_RAM32(a)) return gen_bus_read32(a);
    const uint8_t *p = g_ram + (a & 0xFFFE);
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static inline void gen_write32(uint32_t a, uint32_t v)
{
    if (!GEN_IS_RAM32(a)) { gen_bus_write32(a, v); return; }
    uint8_t *p = g_ram + (a & 0xFFFE);
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* Called by gen_instr_event at the start of every frame (after the previous
 * frame's vblank ends). Set by the host. */
extern void (*gen_frame_cb)(void);
/* Called at the start of vblank, when the frame's picture is complete.
 * The host renders here. Must not touch emulated state. */
extern void (*gen_vblank_cb)(void);

/* State checksum line for lockstep comparison (memory side only). */
void gen_state_crcs(uint32_t out[4]);

/* ---- timing ---- */
/* Count down to the next event instead of comparing 64-bit clocks before
 * every instruction. g_run is the number of ticks that need no check, and
 * g_limit is the instruction count at which it reaches zero. While a vblank
 * interrupt waits for the CPU to accept it, every tick is an event. */
extern int32_t g_run;
extern uint64_t g_limit;
static inline uint64_t gen_icount(void) { return g_limit - (uint32_t)g_run; }

/* Take the slow path for one tick after g_run drops below zero. sr_mask is
 * the CPU interrupt mask (SR bits 8-10). Returns 1 when the CPU must take the
 * level-6 vblank interrupt, or yield the frame, before the instruction. */
int gen_instr_event(int sr_mask);

/* In a loop that only waits for vblank, skip to just before the next event in
 * steps of two instructions. Returns 0 if there is nothing to skip, which
 * includes a waiting interrupt because g_run is then zero. */
static inline int gen_skip_pairs(void)
{
    if (g_run < 2) return 0;
    g_run &= 1;
    return 1;
}

/* Fast RAM paths for generated code */
static inline uint32_t gen_ram_r16(uint32_t a) { a &= 0xFFFF; return (g_ram[a] << 8) | g_ram[(a + 1) & 0xFFFF]; }

#endif
