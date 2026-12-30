/* Software VDP renderer. See vdp_render.h. */
#include "rx_types.h"
#include "genesis.h"
#include "vdp_render.h"
#include "../desert_game.h"

/* Measured Genesis DAC output levels for the 3-bit colour channels, plus
 * the shadow and highlight levels used by shadow/highlight mode. */
static const uint8_t lv_norm[8] = { 0, 52, 87, 116, 144, 172, 206, 255 };
static const uint8_t lv_shad[8] = { 0, 29, 52, 70, 87, 101, 116, 130 };
static const uint8_t lv_high[8] = { 130, 144, 158, 172, 187, 206, 228, 255 };

static uint32_t mkcol(uint16_t c, const uint8_t *lv)
{
    return 0xFF000000u | (uint32_t)lv[(c >> 1) & 7] << 16 | (uint32_t)lv[(c >> 5) & 7] << 8 | lv[(c >> 9) & 7];
}

uint32_t vdp_color(uint16_t c) { return mkcol(c, lv_norm); }

int vdp_display_width(void) { return (g_vreg[12] & 0x81) ? 320 : 256; }

typedef struct {
    const uint8_t *vram, *reg;
    const uint16_t *cram, *vsram;
    const uint32_t *pages;
} VideoView;

static inline uint16_t vw(const VideoView *state, uint32_t a) { a &= 0xFFFE; return (uint16_t)(state->vram[a] << 8 | state->vram[a + 1]); }

/* One pixel of a pattern: 4-bit colour index, 0 = transparent. */
static inline int tile_px(const VideoView *state, uint32_t tile, int x, int y)
{
    uint8_t b = state->vram[(tile * 32 + y * 4 + (x >> 1)) & 0xFFFF];
    return (x & 1) ? (b & 15) : (b >> 4);
}

/* Store only the eight bits used by the native compositor. Zero is
 * transparent. A row fetch decodes up to eight pixels, including flip,
 * palette and priority, with one name table read. */
static uint8_t fa[VDP_MAX_W], fbuf_b[VDP_MAX_W], fs[VDP_MAX_W];

static inline uint8_t attrs(uint16_t t)
{
    return (uint8_t)(((t >> 9) & 0x30) | ((t >> 8) & 0x80));
}
static inline uint8_t ink(int i, int flags)
{
    return i ? (uint8_t)(flags | i) : 0;
}
static inline void span(const VideoView *state, uint8_t *dst, uint16_t t, int px, int py, int count)
{
    if (t & 0x1000) py ^= 7;
    const uint8_t *p = state->vram + ((t & 0x7ff) * 32 + py * 4);
    int a = attrs(t);
    if (count == 8) {
        if (t & 0x800) {
            for (int j = 0; j < 4; ++j) {
                int v = p[3-j];
                dst[2*j] = ink(v & 15, a);
                dst[2*j+1] = ink(v >> 4, a);
            }
        } else {
            for (int j = 0; j < 4; ++j) {
                int v = p[j];
                dst[2*j] = ink(v >> 4, a);
                dst[2*j+1] = ink(v & 15, a);
            }
        }
        return;
    }
    int flip = (t & 0x800) ? 7 : 0;
    for (int j = 0; j < count; ++j) {
        int x = (px+j) ^ flip, v = p[x >> 1];
        dst[j] = ink((x & 1) ? v & 15 : v >> 4, a);
    }
}

static const int plane_cells[4] = { 32, 64, 32, 128 };

