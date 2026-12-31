/* Synthetic Z80 code. Compare the optimized path to a single-step run at
 * the same cycle boundary, including refresh and CPU interrupt behavior. */
#include "hw/z80.h"
#include <stdio.h>
#include <string.h>

uint8_t g_zram[0x2000];
static uint32_t quiet(void) { return 0x10000; }

static int check(const char *name, const uint8_t *code, unsigned len, int irq)
{
    memset(g_zram, 0, sizeof g_zram);
    memcpy(g_zram + 0x38, code, len);
    for (unsigned cycles = 1; cycles <= 1024; ++cycles) {
        z80 ref = {0}, fast = {0};
        z80_init(&ref);
        ref.pc = 0x38;
        ref.sp = 0x1000;
        ref.b = 20;
        ref.r = 0x80;
        if (irq) {
            ref.iff1 = 1;
            ref.interrupt_mode = 1;
            z80_gen_int(&ref, 0xff);
        }
        memcpy(&fast, &ref, sizeof ref);
        while (ref.cyc < cycles) z80_step(&ref);
        z80_disturb();
        uint32_t elapsed = z80_run(&fast, cycles, cycles, quiet);
        if (elapsed != ref.cyc || memcmp(&fast, &ref, sizeof ref)) {
            fprintf(stderr, "%s failed at cycle %u\n", name, cycles);
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    static const uint8_t refresh[] = { 0xed,0x5f,0xe6,8,0x28,0xfa,0x76 };
    static const uint8_t delay[]   = { 0x10,0xfe,0x76 };
    static const uint8_t padded[]  = { 0x00,0x10,0xfd,0x76 };
    static const uint8_t halted[]  = { 0x76,0x10,0xfe };
    static const uint8_t irq[]     = { 0x10,0x00,0x76 };
    int bad = check("LD A,R", refresh, sizeof refresh, 0);
    bad |= check("DJNZ", delay, sizeof delay, 0);
    bad |= check("NOP/DJNZ", padded, sizeof padded, 0);
    bad |= check("HALT", halted, sizeof halted, 0);
    bad |= check("INT", irq, sizeof irq, 1);
    if (!bad) puts("Z80 loop, refresh, HALT and interrupt checks passed.");
    return bad;
}
