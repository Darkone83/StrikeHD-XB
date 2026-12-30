/* Runtime support for recompiled 68000 code: dispatch, interrupts, RAM code. */
#include "cpu.h"

cpu_t R;
int32_t g_ws_ext;
int32_t g_ws_win;
uint64_t g_ws_flight_frame;
int32_t g_start_campaign;
int32_t g_strafe_speed = 0xC00, g_strafe_mul = 0x80;
int (*g_sfx_hook)(int id);
int (*g_music_hook)(int id);
int g_music_ctx;
uint32_t g_scene_rec;
int (*g_damage_hook)(uint32_t target, uint32_t weapon, int dmg);
void (*g_fire_hook)(uint32_t shooter, uint32_t weapon);
uint32_t cpu_cur_pc;
int cpu_end;
const char *cpu_error;
uint32_t cpu_error_pc;
recomp_fn (*cpu_lookup)(uint32_t pc);

void cpu_fatal(const char *msg, uint32_t pc)
{
    cpu_error = msg;
    cpu_error_pc = pc;
    cpu_end = 1;
}

/* The only RAM-resident code is the vblank trampoline at $FF1C72, a
 * `jmp abs.l` the game rewrites. Interpret the few opcodes it can hold. */
static void ram_exec(uint32_t pc)
{
    TICK(pc);
    uint32_t op = R16(pc);
    if (op == 0x4EF9) {
        cpu_dispatch(R32(pc + 2) & 0xFFFFFF);
        return;
    }
    if (op == 0x4E73) {
        uint32_t sr = POP16();
        R.pc = POP32();
        cpu_set_sr(sr);
        return;
    }
    if (op == 0x4E75) {
        R.pc = POP32();
        return;
    }
    cpu_fatal("unsupported RAM opcode", pc);
}

void cpu_dispatch(uint32_t pc)
{
    pc &= 0xFFFFFF;
    recomp_fn fn = cpu_lookup(pc);
    if (fn) { fn(pc); return; }
    if (pc >= 0xFF0000) { ram_exec(pc); return; }
    cpu_fatal("no recompiled code for address", pc);
}

void cpu_irq(uint32_t pc)
{
    uint16_t sr = cpu_get_sr();
    cpu_set_sr((sr & 0x00FF) | 0x2000 | 0x0600);   /* supervisor, mask 6, trace off */
    PUSH32(pc);
    PUSH16(sr);
    uint32_t vec = R32(0x78) & 0xFFFFFF;
    cpu_dispatch(vec);
    if (!cpu_end && R.pc != pc) cpu_fatal("interrupt returned to unexpected address", R.pc);
}

void cpu_reset(void)
{
    for (int i = 0; i < 8; i++) R.d[i] = R.a[i] = 0;
    cpu_error = 0; cpu_error_pc = cpu_cur_pc = 0; cpu_end = 0;
    R.usp = 0;
    R.srh = 0x27;
    R.x = R.n = R.z = R.v = R.c = 0;
    R.a[7] = R32(0);
    R.pc = R32(4) & 0xFFFFFF;
}

/* A frame often resumes in the two-instruction VBlank poll shared by
 * all three games. BTST #0,($00FFxxxx).L / BEQ.S -10 only reads ordinary
 * RAM and sets Z. Between hardware events there is no writer to this RAM.
 * Account for complete pairs in one operation, leaving the PC at the same
 * instruction. The normal TICK path takes the interrupt at the exact edge.
 * A set RAM flag, a pending interrupt or any other loop runs normally. */
static void account_vblank_poll(void)
{
    uint32_t pc = R.pc;
    if (g_icount != g_frame_start || g_vint_flag || g_rom_size < 10 ||
        pc > g_rom_size - 2 || (pc & 1)) return;
    if (g_rom[pc] == 0x67) {
        if (pc < 8 || !R.z) return;
        pc -= 8;
    }
    if (pc > g_rom_size - 10) return;
    const uint8_t *p = g_rom + pc;
    if (p[0] != 0x08 || p[1] != 0x39 || p[2] || p[3] || p[4] ||
        p[5] != 0xff || p[8] != 0x67 || p[9] != 0xf6) return;
    if (g_ram[(p[6] << 8) | p[7]] & 1) return;
    uint64_t edge = g_next_vblank < g_next_frame ? g_next_vblank : g_next_frame;
    if (edge <= g_icount + 1) return;
    g_icount += (edge - g_icount) & ~(uint64_t)1;
    R.z = 1;
}

void cpu_run_frame(void)
{
    if (cpu_error) return;
    cpu_end = 0;
    account_vblank_poll();
    while (!cpu_end) cpu_dispatch(R.pc);
}

void cpu_frame_yield(void)
{
    R.pc = cpu_cur_pc;
    cpu_end = 1;
}
