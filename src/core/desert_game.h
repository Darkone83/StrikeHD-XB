/* One running cartridge, no heap allocation. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
enum { DS_BYTES=1048576, DS_PITCH=512, DS_SAMPLES=800 };
enum { DS_UP=1, DS_DOWN=2, DS_LEFT=4, DS_RIGHT=8,
       DS_B=16, DS_C=32, DS_A=64, DS_START=128 };
unsigned char *ds_image(void);
int ds_boot(int wide);
int ds_launch(unsigned game, int wide);
void ds_unload(void);
void ds_wide(int wide);
/* Pass a null surface to simulate a tick without painting. Zero means fault. */
unsigned ds_step(unsigned buttons, unsigned *surface);
/* Owned VBlank snapshot. Only the game thread touches the live machine.
 * The video thread can paint a different, completed snapshot at any time.
 * Zero-initialize each capture destination once and keep the whole object
 * intact between calls. Untracked, manually built views use revision 0. */
typedef struct {
    unsigned char vram[65536], reg[32];
    unsigned short cram[64], vsram[40];
    unsigned width;
    unsigned revision, pages[256];
} DSFrame;
/* Called by the producer only, at the exact VBlank capture point. */
void ds_snapshot_vram(DSFrame *frame);
unsigned ds_capture(unsigned buttons, DSFrame *frame);
/* Pitch in pixels, including any device padding. */
void ds_render_pitch(const DSFrame *frame, unsigned *surface, unsigned pitch);
void ds_render(const DSFrame *frame, unsigned *surface);
unsigned ds_fault_pc(void);
/* Drain once per tick, including skipped video frames. 800 stereo pairs. */
void ds_audio(short *dst);
#ifdef __cplusplus
}
#endif
