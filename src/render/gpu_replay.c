#include <stdlib.h>
#include <string.h>

#include "gpu_replay.h"
#include "texrep.h"

/* ------------------------------------------------------------ replay */

void nr_gpu_replay_init(nr_gpu_replay_state *st) { memset(st, 0, sizeof(*st)); }

void nr_gpu_replay_free(nr_gpu_replay_state *st)
{
    free(st->v);
    free(st->tmp);
    memset(st, 0, sizeof(*st));
}

void nr_gpu_quad(nr_gvtx q[6], float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1)
{
    static const int idx[6] = { 0, 1, 2, 1, 3, 2 };
    int i;
    memset(q, 0, sizeof(nr_gvtx) * 6);
    for (i = 0; i < 6; i++) {
        int c = idx[i];
        q[i].x = (c & 1) ? x1 : x0;
        q[i].y = (c & 2) ? y1 : y0;
        q[i].u = (c & 1) ? u1 : u0;
        q[i].v = (c & 2) ? v1 : v0;
        q[i].r = q[i].g = q[i].b = q[i].a = 255;
    }
}

static nr_gvtx *grow(nr_gpu_replay_state *st, int n)
{
    if (st->n + n > st->cap) {
        int nc = st->cap ? st->cap * 2 : 4096;
        nr_gvtx *p;
        while (nc < st->n + n) nc *= 2;
        p = (nr_gvtx *)realloc(st->v, (size_t)nc * sizeof(nr_gvtx));
        if (!p) return NULL;
        st->v = p;
        st->cap = nc;
    }
    st->n += n;
    return st->v + st->n - n;
}

u64 nr_replay_draws, nr_replay_copies, nr_replay_copy_pixels;
u64 nr_diag_ns[NR_DIAG_N], nr_diag_count[NR_DIAG_N], nr_diag_up_pixels;
u64 nr_replay_opaque_draws, nr_replay_semi_tex_draws;
u64 nr_diag_vbuf_ns, nr_diag_call_ns;
u64 nr_replay_copy_tex, nr_replay_copy_clut, nr_replay_copy_mask, nr_replay_copy_rcopy;

static void flush(nr_gpu_replay_state *st, const nr_gpu_ops *ops)
{
    if (st->n > 0) {
        if (st->single_pass_semi) {
            ops->draw(ops->ctx, st->v, st->n, 2, 0, st->scissor);
            st->draws++;
            nr_replay_draws++;
            nr_replay_opaque_draws++;
        } else if (st->batch_semi_tex) {
            /* opaque texels first, then the semi-transparent ones with blending */
            ops->draw(ops->ctx, st->v, st->n, 0, st->batch_mode, st->scissor);
            ops->draw(ops->ctx, st->v, st->n, 1, st->batch_mode, st->scissor);
            st->draws += 2;
            nr_replay_draws += 2;
            nr_replay_semi_tex_draws += 2;
        } else {
            ops->draw(ops->ctx, st->v, st->n, st->batch_semi ? 1 : 0, st->batch_mode, st->scissor);
            st->draws++;
            nr_replay_draws++;
            nr_replay_opaque_draws++;
        }
    }
    st->n = 0;
}

static inline u16 tile_mask(int t0, int t1)
{
    return (u16)(((2u << t1) - 1u) ^ ((1u << t0) - 1u));
}

static void mark_raw(nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    int tx0 = x0 >> 6, tx1 = (x1 - 1) >> 6;
    int ty0 = y0 >> 5, ty1 = (y1 - 1) >> 5, ty, y;
    u16 xm = tile_mask(tx0, tx1);
    for (ty = ty0; ty <= ty1; ty++) st->dirty_rows[ty] |= xm;
    for (y = y0; y < y1; y++) st->dirty_y[y] |= xm;
    st->dirty = true;
}

static void mark_x(nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    int w = x1 - x0, ax0;
    if (w >= 1024) { mark_raw(st, 0, y0, 1024, y1); return; }
    ax0 = x0 & 1023;
    if (ax0 + w <= 1024) mark_raw(st, ax0, y0, ax0 + w, y1);
    else { mark_raw(st, ax0, y0, 1024, y1); mark_raw(st, 0, y0, ax0 + w - 1024, y1); }
}

