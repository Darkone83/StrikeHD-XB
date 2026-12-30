/*
 * Software VDP renderer. Draws the current VDP state (g_vreg, g_vram,
 * g_cram, g_vsram) into a 32-bit XRGB framebuffer.
 *
 * The frame is rendered once per frame at the start of vblank. The game
 * uses no raster effects (its HBlank vector is a bare RTE), so a whole-
 * frame render is exact.
 *
 * ext_left / ext_right add extra columns either side of the 320 (H40) or
 * 256 (H32) pixel display. Planes wrap and sprites extend into them, which
 * is the basis for widescreen. Use 0, 0 for the original image.
 */
#ifndef VDP_RENDER_H
#define VDP_RENDER_H
#include "rx_types.h"

#define VDP_MAX_W 432
#define VDP_H     224

/* A plane supplied in world coordinates instead of from VRAM (ultrawide).
 * cells[w*h] are name-table entries for world cells (cx0.., cy0..);
 * 0xFFFF = transparent. (ox, oy) = world pixel at screen (0, 0). */
typedef struct {
    const uint16_t *cells;
    int cx0, cy0, w, h;
    int ox, oy;
} vdp_world_plane;

typedef struct {
    int ext_left, ext_right;   /* extra pixels each side (widescreen) */
    int sprite_limits;         /* 1: hardware per-line sprite limits (flicker); 0: unlimited */
    /* Ultrawide: planes A (0) and B (1) from world buffers when non-NULL,
     * and sprite X read as a signed 16-bit value instead of 9 bits. */
    const vdp_world_plane *world[2];
    int wide_sprites;
} vdp_render_opts;

/* Width of the active display in pixels (256 or 320), without extensions. */
int vdp_display_width(void);

/* Render into fb (pitch in pixels). Output size is
 * (ext_left + vdp_display_width() + ext_right) x VDP_H. */
void vdp_render(uint32_t *fb, int pitch, const vdp_render_opts *o);

/* Genesis 9-bit colour to XRGB8888 using the console's DAC levels. */
uint32_t vdp_color(uint16_t c);

#endif