static void draw_plane(const VideoView *state, uint8_t *out, int line, int plane, uint32_t base, int x0, int n, int W)
{
    int pw = plane_cells[state->reg[16] & 3], ph = plane_cells[(state->reg[16] >> 4) & 3];
    /* 128x128 is not a valid size; hardware limits total cells to 4096. */
    if (pw == 128 && ph > 32) ph = 32;
    if (ph == 128 && pw > 32) pw = 32;
    uint32_t hs = (state->reg[13] & 0x3F) << 10;
    int hmode = state->reg[11] & 3, vcol = (state->reg[11] >> 2) & 1;
    uint32_t ha;
    switch (hmode) {
    case 0:  ha = hs; break;
    case 1:  ha = hs + (line & 7) * 4; break;
    case 2:  ha = hs + (line & ~7) * 4; break;
    default: ha = hs + line * 4; break;
    }
    int hsc = vw(state, ha + plane * 2) & 0x3FF;
    int wpx = pw * 8, hpx = ph * 8;
    for (int i = 0; i < n;) {
        int x = x0 + i, sx = (x - hsc) & (wpx - 1);
        int take = 8 - (sx & 7);
        int vs = state->vsram[plane];
        if (vcol) {
            int col = x < 0 ? 0 : x >= W ? (W / 16) - 1 : x / 16;
            vs = state->vsram[col * 2 + plane];
            int rem = 16 - (x & 15);
            if (take > rem) take = rem;
        }
        if (take > n-i) take = n-i;
        int sy = (line + (vs & 0x3FF)) & (hpx - 1);
        uint16_t ent = vw(state, base + ((sy >> 3) * pw + (sx >> 3)) * 2);
        span(state, out+i, ent, sx & 7, sy & 7, take);
        i += take;
    }
}

static void draw_world(const VideoView *state, uint8_t *out, int line, const vdp_world_plane *w, int x0, int n)
{
    int wy = line + w->oy, j = (wy >> 3) - w->cy0, py0 = wy & 7;
    for (int i = 0; i < n;) {
        int wx = x0 + i + w->ox, k = (wx >> 3) - w->cx0;
        int take = 8 - (wx & 7);
        if (take > n-i) take = n-i;
        uint16_t t = (j < 0 || j >= w->h || k < 0 || k >= w->w) ?
                     0xffff : w->cells[j * w->w + k];
        if (t == 0xffff) memset(out+i, 0, take);
        else span(state, out+i,t,wx & 7,py0,take);
        i += take;
    }
}

static void draw_window(const VideoView *state, uint8_t *out, int line, int x0, int n, int W, int h40)
{
    int hp = (state->reg[17] & 0x1F) * 16, right = state->reg[17] & 0x80;
    int vp = (state->reg[18] & 0x1F) * 8, down = state->reg[18] & 0x80;
    int full_line = down ? line >= vp : line < vp;
    uint32_t base = h40 ? (state->reg[3] & 0x3C) << 10 : (state->reg[3] & 0x3E) << 10;
    int wcells = h40 ? 64 : 32;
    int first = (!full_line && right) ? hp : 0;
    int last = (!full_line && !right && hp < W) ? hp : W;
    if (first < x0) first = x0;
    if (last > x0+n) last = x0+n;
    for (int x = first; x < last;) {
        int take = 8 - (x & 7);
        if (take > last-x) take = last-x;
        uint16_t ent = vw(state, base + ((line >> 3) * wcells + (x >> 3)) * 2);
        span(state, out+(x-x0),ent,x & 7,line & 7,take);
        x += take;
    }
}

static int window_active(const VideoView *state)
{
    return (state->reg[17] & 0x9F) != 0 || (state->reg[18] & 0x9F) != 0;
}

static int draw_sprites(const VideoView *state, uint8_t *out, int line, int x0, int n, int h40, int limits, int wide)
{
    uint32_t sat = h40 ? (state->reg[5] & 0x7E) << 9 : (state->reg[5] & 0x7F) << 9;
    int max_spr = h40 ? 80 : 64;
    int max_line = h40 ? 20 : 16;
    int max_dots = h40 ? 320 : 256;
    int link = 0, count = 0, dots = 0, any_drawn = 0;
    int ly = line + 128, visible = 0;
    memset(out, 0, (size_t)n * sizeof *out);
    for (int k = 0; k < max_spr; k++) {
        uint32_t e = sat + link * 8;
        int y = vw(state, e) & 0x3FF;
        uint16_t s = vw(state, e + 2), t = vw(state, e + 4);
        int x = wide ? (int16_t)vw(state, e + 6) : (int)(vw(state, e + 6) & 0x1FF);
        int w = ((s >> 10) & 3) + 1, h = ((s >> 8) & 3) + 1;
        link = s & 0x7F;
        if (ly >= y && ly < y + h * 8) {
            if (limits && ++count > max_line) break;
            if (x == 0) {
                if (any_drawn) break;          /* sprite masking */
            } else {
                any_drawn = 1;
                int ty = ly - y;
                if (t & 0x1000) ty = h * 8 - 1 - ty;
                int sw = w * 8;
                if (limits && dots + sw > max_dots) sw = max_dots - dots;
                if (x-128 < x0+n && x-128+sw > x0) visible=1;
                for (int tx = 0; tx < sw; tx++) {
                    int sx = x - 128 + tx;     /* screen x */
                    int i = sx - x0;
                    if (i < 0 || i >= n || out[i]) continue;
                    int cx = (t & 0x0800) ? w * 8 - 1 - tx : tx;
                    uint16_t tile = (uint16_t)(((t & 0x7FF) + (cx >> 3) * h + (ty >> 3)) & 0x7FF);
                    int idx = tile_px(state, tile, cx & 7, ty & 7);
                    if (idx) out[i] = (uint8_t)(attrs(t) | idx);
                }
            }
            if (limits) { dots += w * 8; if (dots >= max_dots) break; }
        }
        if (link == 0 || link >= max_spr) break;
    }
    return visible;
}