static void mark(nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    int h = y1 - y0, ay0;
    if (x0 >= x1 || y0 >= y1) return;
    if (h >= 512) { mark_x(st, x0, 0, x1, 512); return; }
    ay0 = y0 & 511;
    if (ay0 + h <= 512) mark_x(st, x0, ay0, x1, ay0 + h);
    else { mark_x(st, x0, ay0, x1, 512); mark_x(st, x0, 0, x1, ay0 + h - 512); }
}

static bool hits_raw(const nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    int tx0 = x0 >> 6, tx1 = (x1 - 1) >> 6;
    int ty0 = y0 >> 5, ty1 = (y1 - 1) >> 5, ty;
    u16 xm = tile_mask(tx0, tx1);
    for (ty = ty0; ty <= ty1; ty++) if (st->dirty_rows[ty] & xm) return true;
    return false;
}

static bool hits_x(const nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    int w = x1 - x0, ax0;
    if (w >= 1024) return hits_raw(st, 0, y0, 1024, y1);
    ax0 = x0 & 1023;
    if (ax0 + w <= 1024) return hits_raw(st, ax0, y0, ax0 + w, y1);
    return hits_raw(st, ax0, y0, 1024, y1) || hits_raw(st, 0, y0, ax0 + w - 1024, y1);
}

static bool hits_clut_row(const nr_gpu_replay_state *st, int x0, int y, int x1)
{
    int w, ax0, ay = y & 511;
    u16 row = st->dirty_y[ay];
    if (!st->dirty || !row || x0 >= x1) return false;
    w = x1 - x0;
    if (w >= 1024) return true;
    ax0 = x0 & 1023;
    if (ax0 + w <= 1024) return (row & tile_mask(ax0 >> 6, (ax0 + w - 1) >> 6)) != 0;
    return (row & tile_mask(ax0 >> 6, 15)) != 0 || (row & tile_mask(0, (ax0 + w - 1025) >> 6)) != 0;
}

static bool hits(const nr_gpu_replay_state *st, int x0, int y0, int x1, int y1)
{
    int h = y1 - y0, ay0;
    if (!st->dirty || x0 >= x1 || y0 >= y1) return false;
    if (h >= 512) return hits_x(st, x0, 0, x1, 512);
    ay0 = y0 & 511;
    if (ay0 + h <= 512) return hits_x(st, x0, ay0, x1, ay0 + h);
    return hits_x(st, x0, ay0, x1, 512) || hits_x(st, x0, 0, x1, ay0 + h - 512);
}

static void refresh_raw(nr_gpu_replay_state *st, const nr_gpu_ops *ops, int x0, int y0, int x1, int y1)
{
    int tx0 = x0 >> 6, tx1 = (x1 - 1) >> 6;
    int ty0 = y0 >> 5, ty1 = (y1 - 1) >> 5, ty;
    u16 xm = tile_mask(tx0, tx1), hit_cols = 0;
    int min_ty = 16, max_ty = -1, min_tx = 16, max_tx = -1, tx;
    for (ty = ty0; ty <= ty1; ty++) {
        u16 m = st->dirty_rows[ty] & xm;
        if (m) {
            hit_cols |= m;
            if (ty < min_ty) min_ty = ty;
            if (ty > max_ty) max_ty = ty;
        }
    }
    if (!hit_cols) return;
    for (tx = tx0; tx <= tx1; tx++) {
        if (hit_cols & (1u << tx)) {
            if (tx < min_tx) min_tx = tx;
            if (tx > max_tx) max_tx = tx;
        }
    }
    flush(st, ops);
    ops->refresh(ops->ctx, min_tx << 6, min_ty << 5, (max_tx + 1) << 6, (max_ty + 1) << 5);
    st->refreshes++;
    nr_replay_copies++;
    nr_replay_copy_pixels += (u64)((max_tx + 1 - min_tx) << 6) * (u64)((max_ty + 1 - min_ty) << 5);
    {
        u16 cm = (u16)~tile_mask(min_tx, max_tx);
        int y;
        for (ty = min_ty; ty <= max_ty; ty++) st->dirty_rows[ty] &= cm;
        for (y = (min_ty << 5); y < ((max_ty + 1) << 5); y++) st->dirty_y[y] &= cm;
    }
}

