/* GPU replay of the render command list (rlist.h): translates console
 * primitives into batched GPU operations (draws, uploads, fills, copies and
 * refreshes of the read copy). Shared by the Direct3D and OpenGL backends;
 * the API-specific part is the nr_gpu_ops callbacks and the shaders. */
#ifndef NR_GPU_REPLAY_H
#define NR_GPU_REPLAY_H

#include "rlist.h"
#include "gfx.h"

/* vertex layout shared by every pipeline (28 floats) */
typedef struct {
    float x, y;            /* position in target pixels */
    float r, g, b, a;      /* colour 0..255 */
    float u, v;            /* texel coordinates */
    float tpx, tpy, clx, cly;
    float mode, flags, pad0, pad1;
    float umin, vmin, umax, vmax;
    float twmx, twmy, twox, twoy;
} nr_gvtx;

enum { GV_TEXTURED = 1, GV_RAW = 2, GV_SEMI = 4, GV_DITHER = 8, GV_SPRITE = 16, GV_FILTER = 32, GV_SETMASK = 64, GV_CHECKMASK = 128 };
/* mask bit settings of a copy (GP0 E6h) */
enum { GC_SETMASK = 1, GC_CHECKMASK = 2 };

/* constant buffer layout (see d3d_shaders.h), 11 float4 */
typedef struct {
    float target[4], vram[4], pass[4], quad[4], color[4], psize[4], pfx[4], pgrade[4], pmisc[4], resolve[4], tsize[4];
} nr_gcb;

typedef struct {
    void *ctx;
    /* pass 0: opaque (no blending); pass 1: semi-transparent texels with the
     * console blend mode (0..3). scissor = high-resolution rectangle
     * [x0, x1) x [y0, y1). */
    void (*draw)(void *ctx, const nr_gvtx *v, int n, int pass, int semi_mode, const int scissor[4]);
    /* native rectangle from 15-bit data (already expanded to RGBA8, alpha = bit 15) */
    void (*upload)(void *ctx, int x, int y, int w, int h, const u32 *rgba);
    void (*fill)(void *ctx, int x, int y, int w, int h, const float rgba[4]);
    /* mask: GC_* (the destination's mask bit is the read copy's alpha) */
    void (*copy)(void *ctx, int sx, int sy, int dx, int dy, int w, int h, int mask);
    /* make the texture-read copy of the render target current for a native rectangle */
    void (*refresh)(void *ctx, int x0, int y0, int x1, int y1);
    /* opsional: tulis data unggahan langsung ke salinan baca juga. Kalau
     * berhasil (true), area itu tidak perlu disalin lagi di tengah frame. */
    bool (*upload_read)(void *ctx, int x, int y, int w, int h, const u32 *rgba);
} nr_gpu_ops;

/* counters for the performance log, summed until the reader clears them:
 * draw calls, read-copy updates and the native pixels those updates cover */
extern u64 nr_replay_draws, nr_replay_copies, nr_replay_copy_pixels;
/* diagnosa: waktu dan jumlah tiap operasi renderer GPU */
enum { NR_DIAG_DRAW, NR_DIAG_UPLOAD, NR_DIAG_FILL, NR_DIAG_COPY, NR_DIAG_REFRESH, NR_DIAG_N };
extern u64 nr_diag_ns[NR_DIAG_N], nr_diag_count[NR_DIAG_N], nr_diag_up_pixels;
/* rincian satu draw: isi buffer titik dan panggilan gambar (bagian dari NR_DIAG_DRAW) */
extern u64 nr_diag_vbuf_ns, nr_diag_call_ns;
extern u64 nr_replay_opaque_draws, nr_replay_semi_tex_draws;
extern u64 nr_replay_copy_tex, nr_replay_copy_clut, nr_replay_copy_mask, nr_replay_copy_rcopy;

typedef struct {
    nr_gvtx *v;
    int n, cap;
    int scissor[4];
    bool any;
    bool batch_semi;
    bool batch_semi_tex;
    bool single_pass_semi;
    int batch_mode;
    /* 16x16 grid of 64x32 native VRAM tiles written since the read copy was refreshed */
    u16 dirty_rows[16];
    /* exact-row 64-px column mask for CLUT hits (avoids 32-row false positives) */
    u16 dirty_y[512];
    bool dirty;
    u32 *tmp;
    size_t tmp_cap;
    u64 draws, refreshes;
} nr_gpu_replay_state;

void nr_gpu_replay_init(nr_gpu_replay_state *st);
void nr_gpu_replay_free(nr_gpu_replay_state *st);
void nr_gpu_replay(nr_gpu_replay_state *st, const nr_rlist *l, const nr_gfx_settings *s, int sx, int sy, const nr_gpu_ops *ops);
/* full VRAM upload (sync) */
void nr_gpu_sync(nr_gpu_replay_state *st, const u16 *vram, const nr_gpu_ops *ops);
/* fills a quad (2 triangles) covering [x0,x1) x [y0,y1) in target pixels */
void nr_gpu_quad(nr_gvtx q[6], float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1);

/* expands 15-bit console pixels to RGBA8 (alpha = bit 15) */
static inline u32 nr_expand15(u16 v)
{
    u32 r = v & 31, g = (v >> 5) & 31, b = (v >> 10) & 31;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return r | (g << 8) | (b << 16) | ((v & 0x8000) ? 0xFF000000u : 0);
}

#endif