/* In normal play there are no hardware sprite limits. Walk the linked
 * table once per snapshot and queue just the sprites crossing each row.
 * The 80-entry traversal cap also bounds cyclic links and each row list.
 * These are render-thread scratch buffers, independent of the live VDP. */
enum { MAX_SPRITES = 80 };
typedef struct {
    int x, y, first, end, width, height;
    uint16_t tile;
} Sprite;
typedef struct {
    uint8_t order[MAX_SPRITES];
    uint8_t count, started, masked;
    uint16_t first, end;
} SpriteLine;
static Sprite sprites[MAX_SPRITES];
static SpriteLine sprite_lines[VDP_H];

static void index_sprites(const VideoView *v, int x0, int n, int h40, int wide)
{
    unsigned sat = (v->reg[5] & (h40 ? 0x7e : 0x7f)) << 9;
    int limit = h40 ? MAX_SPRITES : 64, link = 0;
    for (int line=0; line<VDP_H; ++line) {
        SpriteLine *row = &sprite_lines[line];
        row->count = row->started = row->masked = 0;
        row->first = (uint16_t)n;
        row->end = 0;
    }
    for (int k=0; k<limit; ++k) {
        unsigned e = sat + link*8;
        uint16_t shape = vw(v,e+2);
        int x = wide ? (int16_t)vw(v,e+6) : (int)(vw(v,e+6) & 0x1ff);
        Sprite *s = &sprites[k];
        s->x = x - 128 - x0;
        s->y = (vw(v,e) & 0x3ff) - 128;
        s->tile = vw(v,e+4);
        s->width = (((shape>>10)&3)+1)*8;
        s->height = ((shape>>8)&3)+1;
        s->first = s->x < 0 ? 0 : s->x;
        s->end = s->x+s->width < n ? s->x+s->width : n;
        int bottom = s->y + s->height*8;
        if (bottom>VDP_H) bottom = VDP_H;
        for (int line=s->y<0 ? 0 : s->y; line<bottom; ++line) {
            SpriteLine *row = &sprite_lines[line];
            if (row->masked) continue;
            /* An offscreen nonzero X still arms the next X=0 mask. */
            if (!x) { row->masked = row->started; continue; }
            row->started = 1;
            if (s->first>=s->end) continue;
            row->order[row->count++] = (uint8_t)k;
            if (row->first>s->first) row->first = (uint16_t)s->first;
            if (row->end<s->end) row->end = (uint16_t)s->end;
        }
        link = shape & 0x7f;
        if (!link || link>=limit) break;
    }
}

/* Only the horizontal range [first,end) is used by the compositor.
 * Draw back to front so the earliest nontransparent sprite always wins. */
