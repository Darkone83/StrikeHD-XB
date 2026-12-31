/* Host only. Verify that grouping the RAM poll preserves the interrupt
 * boundary, PC, flags and instruction count for both ways into the loop. */
#include "runtime/cpu.c"
#include <assert.h>
#include <stdio.h>
uint8_t g_rom[0x200000], g_ram[0x10000];
uint32_t g_rom_size;
uint64_t g_limit, g_frame_start;
int32_t g_run;
static void check(unsigned pc, unsigned z, unsigned pairs) {
    R.pc=pc;
    R.z=(uint8_t)z;
    cpu_t expected=R;
    if (pairs) expected.z=1;
    uint64_t before=gen_icount();
    int32_t run=g_run;
    account_vblank_poll();
    assert(gen_icount()==before+2*pairs);
    assert(!memcmp(&R,&expected,sizeof R));
    g_run=run;
}
int main(void) {
    const uint8_t loop[]={8,57,0,0,0,255,4,32,103,246};
    memset(&R,0x5a,sizeof R);
    g_rom_size=sizeof g_rom;
    unsigned base=g_rom_size-sizeof loop;
    memcpy(g_rom+base,loop,sizeof loop);
    g_frame_start=0xfffffff0u;
    g_limit=g_frame_start+17000;
    g_run=17000;
    check(base,0,8500);
    check(base+8,1,8500);
    check(base+8,0,0);
    check(base+1,0,0);
    check(base+6,1,0);
    check(0xfffffffeu,1,0);
    g_ram[0x420]=1;
    check(base,1,0);
    g_ram[0x420]=2;
    /* A waiting interrupt stops the countdown at the current instruction. */
    g_limit=g_frame_start; g_run=0;
    check(base,1,0);
    g_limit=g_frame_start+1; g_run=1;
    check(base,1,0);
    g_limit=g_frame_start+11; g_run=11;
    check(base,0,5);
    g_limit=g_frame_start+5; g_run=5;
    check(base+8,1,2);
    /* Only the first instruction of a frame qualifies. */
    g_run=4;
    check(base,1,0);
    g_run=5;
    for(unsigned i=0;i<sizeof loop;++i) {
        if(i==6 || i==7) continue;
        g_rom[base+i]^=1;
        check(base,1,0);
        check(base+8,1,0);
        g_rom[base+i]^=1;
    }
    puts("RAM polling edge and fallback checks passed.");
}
