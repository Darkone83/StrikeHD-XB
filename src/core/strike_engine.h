/*
 * Helpers shared by the three Strike games, which use the same map engine
 * (layer records with the camera at +$48/+$4A, see docs/07-widescreen.md).
 */
#ifndef STRIKE_ENGINE_H
#define STRIKE_ENGINE_H
#include "runtime/cpu.h"
#include "hw/vdp_render.h"

/*
 * Widescreen playfield test: the scroll registers of `plane` (0 = A, 1 = B)
 * hold the camera of the layer record whose x/y words are at cam_x/cam_y
 * (RAM offsets), within a small tolerance for camera movement between the
 * scroll write and vblank.
 *
 * The match alone is not enough: a menu can show scroll 0 while a stale
 * camera is also 0. So the playfield is latched on when the match holds in a
 * frame where the game's scroll writer ran (g_ws_flight_frame, set by a
 * patch), and stays on while the match holds, even when the camera stops
 * and the writer stops being called. Any frame without the match (the
 * status/map screens reset scroll, menus, cutscenes) turns it off.
 */
static inline int strike_ws_active(uint16_t cam_x, uint16_t cam_y, int plane)
{
    static int latched;
    static uint64_t last_frame;
    if (g_frame < last_frame) latched = 0;          /* reset or state load */
    last_frame = g_frame;
    uint32_t hs = ((g_vreg[13] & 0x3F) << 10) + plane * 2;
    uint16_t hscroll = (uint16_t)(g_vram[hs & 0xFFFF] << 8 | g_vram[(hs + 1) & 0xFFFF]);
    uint16_t cx = (uint16_t)(g_ram[cam_x] << 8 | g_ram[cam_x + 1]);
    uint16_t cy = (uint16_t)(g_ram[cam_y] << 8 | g_ram[cam_y + 1]);
    int dx = (int)((hscroll + cx) & 0x3FF), dy = (int)((g_vsram[plane] - cy) & 0x3FF);
    if (dx > 512) dx = 1024 - dx;
    if (dy > 512) dy = 1024 - dy;
    if (dx > 24 || dy > 24 || !(g_vreg[1] & 0x40)) { latched = 0; return 0; }
    if (g_ws_flight_frame && g_ws_flight_frame + 2 >= g_frame) latched = 1;
    return latched;
}

/* Per-game addresses for the ultrawide painter (games/strike_world.c). */
typedef struct {
    uint32_t level_ptr;      /* RAM: pointer to the level descriptor */
    int ground_kind;         /* 0: Desert 64x64 sectors (+$62); 1: 32x16 blocks */
    uint32_t ground_tab;     /* kind 1: offset of the block table pointer */
    uint32_t tileset_ptr;    /* RAM: pointer to the tile-set table */
    uint32_t ground_rec, overlay_rec;   /* layer records */
    int ground_plane;        /* VDP plane of the ground (overlay is the other) */
    uint32_t obj_head;       /* RAM: head of the map-object list */
    uint8_t obj_mask;        /* flags at +$19 that mark a drawn object */
    int obj_add;             /* add the object's tile offset (Jungle/Urban) */
    uint16_t empty;          /* entry for an empty byte-map cell */
} strike_cfg;

/* Pass NULL for out to validate the ground without constructing the two planes. */
int strike_ws_world(const strike_cfg *c, vdp_world_plane out[2], int ext_left, int ext_right);
#endif
