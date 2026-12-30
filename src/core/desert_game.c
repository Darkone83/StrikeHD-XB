/* Strike series, RXDK host boundary. See licenses/strike-MIT.txt. */
#include "rx_types.h"
#include "desert_game.h"
#include "tick_trace.h"
#include "strike_engine.h"
#include "hw/sound.h"
#include "sxp.h"

extern recomp_fn ds_recomp_lookup(uint32_t pc);
extern recomp_fn js_recomp_lookup(uint32_t pc);
extern recomp_fn us_recomp_lookup(uint32_t pc);
static const struct {
    recomp_fn (*lookup)(uint32_t);
    uint16_t camX, camY;
    int plane;
    strike_cfg map;
} titles[SP_COUNT] = {
    {ds_recomp_lookup, 0x1AF2, 0x1AF0, 1,
     {0xFF24BA, 0, 0, 0xFF255C, 0xFF1AA8, 0xFF1A50, 1, 0xFF2508, 1, 0, 0x34}},
    {js_recomp_lookup, 0x1386, 0x1384, 0,
     {0xFF283C, 1, 0x5C, 0xFF2982, 0xFF133C, 0xFF12E4, 1, 0xFF29CC, 0x48, 1, 1}},
    {us_recomp_lookup, 0x13CC, 0x13CA, 0,
     {0xFF4542, 1, 0x68, 0xFF4690, 0xFF1382, 0xFF132A, 1, 0xFF4998, 0x48, 1, 1}}
};
static unsigned active;
static unsigned *target;
static DSFrame *capture;
static unsigned width;
static int ready, settle, plain;
static int16_t raw[2 * 902];

unsigned char *ds_image(void) { return g_rom; }
unsigned ds_fault_pc(void) { return cpu_error_pc; }

void ds_wide(int wide)
{
    g_ws_ext = g_ws_win = wide ? 56 : 0;
    settle = 6;
    plain = 0;
}

/* Keep fixed screens at their native aspect. Match the PC host's settling
 * window so short transitions over the playfield do not widen the picture. */
static int playfield(void)
{
    int play = strike_ws_active(titles[active].camX, titles[active].camY, titles[active].plane);
    if (play && !strike_ws_world(&titles[active].map, NULL, 56, 56)) {
        settle = 30;
        plain = 0;
        return 0;
    }
    if (!play) {
        if (plain < 20) ++plain;
        if (plain >= 20 || settle < 6) settle = 6;
        return 0;
    }
    if (settle) { --settle; return 0; }
    plain = 0;
    return 1;
}

static void paint(void)
{
#if STRIKE_CORE_TIMING
    unsigned begin = ds_trace ? ds_trace->now() : 0;
#endif
    vdp_render_opts opts = {0};
    width = vdp_display_width();
    if (g_ws_win && width == 320 && playfield()) {
        opts.ext_left = opts.ext_right = 56;
        opts.wide_sprites = 1;
        width += 112;
    }
    if (capture) {
        capture->width = width;
        ds_snapshot_vram(capture);
        memcpy(capture->reg, g_vreg, sizeof g_vreg);
        memcpy(capture->cram, g_cram, sizeof g_cram);
        memcpy(capture->vsram, g_vsram, sizeof g_vsram);
    }
    if (target) vdp_render(target, DS_PITCH, &opts);
#if STRIKE_CORE_TIMING
    if (ds_trace) ds_trace->snapshotMs += ds_trace->now() - begin;
#endif
}

void ds_unload(void)
{
    ready = 0;
    target = 0;
    cpu_lookup = 0;
    gen_frame_cb = gen_vblank_cb = 0;
    g_rom_size = 0;
    cpu_error_pc = 0;
    memset(g_rom, 0, sizeof g_rom);
}

int ds_boot(int wide) { return ds_launch(SP_DESERT, wide); }

int ds_launch(unsigned game, int wide)
{
    ready = 0;
    g_rom_size = 0;
    cpu_lookup = 0;
    if (game >= SP_COUNT || sp_identify(g_rom, sp_games[game].size) != (int)game) return 0;
    active = game;
    g_rom_size = sp_games[game].size;
    cpu_lookup = titles[active].lookup;
    g_start_campaign = 0;
    g_strafe_speed = 0xC00;
    g_strafe_mul = 0x80;
    gen_frame_cb = cpu_frame_yield;
    gen_vblank_cb = paint;
    g_ws_flight_frame = 0;
    g_scene_rec = g_music_ctx = 0;
    ds_wide(wide);
    raw[0] = raw[1] = 0;
    gen_reset();
    cpu_reset();
    ready = 1;
    return 1;
}

unsigned ds_step(unsigned buttons, unsigned *surface)
{
    if (!ready) return 0;
    target = surface;
    width = 0;
    g_pad_buttons[0] = (uint16_t)(buttons & 255);
    cpu_run_frame();
    target = 0;
    if (cpu_error) ready = 0;
    return ready ? width : 0;
}

unsigned ds_capture(unsigned buttons, DSFrame *frame)
{
    capture = frame;
    unsigned w = ds_step(buttons, 0);
    capture = 0;
    return w;
}

void ds_audio(short *dst)
{
    /* 888 to 890 native pairs per frame. Keep the last pair across
     * boundaries and interpolate at the console's 48 kHz clock. */
    const int n = snd_read(raw + 2, 900);
    int phase = 0;
    if (n == 0) { memset(dst, 0, DS_SAMPLES * 4); return; }
    for (int i = 0; i < DS_SAMPLES; ++i) {
        const int k = (phase / DS_SAMPLES) * 2;
        const int f = phase % DS_SAMPLES;
        for (int c = 0; c < 2; ++c)
            *dst++ = (short)((raw[k+c]*(DS_SAMPLES-f) + raw[k+c+2]*f) / DS_SAMPLES);
        phase += n;
    }
    raw[0] = raw[2*n];
    raw[1] = raw[2*n+1];
}