static void draw_indexed(const VideoView *v, const SpriteLine *row, int line)
{
    if (!row->count) return;
    memset(fs+row->first, 0, row->end-row->first);
    for (int k=row->count-1; k>=0; --k) {
        const Sprite *s = &sprites[row->order[k]];
        uint16_t t = s->tile;
        int y = line-s->y;
        if (t & 0x1000) y = s->height*8-1-y;
        int flags = attrs(t);
        int step = (t & 0x0800) ? -1 : 1;
        int src = s->first - s->x;
        if (step<0) src = s->width-1-src;
        /* Sprite patterns advance down each column, then to the right. */
        unsigned base = (t&0x7ff)*32 + y*4;
        if (!src && step>0 && s->end-s->first == s->width) {
            /* A fully visible, unflipped row is four byte pairs per tile. */
            for (int i=s->first; i<s->end; i+=8,base+=s->height*32) {
                const uint8_t *p = v->vram + (base&65535);
                for (int j=0; j<4; ++j) {
                    int pair = p[j];
                    if (pair&0xf0) fs[i+2*j] = (uint8_t)(flags|(pair>>4));
                    if (pair&0x0f) fs[i+2*j+1] = (uint8_t)(flags|(pair&15));
                }
            }
            continue;
        }
        for (int i=s->first; i<s->end; ++i,src+=step) {
            unsigned pos = base + (src>>3)*s->height*32 + ((src&7)>>1);
            int pair = v->vram[pos&65535];
            int idx = (src&1) ? pair&15 : pair>>4;
            if (idx) fs[i] = (uint8_t)(flags|idx);
        }
    }
}

/* Each plane can address up to 4096 tiles. Cache indexed pixels with
 * priority so palette animation never requires decoding old tiles again.
 * Compare against the snapshot being displayed, so a later snapshot may
 * have replaced any number of intermediate game states. Render thread only. */
typedef struct {
    uint8_t pixels[512*512];
    uint16_t entry[4096];
    uint32_t stamp[4096];
} PlaneCache;
static PlaneCache cache[2];
static uint8_t mirror[65536];
static uint32_t changed[2048];
static uint32_t epoch, seen[256];
static int cache_stride;
static uint8_t merge[65536];

static void prepare_cache(const VideoView *v,int stride)
{
    if (!epoch) {
        for (int a=0; a<256; ++a) for (int b=0; b<256; ++b)
            merge[(a<<8)+b]=(uint8_t)((a && ((a&128) || !(b&128))) ? a : b);
    }
    if (++epoch==0 || stride!=cache_stride) {
        memset(cache[0].stamp,0,sizeof cache[0].stamp);
        memset(cache[1].stamp,0,sizeof cache[1].stamp);
        cache_stride=stride;
        epoch=1;
    }
    for (unsigned base=0; base<65536; base+=256) {
        unsigned page=base>>8;
        uint32_t stamp=v->pages ? v->pages[page] : 0;
        if (epoch!=1 && stamp && stamp==seen[page]) continue;
        seen[page]=stamp;
        if (epoch!=1 && !memcmp(v->vram+base,mirror+base,256)) continue;
        for (unsigned p=base;p<base+256;p+=32)
            if (epoch==1 || memcmp(v->vram+p,mirror+p,32))
                changed[p>>5]=epoch;
        memcpy(mirror+base,v->vram+base,256);
    }
}

static void update_tile_row(const VideoView *v, PlaneCache *plane, unsigned base, unsigned y, unsigned stride)
{
    unsigned cell=(y>>3)*(stride>>3);
    uint8_t *dst=plane->pixels + (y & ~7u)*stride;
    for (unsigned i=cell; i<cell+(stride>>3); ++i,dst+=8) {
        uint16_t tile=vw(v,base+i*2);
        uint32_t ver=changed[tile&2047];
        if (plane->stamp[i]==ver && plane->entry[i]==tile) continue;
        plane->stamp[i]=ver;
        plane->entry[i]=tile;
        for (int j=0; j<8; ++j)
            span(v,dst+j*stride,tile,0,j,8);
    }
}

/* Emit eight indexed pixels at a time. Transparent foreground spans
 * expose plane B directly. A direct byte test permits unaligned scroll. */
static void compose_row(uint32_t *dst,const uint32_t *pal,const uint8_t *a,
                        const uint8_t *b,int n)
{
    while (n>=8) {
        if (!(a[0]|a[1]|a[2]|a[3]|a[4]|a[5]|a[6]|a[7])) {
            for (int j=0;j<8;++j) dst[j]=pal[b[j]];
        } else {
            for (int j=0;j<8;++j) dst[j]=pal[merge[(a[j]<<8)+b[j]]];
        }
        a+=8; b+=8; dst+=8; n-=8;
    }
    while (n-->0) *dst++=pal[merge[(*a++<<8)+*b++]];
}

/* A merged background keeps the high bit if either plane has priority.
 * With shadow mode enabled the palette already includes that distinction.
 * Only sprite spans can override the brightness or operate on a plane. */