static void refresh_x(nr_gpu_replay_state *st, const nr_gpu_ops *ops, int x0, int y0, int x1, int y1)
{
    int w = x1 - x0, ax0;
    if (w >= 1024) { refresh_raw(st, ops, 0, y0, 1024, y1); return; }
    ax0 = x0 & 1023;
    if (ax0 + w <= 1024) refresh_raw(st, ops, ax0, y0, ax0 + w, y1);
    else { refresh_raw(st, ops, ax0, y0, 1024, y1); refresh_raw(st, ops, 0, y0, ax0 + w - 1024, y1); }
}

static void refresh_rect(nr_gpu_replay_state *st, const nr_gpu_ops *ops, int x0, int y0, int x1, int y1)
{
    int h = y1 - y0, ay0, ty;
    u16 any = 0;
    if (!st->dirty || x0 >= x1 || y0 >= y1) return;
    if (h >= 512) refresh_x(st, ops, x0, 0, x1, 512);
    else {
        ay0 = y0 & 511;
        if (ay0 + h <= 512) refresh_x(st, ops, x0, ay0, x1, ay0 + h);
        else { refresh_x(st, ops, x0, ay0, x1, 512); refresh_x(st, ops, x0, 0, x1, ay0 + h - 512); }
    }
    for (ty = 0; ty < 16; ty++) any |= st->dirty_rows[ty];
    st->dirty = any != 0;
}

static void fill_common(nr_gvtx *o, const nr_rcmd *c, const nr_gfx_settings *s, bool hires)
{
    u32 fl = 0;
    bool sprite = (c->flags & RF_SPRITE) != 0;
    if (c->flags & RF_TEXTURED) fl |= GV_TEXTURED;
    if (c->flags & RF_RAW) fl |= GV_RAW;
    if (c->flags & RF_SEMI) fl |= GV_SEMI;
    if ((c->flags & RF_DITHER) && s->dithering && !s->true_color) fl |= GV_DITHER;
    if (sprite) fl |= GV_SPRITE;
    if ((c->flags & RF_TEXTURED) && (s->texture_filter >= 2 || (s->texture_filter == 1 && !sprite))) fl |= GV_FILTER;
    if (c->flags & RF_SET_MASK) fl |= GV_SETMASK;
    if (c->flags & RF_CHECK_MASK) fl |= GV_CHECKMASK;
    o->tpx = c->tp_x; o->tpy = c->tp_y; o->clx = c->clut_x; o->cly = c->clut_y;
    o->mode = c->tp_mode;
    o->flags = (float)fl;
    o->pad1 = (float)(c->semi_mode & 3);
    o->umin = c->uv_min_u; o->vmin = c->uv_min_v; o->umax = c->uv_max_u; o->vmax = c->uv_max_v;
    /* Above 1x a polygon also covers the fractional area next to its right
     * and bottom edges, which the console never draws; its texture
     * coordinate there reaches the vertex maximum (one texel outside the
     * picture, e.g. the seam between the two halves of a 320-pixel
     * background). Clamp to max - 1 as the console's last pixel does. */
    if (hires && !sprite) {
        if (o->umax > o->umin) o->umax -= 1;
        if (o->vmax > o->vmin) o->vmax -= 1;
    }
    o->twmx = (float)((c->texwin & 0x1F) * 8);
    o->twmy = (float)(((c->texwin >> 5) & 0x1F) * 8);
    o->twox = (float)(((c->texwin >> 10) & 0x1F) * 8);
    o->twoy = (float)(((c->texwin >> 15) & 0x1F) * 8);
    if (c->rep) {
        /* replaced texture (texrep.h): mode 3, the page rectangle it covers
         * in the clamp fields and its place in the atlas in the window ones */
        nr_texrep_image im;
        if (nr_texrep_image_get(c->rep, &im)) {
            o->mode = 3;
            o->umin = c->rep_u0; o->vmin = c->rep_v0; o->umax = c->rep_w; o->vmax = c->rep_h;
            o->twmx = (float)im.ax; o->twmy = (float)im.ay; o->twox = (float)im.w; o->twoy = (float)im.h;
        }
    }
}