static void compose_sprites(uint32_t *dst,const uint32_t *colors,const uint8_t *a,
                            const uint8_t *b,const uint8_t *spr,int n,int sh,int bg,
                            const uint32_t *pal,const uint32_t *shadow,const uint32_t *high)
{
    if (!sh) {
        for (int i=0;i<n;++i) {
            unsigned ab=merge[(a[i]<<8)+b[i]];
            dst[i]=colors[merge[(spr[i]<<8)+ab]];
        }
        return;
    }
    for (int i=0;i<n;++i) {
        unsigned ab=merge[(a[i]<<8)+b[i]], s=spr[i], color=s&63;
        if (color==62 || color==63) {
            unsigned idx=ab ? ab&63 : (unsigned)bg;
            dst[i]=color==63 ? shadow[idx] : (ab&128) ? high[idx] : pal[idx];
        } else if (color==14 && !(ab&128)) {
            dst[i]=pal[14];
        } else dst[i]=colors[merge[(s<<8)+ab]];
    }
}

static void cached_scene(const VideoView *v,uint32_t *fb,int pitch,
                         const uint32_t *pal,const uint32_t *shadow,const uint32_t *high,
                         int bg,int x0,int n,int h40,int limits,int wide)
{
    int stride=plane_cells[v->reg[16]&3]*8;
    int height=plane_cells[(v->reg[16]>>4)&3]*8;
    if (stride==1024 && height>256) height=256;
    if (height==1024 && stride>256) stride=256;
    const int xmask=stride-1, ymask=height-1;
    prepare_cache(v,stride);
    if (!limits) index_sprites(v,x0,n,h40,wide);
    const int sh=v->reg[12]&8;
    uint32_t colors[256];
    for (int i=0;i<256;++i)
        colors[i]=(sh && !(i&128) ? shadow : pal)[i?i&63:bg];
    const unsigned hs=(v->reg[13]&63)<<10;
    const int mode=v->reg[11]&3;
    const int scrollMask=mode==0 ? 0 : mode==1 ? 7 : mode==2 ? ~7 : -1;
    unsigned baseA=(v->reg[2]&0x38)<<10, baseB=(v->reg[4]&7)<<13;
    for (int line=0;line<VDP_H;++line) {
        unsigned offset=hs+4*(line&scrollMask);
        int ax=x0-vw(v,offset), bx=x0-vw(v,offset+2);
        unsigned ay=(line+v->vsram[0])&ymask, by=(line+v->vsram[1])&ymask;
        if (!line || !(ay&7)) update_tile_row(v,&cache[0],baseA,ay,stride);
        if (!line || !(by&7)) update_tile_row(v,&cache[1],baseB,by,stride);
        const uint8_t *a=cache[0].pixels+ay*stride, *b=cache[1].pixels+by*stride;
        int first=0, end=0;
        if (limits) {
            if (draw_sprites(v,fs,line,x0,n,h40,limits,wide)) end=n;
        } else {
            const SpriteLine *row=&sprite_lines[line];
            draw_indexed(v,row,line);
            first=row->first;
            end=row->end;
        }
        for (int i=0;i<n;) {
            int au=(ax+i)&xmask,bu=(bx+i)&xmask;
            int count=n-i;
            if (count>stride-au) count=stride-au;
            if (count>stride-bu) count=stride-bu;
            if (i<first && count>first-i) count=first-i;
            if (i<end && count>end-i) count=end-i;
            if (i>=first && i<end)
                compose_sprites(fb+i,colors,a+au,b+bu,fs+i,count,sh,bg,pal,shadow,high);
            else compose_row(fb+i,colors,a+au,b+bu,count);
            i+=count;
        }
        fb+=pitch;
    }
}