static void set_vtx(nr_gvtx *o, const nr_rvtx *v, const nr_rvtx *flat, bool gouraud, int sx, int sy, const nr_rcmd *c, bool precise)
{
    /* The console samples polygons at integer coordinates (pixel n is the
     * point n) while D3D samples at pixel centres: shift polygons by half a
     * console pixel so 1x output matches the console. Sprites are already
     * expressed as pixel-edge rectangles. */
    float off = (c->flags & RF_SPRITE) ? 0.0f : 0.5f;
    o->x = ((precise ? v->fx : (float)v->x) + off) * (float)sx;
    o->y = ((precise ? v->fy : (float)v->y) + off) * (float)sy;
    o->r = (float)(gouraud ? v->r : flat->r);
    o->g = (float)(gouraud ? v->g : flat->g);
    o->b = (float)(gouraud ? v->b : flat->b);
    o->a = 255;
    o->u = v->u;
    o->v = v->v;
    o->pad0 = precise && c->v[0].fw > 0.0f && c->v[1].fw > 0.0f && c->v[2].fw > 0.0f ? v->fw : 1.0f;   /* w: perspective-correct interpolation */
    (void)c;
}

static void emit_prim(nr_gpu_replay_state *st, const nr_rcmd *c, const nr_gfx_settings *s, int sx, int sy, const nr_gpu_ops *ops)
{
    int sc[4], i;
    nr_gvtx tri[6];
    int nv = 0;
    bool gour = (c->flags & RF_GOURAUD) != 0;
    sc[0] = c->clip_x1 * sx; sc[1] = c->clip_y1 * sy;
    sc[2] = (c->clip_x2 + 1) * sx; sc[3] = (c->clip_y2 + 1) * sy;
    if (sc[0] >= sc[2] || sc[1] >= sc[3]) return;
    if (c->type == R_TRI) {
        for (i = 0; i < 3; i++) {
            fill_common(&tri[i], c, s, sx > 1 || sy > 1);
            set_vtx(&tri[i], &c->v[i], &c->v[0], gour, sx, sy, c, (c->flags & RF_PRECISE) != 0);
        }
        nv = 3;
    } else {
        /* line: a quad one console pixel thick along the minor axis */
        const nr_rvtx *a = &c->v[0], *b = &c->v[1];
        float ax = a->x, ay = a->y, bx = b->x, by = b->y;
        bool xm = (bx - ax) * (bx - ax) >= (by - ay) * (by - ay);
        float ex = xm ? (bx >= ax ? 1.0f : -1.0f) : 0, ey = xm ? 0 : (by >= ay ? 1.0f : -1.0f);
        float px[4], py[4];
        const nr_rvtx *src[4] = { a, b, b, a };
        static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
        if (ex < 0) ax += 1;
        if (ey < 0) ay += 1;
        if (ex > 0) bx += 1;
        if (ey > 0) by += 1;
        px[0] = ax; py[0] = ay; px[1] = bx; py[1] = by;
        px[2] = bx + (xm ? 0 : 1); py[2] = by + (xm ? 1 : 0);
        px[3] = ax + (xm ? 0 : 1); py[3] = ay + (xm ? 1 : 0);
        for (i = 0; i < 6; i++) {
            int k = idx[i];
            fill_common(&tri[i], c, s, sx > 1 || sy > 1);
            tri[i].x = px[k] * (float)sx;
            tri[i].y = py[k] * (float)sy;
            tri[i].r = (float)(gour ? src[k]->r : a->r);
            tri[i].g = (float)(gour ? src[k]->g : a->g);
            tri[i].b = (float)(gour ? src[k]->b : a->b);
            tri[i].a = 255;
            tri[i].pad0 = 1.0f;
        }
        nv = 6;
    }
    if (st->single_pass_semi) {
        nr_gvtx *o;
        if (st->n > 0 && memcmp(sc, st->scissor, sizeof(sc)) != 0)
            flush(st, ops);
        memcpy(st->scissor, sc, sizeof(sc));
        st->batch_semi = false;
        st->batch_semi_tex = false;
        st->batch_mode = 0;
        o = grow(st, nv);
        if (o) memcpy(o, tri, sizeof(nr_gvtx) * (size_t)nv);
        return;
    }
    if (c->flags & RF_SEMI) {
        if (c->flags & RF_TEXTURED) {
            /* batch consecutive semi-transparent textured prims with matching mode & scissor */
            nr_gvtx *o;
            if (st->n > 0 && (!st->batch_semi_tex || st->batch_mode != c->semi_mode || memcmp(sc, st->scissor, sizeof(sc)) != 0))
                flush(st, ops);
            memcpy(st->scissor, sc, sizeof(sc));
            st->batch_semi = true;
            st->batch_semi_tex = true;
            st->batch_mode = c->semi_mode;
            o = grow(st, nv);
            if (o) memcpy(o, tri, sizeof(nr_gvtx) * (size_t)nv);
        } else {
            nr_gvtx *o;
            if (st->n > 0 && (st->batch_semi_tex || !st->batch_semi || st->batch_mode != c->semi_mode || memcmp(sc, st->scissor, sizeof(sc)) != 0))
                flush(st, ops);
            memcpy(st->scissor, sc, sizeof(sc));
            st->batch_semi = true;
            st->batch_semi_tex = false;
            st->batch_mode = c->semi_mode;
            o = grow(st, nv);
            if (o) memcpy(o, tri, sizeof(nr_gvtx) * (size_t)nv);
        }
    } else {
        nr_gvtx *o;
        if (st->n > 0 && (st->batch_semi_tex || st->batch_semi || memcmp(sc, st->scissor, sizeof(sc)) != 0))
            flush(st, ops);
        memcpy(st->scissor, sc, sizeof(sc));
        st->batch_semi = false;
        st->batch_semi_tex = false;
        st->batch_mode = 0;
        o = grow(st, nv);
        if (o) memcpy(o, tri, sizeof(nr_gvtx) * (size_t)nv);
    }
}

static void prim_bounds(const nr_rcmd *c, int *x0, int *y0, int *x1, int *y1)
{
    int i, n = c->type == R_TRI ? 3 : 2;
    *x0 = 1024; *y0 = 512; *x1 = 0; *y1 = 0;
    for (i = 0; i < n; i++) {
        if (c->v[i].x < *x0) *x0 = c->v[i].x;
        if (c->v[i].y < *y0) *y0 = c->v[i].y;
        if (c->v[i].x + 1 > *x1) *x1 = c->v[i].x + 1;
        if (c->v[i].y + 1 > *y1) *y1 = c->v[i].y + 1;
    }
    if (*x0 < c->clip_x1) *x0 = c->clip_x1;
    if (*y0 < c->clip_y1) *y0 = c->clip_y1;
    if (*x1 > c->clip_x2 + 1) *x1 = c->clip_x2 + 1;
    if (*y1 > c->clip_y2 + 1) *y1 = c->clip_y2 + 1;
}

static u32 *tmp_buf(nr_gpu_replay_state *st, size_t n)
{
    if (n > st->tmp_cap) {
        u32 *p = (u32 *)realloc(st->tmp, n * 4);
        if (!p) return NULL;
        st->tmp = p;
        st->tmp_cap = n;
    }
    return st->tmp;
}