static void render(const VideoView *state, uint32_t *fb, int pitch, const vdp_render_opts *o)
{
    int h40 = (state->reg[12] & 0x81) != 0;
    int W = h40 ? 320 : 256;
    int extl = o ? o->ext_left : 0, extr = o ? o->ext_right : 0;
    int n = extl + W + extr;
    if (n > VDP_MAX_W) { n = VDP_MAX_W; }
    int x0 = -extl;
    int limits = o ? o->sprite_limits : 1;
    int sh = (state->reg[12] & 0x08) != 0;
    uint32_t pal[64], pal_s[64], pal_h[64];
    for (int i = 0; i < 64; i++) {
        pal[i] = mkcol(state->cram[i], lv_norm);
        pal_s[i] = mkcol(state->cram[i], lv_shad);
        pal_h[i] = mkcol(state->cram[i], lv_high);
    }
    int bgi = state->reg[7] & 0x3F;
    uint32_t base_a = (state->reg[2] & 0x38) << 10;
    uint32_t base_b = (state->reg[4] & 0x07) << 13;
    int win = window_active(state);
    if ((state->reg[1]&0x40) && !win && !(state->reg[11]&4) &&
        (!o || (!o->world[0] && !o->world[1]))) {
        cached_scene(state,fb,pitch,pal,pal_s,pal_h,bgi,x0,n,h40,limits,o ? o->wide_sprites : 0);
        return;
    }

    for (int line = 0; line < VDP_H; line++) {
        uint32_t *row = fb + (size_t)line * pitch;
        uint8_t *la = fa, *lb = fbuf_b, *ls = fs;
        if (!(state->reg[1] & 0x40)) {             /* display disabled: backdrop */
            for (int i = 0; i < n; i++) { row[i] = pal[bgi];  }
            continue;
        }
        if (o && o->world[1]) draw_world(state, lb, line, o->world[1], x0, n);
        else draw_plane(state, lb, line, 1, base_b, x0, n, W);
        if (o && o->world[0]) draw_world(state, la, line, o->world[0], x0, n);
        else draw_plane(state, la, line, 0, base_a, x0, n, W);
        if (win) draw_window(state, la, line, x0, n, W, h40);
        draw_sprites(state, ls, line, x0, n, h40, limits, o ? o->wide_sprites : 0);

        for (int i = 0; i < n; i++) {
            uint8_t a = la[i], b = lb[i], s = ls[i];
            /* Priority order: S hi, A hi, B hi, S lo, A lo, B lo, backdrop. */
            uint8_t ab = ((a & 128) || (!(b & 128) && a)) ? a : b;
            uint8_t px = ((s & 128) || (!(ab & 128) && s)) ? s : ab;
            int idx = px ? px & 63 : bgi;

            if (!sh) { row[i] = pal[idx]; continue; }

            /* Shadow/highlight: a pixel is shadowed unless plane A or B is
             * high priority there. Sprite colours 3:14 and 3:15 act as
             * highlight and shadow operators instead of being drawn. */
            int shadowed = !((a & 0x80) || (b & 0x80));
            int op = 0;                         /* 1 highlight, 2 shadow */
            if ((s & 0x3F) == 0x3E || (s & 0x3F) == 0x3F) {
                op = (s & 0x3F) == 0x3E ? 1 : 2;
                /* the operator is invisible: pick what lies beneath it */
                idx = ab ? ab & 63 : bgi;
            } else if (px == s && (s & 15) && (s & 0x80)) {
                shadowed = 0;                   /* high-priority sprites are never shadowed */
            } else if (px == s && (s & 15) && (s & 0x3F) == 0x0E) {
                shadowed = 0;                   /* colour 14 of any palette is drawn normally */
            }
            int level = shadowed ? -1 : 0;
            if (op == 1) level++;
            if (op == 2) level--;
            if (level < -1) level = -1;
            if (level > 1) level = 1;
            
            row[i] = level < 0 ? pal_s[idx] : level > 0 ? pal_h[idx] : pal[idx];
        }
    }
}

void vdp_render(uint32_t *fb, int pitch, const vdp_render_opts *o)
{
    const VideoView live = { g_vram, g_vreg, g_cram, g_vsram, NULL };
    render(&live, fb, pitch, o);
}

void ds_render_pitch(const DSFrame *frame, unsigned *surface, unsigned pitch)
{
    const VideoView frozen = { frame->vram, frame->reg, frame->cram, frame->vsram,
                               frame->revision ? frame->pages : NULL };
    vdp_render_opts opts = {0};
    if (frame->width == 432) {
        opts.ext_left = opts.ext_right = 56;
        opts.wide_sprites = 1;
    }
    if (pitch >= frame->width) render(&frozen, surface, (int)pitch, &opts);
}

void ds_render(const DSFrame *frame, unsigned *surface)
{
    ds_render_pitch(frame, surface, DS_PITCH);
}