void nr_gpu_replay(nr_gpu_replay_state *st, const nr_rlist *l, const nr_gfx_settings *s, int sx, int sy, const nr_gpu_ops *ops)
{
    u32 i;
    st->n = 0;
    for (i = 0; i < l->n; i++) {
        const nr_rcmd *c = &l->cmd[i];
        switch (c->type) {
        case R_TRI:
        case R_LINE: {
            int x0, y0, x1, y1;
            if ((c->flags & RF_TEXTURED) && st->dirty) {
                int tx0, ty0, tx1, ty1;
                if (c->texwin == 0 && c->uv_min_u >= 0 && c->uv_max_u <= 255 && c->uv_min_v >= 0 && c->uv_max_v <= 255 &&
                    c->uv_min_u <= c->uv_max_u && c->uv_min_v <= c->uv_max_v) {
                    int sh = c->tp_mode == 0 ? 2 : c->tp_mode == 1 ? 1 : 0;
                    int pad = (s->texture_filter >= 2 || (s->texture_filter == 1 && !(c->flags & RF_SPRITE))) ? 1 : 0;
                    int u0 = c->uv_min_u - pad, u1 = c->uv_max_u + pad;
                    int v0 = c->uv_min_v - pad, v1 = c->uv_max_v + pad;
                    if (u0 < 0) u0 = 0;
                    if (u1 > 255) u1 = 255;
                    if (v0 < 0) v0 = 0;
                    if (v1 > 255) v1 = 255;
                    tx0 = c->tp_x + (u0 >> sh); tx1 = c->tp_x + (u1 >> sh) + 1;
                    ty0 = c->tp_y + v0; ty1 = c->tp_y + v1 + 1;
                } else {
                    int tw = c->tp_mode == 0 ? 64 : c->tp_mode == 1 ? 128 : 256;
                    tx0 = c->tp_x; tx1 = c->tp_x + tw;
                    ty0 = c->tp_y; ty1 = c->tp_y + 256;
                }
                if (hits(st, tx0, ty0, tx1, ty1)) { u64 _c = nr_replay_copies; refresh_rect(st, ops, tx0, ty0, tx1, ty1); nr_replay_copy_tex += nr_replay_copies - _c; }
                if (c->tp_mode < 2 && hits_clut_row(st, c->clut_x, c->clut_y, c->clut_x + (c->tp_mode ? 256 : 16)))
                    { u64 _c = nr_replay_copies; refresh_rect(st, ops, c->clut_x, c->clut_y, c->clut_x + (c->tp_mode ? 256 : 16), c->clut_y + 1); nr_replay_copy_clut += nr_replay_copies - _c; }
            }
            prim_bounds(c, &x0, &y0, &x1, &y1);
            /* the mask bit check reads the destination from the read copy,
             * earlier primitives of the batch included */
            if ((c->flags & RF_CHECK_MASK) && x0 < x1 && y0 < y1 && hits(st, x0, y0, x1, y1)) { u64 _c = nr_replay_copies; refresh_rect(st, ops, x0, y0, x1, y1); nr_replay_copy_mask += nr_replay_copies - _c; }
            emit_prim(st, c, s, sx, sy, ops);
            if (x0 < x1 && y0 < y1) mark(st, x0, y0, x1, y1);
            break;
        }
        case R_UPLOAD: {
            u32 *t = tmp_buf(st, (size_t)c->w * c->h), k;
            flush(st, ops);
            if (!t) break;
            for (k = 0; k < (u32)c->w * c->h; k++) t[k] = nr_expand15(l->data[c->data + k]);
            ops->upload(ops->ctx, c->x, c->y, c->w, c->h, t);
            if (!ops->upload_read || !ops->upload_read(ops->ctx, c->x, c->y, c->w, c->h, t))
                mark(st, c->x, c->y, c->x + c->w, c->y + c->h);
            break;
        }
        case R_FILL: {
            u32 e = nr_expand15((u16)c->color);
            float col[4];
            flush(st, ops);
            col[0] = (float)(e & 0xFF) / 255.0f; col[1] = (float)((e >> 8) & 0xFF) / 255.0f;
            col[2] = (float)((e >> 16) & 0xFF) / 255.0f; col[3] = 0;
            ops->fill(ops->ctx, c->x, c->y, c->w, c->h, col);
            mark(st, c->x, c->y, c->x + c->w, c->y + c->h);
            break;
        }
        case R_COPY:
            flush(st, ops);
            if (hits(st, c->sx, c->sy, c->sx + c->w, c->sy + c->h))
                { u64 _c = nr_replay_copies; refresh_rect(st, ops, c->sx, c->sy, c->sx + c->w, c->sy + c->h); nr_replay_copy_rcopy += nr_replay_copies - _c; }
            if ((c->flags & RF_CHECK_MASK) && hits(st, c->x, c->y, c->x + c->w, c->y + c->h))
                { u64 _c = nr_replay_copies; refresh_rect(st, ops, c->x, c->y, c->x + c->w, c->y + c->h); nr_replay_copy_mask += nr_replay_copies - _c; }
            ops->copy(ops->ctx, c->sx, c->sy, c->x, c->y, c->w, c->h,
                      ((c->flags & RF_SET_MASK) ? GC_SETMASK : 0) | ((c->flags & RF_CHECK_MASK) ? GC_CHECKMASK : 0));
            mark(st, c->x, c->y, c->x + c->w, c->y + c->h);
            break;
        default: break;
        }
    }
    flush(st, ops);
}

void nr_gpu_sync(nr_gpu_replay_state *st, const u16 *vram, const nr_gpu_ops *ops)
{
    u32 *t = tmp_buf(st, 1024 * 512), k;
    if (!t) return;
    for (k = 0; k < 1024 * 512; k++) t[k] = nr_expand15(vram[k]);
    ops->upload(ops->ctx, 0, 0, 1024, 512, t);
    mark(st, 0, 0, 1024, 512);
    refresh_rect(st, ops, 0, 0, 1024, 512);
}
