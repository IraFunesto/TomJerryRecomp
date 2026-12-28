/*
 * Native 3D renderer for Tom and Jerry in House Trap (Vulkan).
 *
 * The gameplay overlay draws every room shell and piece of furniture with one
 * routine, GAME.OVL 0x800776E0 (model, ordering table, bounding box): it
 * projects the model's vertices with the GTE (integer screen pixels, depth
 * only for sorting) and builds PS1 polygon packets. This plugin replaces that
 * routine. It projects the same vertices with the same GTE matrix in floating
 * point and hands each polygon to the renderer as a native polygon
 * (psx_mod_native_poly): sub-pixel positions, perspective-correct textures and
 * a real depth buffer, so the polygons of the furniture no longer wobble,
 * warp or sort wrongly. Each polygon still goes into the game's ordering table
 * slot the original would have used, so the characters, the floor and the
 * HUD keep the game's own drawing order.
 *
 * Model layout (offsets from the model): +4 vertices, +12 flat textured
 * triangles, +16 flat textured quads, +20 shaded textured triangles, +24
 * shaded textured quads, +28 vertex colours. A section is {u32, s16 count,
 * s16} followed by its entries. Vertex: s16 x, y, z, pad. Face indices are
 * 8 * vertex.
 */
#include <stdint.h>
#include <string.h>
#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"
#include <stdlib.h>
#include <stddef.h>
#include <stdio.h>
#include <math.h>
#include <time.h>

/* the runtime's GTE (gte.cpp): the integer results the game keeps */
extern void gte_execute(struct CPUState* cpu, uint32_t cmd);
extern uint32_t gte_read_data(struct CPUState* cpu, uint8_t reg);
extern void gte_write_data(struct CPUState* cpu, uint8_t reg, uint32_t val);
extern void gte_write_ctrl(struct CPUState* cpu, uint8_t reg, uint32_t val);

#define FN_DRAW_MODEL 0x800776E0u   /* rooms, furniture (sorted by depth) */
#define FN_DRAW_FLAT  0x80077ED8u   /* the same, every polygon in OT slot 2 */
#define FN_DRAW_ACTOR 0x800785E8u   /* Tom, Jerry: boned models */
#define PRIM_PTR      0x8006B808u   /* next free byte of the primitive buffer */
#define MAX_VERTS     4096
#define NEAR_Z        16.0f         /* polygons closer than this are dropped */

/* The columns of the picture the view being drawn can show, in its own
 * coordinates. Polygons wholly to one side of them are not sent: with four
 * views in a full room they were more than half of all, each one built,
 * written, carried by the DMA and read again only to be thrown away. */
static float s_col_lo = -1e9f, s_col_hi = 1e9f;
/* The view being drawn will never be on this PC's screen: its cameras, bones and
 * hands are worked out as always, its polygons are not made at all. Online they
 * were, for two or three views of others, only to be thrown away. */
static int s_unshown;
static void view_columns(void) { tj_view_columns(&s_col_lo, &s_col_hi); s_unshown = tj_view_unshown(); }

extern int tj_level_slots;   /* tomjerry_levels.c: above 239 the big model table is in use */

static int s_on;

/* The game never checks the end of its packet buffers (two, one for each frame
 * buffer): a view with more polygons than it was made for wrote over the
 * memory block that follows. Its size is in the heap's header word. */
uint32_t tj_packet_bytes(int b) {
    const uint32_t at = psx_mod_read_word(0x8006B2C0u + 4u * (uint32_t)b) & 0xFFFFFFu;
    if (at < 0x10000u || at >= 0x800000u) return 0;
    const uint32_t size = psx_mod_read_word(0x80000000u + at - 4u) & 0x7FFFFFFCu;
    return size >= 0x16670u && size <= 0x100000u ? size : 0x16670u;
}
/* room for one more polygon, with some left for what the game adds after
 * (characters, items, icons); without it the polygon is not drawn */
#define PACKET_RESERVE 0x2000u
static int prim_room(uint32_t prim) {
    const uint32_t at = prim & 0xFFFFFFu;
    for (int b = 0; b < 2; ++b) {
        const uint32_t buf = psx_mod_read_word(0x8006B2C0u + 4u * (uint32_t)b) & 0xFFFFFFu;
        if (at < buf || at - buf >= 0x100000u) continue;
        const uint32_t size = tj_packet_bytes(b);
        if (at < buf + size) return at + PACKET_RESERVE <= buf + size;
    }
    return 1;
}

typedef struct {
    float sx, sy, z;   /* screen position, view depth */
    int32_t sz;        /* the GTE's integer SZ (ordering) */
    float vx, vy;      /* view-space x, y (draw_model only: quad splitting) */
} Vtx;
/* the projection of the model being drawn, for points inside its quads */
static struct { int on; float ofx, ofy, h, xs; } s_proj;
static Vtx s_v[MAX_VERTS > 12000 ? MAX_VERTS : 12000];      /* (12000: HD_POINTS) */

static void native_state(void);
static void native_activate(void) {
    s_on = 1;
    native_state();
    psx_mod_set_native_pgxp_depth(1);   /* everything not rewritten here: shadows, held items, effects */
}

/* One polygon: cull it as the game does, queue it, link a packet into the
 * ordering table at the game's slot. Returns the new primitive pointer. */
/* With layered sorting on (0x800653E4) the callers offset the OT they pass by a
 * per-object amount (room byte +298, actor depth row): in OT words, and an OT
 * word is about 4 units of z, so the byte offset is the z bias that keeps the
 * original's object order in the depth test. */
#define LAYER_FLAG 0x800653E4u
#define LAYER_OT   0x8006B6C8u
static float s_zbias;
static uint16_t s_flags;   /* PSX_MOD_NATIVE_* for the polygons being emitted */
static void set_layer_bias(uint32_t ot) {
    const uint32_t base = psx_mod_read_word(LAYER_OT);
    s_zbias = (psx_mod_read_word(LAYER_FLAG) != 0 && ot >= base && ot < base + 0x1000u)
                  ? (float)(ot - base) : 0.0f;
}

/* bilinear point (s,t) of quad corners 0,1 (top) and 2,3 (bottom) */
static float bil(float a, float b, float c, float d, float s, float t) {
    return (1.0f - t) * ((1.0f - s) * a + s * b) + t * ((1.0f - s) * c + s * d);
}
static uint32_t bil_col(const uint32_t* col, float s, float t) {
    uint32_t out = 0;
    for (int sh = 0; sh < 24; sh += 8) {
        const float v = bil((float)((col[0] >> sh) & 0xFF), (float)((col[1] >> sh) & 0xFF),
                            (float)((col[2] >> sh) & 0xFF), (float)((col[3] >> sh) & 0xFF), s, t);
        out |= (uint32_t)(v + 0.5f) << sh;
    }
    return out;
}
static int off_view(const PSXModNativePoly* p) {
    int left = 1, right = 1;
    for (int k = 0; k < p->nverts; ++k) {
        if (p->v[k].x >= s_col_lo) left = 0;
        if (p->v[k].x <= s_col_hi) right = 0;
    }
    return left | right;
}

static uint32_t emit_split(uint32_t prim, uint32_t entry, const PSXModNativePoly* tmpl,
                           const int* vi, const uint16_t* uv, const uint32_t* col, int g) {
    const Vtx* c[4] = {&s_v[vi[0]], &s_v[vi[1]], &s_v[vi[2]], &s_v[vi[3]]};
    float cu[4], cv[4];
    for (int k = 0; k < 4; ++k) { cu[k] = (float)(uv[k] & 0xFF); cv[k] = (float)(uv[k] >> 8); }
    /* one packet, a native command word per piece (the DMA runs each word as
     * its own GP0 command): 3x3 is 40 bytes, an original FT4's size, so the
     * game's primitive buffer cannot overflow */
    uint32_t cnt = 0;
    for (int j = 0; j < g; ++j)
        for (int i = 0; i < g; ++i) {
            PSXModNativePoly p = *tmpl;
            for (int k = 0; k < 4; ++k) {
                const float s = (float)(i + (k & 1)) / (float)g, t = (float)(j + (k >> 1)) / (float)g;
                const float x = bil(c[0]->vx, c[1]->vx, c[2]->vx, c[3]->vx, s, t);
                const float y = bil(c[0]->vy, c[1]->vy, c[2]->vy, c[3]->vy, s, t);
                const float z = bil(c[0]->z, c[1]->z, c[2]->z, c[3]->z, s, t);
                const float kk = s_proj.h / z;
                const float u = bil(cu[0], cu[1], cu[2], cu[3], s, t);
                const float v = bil(cv[0], cv[1], cv[2], cv[3], s, t);
                PSXModNativeVertex* o = &p.v[k];
                o->x = s_proj.ofx + x * kk * s_proj.xs;
                o->y = s_proj.ofy + y * kk;
                o->z = z;
                o->u = (uint8_t)u;
                o->uf = (uint8_t)((u - (float)(int)u) * 256.0f);
                o->v = (uint8_t)v;
                o->vf = (uint8_t)((v - (float)(int)v) * 256.0f);
                o->color = col ? bil_col(col, s, t) : 0x808080u;
            }
            if (off_view(&p)) continue;
            const uint32_t word = psx_mod_native_poly(&p);
            if (word) psx_mod_write_word(prim + 4u + 4u * cnt++, word);
        }
    if (!cnt) return prim;
    psx_mod_write_word(prim, psx_mod_read_word(entry) | (cnt << 24));
    psx_mod_write_word(entry, prim);
    return prim + 4u + 4u * cnt;
}

/* texels the two triangles of a quad misplace (see emit) */
static float bend_err(const int* vi, const uint16_t* uv) {
    const int du = (uv[0] & 0xFF) + (uv[3] & 0xFF) - (uv[1] & 0xFF) - (uv[2] & 0xFF);
    const int dv = (uv[0] >> 8) + (uv[3] >> 8) - (uv[1] >> 8) - (uv[2] >> 8);
    float err = (float)(abs(du) > abs(dv) ? abs(du) : abs(dv));
    /* the same bend comes from a quad that is no parallelogram in 3D (the
     * models are integer: a panel 2% narrower at one end): the texels it
     * misplaces along the diagonal, about the shape error over the side
     * length times the texels across */
    {
        const Vtx *q0 = &s_v[vi[0]], *q1 = &s_v[vi[1]], *q2 = &s_v[vi[2]], *q3 = &s_v[vi[3]];
        const float ex = q0->vx + q3->vx - q1->vx - q2->vx, ey = q0->vy + q3->vy - q1->vy - q2->vy,
                    ez = q0->z + q3->z - q1->z - q2->z;
        const float ax = q1->vx - q0->vx, ay = q1->vy - q0->vy, az = q1->z - q0->z;
        const float bx = q2->vx - q0->vx, by = q2->vy - q0->vy, bz = q2->z - q0->z;
        const float la = ax * ax + ay * ay + az * az, lb = bx * bx + by * by + bz * bz;
        const float len = sqrtf(la < lb ? la : lb);
        int span = 0;
        for (int k = 1; k < 4; ++k) {
            const int su = abs((int)(uv[k] & 0xFF) - (int)(uv[0] & 0xFF));
            const int sv = abs((int)(uv[k] >> 8) - (int)(uv[0] >> 8));
            if (su > span) span = su;
            if (sv > span) span = sv;
        }
        if (len > 0.0f) {
            const float e3 = sqrtf(ex * ex + ey * ey + ez * ez) / len * (float)span;
            if (e3 > err) err = e3;
        }
    }
    return err;
}

static uint32_t shell_poly(uint32_t prim, uint32_t entry, const PSXModNativePoly* p, const int* vi, const uint16_t* uv, const uint32_t* col);
static uint32_t backdrop_poly(uint32_t prim, uint32_t entry, const PSXModNativePoly* p, const int* vi, const uint16_t* uv, const uint32_t* col);
/* the painted scenery out past a side wall (seen through its window): the
 * room's model x of each vertex, the side walls' x and the plane through the
 * camera and each wall's front end (see shell_begin) */
static int16_t s_mx[MAX_VERTS];
static int s_bd_on[2];
static float s_bd_x[2], s_bd_pl[2][4];
static int s_ncuts;   /* doorways of the room whose shell is being drawn */
/* the hammock (HAMMOCKT, every garden): its cloth's quads drawn as the two
 * triangles they are on the PS1, not as the grid (emit). Cut into a grid, one
 * piece's edge left a dark hairline up the cloth where it met the next; the
 * cloth is plain blue, it has no drawing that could swim */
static int s_nogrid;
static void shell_begin(struct CPUState* cpu, uint32_t model);

/* Faces laid on another face. The PS1 sorts whole polygons by mean depth, so
 * a big face with corners far back loses to whatever lies behind it (the
 * kitchen cooker's side: half of it goes under the oven's inside). Native
 * keeps that ordering only where it matters -- a face lying on a parallel
 * face a few units away (a door on a cupboard, a plate on a shelf), where
 * per-pixel depth would flicker -- and gives every other face true depth.
 * Worked out once per model. */
typedef struct { uint32_t model, sig; int base[4]; uint8_t* layered; uint16_t (*uv)[5]; } Layers;
static void mirror_fix(Layers* t, uint32_t model, uint32_t vs, int nv, const int* n, const uint32_t* sec_at, int total);
static void art_patch(Layers* t, int nv, const int* n, const uint32_t* sec_at, int total);
static Layers s_layers[256];
static const Layers* s_last_layers;   /* the entry layered_faces last returned */
static int s_layers_next;
static const uint8_t* layered_faces(uint32_t model, uint32_t vs, int nv, int* base) {
    int n[4], total = 0;
    uint32_t sec_at[4], sig = (uint32_t)nv * 2654435761u ^ psx_mod_read_word(vs + 8u) ^ psx_mod_read_word(vs + 16u) * 40503u;
    for (int sec = 0; sec < 4; ++sec) {
        sec_at[sec] = model + psx_mod_read_word(model + 12u + 4u * (uint32_t)sec);
        n[sec] = (int16_t)psx_mod_read_half(sec_at[sec] + 4u);
        if (n[sec] < 0 || n[sec] > 4096) return NULL;
        base[sec] = total;
        total += n[sec];
        sig = sig * 31u + (uint32_t)n[sec];
    }
    for (int i = 0; i < 256; ++i)
        if (s_layers[i].model == model && s_layers[i].sig == sig) { memcpy(base, s_layers[i].base, sizeof s_layers[i].base); s_last_layers = &s_layers[i]; return s_layers[i].layered; }
    Layers* t = &s_layers[s_layers_next];
    s_layers_next = (s_layers_next + 1) & 255;
    s_last_layers = t;
    free(t->layered);
    free(t->uv);
    t->layered = NULL;
    t->uv = NULL;
    t->model = model;
    t->sig = sig;
    memcpy(t->base, base, sizeof t->base);
    if (!total) return NULL;
    typedef struct { float n[3], d, lo[3], hi[3], q[4][3]; int nq; } Face;
    Face* f = (Face*)malloc(sizeof(Face) * (size_t)total);
    t->layered = (uint8_t*)calloc((size_t)total, 1);
    if (!f || !t->layered) { free(f); return t->layered; }
    static const int order[2][4] = {{0, 1, 2, 0}, {0, 1, 3, 2}};   /* a quad's corners go round 0 1 3 2 */
    for (int sec = 0; sec < 4; ++sec) {
        const int quad = sec & 1, nvx = quad ? 4 : 3;
        for (int k0 = 0; k0 < n[sec]; ++k0) {
            Face* o = &f[base[sec] + k0];
            const uint32_t e = sec_at[sec] + 8u + (quad ? 20u : 16u) * (uint32_t)k0;
            float q[4][3];
            for (int k = 0; k < nvx; ++k) {
                int vi = psx_mod_read_half(e + 2u * (uint32_t)order[quad][k]) >> 3;
                if (vi >= nv) vi = 0;
                for (int a = 0; a < 3; ++a) q[k][a] = (float)(int16_t)psx_mod_read_half(vs + 8u + 8u * (uint32_t)vi + 2u * (uint32_t)a);
            }
            float c[3] = {0, 0, 0};                     /* Newell's normal */
            for (int k = 0; k < nvx; ++k) {
                const float *a = q[k], *b = q[(k + 1) % nvx];
                c[0] += (a[1] - b[1]) * (a[2] + b[2]);
                c[1] += (a[2] - b[2]) * (a[0] + b[0]);
                c[2] += (a[0] - b[0]) * (a[1] + b[1]);
            }
            const float l = sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
            o->d = 0;
            o->nq = nvx;
            memcpy(o->q, q, sizeof q);
            for (int a = 0; a < 3; ++a) {
                o->n[a] = l > 0 ? c[a] / l : 0;
                o->lo[a] = o->hi[a] = q[0][a];
                for (int k = 1; k < nvx; ++k) {
                    if (q[k][a] < o->lo[a]) o->lo[a] = q[k][a];
                    if (q[k][a] > o->hi[a]) o->hi[a] = q[k][a];
                }
            }
            for (int k = 0; k < nvx; ++k) o->d += (o->n[0] * q[k][0] + o->n[1] * q[k][1] + o->n[2] * q[k][2]) / (float)nvx;
        }
    }
    for (int i = 0; i < total; ++i)
        for (int j = i + 1; j < total; ++j) {
            const Face *x = &f[i], *y = &f[j];
            if (x->n[0] * y->n[0] + x->n[1] * y->n[1] + x->n[2] * y->n[2] < 0.97f) continue;
            if (fabsf(x->d - y->d) > 5.0f) continue;
            int apart = 0;
            for (int a = 0; a < 3 && !apart; ++a) apart = x->lo[a] > y->hi[a] + 1.0f || y->lo[a] > x->hi[a] + 1.0f;
            /* one on the other, not side by side: the outlines, seen along
             * the normal, overlap by more than a unit (neighbours sharing an
             * edge of one flat surface only touch) */
            int ax = 0;
            for (int a = 1; a < 3; ++a) if (fabsf(x->n[a]) > fabsf(x->n[ax])) ax = a;
            const int u = ax == 0 ? 1 : 0, v = ax == 2 ? 1 : 2;
            for (int side = 0; side < 2 && !apart; ++side) {
                const Face* e = side ? y : x;
                for (int k = 0; k < e->nq && !apart; ++k) {
                    const float* a = e->q[k], *b = e->q[(k + 1) % e->nq];
                    const float nx = b[v] - a[v], ny = a[u] - b[u], l = sqrtf(nx * nx + ny * ny);
                    if (l <= 0) continue;
                    float xl = 1e30f, xh = -1e30f, yl = 1e30f, yh = -1e30f;
                    for (int m = 0; m < x->nq; ++m) { const float t2 = (x->q[m][u] * nx + x->q[m][v] * ny) / l; if (t2 < xl) xl = t2; if (t2 > xh) xh = t2; }
                    for (int m = 0; m < y->nq; ++m) { const float t2 = (y->q[m][u] * nx + y->q[m][v] * ny) / l; if (t2 < yl) yl = t2; if (t2 > yh) yh = t2; }
                    apart = xl >= yh - 1.0f || yl >= xh - 1.0f;
                }
            }
            if (!apart) t->layered[i] = t->layered[j] = 1;
        }
    free(f);
    mirror_fix(t, model, vs, nv, n, sec_at, total);
    art_patch(t, nv, n, sec_at, total);
    return t->layered;
}

/* The kitchen bin's lid: its two halves take two different corners of the
 * texture, turned a quarter from each other, and the drawing of the handle
 * does not meet in the middle (a step, on the PS1 too). The left half takes
 * the right half's texture, mirrored. Found by its shape. */
static void mirror_fix(Layers* t, uint32_t model, uint32_t vs, int nv, const int* n, const uint32_t* sec_at, int total) {
    if (nv != 27 || n[0] != 4 || n[1] != 16 || n[2] || n[3]) return;
    if ((int16_t)psx_mod_read_half(vs + 8u) != 0 || (int16_t)psx_mod_read_half(vs + 10u) != -205) return;
    int vx[27][3], mir[27];
    for (int i = 0; i < nv; ++i)
        for (int a = 0; a < 3; ++a) vx[i][a] = (int16_t)psx_mod_read_half(vs + 8u + 8u * (uint32_t)i + 2u * (uint32_t)a);
    for (int i = 0; i < nv; ++i) {                  /* the vertex across x = 0 */
        int best = -1, bd = 1 << 30;
        for (int j = 0; j < nv; ++j) {
            const int d = abs(vx[i][0] + vx[j][0]) + abs(vx[i][1] - vx[j][1]) + abs(vx[i][2] - vx[j][2]);
            if (d < bd) { bd = d; best = j; }
        }
        mir[i] = bd <= 3 ? best : -1;
    }
    t->uv = (uint16_t(*)[5])calloc((size_t)total, sizeof *t->uv);
    if (!t->uv) return;
    int fixed = 0;
    for (int sec = 0; sec < 2; ++sec) {
        const int nvx = sec ? 4 : 3;
        const uint32_t size = sec ? 20u : 16u;
        for (int f = 0; f < n[sec]; ++f) {
            const uint32_t e = sec_at[sec] + 8u + size * (uint32_t)f;
            int vi[4], left = 1;
            for (int k = 0; k < nvx; ++k) {
                vi[k] = psx_mod_read_half(e + 2u * (uint32_t)k) >> 3;
                if (vi[k] >= nv || vx[vi[k]][0] > 0 || vx[vi[k]][1] < -205 || vx[vi[k]][1] > -145 || mir[vi[k]] < 0) left = 0;
            }
            int all_mid = 1;
            for (int k = 0; k < nvx && left; ++k) all_mid &= vx[vi[k]][0] == 0;
            if (!left || all_mid) continue;
            for (int g = 0; g < n[sec]; ++g) {         /* the face made of the mirrored corners */
                const uint32_t e2 = sec_at[sec] + 8u + size * (uint32_t)g;
                int wi[4], found = 1;
                for (int k = 0; k < nvx; ++k) wi[k] = psx_mod_read_half(e2 + 2u * (uint32_t)k) >> 3;
                uint16_t uvs[4];
                const uint32_t w8 = psx_mod_read_word(e2 + 8u), w12 = psx_mod_read_word(e2 + 12u);
                const uint16_t src[4] = {(uint16_t)w8, (uint16_t)w12, sec ? psx_mod_read_half(e2 + 16u) : psx_mod_read_half(e2 + 6u),
                                         sec ? psx_mod_read_half(e2 + 18u) : 0};
                for (int k = 0; k < nvx && found; ++k) {
                    int m = -1;
                    for (int j = 0; j < nvx; ++j) if (wi[j] == mir[vi[k]]) m = j;
                    if (m < 0) found = 0; else uvs[k] = src[m];
                }
                if (!found || g == f) continue;
                uint16_t* o = t->uv[t->base[sec] + f];
                for (int k = 0; k < nvx; ++k) o[k] = uvs[k];
                o[4] = (uint16_t)(w8 >> 16);   /* the clut of the mirrored face (never 0 here) */
                ++fixed;
                break;
            }
        }
    }
    if (!fixed) { free(t->uv); t->uv = NULL; }
}

/* Faces whose texture was borrowed from a part with a drawing on it. A model
 * (its vertex and face counts) and a texture box; the faces wholly inside it
 * take another column range of the same page. */
typedef struct { int nv, n0, n1, ulo, uhi, vlo, vhi, to_ulo, to_uhi, to_vlo, to_vhi; } ArtPatch;
static const ArtPatch k_art[] = {
    /* the kitchen's green cupboard. Its front stops 3 texels short of the
     * drawing's right edge, cutting off the right door's hinges (the left
     * door shows its own): the whole width */
    {42, 11, 9, 204, 252, 3, 65, 204, 255, 3, 65},
    /* its sides took the middle of the left door, with the door's diagonal
     * shine, stretched over the whole height: a plain patch of the right
     * door instead, so the side reads as a side, not the door going round
     * the corner (later entries win) */
    {42, 11, 9, 206, 222, 12, 58, 244, 250, 25, 52},
};
/* Single corners whose texture point disagrees with the same corner in the
 * face next to it: model (counts), section, face, corner, the right point. */
typedef struct { int nv, n0, n1, sec, face, k, u, v; } UvPoint;
static const UvPoint k_uvpts[] = {
    /* the kitchen fridge's door: its pale rim is drawn at texels 3-4; the
     * lower front takes the right-hand corner at mid height at 3, the upper
     * at 4, so the rim steps a texel there */
    {39, 64, 1, 0, 13, 1, 3, 187},
};
/* Texture rows that the faces of one drawing disagree on by a texel: a model
 * (counts), the texture page (low 5 bits), a texture box the faces lie wholly
 * in, and a row moved to another. Each panel of a wall then shows the drawing
 * a texel higher or lower than the next, a step at every seam. */
typedef struct { int nv, n0, n1, page, ulo, uhi, vlo, vhi, from, to; } RowSnap;
static const RowSnap k_rows[] = {
    /* the study's bookcases: the books run from row 160 to 207, but some
     * panels start at 161 or end at 208, so the shelves jump at the seams */
    {342, 261, 47, 0x0D, 0, 40, 158, 210, 161, 160},
    {342, 261, 47, 0x0D, 0, 40, 158, 210, 208, 207},
    /* the garden fence: its foot takes row 255, which the game never
     * reaches (a texture's far edge is not drawn) and holds a pale blue
     * line: a sky-coloured hairline between fence and lawn */
    {207, 178, 31, 0x0D, 72, 105, 222, 255, 255, 254},
};
static void art_patch(Layers* t, int nv, const int* n, const uint32_t* sec_at, int total) {
    for (size_t a = 0; a < sizeof k_rows / sizeof k_rows[0]; ++a) {
        const RowSnap* rs = &k_rows[a];
        if (nv != rs->nv || n[0] != rs->n0 || n[1] != rs->n1) continue;
        for (int sec = 0; sec < 4; ++sec) {
            const int quad = sec & 1, nvx = quad ? 4 : 3;
            for (int f = 0; f < n[sec]; ++f) {
                const uint32_t e = sec_at[sec] + 8u + (quad ? 20u : 16u) * (uint32_t)f;
                const uint32_t w8 = psx_mod_read_word(e + 8u), w12 = psx_mod_read_word(e + 12u);
                if (!(w8 >> 16) || (int)((w12 >> 16) & 0x1Fu) != rs->page) continue;
                uint16_t uv[4] = {(uint16_t)w8, (uint16_t)w12, quad ? psx_mod_read_half(e + 16u) : psx_mod_read_half(e + 6u),
                                  quad ? psx_mod_read_half(e + 18u) : 0};
                if (t->uv && t->uv[t->base[sec] + f][4])
                    for (int k = 0; k < nvx; ++k) uv[k] = t->uv[t->base[sec] + f][k];
                int in = 1, hit = 0;
                for (int k = 0; k < nvx && in; ++k) {
                    const int u = uv[k] & 0xFF, v = uv[k] >> 8;
                    in = u >= rs->ulo && u <= rs->uhi && v >= rs->vlo && v <= rs->vhi;
                    hit |= v == rs->from;
                }
                if (!in || !hit) continue;
                if (!t->uv && !(t->uv = (uint16_t(*)[5])calloc((size_t)total, sizeof *t->uv))) return;
                uint16_t* o = t->uv[t->base[sec] + f];
                for (int k = 0; k < nvx; ++k)
                    o[k] = (uv[k] >> 8) == rs->from ? (uint16_t)(rs->to << 8 | (uv[k] & 0xFF)) : uv[k];
                o[4] = (uint16_t)(w8 >> 16);
            }
        }
    }
    for (size_t a = 0; a < sizeof k_uvpts / sizeof k_uvpts[0]; ++a) {
        const UvPoint* up = &k_uvpts[a];
        if (nv != up->nv || n[0] != up->n0 || n[1] != up->n1 || up->face >= n[up->sec]) continue;
        const int quad = up->sec & 1, nvx = quad ? 4 : 3;
        const uint32_t e = sec_at[up->sec] + 8u + (quad ? 20u : 16u) * (uint32_t)up->face;
        const uint32_t w8 = psx_mod_read_word(e + 8u), w12 = psx_mod_read_word(e + 12u);
        if (!(w8 >> 16)) continue;
        if (!t->uv && !(t->uv = (uint16_t(*)[5])calloc((size_t)total, sizeof *t->uv))) return;
        uint16_t* o = t->uv[t->base[up->sec] + up->face];
        if (!o[4]) {
            const uint16_t uv[4] = {(uint16_t)w8, (uint16_t)w12, quad ? psx_mod_read_half(e + 16u) : psx_mod_read_half(e + 6u),
                                    quad ? psx_mod_read_half(e + 18u) : 0};
            for (int k = 0; k < nvx; ++k) o[k] = uv[k];
            o[4] = (uint16_t)(w8 >> 16);
        }
        o[up->k] = (uint16_t)(up->v << 8 | up->u);
    }
    for (size_t a = 0; a < sizeof k_art / sizeof k_art[0]; ++a) {
        const ArtPatch* ap = &k_art[a];
        if (nv != ap->nv || n[0] != ap->n0 || n[1] != ap->n1) continue;
        for (int sec = 0; sec < 4; ++sec) {
            const int quad = sec & 1, nvx = quad ? 4 : 3;
            for (int f = 0; f < n[sec]; ++f) {
                const uint32_t e = sec_at[sec] + 8u + (quad ? 20u : 16u) * (uint32_t)f;
                const uint32_t w8 = psx_mod_read_word(e + 8u), w12 = psx_mod_read_word(e + 12u);
                uint16_t uv[4] = {(uint16_t)w8, (uint16_t)w12, quad ? psx_mod_read_half(e + 16u) : psx_mod_read_half(e + 6u),
                                  quad ? psx_mod_read_half(e + 18u) : 0};
                int in = 1;
                for (int k = 0; k < nvx && in; ++k) {
                    const int u = uv[k] & 0xFF, v = uv[k] >> 8;
                    in = u >= ap->ulo && u <= ap->uhi && v >= ap->vlo && v <= ap->vhi;
                }
                if (!in || !(w8 >> 16)) continue;
                if (!t->uv && !(t->uv = (uint16_t(*)[5])calloc((size_t)total, sizeof *t->uv))) return;
                uint16_t* o = t->uv[t->base[sec] + f];
                for (int k = 0; k < nvx; ++k) {
                    const int u = uv[k] & 0xFF;
                    const int v = uv[k] >> 8;
                    const int nu = ap->to_ulo + (u - ap->ulo) * (ap->to_uhi - ap->to_ulo) / (ap->uhi - ap->ulo);
                    const int nv2 = 2 * v < ap->vlo + ap->vhi ? ap->to_vlo : ap->to_vhi;   /* top or foot */
                    o[k] = (uint16_t)(nv2 << 8 | nu);
                }
                o[4] = (uint16_t)(w8 >> 16);
            }
        }
    }
}

/* Models moved for the look only (the game's own data is left alone): a
 * model (vertex and face counts, its first vertex) shifted along its own z. */
typedef struct { int nv, n0, n1, x0, y0, z0, dx, dz; } ModelShift;
static const ModelShift k_shift[] = {
    /* the kitchen cooker's oven door (an object of its own, it drops open):
     * its edge sat 19 units behind the cooker's front, the frame round it
     * showing the lilac inside; brought up so the edge meets the front and
     * the panel stands a little proud, as a door's does; and 5 right, its
     * middle was 5.5 left of the opening's (dx: worked out from the cooker,
     * see oven_dx) */
    {9, 10, 1, 93, 0, 0, 5, -18},
};
/* The game puts the oven door at x 343 in every level (0x8004ED38 and on,
 * a constant), but each level has its cooker unit (UNITS01 or UNITS06, the
 * oven opening the same in both, its middle 300 right of the unit's) at its
 * own x, 36 to 48: the door is brought to the opening's middle */
static int oven_dx(int fallback) {
    uint32_t in;
    for (int k = 0; (in = tj_room_slot(k)) != 0; ++k) {
        uint32_t o = psx_mod_read_word(in + 776u);
        for (int guard = 0; o >= 0x80000000u && guard < 512; ++guard, o = psx_mod_read_word(o + 180u)) {
            const uint32_t model = psx_mod_read_word(o + 176u);
            if (model < 0x80000000u) continue;
            const int nv = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 4u) + 4u);
            const int n0 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u);
            const int n1 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u);
            if ((nv == 225 && n0 == 136 && n1 == 33) || (nv == 195 && n0 == 121 && n1 == 29))
                return (int16_t)psx_mod_read_half(o) + 300 - 343;
        }
    }
    return fallback;
}
static int model_shift(uint32_t model, int nv, int* dx) {
    if (dx) *dx = 0;
    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    for (size_t a = 0; a < sizeof k_shift / sizeof k_shift[0]; ++a) {
        const ModelShift* m = &k_shift[a];
        if (nv != m->nv || (int16_t)psx_mod_read_half(vs + 8u) != m->x0 || (int16_t)psx_mod_read_half(vs + 10u) != m->y0 ||
            (int16_t)psx_mod_read_half(vs + 12u) != m->z0) continue;
        if ((int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u) != m->n0 ||
            (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u) != m->n1) continue;
        if (dx) *dx = a == 0 ? oven_dx(m->dx) : m->dx;
        return m->dz;
    }
    return 0;
}

/* A face coloured from a speck of texture (2 x 2 texels or so, meant as one
 * colour): smoothing spreads that speck's few texels across the whole face,
 * differently on each triangle, and a flat side shows diagonal bands. One
 * texel, the same for all its faces. */
static void solid_speck(uint16_t* uv, int n) {
    int ulo = 255, uhi = 0, vlo = 255, vhi = 0;
    for (int k = 0; k < n; ++k) {
        const int u = uv[k] & 0xFF, v = uv[k] >> 8;
        if (u < ulo) ulo = u; if (u > uhi) uhi = u;
        if (v < vlo) vlo = v; if (v > vhi) vhi = v;
    }
    if (uhi - ulo > 2 || vhi - vlo > 2) return;
    for (int k = 0; k < n; ++k) uv[k] = (uint16_t)(ulo | vlo << 8);
}

static uint32_t emit(uint32_t prim, uint32_t ot, int slot, const int* vi, int n,
                     uint32_t nverts, uint8_t code, uint16_t clut, uint16_t tpage,
                     const uint16_t* uv, const uint32_t* col) {
    for (int k = 0; k < n; ++k)
        if ((uint32_t)vi[k] >= nverts || s_v[vi[k]].z < NEAR_Z) return prim;
    const Vtx *a = &s_v[vi[0]], *b = &s_v[vi[1]], *c = &s_v[vi[2]];
    /* NCLIP on the first three vertices; the game keeps negative only. A
     * quad by its whole outline: a bent one seen nearly edge on (the
     * hammock's cloth) had the first triangle turned away on both of its
     * sides, front face and back face, and left a hole; at 320 wide a sliver
     * under a pixel, at today's sizes the fence showing through */
    float ncl = (b->sx - a->sx) * (c->sy - a->sy) - (c->sx - a->sx) * (b->sy - a->sy);
    if (n == 4) {
        static const int o[4] = {0, 1, 3, 2};
        ncl = 0.0f;
        for (int k = 0; k < 4; ++k) {
            const Vtx *p0 = &s_v[vi[o[k]]], *p1 = &s_v[vi[o[(k + 1) & 3]]];
            ncl += p0->sx * p1->sy - p1->sx * p0->sy;
        }
    }
    if (ncl >= 0.0f) return prim;
    if (!(s_ncuts | s_bd_on[0] | s_bd_on[1])) {     /* those are cut and moved: off_view, piece by piece */
        int left = 1, right = 1;
        for (int k = 0; k < n; ++k) {
            if (s_v[vi[k]].sx >= s_col_lo) left = 0;
            if (s_v[vi[k]].sx <= s_col_hi) right = 0;
        }
        if (left | right) return prim;
    }
    if (slot != 2 && (slot < 50 || slot > 767)) return prim;
    PSXModNativePoly p;
    memset(&p, 0, sizeof p);
    p.code = code;
    p.nverts = (uint8_t)n;
    p.clut = clut;
    p.tpage = tpage;
    p.zbias = s_zbias;
    p.flags = s_flags;

    /* the OT index the original would use: slot plus the object's offset (the
     * bias is in z units, 4 per OT word) */
    p.zorder = 4.0f * (float)slot + s_zbias;
    for (int k = 0; k < n; ++k) {
        p.v[k].x = s_v[vi[k]].sx;
        p.v[k].y = s_v[vi[k]].sy;
        p.v[k].z = s_v[vi[k]].z;
        p.v[k].u = (uint8_t)(uv[k] & 0xFF);
        p.v[k].v = (uint8_t)(uv[k] >> 8);
        p.v[k].color = col ? (col[k] & 0xFFFFFFu) : 0x808080u;
    }
    const uint32_t entry = ot + 4u * (uint32_t)slot;
    if (s_ncuts) {
        const uint32_t done = shell_poly(prim, entry, &p, vi, uv, col);
        if (done) return done;
    }
    if (s_bd_on[0] | s_bd_on[1]) {
        const uint32_t done = backdrop_poly(prim, entry, &p, vi, uv, col);
        if (done) return done;
    }
    if (!prim_room(prim)) return prim;
    if (n == 4 && (code & 0x04) && s_proj.on) {
        /* A textured quad whose UVs are no parallelogram bends its texture
         * along the diagonal when drawn as two triangles, and the bend moves
         * with the camera (wall panels "swimming"). Split it into a grid
         * with the 3D position, UVs and colours bilinear over the corners,
         * the mapping the quad describes; every piece keeps the quad's OT
         * entry and ordering depth. */
        const float err = bend_err(vi, uv);
        if (err >= 0.25f && !s_nogrid) return emit_split(prim, entry, &p, vi, uv, col, err >= 1.0f ? 3 : 2);
    }
    const uint32_t word = psx_mod_native_poly(&p);
    if (!word) return prim;
    psx_mod_write_word(prim, psx_mod_read_word(entry) | 0x01000000u);
    psx_mod_write_word(prim + 4u, word);
    psx_mod_write_word(entry, prim);
    return prim + 8u;
}

static int s_npieces, s_cappieces;   /* the free pieces (see below) */
/* the characters' layer offset (z units, 340 in the house): the free pieces
 * take the same, so a character in front of a new wall is drawn in front of
 * it and one behind it is hidden -- with no offset the wall won the depth
 * test against a character up to 340 units in front of it */
static float s_actor_bias = 340.0f;


/* The wooden board on a wall's cut front edge: most rooms have it in their
 * model (the laundry, the study, the kitchen: 71 wide, page 0x0E, clut 0x13D);
 * some never needed it at 4:3, their wall just ends where a wide picture now
 * sees it. A model (counts) and the side wall's plane x; the board's depth,
 * height and rail come from that wall's corners. */
typedef struct { int nv, n0, n1, x; } EndCap;
static const EndCap k_caps[] = {
    /* (not the sides with a bay window, the billiard room's and the dining
     * room's left: the bay stands out past the wall, a board would cross
     * its window, and the game's own piece under the sill is there) */
    {426, 298, 68, 1059},                           /* the billiard room (GAMERM03) */
    {282, 238, 40, 1059},                           /* and its other version (GAMERM02) */
    {207, 178, 31, -1273},                          /* the garden: the house (GARDEN06) */
    {141, 105, 29, -1273},                          /* (GARDEN04) */
    {171, 141, 24, 1060},                           /* the dining room (DINROOM) */
    {195, 226, 9, -1269}, {195, 226, 9, 1273},     /* a living room (LIVING07; LIVING01 has its own) */
    {120, 115, 11, -1272},                          /* the alley's left (ALLEY06; its right has one) */
};
/* Faces a model lacks, a side never meant to be seen: which model (counts), corners, picture. */
typedef struct { int nv, n0, n1; int16_t at[4][3]; uint16_t uv[4], clut, tpage; } OwnFace;
static const OwnFace k_own[] = {
#define SILL {{-1169, -100, -344}, {-1168, 0, -343}, {-1060, -99, -340}, {-1060, 0, -339}}, \
             {55 | 175 << 8, 55 | 205 << 8, 27 | 175 << 8, 27 | 205 << 8}, 0x13D, 0x2C0E
    {426, 298, 68, SILL}, {282, 238, 40, SILL},     /* the billiard rooms: under the bay window's sill, the dining room's */
    /* the laundry (LBASKET, every level): the pile of folded clothes by the basket has a
     * front, a left side and a top; its right side, with the left one's picture */
    {45, 38, 7, {{-60, -62, -30}, {-60, -1, -30}, {-77, -63, 42}, {-68, -1, 42}},
     {187 | 242 << 8, 187 | 254 << 8, 180 | 242 << 8, 180 | 254 << 8}, 0x117C, 0x240C},
};
static uint32_t end_caps(uint32_t prim, uint32_t ot, uint32_t model, uint32_t vs, int nv,
                         const int64_t* r, int64_t tx, int64_t ty, int64_t tz, float ofx, float ofy, float h, float xs) {
    if (nv + 6 > MAX_VERTS) return prim;
    const int n0 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u);
    const int n1 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u);
    for (size_t a = 0; a < sizeof k_caps / sizeof k_caps[0]; ++a) {
        const EndCap* c = &k_caps[a];
        if (nv != c->nv || n0 != c->n0 || n1 != c->n1) continue;
        int zf = 32767, top = 0, any = 0;
        for (int i = 0; i < nv; ++i) {
            const uint32_t e = vs + 8u + 8u * (uint32_t)i;
            if ((int16_t)psx_mod_read_half(e) != c->x) continue;
            const int y = (int16_t)psx_mod_read_half(e + 2u), z = (int16_t)psx_mod_read_half(e + 4u);
            if (z < zf) zf = z;
            if (y < top) top = y;
            any = 1;
        }
        if (!any || top > -50) continue;
        int rail = top * 45 / 100, best = 1 << 30;   /* the rail: the wall's corner nearest 45% up */
        for (int i = 0; i < nv; ++i) {
            const uint32_t e = vs + 8u + 8u * (uint32_t)i;
            if ((int16_t)psx_mod_read_half(e) != c->x) continue;
            const int y = (int16_t)psx_mod_read_half(e + 2u);
            if (y >= -10 || y <= top + 10) continue;
            const int dd = abs(y - top * 45 / 100);
            if (dd < best) { best = dd; rail = y; }
        }
        const int out = c->x < 0 ? -71 : 71, in = c->x < 0 ? 4 : -4;   /* a little into the wall: no seam */
        /* inner foot, inner rail, inner top, outer foot, outer rail, outer top */
        const int px[6] = {c->x + in, c->x + in, c->x + in, c->x + out, c->x + out, c->x + out};
        const int py[6] = {0, rail, top, 0, rail, top};
        for (int i = 0; i < 6; ++i) {
            const int64_t x = px[i], y = py[i], z = zf - 1;
            const int64_t m1 = tx * 4096 + r[0] * x + r[1] * y + r[2] * z;
            const int64_t m2 = ty * 4096 + r[3] * x + r[4] * y + r[5] * z;
            const int64_t m3 = tz * 4096 + r[6] * x + r[7] * y + r[8] * z;
            Vtx* v = &s_v[nv + i];
            const int64_t sz = m3 >> 12;
            v->sz = (int32_t)(sz < 0 ? 0 : sz > 0xFFFF ? 0xFFFF : sz);
            v->z = (float)m3 / 4096.0f;
            v->vx = (float)m1 / 4096.0f;
            v->vy = (float)m2 / 4096.0f;
            if (v->z >= NEAR_Z) {
                const float k = h / v->z;
                v->sx = ofx + (float)m1 / 4096.0f * k * xs;
                v->sy = ofy + (float)m2 / 4096.0f * k;
            }
        }
        /* as the other rooms' boards: u 27 inside to 55 outside; the lower
         * part v 186 (foot) to 220 (rail), the upper 227 (rail) to 185 (top) */
        const int b = nv;
        const int lo_l[4] = {b + 0, b + 1, b + 3, b + 4}, up_l[4] = {b + 1, b + 2, b + 4, b + 5};
        const int lo_r[4] = {b + 1, b + 0, b + 4, b + 3}, up_r[4] = {b + 2, b + 1, b + 5, b + 4};
        const uint16_t uvlo_l[4] = {27 | 186 << 8, 27 | 220 << 8, 55 | 186 << 8, 55 | 220 << 8};
        const uint16_t uvup_l[4] = {27 | 227 << 8, 27 | 185 << 8, 55 | 227 << 8, 55 | 185 << 8};
        const uint16_t uvlo_r[4] = {27 | 220 << 8, 27 | 186 << 8, 55 | 220 << 8, 55 | 186 << 8};
        const uint16_t uvup_r[4] = {27 | 185 << 8, 27 | 227 << 8, 55 | 185 << 8, 55 | 227 << 8};
        const int left = c->x < 0;
        for (int part = 0; part < 2; ++part) {
            const int* vi = part ? (left ? up_l : up_r) : (left ? lo_l : lo_r);
            const uint16_t* uv = part ? (left ? uvup_l : uvup_r) : (left ? uvlo_l : uvlo_r);
            int slot = 0;
            for (int k = 0; k < 4; ++k) slot += s_v[vi[k]].sz;
            prim = emit(prim, ot, slot >> 4, vi, 4, (uint32_t)(nv + 6), 0x2C, 0x13D, 0x240E, uv, NULL);
        }
    }
    /* the brown board under a bay window's sill at the front: the dining
     * room has it (DINROOM section 1 face 14), the billiard room, the same
     * bay with the same corners, lacks it: the dining room's face */
    for (size_t a = 0; a < sizeof k_own / sizeof k_own[0]; ++a) {
        if (nv != k_own[a].nv || n0 != k_own[a].n0 || n1 != k_own[a].n1) continue;
        int vi[4], slot = 0;
        for (int i = 0; i < 4; ++i) {
            const int64_t x = k_own[a].at[i][0], y = k_own[a].at[i][1], z = k_own[a].at[i][2];
            const int64_t m1 = tx * 4096 + r[0] * x + r[1] * y + r[2] * z;
            const int64_t m2 = ty * 4096 + r[3] * x + r[4] * y + r[5] * z;
            const int64_t m3 = tz * 4096 + r[6] * x + r[7] * y + r[8] * z;
            Vtx* v = &s_v[nv + i];
            const int64_t sz = m3 >> 12;
            v->sz = (int32_t)(sz < 0 ? 0 : sz > 0xFFFF ? 0xFFFF : sz);
            v->z = (float)m3 / 4096.0f;
            v->vx = (float)m1 / 4096.0f;
            v->vy = (float)m2 / 4096.0f;
            if (v->z >= NEAR_Z) {
                const float k = h / v->z;
                v->sx = ofx + (float)m1 / 4096.0f * k * xs;
                v->sy = ofy + (float)m2 / 4096.0f * k;
            }
            vi[i] = nv + i;
            slot += v->sz;
        }
        prim = emit(prim, ot, slot >> 4, vi, 4, (uint32_t)(nv + 4), 0x2C, k_own[a].clut, k_own[a].tpage, k_own[a].uv, NULL);
    }
    return prim;
}

/* ---- Models kept on the graphics card (Vulkan) ---------------------------
 * A room or a piece of furniture never changes: its faces, with the fixes made
 * here (layered_faces, art_patch, solid_speck), are given to the card once and
 * a draw is the camera and the doorways. A model with faces that let light
 * through (glass, water) stays polygons: what of it is drawn before them and
 * what after is seen, and that is the ordering table's to say. Found again by the model's own bytes: a level
 * loaded over another one's memory makes new ones. TJ_OLD_ROOMS=1: as before. */
#include "tomjerry_rooms.h"
typedef struct { uint32_t model, sig, id, used; int semi, loose; FineModel *fine, *part; float lo[3], hi[3]; } KeptRoom;
static KeptRoom s_keptroom[1024];
static int s_rooms_kept = -1;
static int s_new_log;                /* test (TJ_READY_LOG): says when a model is made */
static int preview_hidden(int nv, uint32_t model, int sec, int face);

static uint32_t bytes_sig(uint32_t at, uint32_t n, uint32_t sig) {
    const uint32_t a = at & g_psx_ram_mask;
    if ((at & 0x5F800000u) || a + n > g_psx_ram_mask) return 0;
    uint64_t h = sig;
    for (uint32_t i = 0; i + 8u <= n; i += 8u) {
        uint64_t w;
        memcpy(&w, g_psx_ram + a + i, 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 29;
    }
    return (uint32_t)(h ^ h >> 32);
}

/* back: as seen through a doorway (the order there is the model's own, here the
 * ordering table's: the last of a slot is drawn first); NULL: not to be had */
static const KeptRoom* kept_room(uint32_t model, uint32_t vs, int nv, int dx, int dz, int back) {
    if (s_rooms_kept < 0) s_rooms_kept = !getenv("TJ_OLD_ROOMS");
    const int keeps = psx_mod_native_room_supported();      /* (OpenGL: only what is in high detail) */
    if (!s_rooms_kept || (!keeps && !fine_ready()) || nv <= 0) return NULL;
    int lay_base[4], n[4], total = 0;
    uint32_t sig = 2166136261u + (fine_ready() ? 0x5A5A0000u : 0u) + (uint32_t)back + 2u * (uint32_t)(dx & 0xFFFF) + ((uint32_t)dz << 17);
    s_last_layers = NULL;
    const uint8_t* lay = layered_faces(model, vs, nv, lay_base);
    const uint32_t colors = model + 8u + psx_mod_read_word(model + 28u);
    sig = bytes_sig(vs + 8u, 8u * (uint32_t)nv, sig);
    for (int sec = 0; sec < 4; ++sec) {
        const uint32_t s = model + psx_mod_read_word(model + 12u + 4u * (uint32_t)sec);
        n[sec] = (int16_t)psx_mod_read_half(s + 4u);
        if (n[sec] < 0 || n[sec] > 4096) return NULL;
        total += n[sec];
        sig = bytes_sig(s, 8u + (sec & 1 ? 20u : 16u) * (uint32_t)n[sec], sig);
    }
    if (n[2] + n[3]) sig = bytes_sig(colors, 4u * (uint32_t)nv, sig);
    if (!sig || !total) return NULL;
    static uint32_t s_used;
    KeptRoom* k = NULL;
    for (uint32_t i = 0; i < 8u; ++i) {            /* the longest unused of its eight places goes */
        KeptRoom* q = &s_keptroom[((sig ^ model >> 4) + i) & 1023u];
        if (q->model == model && q->sig == sig && (!q->id || psx_mod_native_room_model_ok(q->id))) { q->used = ++s_used; return q->semi ? NULL : q; }
        if (!k || q->used < k->used) k = q;
    }

    PSXModRoomFace* faces = (PSXModRoomFace*)calloc((size_t)total, sizeof *faces);
    if (!faces) return NULL;
    const uint16_t (*uvfix)[5] = s_last_layers && lay ? (const uint16_t(*)[5])s_last_layers->uv : NULL;
    const int nogrid = !back && nv == 105 && n[0] == 70 && n[1] == 33;     /* the hammock */
    FineModel* const fine = fine_of(model, vs, nv, n);
    k->model = model; k->sig = sig; k->id = 0; k->used = ++s_used; k->semi = !keeps && !fine; k->loose = 0; k->fine = fine; k->part = fine ? fine_part(fine, fine_frame(model)) : NULL;
    if (k->semi) { free(faces); return NULL; }
    for (int a = 0; a < 3; ++a) { k->lo[a] = 1e9f; k->hi[a] = -1e9f; }
    int count = 0;
    for (int sec = 0; sec < 4; ++sec) {
        const int quad = sec & 1, shaded = sec >> 1, nvx = quad ? 4 : 3;
        const uint32_t s = model + psx_mod_read_word(model + 12u + 4u * (uint32_t)sec);
        for (int f = 0; f < n[sec]; ++f) {
            const uint32_t e = s + 8u + (quad ? 20u : 16u) * (uint32_t)f;
            const uint32_t w8 = psx_mod_read_word(e + 8u), w12 = psx_mod_read_word(e + 12u);
            const uint8_t code = !quad && !shaded ? (uint8_t)(w12 >> 24) : 0x2C;
            /* (nor one whose textures are in the second memory: the clut's bit 15) */
            const int stays = fine ? fine_keeps(fine, sec, f) : 1;
            if (!stays) continue;
            if ((code & 2) || !(code & 4) || (w8 >> 31)) { k->semi = 1; free(faces); return NULL; }
            if (back && preview_hidden(nv, model, sec, f)) continue;
            PSXModRoomFace o;
            memset(&o, 0, sizeof o);
            int vi[4], ok = 1;
            for (int c = 0; c < nvx; ++c) {
                vi[c] = psx_mod_read_half(e + 2u * (uint32_t)c) >> 3;
                if (vi[c] >= nv) { ok = 0; break; }
                const uint32_t v = vs + 8u + 8u * (uint32_t)vi[c];
                for (uint32_t a = 0; a < 3; ++a) o.at[c][a] = (int16_t)psx_mod_read_half(v + 2u * a);
                o.at[c][0] = (int16_t)(o.at[c][0] + dx);
                o.at[c][2] = (int16_t)(o.at[c][2] + dz);
                o.color[c] = shaded ? psx_mod_read_word(colors + 4u * (uint32_t)vi[c]) & 0xFFFFFFu : 0x808080u;
            }
            if (!ok) continue;
            o.uv[0] = (uint16_t)w8; o.uv[1] = (uint16_t)w12;
            o.uv[2] = psx_mod_read_half(e + (quad ? 16u : 6u));
            if (quad) o.uv[3] = psx_mod_read_half(e + 18u);
            o.clut = (uint16_t)(w8 >> 16);
            o.tpage = (uint16_t)(w12 >> 16);
            const int at = lay_base[sec] + f;
            if (uvfix && uvfix[at][4]) {
                for (int c = 0; c < nvx; ++c) o.uv[c] = uvfix[at][c];
                o.clut = uvfix[at][4];
            }
            solid_speck(o.uv, nvx);
            if (nogrid && o.clut == 0x0C7Du) o.clut = 0x0C3Eu;
            o.n = (uint8_t)nvx;
            o.raw = code & 1;
            o.exact = stays == 2 || (lay && !lay[at]);
            o.grid = 1;
            if (quad && !nogrid) {
                for (int c = 0; c < 4; ++c) {                /* bend_err reads the projected corners: the model's own do */
                    s_v[vi[c]].vx = o.at[c][0]; s_v[vi[c]].vy = o.at[c][1]; s_v[vi[c]].z = o.at[c][2];
                }
                const float err = bend_err(vi, o.uv);
                o.grid = err >= 1.0f ? 3 : err >= 0.25f ? 2 : 1;
            }
            for (int c = 0; c < nvx; ++c)
                for (int a = 0; a < 3; ++a) {
                    if (o.at[c][a] < k->lo[a]) k->lo[a] = o.at[c][a];
                    if (o.at[c][a] > k->hi[a]) k->hi[a] = o.at[c][a];
                }
            faces[count++] = o;
        }
    }
    for (int a = 0; a < 3 && fine; ++a) {
        const float by = (float)(a == 0 ? dx : a == 2 ? dz : 0);
        if (fine->lo[a] + by < k->lo[a]) k->lo[a] = fine->lo[a] + by;
        if (fine->hi[a] + by > k->hi[a]) k->hi[a] = fine->hi[a] + by;
    }
    if (!back)
        for (int i = 0, j = count - 1; i < j; ++i, --j) { const PSXModRoomFace t = faces[i]; faces[i] = faces[j]; faces[j] = t; }
    if (s_new_log) { printf("TJ ROOM NEW step %u back %d model %08X faces %d\n", psx_mod_read_word(0x8006B104u), back, model, count); fflush(stdout); }
    if (count && !keeps) k->loose = 1;      /* its faces that stay: as polygons */
    else if (count) k->id = psx_mod_native_room_model(faces, (uint32_t)count);
    free(faces);
    return !count || k->id ? k : NULL;
}

static void room_cuts(PSXModNativeRoom* o, int ncuts);
static void room_camera(PSXModNativeRoom* o, const int64_t* r, int64_t tx, int64_t ty, int64_t tz, float ofx, float ofy, float h, float xs) {
    memset(o, 0, offsetof(PSXModNativeRoom, cone));
    for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 3; ++b) o->rt[a][b] = (int32_t)r[3 * a + b];
        o->rt[a][3] = (int32_t)(a == 0 ? tx : a == 1 ? ty : tz);
    }
    o->ofx = ofx; o->ofy = ofy; o->h = h; o->xs = xs;
}
static uint32_t link_word(uint32_t prim, uint32_t entry, uint32_t word) {
    if (!word) return prim;
    psx_mod_write_word(prim, psx_mod_read_word(entry) | 0x01000000u);
    psx_mod_write_word(prim + 4u, word);
    psx_mod_write_word(entry, prim);
    return prim + 8u;
}

/* What someone holds is drawn with the matrix their hand was drawn with, whether or not the
 * body is drawn in this view: while it flashes (every other step) it is not, nor in the
 * reactions whose model has no hand, and the weapon alone hung in the air where the hand
 * had been, seen from where the camera had been. Without its hand it is not drawn. */
#define FN_VIEW     0x8003EC84u      /* (view): its drawing begins */
#define HELD        2u               /* +236 */
static uint32_t s_view_no = 1, s_hand_no[4];
/* tomjerry_top.h, further down */
static int s_topping;                /* the level from above is being drawn */
static float s_top_r[9], s_top_t[3];
static void top_picture(struct CPUState* cpu, uint32_t view);
static void top_thing(uint32_t o, uint32_t model, int kind, const int64_t* r, const int64_t* at);
static int view_begin_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    top_picture(cpu, cpu->gpr[4] & 0xFFFFu);
    ++s_view_no;
    return 0;
}
static void hand_drawn(uint32_t matrix) {
    for (int i = 0; i < tj_players() && i < 4; ++i)
        if (matrix - tj_actor(i) - 592u < 64u) s_hand_no[i] = s_view_no;
}
static int no_hand(uint32_t o) {
    static int log = -1;
    if (log < 0) log = getenv("TJ_HAND_LOG") != NULL;
    if (psx_mod_read_byte(o + 236u) != HELD) return 0;
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t a = tj_actor(i);
        if (psx_mod_read_word(a + 368u) != o) continue;
        const int none = s_hand_no[i] != s_view_no;
        if (log && none) { fprintf(stdout, "HAND: player %d, movement %u, flash %u %u, health %d: weapon %u without a hand\n", i + 1, psx_mod_read_byte(a + 247u),
            psx_mod_read_byte(a + 711u), psx_mod_read_byte(a + 712u), (int16_t)psx_mod_read_half(a + 684u), psx_mod_read_byte(o + 237u)); fflush(stdout); }
        return none && log != 2;
    }
    if (log) { fprintf(stdout, "HAND: weapon %u held by nobody\n", psx_mod_read_byte(o + 237u)); fflush(stdout); }
    return 0;
}

static int draw_model_filter(struct CPUState* cpu, uint32_t address) {
    if (s_on) view_columns();
    const int flat = (address & 0x1FFFFFFFu) == (FN_DRAW_FLAT & 0x1FFFFFFFu);
    if (!s_on || !psx_mod_native_supported()) return 0;
    const uint32_t model = cpu->gpr[4], ot = cpu->gpr[5], box = cpu->gpr[6], from = cpu->gpr[31] | 0x80000000u;
    /* (the object the model is of: its box is in it) */
    if ((from == 0x8003F854u || from == 0x8003F8D4u) &&
        tj_trap_unseen(box - 144u, (psx_mod_read_half(0x8006B108u) & 1) + 2 * g_tj_pass)) { cpu->gte_ctrl[29] = 1365u; return 1; }
    if (from == 0x8003F854u && no_hand(box - 144u)) { cpu->gte_ctrl[29] = 1365u; return 1; }
    set_layer_bias(ot);
    /* the flat variant fills the decal OT (rugs, traps on the floor), linked
     * right after the floor's and before shadows, furniture and characters:
     * like the floor it never covers anything, so no depth write */
    s_flags = flat ? PSX_MOD_NATIVE_NO_DEPTH : PSX_MOD_NATIVE_ORDERED;
    /* with the level's free pieces (walls drawn before the decals, depth
     * tested): a decal is depth tested as far behind everything, so a rug
     * under a new wall is hidden by it and still covers the floor */
    if (flat && s_npieces) { s_flags = 0; s_zbias = 30000.0f; }
    const uint32_t* c = cpu->gte_ctrl;
    const int64_t r[9] = {
        (int16_t)c[0], (int16_t)(c[0] >> 16), (int16_t)c[1],
        (int16_t)(c[1] >> 16), (int16_t)c[2], (int16_t)(c[2] >> 16),
        (int16_t)c[3], (int16_t)(c[3] >> 16), (int16_t)c[4]};
    const int64_t tx = (int32_t)c[5], ty = (int32_t)c[6], tz = (int32_t)c[7];
    const float ofx = (float)(int32_t)c[24] / 65536.0f, ofy = (float)(int32_t)c[25] / 65536.0f;
    const float h = (float)(c[26] & 0xFFFFu), xs = psx_mod_gte_x_scale();
    cpu->gte_ctrl[29] = 1365u;   /* ZSF3, as the original leaves it */
    if (from == 0x8003F854u && tj_watch_top()) {
        const int64_t at[3] = {tx, ty, tz};
        top_thing(box - 144u, model, (int8_t)psx_mod_read_byte(psx_mod_read_word(0x8006CA20u + 4u * (psx_mod_read_half(0x8006B108u) & 1u)) + 692u), r, at);
    }
    if (s_unshown) return 1;

    /* the game skips a model whose box is off screen; native only skips one
     * wholly behind the camera (the widescreen view sees past the 4:3 edges) */
    int ahead = 0;
    for (uint32_t k = 0; k < 4 && !ahead; ++k) {
        const int64_t x = (int16_t)psx_mod_read_half(box + 8u * k);
        const int64_t y = (int16_t)psx_mod_read_half(box + 8u * k + 2u);
        const int64_t z = (int16_t)psx_mod_read_half(box + 8u * k + 4u);
        ahead = (tz * 4096 + r[6] * x + r[7] * y + r[8] * z) > 0;
    }
    if (!ahead) return 1;

    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    int32_t nv = (int16_t)psx_mod_read_half(vs + 4u);
    if (nv < 0) nv = 0;
    if (nv > MAX_VERTS) nv = MAX_VERTS;
    int dx;
    const int dz = model_shift(model, nv, &dx);
    const KeptRoom* kept = NULL;
    if (flat) {                        /* (a rug in high detail) */
        if (fine_ready()) kept = kept_room(model, vs, nv, dx, dz, 0);
        if (kept && !kept->fine) kept = NULL;
    } else kept = kept_room(model, vs, nv, dx, dz, 0);
    const int loose = kept && kept->loose;
    for (int32_t i = 0; i < nv && (!kept || loose); ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        int64_t x = (int16_t)psx_mod_read_half(e), y = (int16_t)psx_mod_read_half(e + 2u),
                z = (int16_t)psx_mod_read_half(e + 4u);
        x += dx;
        z += dz;
        s_mx[i] = (int16_t)x;
        const int64_t m1 = tx * 4096 + r[0] * x + r[1] * y + r[2] * z;
        const int64_t m2 = ty * 4096 + r[3] * x + r[4] * y + r[5] * z;
        const int64_t m3 = tz * 4096 + r[6] * x + r[7] * y + r[8] * z;
        int64_t sz = m3 >> 12;
        s_v[i].sz = (int32_t)(sz < 0 ? 0 : sz > 0xFFFF ? 0xFFFF : sz);
        s_v[i].z = (float)m3 / 4096.0f;
        s_v[i].vx = (float)m1 / 4096.0f;
        s_v[i].vy = (float)m2 / 4096.0f;
        if (s_v[i].z >= NEAR_Z) {
            const float k = h / s_v[i].z;
            s_v[i].sx = ofx + (float)m1 / 4096.0f * k * xs;
            s_v[i].sy = ofy + (float)m2 / 4096.0f * k;
        }
    }

    s_proj.on = 1;
    s_proj.ofx = ofx; s_proj.ofy = ofy; s_proj.h = h; s_proj.xs = xs;
    if (!flat) shell_begin(cpu, model);
    uint32_t prim = psx_mod_read_word(PRIM_PTR);
    const uint32_t colors = model + 8u + psx_mod_read_word(model + 28u);
    if (kept && (kept->id || kept->fine)) {
        PSXModNativeRoom o;
        room_camera(&o, r, tx, ty, tz, ofx, ofy, h, xs);
        o.bias = flat ? 30000.0f : s_zbias;
        room_cuts(&o, s_ncuts);
        for (int side = 0; side < 2; ++side) {
            o.bd[2 * side] = (float)s_bd_on[side];
            o.bd[2 * side + 1] = s_bd_x[side];
            memcpy(o.bd_plane[side], s_bd_pl[side], sizeof o.bd_plane[side]);
        }
        if (prim_room(prim + 16u)) {
            /* drawn before everything of this table: the depth buffer does the
             * sorting, and between two of them the table's rule stays */
            const uint32_t base = psx_mod_read_word(LAYER_OT);
            const uint32_t entry = flat ? ot + 8u : (ot >= base && ot < base + 0x1000u ? base : ot) + 4u * 767u;
            if (kept->id) prim = link_word(prim, entry, psx_mod_native_room(kept->id, &o));
            if (kept->fine) prim = link_word(prim, entry, fine_word(kept->fine, &o, dx, dz));
            if (kept->part) prim = link_word(prim, entry, fine_word(kept->part, &o, dx, dz));
        }
    }
    int lay_base[4];
    s_last_layers = NULL;
    const uint8_t* lay = flat ? NULL : layered_faces(model, vs, nv, lay_base);
    const uint16_t (*uvfix)[5] = s_last_layers && lay ? (const uint16_t(*)[5])s_last_layers->uv : NULL;
    const uint32_t flags_was = s_flags;
    s_nogrid = nv == 105 && (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u) == 70 &&
               (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u) == 33;
    for (int sec = 0; sec < (kept && !kept->loose ? 0 : 4); ++sec) {
        const int quad = sec & 1, shaded = sec >> 1, nvx = quad ? 4 : 3;
        const uint32_t s = model + psx_mod_read_word(model + 12u + 4u * (uint32_t)sec);
        const int32_t n = (int16_t)psx_mod_read_half(s + 4u);
        const uint32_t size = quad ? 20u : 16u;
        for (int32_t f = 0; f < n; ++f) {
            const uint32_t e = s + 8u + size * (uint32_t)f;
            const int stays = loose ? fine_keeps(kept->fine, sec, f) : 1;
            if (!stays) continue;
            int vi[4];
            for (int k = 0; k < nvx; ++k) vi[k] = psx_mod_read_half(e + 2u * (uint32_t)k) >> 3;
            const uint32_t w8 = psx_mod_read_word(e + 8u), w12 = psx_mod_read_word(e + 12u);
            uint16_t uv[4] = {(uint16_t)w8, (uint16_t)w12, 0, 0};
            if (quad) {
                uv[2] = psx_mod_read_half(e + 16u);
                uv[3] = psx_mod_read_half(e + 18u);
            } else {
                uv[2] = psx_mod_read_half(e + 6u);
            }
            uint32_t w8c = w8;
            if (uvfix && uvfix[lay_base[sec] + f][4]) {
                for (int k = 0; k < nvx; ++k) uv[k] = uvfix[lay_base[sec] + f][k];
                w8c = (w8 & 0xFFFFu) | (uint32_t)uvfix[lay_base[sec] + f][4] << 16;
            }
            solid_speck(uv, nvx);
            int slot = 0;
            for (int k = 0; k < nvx; ++k)
                if ((uint32_t)vi[k] < (uint32_t)nv) slot += s_v[vi[k]].sz;
            slot = flat ? 2 : quad ? slot >> 4 : (int)(((int64_t)slot * 1365) >> 14);
            uint32_t col[4];
            if (shaded)
                for (int k = 0; k < nvx; ++k) col[k] = psx_mod_read_word(colors + 4u * (uint32_t)vi[k]);
            uint8_t code;
            if (!quad && !shaded) code = (uint8_t)(w12 >> 24);   /* the model's own (semi) */
            else code = quad ? (shaded ? 0x3C : 0x2C) : 0x34;
            if (flags_was == PSX_MOD_NATIVE_ORDERED && (stays == 2 || (lay && !lay[lay_base[sec] + f]))) s_flags = PSX_MOD_NATIVE_EXACT;
            /* the hammock's cloth underneath (palette 0xC7D, a shade darker)
             * is only ever seen as a sliver along the sagging edge, a dark
             * line coming and going as the camera moves: the top's blue */
            if (s_nogrid && (w8c >> 16) == 0x0C7Du) w8c = (w8c & 0xFFFFu) | 0x0C3Eu << 16;
            prim = emit(prim, ot, slot, vi, nvx, (uint32_t)nv, code, (uint16_t)(w8c >> 16),
                        (uint16_t)(w12 >> 16), uv, shaded ? col : NULL);
            s_flags = flags_was;
        }
    }
    s_nogrid = 0;
    s_bd_on[0] = s_bd_on[1] = 0;
    if (!flat) prim = end_caps(prim, ot, model, vs, nv, r, tx, ty, tz, ofx, ofy, h, xs);
    psx_mod_write_word(PRIM_PTR, prim);
    s_ncuts = 0;
    s_proj.on = 0;
    return 1;
}


/* ---- The floor: GAME.OVL 0x80043634 (view index) ------------------------
 * A grid of (w+1) x (d+1) vertices; the columns near the followed character
 * (the window the widescreen patch widens) are projected. Tiles are prebuilt
 * flat quads in a per-view double buffer (only their colour is used here) and
 * go to the floor OT (*0x8006B680) slot 2, rows from the back; then the front
 * edge sprites and their texture page; then, slot 1, the strips in front of
 * the front row's door cells. */
#define FN_FLOOR      0x80043634u
#define VIEWS         0x8006CA20u
#define CAMERA_PTR    0x800653F0u
#define FLOOR_OT      0x8006B680u
#define FRAME_BUF     0x8006B700u
#define FLOOR_WIN_LO  0x80043734u   /* addiu v0,a1,-7 (patched for widescreen) */
#define FLOOR_WIN_HI  0x8004375Cu   /* addiu v0,a1,7 */
#define MAX_GRID      2048

static uint32_t link_poly(uint32_t prim, uint32_t entry, const PSXModNativePoly* p) {
    if (!prim_room(prim)) return prim;
    if (off_view(p)) return prim;
    const uint32_t word = psx_mod_native_poly(p);
    if (!word) return prim;
    psx_mod_write_word(prim, psx_mod_read_word(entry) | 0x01000000u);
    psx_mod_write_word(prim + 4u, word);
    psx_mod_write_word(entry, prim);
    return prim + 8u;
}

static void set_vtx(PSXModNativeVertex* o, const Vtx* v, uint32_t color) {
    o->x = v->sx; o->y = v->sy; o->z = v->z; o->color = color;
}

static Vtx project(const int64_t* r, int64_t tx, int64_t ty, int64_t tz, float ofx, float ofy,
                   float h, float xs, int64_t x, int64_t y, int64_t z) {
    Vtx v;
    v.z = (float)(tz * 4096 + r[6] * x + r[7] * y + r[8] * z) / 4096.0f;
    v.sz = 0;
    v.sx = v.sy = 0.0f;
    if (v.z >= NEAR_Z) {
        const float k = h / v.z;
        v.sx = ofx + (float)(tx * 4096 + r[0] * x + r[1] * y + r[2] * z) / 4096.0f * k * xs;
        v.sy = ofy + (float)(ty * 4096 + r[3] * x + r[4] * y + r[5] * z) / 4096.0f * k;
    }
    return v;
}

/* 0x8004FA9C: the loaded room with this id (3 slots of 832 bytes) */
static uint32_t room_of(struct CPUState* cpu, uint32_t id) {
    (void)cpu;
    uint32_t slot;
    for (int k = 0; (slot = tj_room_slot(k)) != 0; ++k) {
        if (psx_mod_read_byte(slot + 0x33Eu) == 0 && (int8_t)psx_mod_read_byte(slot + 0x33Fu) == (int8_t)(id & 0xFFu))
            return slot;
    }
    return 0;
}

static Vtx s_grid[MAX_GRID];

/* ---- free pieces (tj_data/RESOURCE/LEVELS/LEVELn/PIECES.txt) -------------
 * Walls (straight or curved, thick or thin), floors, ramps and stairs the
 * level editor (tools/editor) builds beyond the game's own room models. The
 * editor bakes them, already cut along the walls, into textured triangles:
 *   tri ROOM TPAGE CLUT  X Y Z U V  X Y Z U V  X Y Z U V
 * in the room's coordinates (the floor grid's and the objects': x right, y
 * down, z deep), ROOM the room's kind ("room KIND" in LEVELn.txt), U V in
 * texels of the texture page. The other lines are the editor's. They are
 * drawn here, by the renderer, not by the game: no PS1 memory, no limit on
 * their number. The walls block the floor cells under them in the level's
 * grid (the CPU's path) and, since Tom and Jerry walk freely and stop only
 * at objects' boxes, their feet are also written as segments:
 *   seg ROOM HALF X0 Z0 X1 Z1
 * that pieces_collide() keeps both characters out of. The sides of a
 *   water ROOM (four corners, as a floor)
 * keep them out too, at any height (a bridge over it needs no rail), but
 * one sees and throws over it. */
typedef struct {
    int room;
    float v[3][5];
    uint16_t tpage, clut;
} Piece;
static Piece* s_pieces;
#define WATER_SIDE (-2)
/* surf: -1 for a wall, WATER_SIDE for the side of a water; else the raised surface (see "slopes") this is an
 * edge of, its height at both ends, and whether it is closed underneath */
typedef struct { int room, wall; float half, x0, z0, x1, z1; int surf, solid; float top0, top1; } WallSeg;
/* a wall: its segments first..last (a polyline), its depth range */
typedef struct { int room, first, last; float half, minz, maxz; int surf; } Wall;
static WallSeg* s_segs;
static Wall* s_walls;
static int s_nsegs, s_capsegs, s_nwalls, s_capwalls;
static struct { int on, room; float x, z; } s_was[4];

#define PLAN_MAX 512
typedef struct { float x, z; } Pt;
/* the CPU's way round (see cpu_steer) */
static struct { int n, room, age, fixed, on; float gx, gz, ax, az; Pt p[PLAN_MAX]; } s_plan;

static void seg_add(const double* n, int surf, int solid, float top0, float top1) {
    if (s_nsegs == s_capsegs) {
        const int cap = s_capsegs ? 2 * s_capsegs : 256;
        WallSeg* ns = (WallSeg*)realloc(s_segs, sizeof(WallSeg) * (size_t)cap);
        if (!ns) return;
        s_segs = ns;
        s_capsegs = cap;
    }
    WallSeg* g = &s_segs[s_nsegs];
    g->room = (int)n[0];
    g->half = (float)n[1];
    g->x0 = (float)n[2];
    g->z0 = (float)n[3];
    g->x1 = (float)n[4];
    g->z1 = (float)n[5];
    g->surf = surf;
    g->solid = solid;
    g->top0 = top0;
    g->top1 = top1;
    /* the editor writes a wall's segments in a row: one goes on where the
     * previous one ended */
    const WallSeg* pv = s_nsegs ? &s_segs[s_nsegs - 1] : NULL;
    if (!pv || pv->surf != surf || pv->room != g->room || pv->half != g->half || fabsf(pv->x1 - g->x0) > 0.05f || fabsf(pv->z1 - g->z0) > 0.05f) {
        if (s_nwalls == s_capwalls) {
            const int cap = s_capwalls ? 2 * s_capwalls : 32;
            Wall* nw = (Wall*)realloc(s_walls, sizeof(Wall) * (size_t)cap);
            if (!nw) return;
            s_walls = nw;
            s_capwalls = cap;
        }
        Wall* w = &s_walls[s_nwalls++];
        w->room = g->room;
        w->half = g->half;
        w->first = s_nsegs;
        w->surf = surf;
        w->minz = w->maxz = g->z0;
    }
    Wall* w = &s_walls[s_nwalls - 1];
    g->wall = s_nwalls - 1;
    w->last = s_nsegs;
    w->minz = fminf(w->minz, fminf(g->z0, g->z1));
    w->maxz = fmaxf(w->maxz, fmaxf(g->z0, g->z1));
    ++s_nsegs;
}

/* ---- slopes: the height of floors, ramps and stairs ----------------------
 * The game's rooms are flat: every position, speed and hit of its own is on
 * the plane y = 0 (y only for what flies or lies on furniture), and it
 * stays so. What stands on a raised surface is lifted when it is drawn
 * (slope_pos_filter / slope_trans_filter: one place in the game builds
 * every object's matrix), with all it holds, its shadow laid on the slope.
 * The editor's lines (four corners, 0-1 the top edge, 2-3 the bottom one, y
 * down) give the surfaces:
 *   floor|ramp|stairs|block ROOM X0 Y0 Z0 X1 Y1 Z1 X2 Y2 Z2 X3 Y3 Z3 ...
 * An edge more than STEP_UP above what is beside it is an obstacle, like a
 * wall, for whoever is lower (the CPU goes round it, to where the slope
 * begins); from above one walks off it and falls. A floor high enough to
 * walk under (a bridge) does not stop who is under it; ramps, stairs and
 * blocks are solid. Heights are up. */
#define STEP_UP 45.0f
enum { SURF_FLOOR, SURF_RAMP, SURF_STAIRS, SURF_BLOCK };
typedef struct {
    int kind, room;
    float c[4][3];               /* x, height, z */
    int steps, along_s, up;      /* stairs, as the editor bakes them */
    float base, rise;
} Surf;
static Surf* s_surfs;
static int s_nsurfs, s_capsurfs;

/* height of surface sf at (x, z), with its slope along x and z */
static int surf_at(const Surf* sf, float x, float z, float* h, float* gx, float* gz) {
    for (int k = 0; k < 2; ++k) {
        const float* o = sf->c[k ? 1 : 2];      /* corner, then the two beside it */
        const float* a = sf->c[k ? 0 : 3];
        const float* b = sf->c[k ? 3 : 0];
        const float ax = a[0] - o[0], az = a[2] - o[2], bx = b[0] - o[0], bz = b[2] - o[2];
        const float det = ax * bz - az * bx;
        if (fabsf(det) < 1e-3f) continue;
        const float dx = x - o[0], dz = z - o[2];
        const float p = (dx * bz - dz * bx) / det, q = (ax * dz - az * dx) / det;
        if (p < -1e-4f || q < -1e-4f || p + q > 1.0001f) continue;
        const float ha = a[1] - o[1], hb = b[1] - o[1];
        if (sf->kind == SURF_STAIRS) {
            const float s = k ? 1.0f - p : p, t = k ? q : 1.0f - q;
            float f = sf->along_s ? s : t;
            if (!sf->up) f = 1.0f - f;
            f *= (float)sf->steps;
            int n = (int)f;
            n = n < 0 ? 0 : n >= sf->steps ? sf->steps - 1 : n;
            /* on the tread; the foot goes up to the next one along its end */
            float r = (f - (float)n - 0.6f) / 0.4f;
            r = n == sf->steps - 1 || r < 0 ? 0 : r > 1 ? 1 : r;
            *h = sf->base + sf->rise * ((float)n + 1.0f + r) / (float)sf->steps;
            *gx = *gz = 0;
        } else {
            *h = o[1] + p * ha + q * hb;
            *gx = (bz * ha - az * hb) / det;
            *gz = (ax * hb - bx * ha) / det;
        }
        return 1;
    }
    return 0;
}

/* the highest surface at (x, z) one can stand on with the feet at `feet`
 * (the floor, -1 and 0, when there is none); not = a surface to leave out */
static int ground(int room, float x, float z, float feet, int not, float* h, float* gx, float* gz) {
    int best = -1;
    *h = *gx = *gz = 0;
    for (int i = 0; i < s_nsurfs; ++i) {
        float hh, g, k;
        if (s_surfs[i].room != room || i == not || !surf_at(&s_surfs[i], x, z, &hh, &g, &k)) continue;
        if (hh > feet + STEP_UP || hh < *h) continue;
        best = i;
        *h = hh; *gx = g; *gz = k;
    }
    return best;
}

static void surf_add(int kind, const double* n) {
    if (s_nsurfs == s_capsurfs) {
        const int cap = s_capsurfs ? 2 * s_capsurfs : 32;
        Surf* ns = (Surf*)realloc(s_surfs, sizeof(Surf) * (size_t)cap);
        if (!ns) return;
        s_surfs = ns;
        s_capsurfs = cap;
    }
    Surf* sf = &s_surfs[s_nsurfs++];
    memset(sf, 0, sizeof *sf);
    sf->kind = kind;
    sf->room = (int)n[0];
    float lo = 1e30f, hi = -1e30f;
    for (int k = 0; k < 4; ++k) {
        sf->c[k][0] = (float)n[1 + 3 * k];
        sf->c[k][1] = -(float)n[2 + 3 * k];
        sf->c[k][2] = (float)n[3 + 3 * k];
        lo = fminf(lo, sf->c[k][1]);
        hi = fmaxf(hi, sf->c[k][1]);
    }
    sf->base = lo;
    sf->rise = hi - lo;
    const float ds = sf->c[1][1] + sf->c[3][1] - sf->c[0][1] - sf->c[2][1];
    const float dt = sf->c[2][1] + sf->c[3][1] - sf->c[0][1] - sf->c[1][1];
    sf->along_s = fabsf(ds) >= fabsf(dt);
    sf->up = sf->along_s ? ds > 0 : dt > 0;
    sf->steps = (int)roundf(sf->rise / 40.0f);
    if (sf->steps < 2) sf->steps = 2;
}

/* the edges of surface i that stop who is lower, as wall segments */
static void surf_edges(int i) {
    const Surf* sf = &s_surfs[i];
    static const int ring[5] = {0, 1, 3, 2, 0};
    enum { MAX_CUT = 256 };
    static struct { float x0, z0, x1, z1, top0, top1; int edge, high; } cut[4 * MAX_CUT];
    const float mx = (sf->c[0][0] + sf->c[1][0] + sf->c[2][0] + sf->c[3][0]) / 4.0f;
    const float mz = (sf->c[0][2] + sf->c[1][2] + sf->c[2][2] + sf->c[3][2]) / 4.0f;
    int n = 0, open = -1;
    for (int e = 0; e < 4; ++e) {
        const float* a = sf->c[ring[e]];
        const float* b = sf->c[ring[e + 1]];
        const float dx = b[0] - a[0], dz = b[2] - a[2], len = sqrtf(dx * dx + dz * dz);
        if (len < 0.5f) continue;
        float nx = -dz / len, nz = dx / len;        /* outwards */
        if (nx * (a[0] - mx) + nz * (a[2] - mz) < 0) { nx = -nx; nz = -nz; }
        int m = (int)ceilf(len / 12.0f);
        if (m > MAX_CUT) m = MAX_CUT;
        for (int k = 0; k < m; ++k) {
            const float f0 = (float)k / (float)m, f1 = (float)(k + 1) / (float)m, f = 0.5f * (f0 + f1);
            const float x = a[0] + dx * f, z = a[2] + dz * f;
            float in, out, g0, g1;
            if (!surf_at(sf, x - nx, z - nz, &in, &g0, &g1)) in = a[1] + (b[1] - a[1]) * f;
            ground(sf->room, x + 4.0f * nx, z + 4.0f * nz, in, i, &out, &g0, &g1);
            cut[n].x0 = a[0] + dx * f0; cut[n].z0 = a[2] + dz * f0;
            cut[n].x1 = a[0] + dx * f1; cut[n].z1 = a[2] + dz * f1;
            cut[n].top0 = cut[n].top1 = in;
            cut[n].edge = e;
            cut[n].high = in - out > STEP_UP;
            if (!cut[n].high) open = n;
            ++n;
        }
    }
    /* runs of high cuts, from an open one on (round the corners in a row),
     * a segment for every side they follow */
    for (int k = 1; k <= n; ++k) {
        const int j = (open + k + n) % n;
        if (!cut[j].high) continue;
        int last = j;
        while (k < n) {
            const int q = (open + k + 1 + n) % n;
            if (!cut[q].high || cut[q].edge != cut[j].edge || q < last) break;
            last = q;
            ++k;
        }
        const double s[6] = {sf->room, 0, cut[j].x0, cut[j].z0, cut[last].x1, cut[last].z1};
        seg_add(s, i, sf->kind != SURF_FLOOR, cut[j].top0, cut[last].top1);
    }
}

/* who the segments are asked for: the height of its feet and its own, the
 * surface it stands on (an edge of it is no obstacle: one walks off it) */
static float s_feet = 1e9f, s_tall;
static int s_on_surf = -1;
static int seg_stops(const WallSeg* g, float x, float z) {
    if (g->surf < 0) return 1;
    if (g->surf == s_on_surf || s_feet > 1e8f) return 0;
    const float dx = g->x1 - g->x0, dz = g->z1 - g->z0, ll = dx * dx + dz * dz;
    float t = ll > 0 ? ((x - g->x0) * dx + (z - g->z0) * dz) / ll : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float top = g->top0 + (g->top1 - g->top0) * t;
    if (s_feet >= top - STEP_UP) return 0;
    return g->solid || s_feet + s_tall > top;
}

/* heights above the rooms' plane: Jerry and Tom, and whatever else moves */
/* h: the height it is drawn at, which follows a step gradually; g: the height
 * of the ground it stands on (its own in the air) */
typedef struct { uint32_t obj, frame; int room, surf; float h, g, vy, x, z; } Lift;
static Lift s_lift[4], s_olift[64];
static uint32_t s_frame;
static int s_view;

/* Where the way from the last place to (x, z) leads: the ground is followed
 * in short steps, so that a dash over half a flight in one frame climbs it as
 * a walk does. */
static int ground_along(const Lift* l, int room, float x, float z, float* h) {
    const float dx = x - l->x, dz = z - l->z;
    const int n = 1 + (int)(hypotf(dx, dz) / 8.0f);
    float feet = l->vy == 0 ? fmaxf(l->h, l->g) : l->h, gx, gz;
    int surf = -1;
    for (int k = 1; k <= n; ++k) {
        const float f = (float)k / (float)n, qx = l->x + dx * f, qz = l->z + dz * f;
        surf = ground(room, qx, qz, feet, -1, h, &gx, &gz);
        if (l->vy == 0 && feet - *h <= 30.0f) feet = *h;
    }
    /* never inside something solid (thrown in by a blow): up on it */
    for (int i = 0; i < s_nsurfs; ++i) {
        float hh;
        if (s_surfs[i].room != room || s_surfs[i].kind == SURF_FLOOR || !surf_at(&s_surfs[i], x, z, &hh, &gx, &gz)) continue;
        if (hh > *h) { *h = hh; surf = i; }
    }
    return surf;
}
static void lift_step(Lift* l, int room, float x, float z, int fresh, float feet) {
    float h, gx, gz;
    if (fresh || l->room != room || fabsf(x - l->x) + fabsf(z - l->z) > 200.0f) {
        l->surf = ground(room, x, z, feet, -1, &l->h, &gx, &gz);
        l->g = l->h;
        l->vy = 0;
    } else {
        l->surf = ground_along(l, room, x, z, &h);
        if (h >= l->h) {
            l->h += fminf(h - l->h, fmaxf(14.0f, 0.5f * (h - l->h)));
            l->vy = 0;
        } else if (l->vy == 0 && l->h - h <= 30.0f) {
            l->h = h;                            /* down a slope */
        } else {
            l->vy += 5.0f;                       /* off an edge */
            l->h -= l->vy;
            if (l->h <= h) { l->h = h; l->vy = 0; }
        }
        if (l->h - h > STEP_UP) l->surf = -1;    /* still in the air */
        l->g = l->vy == 0 ? h : l->h;
    }
    l->room = room;
    l->x = x;
    l->z = z;
    l->frame = s_frame;
}

static void seg_for(int slot, uint32_t actor) {
    s_feet = fmaxf(s_lift[slot].h, s_lift[slot].g);
    s_on_surf = s_lift[slot].surf;
    s_tall = psx_mod_read_byte(actor + 693u) == 1 ? 170.0f : 80.0f;
}
static void seg_for_none(void) { s_feet = 1e9f; s_on_surf = -1; }

/* floor colours of one's own: "tiles ROOM RRGGBB RRGGBB [COL0 ROW0 COL1 ROW1]"
 * (checker of two colours, in the whole room or a carpet of cells) */
typedef struct { int room, c0, r0, c1, r1; uint32_t rgb[2]; } Tiles;
static Tiles s_tiles[1024];
static int s_ntiles;

static uint32_t tile_word(int room, int col, int row, uint32_t word) {
    for (int i = s_ntiles - 1; i >= 0; --i) {
        const Tiles* t = &s_tiles[i];
        if (t->room == room && col >= t->c0 && col <= t->c1 && row >= t->r0 && row <= t->r1)
            return (word & 0xFF000000u) | t->rgb[(col + row) & 1];
    }
    return word;
}

static int s_portal_rooms;
void tj_pieces_load(const char* folder, const char* level) {
    s_portal_rooms = 0;
    s_ntiles = 0;
    s_npieces = 0;
    s_nsegs = 0;
    s_nwalls = 0;
    s_nsurfs = 0;
    memset(s_lift, 0, sizeof s_lift);
    memset(s_olift, 0, sizeof s_olift);
    memset(s_was, 0, sizeof s_was);
    s_plan.on = s_plan.n = 0;
    char path[1200], line[1024];
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/PIECES.txt", folder, level);
    FILE* f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char* q = line;
        while (*q == ' ' || *q == '\t') ++q;
        if (!strncmp(q, "tiles ", 6)) {
            Tiles t = {0, -9, -9, 9999, 9999, {0, 0}};
            unsigned a, b;
            const int n = sscanf(q + 6, "%d %x %x %d %d %d %d", &t.room, &a, &b, &t.c0, &t.r0, &t.c1, &t.r1);
            if ((n == 3 || n == 7) && s_ntiles < (int)(sizeof s_tiles / sizeof s_tiles[0])) {
                t.rgb[0] = (a >> 16 & 0xFFu) | (a & 0xFF00u) | (a & 0xFFu) << 16;   /* the GPU's order: BBGGRR */
                t.rgb[1] = (b >> 16 & 0xFFu) | (b & 0xFF00u) | (b & 0xFFu) << 16;
                s_tiles[s_ntiles++] = t;
            }
            continue;
        }
        if (!strncmp(q, "seg ", 4)) {
            double n[6];
            int k = 0;
            for (q += 4; k < 6; ++k) {
                char* e;
                n[k] = strtod(q, &e);
                if (e == q) break;
                q = e;
            }
            if (k == 6) seg_add(n, -1, 1, 0, 0);
            continue;
        }
        if (!strncmp(q, "water ", 6)) {
            double n[13];
            int k = 0;
            for (q += 6; k < 13; ++k) {
                char* e;
                n[k] = strtod(q, &e);
                if (e == q) break;
                q = e;
            }
            static const int ring[5] = {0, 1, 3, 2, 0};
            for (int e = 0; k == 13 && e < 4; ++e) {
                const double* a = n + 1 + 3 * ring[e]; const double* b = n + 1 + 3 * ring[e + 1];
                const double side[6] = {n[0], 0, a[0], a[2], b[0], b[2]};
                seg_add(side, WATER_SIDE, 1, 0, 0);
            }
            continue;
        }
        {
            static const char* const kw[4] = {"floor ", "ramp ", "stairs ", "block "};
            int kind = 0;
            while (kind < 4 && strncmp(q, kw[kind], strlen(kw[kind]))) ++kind;
            if (kind < 4) {
                double n[13];
                int k = 0;
                for (q += strlen(kw[kind]); k < 13; ++k) {
                    char* e;
                    n[k] = strtod(q, &e);
                    if (e == q) break;
                    q = e;
                }
                if (k == 13) surf_add(kind, n);
                continue;
            }
        }
        if (strncmp(q, "tri ", 4)) continue;
        q += 4;
        double n[18];
        int k = 0;
        for (; k < 18; ++k) {
            char* e;
            n[k] = (k == 1 || k == 2) ? (double)strtol(q, &e, 0) : strtod(q, &e);
            if (e == q) break;
            q = e;
        }
        if (k < 18) continue;
        if (s_npieces == s_cappieces) {
            const int cap = s_cappieces ? 2 * s_cappieces : 1024;
            Piece* np = (Piece*)realloc(s_pieces, sizeof(Piece) * (size_t)cap);
            if (!np) break;
            s_pieces = np;
            s_cappieces = cap;
        }
        Piece* pc = &s_pieces[s_npieces++];
        pc->room = (int)n[0];
        pc->tpage = (uint16_t)n[1];
        pc->clut = (uint16_t)n[2];
        for (int v = 0; v < 3; ++v)
            for (int a = 0; a < 5; ++a) pc->v[v][a] = (float)n[3 + 5 * v + a];
    }
    fclose(f);
    const int nseg = s_nsegs;
    for (int i = 0; i < s_nsurfs; ++i) surf_edges(i);
    fprintf(stdout, "TOMJERRY PIECES: %d triangles, %d wall segments, %d surfaces (%d edges) for %s\n",
            s_npieces, nseg, s_nsurfs, s_nsegs - nseg, level);
    fflush(stdout);
}

typedef struct { const int64_t* r; int64_t tx, ty, tz; float ofx, ofy, h, xs; } Cam;
static int front_plane(const Cam* cam, float x, float zf, const float* inside, float* pl);
static int side_front(uint32_t model, float X, float* zf, float* xo, float* ystep, float* xlow, float* zfs);

static Vtx project_f(const Cam* k, const float* p) {
    const int64_t* r = k->r;
    Vtx v;
    memset(&v, 0, sizeof v);
    v.z = (float)k->tz + ((float)r[6] * p[0] + (float)r[7] * p[1] + (float)r[8] * p[2]) / 4096.0f;
    if (v.z >= NEAR_Z) {
        const float f = k->h / v.z;
        v.sx = k->ofx + ((float)k->tx + ((float)r[0] * p[0] + (float)r[1] * p[1] + (float)r[2] * p[2]) / 4096.0f) * f * k->xs;
        v.sy = k->ofy + ((float)k->ty + ((float)r[3] * p[0] + (float)r[4] * p[1] + (float)r[5] * p[2]) / 4096.0f) * f;
    }
    return v;
}

static uint32_t draw_pieces(uint32_t prim, uint32_t entry, int room, const Cam* cam) {
    PSXModNativePoly p;
    for (int i = 0; i < s_npieces; ++i) {
        const Piece* pc = &s_pieces[i];
        if (pc->room != room) continue;
        memset(&p, 0, sizeof p);
        p.code = 0x24;
        p.nverts = 3;
        p.tpage = pc->tpage;
        p.clut = pc->clut;
        p.zbias = s_actor_bias;
        int ok = 1;
        for (int k = 0; k < 3 && ok; ++k) {
            const Vtx v = project_f(cam, pc->v[k]);
            if (v.z < NEAR_Z) { ok = 0; break; }
            float u = pc->v[k][3], t = pc->v[k][4];
            u = u < 0 ? 0 : u > 255.99f ? 255.99f : u;
            t = t < 0 ? 0 : t > 255.99f ? 255.99f : t;
            p.v[k].x = v.sx;
            p.v[k].y = v.sy;
            p.v[k].z = v.z;
            p.v[k].u = (uint8_t)u;
            p.v[k].v = (uint8_t)t;
            p.v[k].uf = (uint8_t)((u - floorf(u)) * 256.0f);
            p.v[k].vf = (uint8_t)((t - floorf(t)) * 256.0f);
            p.v[k].color = 0x808080u;
        }
        if (ok) prim = link_poly(prim, entry, &p);
    }
    return prim;
}

/* Keep a character (actor = its view: s16 x at +0, z at +4, room kind at
 * +692) out of the walls' feet: closer than HALF + R to a segment, it goes
 * back to the side it came from. Runs once a frame when the first view's
 * camera is set (camera_filter), renderer or not: after the game's own
 * movement and before drawing, so the next step starts outside. */
/* how far a character's body reaches from its centre: Tom's head and arms
 * reach well forward of him when he runs at a wall; Jerry is small (the
 * game stops him about 40 from a room's front edge). Actor +693: 0 Jerry, 1 Tom. */
static float s_body_r = 45.0f;
#define BODY_R s_body_r

/* the room's floor, half width and half depth (the game's grid) */
static int room_half(struct CPUState* cpu, int kind, float* hw, float* hd) {
    const uint32_t room = room_of(cpu, (uint32_t)kind);
    if (!room) return 0;
    const uint32_t grid = psx_mod_read_word(room);
    *hw = (float)((psx_mod_read_half(grid) * 87) >> 1);
    *hd = (float)((psx_mod_read_half(grid + 2u) * 87) >> 1);
    return 1;
}

/* push (x, z) out of every wall of the room; returns the last wall that
 * pushed, or -1 */
static int push_out(int room, float px, float pz, float* x, float* z) {
    int hit = -1;
    for (int pass = 0; pass < 4; ++pass) {
        int moved = 0;
        for (int i = 0; i < s_nsegs; ++i) {
            const WallSeg* g = &s_segs[i];
            if (g->room != room) continue;
            const float dx = g->x1 - g->x0, dz = g->z1 - g->z0, ll = dx * dx + dz * dz;
            const float reach = g->half + BODY_R;
            float t = ll > 0 ? ((*x - g->x0) * dx + (*z - g->z0) * dz) / ll : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const float cx = g->x0 + t * dx, cz = g->z0 + t * dz;
            float nx = *x - cx, nz = *z - cz;
            const float d = sqrtf(nx * nx + nz * nz);
            if (d >= reach || !seg_stops(g, cx, cz)) continue;
            /* the side it was on before this step (a thin wall can be
             * stepped over in one frame) */
            const float sp = dx * (pz - g->z0) - dz * (px - g->x0), sn = dx * (*z - g->z0) - dz * (*x - g->x0);
            const float len = sqrtf(ll);
            if (len > 0 && t > 0 && t < 1 && (sp * sn < 0 || d < 1.0f)) {
                const float side = sp < 0 ? -1.0f : 1.0f;
                nx = -dz / len * side;
                nz = dx / len * side;
            } else if (d < 1e-3f) {
                continue;
            } else {
                nx /= d;
                nz /= d;
            }
            /* who has just come down an edge is moved clear of it gently */
            const float to = g->surf >= 0 && sp * sn >= 0 ? fminf(reach + 0.5f, d + 10.0f) : reach + 0.5f;
            *x = cx + nx * to;
            *z = cz + nz * to;
            moved = 1;
            hit = g->wall;
        }
        if (!moved) break;
    }
    return hit;
}

/* shortest distance between segments ab and cd (2D) */
static float seg_seg(float ax, float az, float bx, float bz, float cx, float cz, float dx, float dz) {
    const float d1x = bx - ax, d1z = bz - az, d2x = dx - cx, d2z = dz - cz;
    const float den = d1x * d2z - d1z * d2x;
    if (fabsf(den) > 1e-6f) {
        const float t = ((cx - ax) * d2z - (cz - az) * d2x) / den, u = ((cx - ax) * d1z - (cz - az) * d1x) / den;
        if (t >= 0 && t <= 1 && u >= 0 && u <= 1) return 0;
    }
    float best = 1e30f;
    const float P[4][2] = {{ax, az}, {bx, bz}, {cx, cz}, {dx, dz}};
    for (int k = 0; k < 4; ++k) {
        const float* p = P[k];
        const float sx = k < 2 ? cx : ax, sz = k < 2 ? cz : az, ex = k < 2 ? dx : bx, ez = k < 2 ? dz : bz;
        const float vx = ex - sx, vz = ez - sz, ll = vx * vx + vz * vz;
        float t = ll > 0 ? ((p[0] - sx) * vx + (p[1] - sz) * vz) / ll : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const float ddx = p[0] - sx - t * vx, ddz = p[1] - sz - t * vz;
        best = fminf(best, sqrtf(ddx * ddx + ddz * ddz));
    }
    return best;
}

/* how near a way may pass, in body reaches */
static float s_way_r = 0.6f;
/* the first wall of the room the straight way (x0,z0)-(x1,z1) runs into */
static int way_blocked(int room, float x0, float z0, float x1, float z1) {
    for (int i = 0; i < s_nsegs; ++i) {
        const WallSeg* g = &s_segs[i];
        if (g->room != room) continue;
        if (seg_seg(x0, z0, x1, z1, g->x0, g->z0, g->x1, g->z1) >= g->half + BODY_R * s_way_r) continue;
        if (g->surf >= 0) {     /* where the way meets the edge */
            const float dx = x1 - x0, dz = z1 - z0, ex = g->x1 - g->x0, ez = g->z1 - g->z0;
            const float den = dx * ez - dz * ex;
            float t = fabsf(den) > 1e-3f ? ((g->x0 - x0) * ez - (g->z0 - z0) * ex) / den : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            if (!seg_stops(g, x0 + t * dx, z0 + t * dz)) continue;
        }
        return g->wall;
    }
    return -1;
}

/* The CPU walks at its AI goal (+756/+760: Jerry's spot when it hunts him)
 * or along a path of cells, and knows only the game's own walls and
 * furniture. While a wall of pieces or the high side of something raised is
 * in the way, the way round is searched on a grid (plan) that knows the
 * heights: up a ramp or stairs, not up their sides. Its speed, set by the
 * game, is turned toward the farthest point of that way it can walk
 * straight to (its length stays: walk, run or stand), before the game moves
 * it, so furniture stops it as ever; and it faces where it goes (+26 and
 * +730: 0 = -z, 1024 = -x, 2048 = +z, as the game counts it). Once the way
 * is clear the game drives it again. */
#define AI_GOAL 756u
#define PLAN_G  24.0f
#define PLAN_W  180
#define PLAN_D  80
#define PLAN_N  (PLAN_W * PLAN_D * 2)       /* two layers: the floor, what is raised */
/* the room between (x, z) and what stops someone with the feet at h (up to
 * the body's reach) */
static float plan_near(int room, float x, float z, float h, int surf) {
    float room_left = BODY_R - 3.0f;
    s_feet = h;
    s_on_surf = surf;
    for (int i = 0; i < s_nsegs; ++i) {
        const WallSeg* g = &s_segs[i];
        if (g->room != room) continue;
        const float dx = g->x1 - g->x0, dz = g->z1 - g->z0, ll = dx * dx + dz * dz;
        float t = ll > 0 ? ((x - g->x0) * dx + (z - g->z0) * dz) / ll : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const float cx = g->x0 + t * dx, cz = g->z0 + t * dz;
        const float d = hypotf(x - cx, z - cz) - g->half;
        if (d < room_left && seg_stops(g, cx, cz)) room_left = d;
    }
    return room_left;
}

static int s_heap[PLAN_N], s_hpos[PLAN_N], s_nheap;
static float s_cost[PLAN_N], s_est[PLAN_N], s_high[PLAN_N];
static int s_from[PLAN_N];
static void heap_up(int i) {
    const int v = s_heap[i];
    while (i > 0 && s_est[s_heap[(i - 1) / 2]] > s_est[v]) {
        s_heap[i] = s_heap[(i - 1) / 2];
        s_hpos[s_heap[i]] = i;
        i = (i - 1) / 2;
    }
    s_heap[i] = v;
    s_hpos[v] = i;
}
static int heap_pop(void) {
    const int top = s_heap[0], v = s_heap[--s_nheap];
    int i = 0;
    for (;;) {
        int k = 2 * i + 1;
        if (k >= s_nheap) break;
        if (k + 1 < s_nheap && s_est[s_heap[k + 1]] < s_est[s_heap[k]]) ++k;
        if (s_est[s_heap[k]] >= s_est[v]) break;
        s_heap[i] = s_heap[k];
        s_hpos[s_heap[i]] = i;
        i = k;
    }
    s_heap[i] = v;
    s_hpos[v] = i;
    s_hpos[top] = -2;
    return top;
}

/* the way from (px, pz) at height ph to within reach of (gx, gz) at gh */
static int plan(struct CPUState* cpu, int room, float px, float pz, float ph, float gx, float gz, float gh) {
    s_plan.n = 0;
    float hw, hd;
    if (!room_half(cpu, room, &hw, &hd)) return 0;
    const uint32_t grid = psx_mod_read_word(room_of(cpu, (uint32_t)room));
    const int cw = psx_mod_read_half(grid), cd = psx_mod_read_half(grid + 2u);
    const uint32_t cells = grid + psx_mod_read_half(grid + 6u);
    int w = (int)(2.0f * hw / PLAN_G), d = (int)(2.0f * hd / PLAN_G);
    if (w > PLAN_W) w = PLAN_W;
    if (d > PLAN_D) d = PLAN_D;
    const float ox = -hw + 0.5f * PLAN_G, oz = -hd + 0.5f * PLAN_G;
    for (int i = 0; i < 2 * w * d; ++i) { s_cost[i] = 1e30f; s_hpos[i] = -1; }
    int sx = (int)((px + hw) / PLAN_G), sz = (int)((pz + hd) / PLAN_G);
    sx = sx < 0 ? 0 : sx >= w ? w - 1 : sx;
    sz = sz < 0 ? 0 : sz >= d ? d - 1 : sz;
    const int start = 2 * (sz * w + sx) + (ph > 1.5f);
    s_cost[start] = 0;
    s_est[start] = hypotf(gx - px, gz - pz);
    s_high[start] = ph;
    s_from[start] = -1;
    s_nheap = 1;
    s_heap[0] = start;
    s_hpos[start] = 0;
    /* it fits where nothing is nearer than the body's reach; pressed against
     * something at the start, it may move along and away from it */
    const float fits = BODY_R - 3.0f;
    const float tight = plan_near(room, px, pz, ph, s_on_surf) - 1.0f;
    int end = -1;
    while (s_nheap) {
        const int n = heap_pop(), cell = n >> 1, cx = cell % w, cz = cell / w;
        const float x = ox + PLAN_G * (float)cx, z = oz + PLAN_G * (float)cz, h = s_high[n];
        if (hypotf(x - gx, z - gz) < 2.0f * PLAN_G && fabsf(h - gh) < STEP_UP + 15.0f) { end = n; break; }
        for (int k = 0; k < 8; ++k) {
            static const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DZ[8] = {0, 0, 1, -1, 1, -1, 1, -1};
            const int mx = cx + DX[k], mz = cz + DZ[k];
            if (mx < 0 || mz < 0 || mx >= w || mz >= d) continue;
            const float qx = ox + PLAN_G * (float)mx, qz = oz + PLAN_G * (float)mz;
            float qh, g0, g1;
            const int surf = ground(room, qx, qz, h, -1, &qh, &g0, &g1);
            const int m = 2 * (mz * w + mx) + (qh > 1.5f);
            if (s_hpos[m] == -2) continue;
            const float left = plan_near(room, qx, qz, qh, surf);
            if (left < fits && (left < tight || hypotf(qx - px, qz - pz) > 4.0f * PLAN_G)) continue;
            float cost = PLAN_G * (k < 4 ? 1.0f : 1.4142f) * (left < fits ? 3.0f : 1.0f);
            int gc = (int)((qx + hw) / 87.0f), gr = (int)((qz + hd) / 87.0f);
            if (gc < cw && gr < cd && (psx_mod_read_half(cells + 8u * (uint32_t)(gr * cw + gc)) & 0x80u)) cost *= 6.0f;   /* furniture */
            cost += s_cost[n];
            if (cost >= s_cost[m]) continue;
            s_cost[m] = cost;
            s_est[m] = cost + hypotf(gx - qx, gz - qz);
            s_high[m] = qh;
            s_from[m] = n;
            if (s_hpos[m] < 0) { s_heap[s_nheap] = m; heap_up(s_nheap++); }
            else heap_up(s_hpos[m]);
        }
    }
    if (end < 0) return 0;
    int len = 0;
    for (int n = end; n >= 0; n = s_from[n]) ++len;
    int k = len;
    for (int n = end; n >= 0; n = s_from[n]) {
        if (--k >= PLAN_MAX) continue;
        s_plan.p[k].x = ox + PLAN_G * (float)((n >> 1) % w);
        s_plan.p[k].z = oz + PLAN_G * (float)((n >> 1) / w);
    }
    s_plan.n = len < PLAN_MAX ? len : PLAN_MAX;
    return s_plan.n;
}

static void cpu_steer(struct CPUState* cpu, uint32_t actor, int slot, int room, float px, float pz, float* vx, float* vz) {
    const float sp = hypotf(*vx, *vz);
    float hw, hd;
    if (sp < 1.0f || !room_half(cpu, room, &hw, &hd)) return;
    /* where it is going: the AI's goal (Jerry's spot, a door, a weapon); or,
     * on its way somewhere else (a path of cells), on to the room's edge
     * where its speed points. Kept while it is steered: its speed then
     * comes from the way round, not from where it wants to go. */
    const float ax = (float)(int16_t)psx_mod_read_half(actor + AI_GOAL), az = (float)(int16_t)psx_mod_read_half(actor + AI_GOAL + 4u);
    /* a door's goal is a step outside the room, where nothing is raised: what
     * counts is the place in front of it */
    float gx = fmaxf(-hw + 12.0f, fminf(hw - 12.0f, ax)), gz = fmaxf(-hd + 12.0f, fminf(hd - 12.0f, az));
    /* a goal up on something (the door at the top of the stairs): the game's
     * own path of cells knows nothing of heights and ends below it */
    float uh, u0, u1;
    seg_for(slot, actor);
    ground(room, gx, gz, 1e9f, -1, &uh, &u0, &u1);
    const int up = uh > fmaxf(s_lift[slot].h, s_lift[slot].g) + STEP_UP;
    if (up) {
        s_plan.fixed = 0;
    } else if (s_plan.on && s_plan.room == room && s_plan.fixed && hypotf(ax - s_plan.ax, az - s_plan.az) < 60.0f && s_plan.age < 90) {
        gx = s_plan.gx;
        gz = s_plan.gz;
    } else if (!s_plan.on || s_plan.room != room) {
        const float tx = ax - px, tz = az - pz, tl = hypotf(tx, tz);
        s_plan.fixed = tl < 1.0f || (*vx * tx + *vz * tz) / (sp * tl) < 0.5f;
        if (s_plan.fixed) {
            gx = fmaxf(-hw + 20.0f, fminf(hw - 20.0f, px + *vx / sp * 2.0f * hw));
            gz = fmaxf(-hd + 20.0f, fminf(hd - 20.0f, pz + *vz / sp * 2.0f * hw));
        }
    } else {
        s_plan.fixed = 0;
    }
    seg_for(slot, actor);
    if (way_blocked(room, px, pz, gx, gz) < 0) { s_plan.on = 0; seg_for_none(); return; }
    const int same = s_plan.on && s_plan.room == room && hypotf(gx - s_plan.gx, gz - s_plan.gz) < PLAN_G;
    ++s_plan.age;
    if (!same || s_plan.age % 15 == 0) {
        const Lift* o = &s_lift[!slot];
        float gh, g0, g1;
        ground(room, gx, gz, o->room == room && hypotf(o->x - gx, o->z - gz) < 60.0f ? o->h : 1e9f, -1, &gh, &g0, &g1);
        seg_for(slot, actor);
        plan(cpu, room, px, pz, fmaxf(s_lift[slot].h, s_lift[slot].g), gx, gz, gh);
        if (!same) s_plan.age = 1;
        s_plan.on = 1;
        s_plan.room = room;
        s_plan.gx = gx; s_plan.gz = gz;
        s_plan.ax = ax; s_plan.az = az;
        seg_for(slot, actor);
    }
    if (s_plan.n < 2) { seg_for_none(); return; }       /* no way there: what is in the way just stops it */
    /* from the point of the way nearest to it, the farthest it can see */
    int at = 0;
    float best = 1e30f;
    for (int k = 0; k < s_plan.n; ++k) {
        const float e = hypotf(s_plan.p[k].x - px, s_plan.p[k].z - pz);
        if (e < best) { best = e; at = k; }
    }
    int to = at + 1 < s_plan.n ? at + 1 : at;
    s_way_r = 0.9f;
    if (to > at && best > 12.0f && way_blocked(room, px, pz, s_plan.p[to].x, s_plan.p[to].z) >= 0) to = at;
    else while (to + 1 < s_plan.n && way_blocked(room, px, pz, s_plan.p[to + 1].x, s_plan.p[to + 1].z) < 0) ++to;
    s_way_r = 0.6f;
    seg_for_none();
    const float dx = s_plan.p[to].x - px, dz = s_plan.p[to].z - pz, dl = hypotf(dx, dz);
    if (dl < 1.0f) return;
    *vx = dx / dl * sp;
    *vz = dz / dl * sp;
    const int16_t yaw = (int16_t)lrintf(atan2f(-dx, -dz) * (2048.0f / 3.14159265f));
    psx_mod_write_half(actor + 26u, (uint16_t)yaw);
    psx_mod_write_half(actor + 730u, (uint16_t)(yaw & 4095));
}

/* A character's own position (+716: s8 x and z within the cell, u8 cell x
 * and z, s16 x y z at +720): the game moves it from there every frame and
 * copies it to +0 for drawing (0x80058470), so a wall has to move both, or
 * the character goes on walking through it inside the game and shows up
 * beyond it a moment later. World x = cell * 87 + offset - (w * 87 >> 1) + 43. */
#define ACT_MOVE 716u
static void set_pos(uint32_t actor, float hw, float hd, float fx, float fz) {
    const int x = (int)lrintf(fx), z = (int)lrintf(fz);
    const int ox = (int)hw - 43, oz = (int)hd - 43;
    int cx = (int)floorf((float)(x + ox + 43) / 87.0f), cz = (int)floorf((float)(z + oz + 43) / 87.0f);
    if (cx < 0) cx = 0;
    if (cz < 0) cz = 0;
    psx_mod_write_byte(actor + ACT_MOVE, (uint8_t)(int8_t)(x + ox - 87 * cx));
    psx_mod_write_byte(actor + ACT_MOVE + 1u, (uint8_t)(int8_t)(z + oz - 87 * cz));
    psx_mod_write_byte(actor + ACT_MOVE + 2u, (uint8_t)cx);
    psx_mod_write_byte(actor + ACT_MOVE + 3u, (uint8_t)cz);
    psx_mod_write_half(actor + ACT_MOVE + 4u, (uint16_t)(int16_t)x);
    psx_mod_write_half(actor + ACT_MOVE + 8u, (uint16_t)(int16_t)z);
    psx_mod_write_half(actor, (uint16_t)(int16_t)x);
    psx_mod_write_half(actor + 4u, (uint16_t)(int16_t)z);
}

static void pieces_collide(struct CPUState* cpu, uint32_t actor, int slot) {
    if (!actor || !s_nsegs) return;
    s_body_r = psx_mod_read_byte(actor + 693u) == 1 ? 60.0f : 38.0f;
    const int room = (int8_t)psx_mod_read_byte(actor + 692u);
    float hw, hd;
    if (!room_half(cpu, room, &hw, &hd)) return;
    float x = (float)(int16_t)psx_mod_read_half(actor + ACT_MOVE + 4u), z = (float)(int16_t)psx_mod_read_half(actor + ACT_MOVE + 8u);
    const float ox = x, oz = z;
    if (!s_was[slot].on || s_was[slot].room != room || fabsf(x - s_was[slot].x) + fabsf(z - s_was[slot].z) > 150.0f) {
        s_was[slot].x = x;     /* new room, or moved by the game (a door, a hit): start here */
        s_was[slot].z = z;
    }
    const float px = s_was[slot].x, pz = s_was[slot].z;
    seg_for(slot, actor);
    /* a step that went right through a wall (the CPU's path moves Tom in
     * strides): back to where it hit, on the side it came from */
    for (int i = 0; i < s_nsegs; ++i) {
        const WallSeg* g = &s_segs[i];
        if (g->room != room) continue;
        const float dx = g->x1 - g->x0, dz = g->z1 - g->z0;
        const float sp = dx * (pz - g->z0) - dz * (px - g->x0), sn = dx * (z - g->z0) - dz * (x - g->x0);
        if (sp * sn >= 0 || sp == sn) continue;
        const float f = sp / (sp - sn);                      /* where the step meets the line */
        const float hx = px + (x - px) * f, hz = pz + (z - pz) * f;
        const float ll = dx * dx + dz * dz;
        const float t = ll > 0 ? ((hx - g->x0) * dx + (hz - g->z0) * dz) / ll : -1;
        if (t < 0 || t > 1 || !seg_stops(g, hx, hz)) continue;
        const float len = sqrtf(ll), side = sp < 0 ? -1.0f : 1.0f, reach = g->half + BODY_R + 0.5f;
        x = hx - dz / len * side * reach;
        z = hz + dx / len * side * reach;
    }
    push_out(room, px, pz, &x, &z);
    seg_for_none();
    if (lrintf(x) != lrintf(ox) || lrintf(z) != lrintf(oz)) set_pos(actor, hw, hd, x, z);
    s_was[slot].on = 1;
    s_was[slot].room = room;
    s_was[slot].x = x;
    s_was[slot].z = z;
}

/* ---- the camera (GAME.OVL 0x80040A48, per view): it follows the character
 * in x and stops where the room's end walls reach the screen's edge:
 * |x| <= half width - margin, the margin from the table at 0x8006603C by
 * the room's depth (the visible half width at the back of the room). It
 * then calls 0x80040DC8 (index) to build the view: here a wall of pieces
 * that closes the room from front to back is an end wall too. */
#define FN_CAMERA_SET 0x80040DC8u
#define CAMERAS       0x8006C780u   /* 32 bytes per view: +0 x goal, +8 x (both -world x), +12 z */
#define CAM_MARGINS   0x8006603Cu   /* {s16 depth, .., s16 margin at +6} ..., -1 */

static int cam_margin(int d) {
    uint32_t e = CAM_MARGINS, pick = CAM_MARGINS;
    for (int k = 0; k < 64; ++k, e += 8u) {
        const int key = (int16_t)psx_mod_read_half(e);
        if (key == -1) break;
        if (d >= key) pick = e;
        if (key >= d) break;
    }
    return (int16_t)psx_mod_read_half(pick + 6u);
}

/* how far before the room's back wall it stands, beyond the room's half depth */
static int cam_far(int d) {
    uint32_t e = CAM_MARGINS, pick = CAM_MARGINS;
    for (int k = 0; k < 64; ++k, e += 8u) {
        const int key = (int16_t)psx_mod_read_half(e);
        if (key == -1) break;
        if (d >= key) pick = e;
        if (key >= d) break;
    }
    return (int16_t)psx_mod_read_half(pick + 4u);
}

/* x of wall w at depth z (its polyline), or 0 when it does not reach it */
static int wall_x_at(const Wall* wl, float z, float* x) {
    for (int i = wl->first; i <= wl->last; ++i) {
        const WallSeg* g = &s_segs[i];
        const float lo = fminf(g->z0, g->z1), hi = fmaxf(g->z0, g->z1);
        if (z < lo || z > hi) continue;
        *x = hi > lo ? g->x0 + (g->x1 - g->x0) * (z - g->z0) / (g->z1 - g->z0) : fminf(g->x0, g->x1);
        return 1;
    }
    return 0;
}

/* does wall wl close the room from front to back (no way round it)? and is
 * it to the right of (ax, az)? */
static int wall_closes(const Wall* wl, float hd, float ax, float az, int* right) {
    const float gap = 2.0f * BODY_R + wl->half;
    if (wl->minz > -hd + gap || wl->maxz < hd - gap) return 0;
    float wx;
    if (!wall_x_at(wl, fminf(fmaxf(az, wl->minz), wl->maxz), &wx)) return 0;
    *right = wx > ax;
    return 1;
}

/* A thrown object (a0) flies with the game's 0x8004BCF8 each frame: s16
 * x, y, z at +0/+2/+4, speed x 16 at +16/+18/+20, its kind at +237. At its
 * room's own walls (the step would leave the room's floor, half sizes from
 * the grid at **(+216)) the game lets it react by kind (the u16 flags at
 * 0x8006AFA8 + 2 * kind): 8 = it bounces off and drops (0x8004BB14: speed
 * / 8, reversed on the side it hit, a little hop), 4 = it breaks
 * (0x80062ED4: the fishbowl). A wall of pieces gets the very same reaction:
 * before the step that would take the object into it, the room's grid is
 * made 0 x 0 for that one test, so the game itself takes its wall branch;
 * where it reacts, the grid is put back and, for a bounce, the speed is
 * mirrored on the wall of pieces' side instead of the room's. Kinds with
 * neither reaction just lose their speed against the wall. */
#define FN_THROWN 0x8004BCF8u
#define FN_BOUNCE 0x8004BB14u
#define FN_BREAK  0x80062ED4u
#define KIND_FLAGS 0x8006AFA8u
#define THROWN_R  20.0f
static struct { uint32_t obj, grid, size; int vx, vz; } s_hit;

static void hit_restore(void) {
    if (!s_hit.obj) return;
    psx_mod_write_word(s_hit.grid, s_hit.size);
    s_hit.obj = 0;
}

/* 1 for what moves about: weapons, traps, effects; not the furniture */
static int is_loose(uint32_t o) {
    const uint32_t k = psx_mod_read_byte(o + 237u);
    return k < 81u || k > 182u;
}

/* the object let go of last by each actor, and how high the actor was */
static struct { uint32_t obj, frame; float h; } s_rel[4];
static int obj_y(uint32_t o) { return (int16_t)psx_mod_read_half(o + 2u); }

/* The height of the ground a loose object counts its own y from, once a
 * frame. Lying, it follows what is under it. In the air (y < 0) it keeps its
 * real height whatever passes below: when the ground under it changes, its y
 * changes by as much the other way, so it does not rise over stairs, and it
 * falls, by the game's own code, onto what is really there. */
static Lift* obj_lift(uint32_t o, int room) {
    Lift* l = NULL;
    Lift* old = &s_olift[0];
    for (int i = 0; i < 64; ++i) {
        if (s_olift[i].obj == o) { l = &s_olift[i]; break; }
        if (s_olift[i].frame < old->frame) old = &s_olift[i];
    }
    int fresh = !l || s_frame - l->frame > 2u || l->room != room;
    if (!l) l = old;
    if (!fresh && l->frame == s_frame) return l;
    const float x = (float)(int16_t)psx_mod_read_half(o), z = (float)(int16_t)psx_mod_read_half(o + 4u);
    if (!fresh && fabsf(x - l->x) + fabsf(z - l->z) > 200.0f) fresh = 1;
    float feet = 1e9f;       /* new: as high as who let go of it, or on top */
    int by = 0;
    if (fresh)
        for (int i = 0; i < tj_players(); ++i)
            if (s_lift[i].room == room && fabsf(s_lift[i].x - x) + fabsf(s_lift[i].z - z) < 150.0f) { feet = s_lift[i].h; by = 1; }
    for (int i = 0; i < tj_players() && fresh; ++i)
        if (s_rel[i].obj == o && s_frame - s_rel[i].frame < 8u) { feet = s_rel[i].h; by = 1; s_rel[i].obj = 0; }
    l->obj = o;
    const int y = obj_y(o);
    /* in someone's hand: as high as who holds it, its y is the hand's */
    const int moves = psx_mod_read_half(o + 16u) || psx_mod_read_half(o + 18u) || psx_mod_read_half(o + 20u);
    if (y < 0 && !moves)
        for (int i = 0; i < tj_players(); ++i) {
            if (s_lift[i].room != room || hypotf(s_lift[i].x - x, s_lift[i].z - z) > 170.0f) continue;
            l->h = l->g = s_lift[i].h;
            l->surf = s_lift[i].surf;
            l->vy = 0;
            l->room = room;
            l->x = x;
            l->z = z;
            l->frame = s_frame;
            return l;
        }
    if (y >= 0 || !moves || (fresh && !by)) {
        lift_step(l, room, x, z, fresh, feet);
        return l;
    }
    if (fresh) l->h = feet;
    const float high = l->h - (float)y;
    float h, gx, gz;
    l->surf = ground(room, x, z, high - STEP_UP + 12.0f, -1, &h, &gx, &gz);
    if (fabsf(h - l->h) >= 1.0f) {
        const int ny = (int)lrintf(h - high);
        psx_mod_write_half(o + 2u, (uint16_t)(int16_t)(ny > 0 ? 0 : ny));
        l->h = h;
    }
    l->g = l->h;
    l->vy = 0;
    l->room = room;
    l->x = x;
    l->z = z;
    l->frame = s_frame;
    return l;
}

/* from a thrown object's middle to its underside */
#define THROWN_LOW 30.0f
/* does something raised stand higher than `high` at (x, z)? */
static int raised_over(int room, float x, float z, float high) {
    for (int i = 0; i < s_nsurfs; ++i) {
        float h, gx, gz;
        if (s_surfs[i].room != room || !surf_at(&s_surfs[i], x, z, &h, &gx, &gz)) continue;
        if (h > high + 8.0f && (s_surfs[i].kind != SURF_FLOOR || h < high + 30.0f)) return 1;
    }
    return 0;
}

/* a thrown object meets something: its speed becomes (rx, rz), x 16 */
static void thrown_hit(uint32_t o, int rx, int rz, int px, int pz) {
    const uint16_t flags = psx_mod_read_half(KIND_FLAGS + 2u * psx_mod_read_byte(o + 237u));
    const uint32_t grid = psx_mod_read_word(psx_mod_read_word(o + 216u));
    if ((flags & 0xCu) && grid && (px || pz)) {
        s_hit.obj = o;
        s_hit.grid = grid;
        s_hit.size = psx_mod_read_word(grid);
        s_hit.vx = rx;
        s_hit.vz = rz;
        psx_mod_write_word(grid, 0u);       /* w = d = 0: the step leaves the room */
    } else {
        psx_mod_write_half(o + 16u, (uint16_t)(int16_t)(rx / 8));
        psx_mod_write_half(o + 20u, (uint16_t)(int16_t)(rz / 8));
    }
}

static int thrown_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    hit_restore();
    if (!s_nsegs && !s_nsurfs) return 0;
    const uint32_t o = cpu->gpr[4];
    const float x = (float)(int16_t)psx_mod_read_half(o), z = (float)(int16_t)psx_mod_read_half(o + 4u);
    const int vx16 = (int16_t)psx_mod_read_half(o + 16u), vz16 = (int16_t)psx_mod_read_half(o + 20u);
    const float vx = (float)vx16 / 16.0f, vz = (float)vz16 / 16.0f;
    if (fabsf(vx) + fabsf(vz) < 0.5f) return 0;
    uint32_t who = psx_mod_read_word(o + 188u);
    if (tj_actor_slot(who) < 0) who = psx_mod_read_word(VIEWS);
    if (!who) return 0;
    const int room = (int8_t)psx_mod_read_byte(who + 692u);
    float low = 1e9f;        /* the height of its underside */
    if (s_nsurfs) {
        const Lift* l = obj_lift(o, room);
        low = fmaxf(l->h - (float)obj_y(o) - THROWN_LOW, l->h);
    }
    for (int i = 0; i < s_nsegs; ++i) {
        const WallSeg* g = &s_segs[i];
        if (g->room != room || g->surf != -1) continue;
        if (seg_seg(x, z, x + vx, z + vz, g->x0, g->z0, g->x1, g->z1) >= g->half + THROWN_R) continue;
        /* the wall's normal, toward the object; only when it flies at it */
        const float dx = g->x1 - g->x0, dz = g->z1 - g->z0, len = sqrtf(dx * dx + dz * dz);
        if (len < 1e-3f) continue;
        float nx = -dz / len, nz = dx / len;
        if (nx * (x - g->x0) + nz * (z - g->z0) < 0) { nx = -nx; nz = -nz; }
        const float into = vx16 * nx + vz16 * nz;
        if (into >= 0) continue;
        const int rx = (int)lrintf((float)vx16 - 2.0f * into * nx), rz = (int)lrintf((float)vz16 - 2.0f * into * nz);
        thrown_hit(o, rx, rz, (int)lrintf(x + vx), (int)lrintf(z + vz));
        return 0;
    }
    /* the side of something raised, or a slope that comes up to it */
    if (s_nsurfs) {
        const float v = hypotf(vx, vz), ux = vx / v, uz = vz / v;
        /* already past the edge (it bounced back inside it): let it out */
        const int in = raised_over(room, x, z, low) && raised_over(room, x - 1.5f * vx, z - 1.5f * vz, low);
        for (float s = 0; !in && s <= v + THROWN_R; s += 8.0f) {
            if (!raised_over(room, x + ux * s, z + uz * s, low)) continue;
            thrown_hit(o, -vx16, -vz16, (int)lrintf(x + vx), (int)lrintf(z + vz));
            break;
        }
    }
    return 0;
}

/* the game's wall reactions, entered for the object hit_restore() is
 * waiting for: the grid back first (they read it), the bounce mirrored */
static int bounce_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_hit.obj || cpu->gpr[4] != s_hit.obj) return 0;
    const uint32_t o = s_hit.obj;
    psx_mod_write_half(o + 16u, (uint16_t)(int16_t)s_hit.vx);
    psx_mod_write_half(o + 20u, (uint16_t)(int16_t)s_hit.vz);
    hit_restore();
    return 0;
}
/* How the game stops a character at furniture and at its rooms' walls:
 * once a frame 0x80045318 moves every object of the room by its speed (s16
 * at +8/+12, added to +0/+4), after taking out of that speed whatever would
 * run into something. A wall of pieces does the same, at the entry of that
 * function: the part of the speed that goes into the wall (toward the
 * nearest point of a segment, within HALF + the body's reach) is taken
 * out, so the character stops at it, or slides along it, without ever
 * being inside and pushed back (which made the walk shake, and at times
 * let it through). The camera hook's push (pieces_collide) stays as the
 * net for anything that still gets in. */
#define FN_MOVE_ALL 0x80045318u
static void door_restore(int i);
static void door_restore(int i);
static int move_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (g_tj_half == 2) return 1;        /* 60 fps: this step is done */
    for (int i = 0; i < 4; ++i) door_restore(i);
    if (!s_nsegs) return 0;
    for (int slot = 0; slot < tj_players(); ++slot) {
        const uint32_t a = tj_actor(slot);
        if (!a) continue;
        const int room = (int8_t)psx_mod_read_byte(a + 692u);
        const float reach_r = psx_mod_read_byte(a + 237u) != 190u ? 60.0f : 38.0f;
        const float px = (float)(int16_t)psx_mod_read_half(a), pz = (float)(int16_t)psx_mod_read_half(a + 4u);
        float vx = (float)(int16_t)psx_mod_read_half(a + 8u), vz = (float)(int16_t)psx_mod_read_half(a + 12u);
        if (vx == 0 && vz == 0) continue;
        int changed = 0;
        if (slot == 1 && psx_mod_read_byte(a + 713u) == 1) {
            const float ux = vx, uz = vz;
            s_body_r = reach_r;
            cpu_steer(cpu, a, slot, room, px, pz, &vx, &vz);
            changed = ux != vx || uz != vz;
        }
        seg_for(slot, a);
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < s_nsegs; ++i) {
                const WallSeg* g = &s_segs[i];
                if (g->room != room) continue;
                const float qx = px + vx, qz = pz + vz;
                const float dx = g->x1 - g->x0, dz = g->z1 - g->z0, ll = dx * dx + dz * dz;
                /* the nearest point of the segment to where the step ends */
                float t = ll > 0 ? ((qx - g->x0) * dx + (qz - g->z0) * dz) / ll : 0;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                const float cx = g->x0 + t * dx, cz = g->z0 + t * dz;
                if (seg_seg(px, pz, qx, qz, g->x0, g->z0, g->x1, g->z1) >= g->half + reach_r || !seg_stops(g, cx, cz)) continue;
                /* away from the wall, as seen from where the character is now */
                float nx = px - cx, nz = pz - cz, nl = sqrtf(nx * nx + nz * nz);
                if (nl < 1e-3f) continue;
                nx /= nl; nz /= nl;
                const float into = vx * nx + vz * nz;
                if (into >= 0) continue;
                vx -= into * nx;
                vz -= into * nz;
                changed = 1;
            }
        seg_for_none();
        if (changed) {
            psx_mod_write_half(a + 8u, (uint16_t)(int16_t)lrintf(vx));
            psx_mod_write_half(a + 12u, (uint16_t)(int16_t)lrintf(vz));
        }
    }
    return 0;
}

/* Doors anywhere. A door is a set of floor cells (flags & 0x7F == 1) whose
 * u16 at +4 points to a record {u16 room index, u16 arrival cell, s16 x, z}.
 * The player's door check (0x80042458, a0 actor) takes the door of the
 * cell it stands on only when its next step (+0 + speed +8, against the
 * room's grid) leaves the room, and then changes room (0x80042984(actor,
 * record)): the game's doors are all on the rooms' edges. A door cell
 * inside a room (a teleport the editor places) works the same: when a
 * character steps onto it, for that one check its step is made to point
 * out of the room, so the game itself changes room; the real step is put
 * back where the change begins (or, if it does not happen, before the move).
 * A character arriving on a door cell does not go back until it steps off. */
#define FN_PLAYER_DOORS 0x80042458u
#define FN_ROOM_CHANGE  0x80042984u
static struct { uint32_t actor; int last, pending; int16_t vx; } s_door[4];

static int door_slot(uint32_t a) {
    return tj_actor_slot(a);
}

static void door_restore(int i) {
    if (!s_door[i].pending) return;
    psx_mod_write_half(s_door[i].actor + 8u, (uint16_t)s_door[i].vx);
    s_door[i].pending = 0;
}

static int door_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    const int i = door_slot(a);
    if (i < 0) return 0;
    door_restore(i);
    int fresh = 0;
    if (s_door[i].actor != a) { s_door[i].actor = a; fresh = 1; }
    const uint32_t roomp = psx_mod_read_word(a + 216u);
    const uint32_t grid = roomp ? psx_mod_read_word(roomp) : 0;
    if (!grid) return 0;
    const int w = psx_mod_read_half(grid), d = psx_mod_read_half(grid + 2u);
    const int hw = (w * 87) >> 1, hd = (d * 87) >> 1;
    const int x = (int16_t)psx_mod_read_half(a) + hw, z = (int16_t)psx_mod_read_half(a + 4u) + hd;
    if (x < 0 || z < 0) return 0;
    const int col = x / 87, row = z / 87;
    if (col >= w || row >= d) return 0;
    const int idx = row * w + col;
    const uint32_t cell = grid + psx_mod_read_half(grid + 6u) + 8u * (uint32_t)idx;
    const int door = (psx_mod_read_half(cell) & 0x7F) == 1;
    const int inside = col > 0 && row > 0 && col < w - 1 && row < d - 1;
    /* only a step onto the door from a cell that is not one: arriving on a
     * door, or walking along its cells, does not take it again */
    if (door && inside && !fresh && s_door[i].last < 0) {
        s_door[i].vx = (int16_t)psx_mod_read_half(a + 8u);
        s_door[i].pending = 1;
        psx_mod_write_half(a + 8u, (uint16_t)(int16_t)(-x - 64));   /* the step leaves by the left edge */
    }
    s_door[i].last = door ? idx : -1;
    return 0;
}

static int room_change_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    /* the doorways are worked out again: rooms come and go in memory as
     * one goes through doors, and what was read half loaded must not stay */
    s_portal_rooms = 0;
    const int i = door_slot(cpu->gpr[4]);
    if (i >= 0 && s_door[i].pending) {
        s_door[i].vx = 0;           /* it arrives standing */
        door_restore(i);
        s_door[i].actor = 0;        /* its first check in the new room only notes the cell */
    }
    return 0;
}

/* The CPU and the doors inside a room. What the CPU knows of a room's doors
 * is a table in the room struct (*(actor+216)), made by 0x8005A210 when the
 * room is set up: 4 walls x 40 bytes from +8, each with 2 door slots, so 8
 * slots, most of them empty:
 *   wall +0 normal, +8 its line x0 z0 x1 z1
 *   slot +16+8*side the opening x0 z0 x1 z1 (z0 = 0: no door)
 *        +32+4*side {room kind it leads to, slot number, column, row}
 * The CPU picks a slot and walks to it. Two doors a wall at most, then, and
 * none inside the room. Here the slots are only a window: the doors are
 * listed from the floor cells, any number of them (list_doors), the choices
 * are made on that list, and the door chosen is put into a slot (slot_load)
 * for the rest of the game's code to use. What the CPU has learnt (the room
 * each door it took leads to; the game has 8 bytes a room for it, at +936)
 * is kept here by door as well.
 * All this only in levels that need it (doors_custom: a door inside a room,
 * or more than two on a wall); the others keep the game's own code. In
 * them too only what assumes a wall is done here:
 *   0x80055430 walking through: a step past the door's cell, outwards
 *   0x80058AFC the door it comes out of: the first one leading back; with
 *              two doors between two rooms that can be the wrong one
 *   0x80058FA0 coming out: placed a step outside the wall
 *   0x80055814 walking in: two cells away from the wall */
#define FN_ROOM_DOORS  0x8005A210u   /* (room): makes the table */
#define FN_CPU_RESET   0x8005D4ECu   /* (actor): forgets what it learnt */
#define FN_CPU_ANY     0x800589D8u   /* (actor, kind not wanted) -> slot */
#define FN_CPU_FLEE    0x800587DCu   /* (actor) -> slot */
#define FN_CPU_NEW     0x80057E84u   /* (actor) -> slot number never taken, 8 none */
#define FN_CPU_PATH    0x80057C9Cu   /* (actor, kind, wanted kind, depth) -> slot number, 8 none */
#define FN_CPU_THROUGH 0x80055430u   /* (actor, state) */
#define FN_CPU_CHANGE  0x8005557Cu   /* (actor, state) */
#define FN_CPU_EXIT    0x80058AFCu   /* (room, kind it comes from) -> slot */
#define FN_CPU_PLACE   0x80058FA0u   /* (actor, slot) */
#define FN_CPU_ENTER   0x80055814u   /* (actor, state) */
#define FN_CPU_TO_ROOM 0x80057D74u   /* (actor, kind) -> slot */
#define LEVEL_ROOMS    0x8006B0FCu

typedef struct { uint32_t grid, cells; int w, d, hw, hd; } Grid;

static int grid_at(uint32_t at, Grid* g) {
    g->grid = at;
    if (!g->grid) return 0;
    g->w = psx_mod_read_half(g->grid);
    g->d = psx_mod_read_half(g->grid + 2u);
    g->cells = g->grid + psx_mod_read_half(g->grid + 6u);
    g->hw = (g->w * 87) >> 1;
    g->hd = (g->d * 87) >> 1;
    return g->w > 0 && g->d > 0;
}

static int room_grid(uint32_t room, Grid* g) { return grid_at(room ? psx_mod_read_word(room) : 0, g); }

static int cell_mid_x(const Grid* g, int c) { return ((2 * c - g->w + 1) * 87) >> 1; }
static int cell_mid_z(const Grid* g, int r) { return ((2 * r - g->d + 1) * 87) >> 1; }

static uint32_t cell_addr(const Grid* g, int c, int r) {
    return c < 0 || r < 0 || c >= g->w || r >= g->d ? 0 : g->cells + 8u * (uint32_t)(r * g->w + c);
}

/* the record of a door cell (the cells of one door share it), 0 if no door */
static uint32_t door_record(const Grid* g, int c, int r) {
    const uint32_t a = cell_addr(g, c, r);
    return a && (psx_mod_read_half(a) & 1u) ? a + psx_mod_read_half(a + 4u) : 0;
}

static int cell_edge(const Grid* g, int c, int r) {
    return c <= 0 || r <= 0 || c >= g->w - 1 || r >= g->d - 1;
}

static int cell_free(const Grid* g, int c, int r) {
    const uint32_t a = cell_addr(g, c, r);
    return a && !(psx_mod_read_half(a) & 0x80u);
}

static uint32_t slot_span(uint32_t room, int s) { return room + 8u + 40u * (uint32_t)(s >> 1) + 16u + 8u * (uint32_t)(s & 1); }
static uint32_t slot_info(uint32_t room, int s) { return room + 8u + 40u * (uint32_t)(s >> 1) + 32u + 4u * (uint32_t)(s & 1); }
static int slot_used(uint32_t room, int s) { return psx_mod_read_half(slot_span(room, s) + 2u) != 0; }

/* is the slot a door inside the room? its cell if so */
static int slot_inside(uint32_t room, const Grid* g, uint32_t s, int* c, int* r) {
    if (s > 7 || !slot_used(room, (int)s)) return 0;
    const uint32_t i = slot_info(room, (int)s);
    *c = psx_mod_read_byte(i + 2u);
    *r = psx_mod_read_byte(i + 3u);
    return !cell_edge(g, *c, *r) && door_record(g, *c, *r) != 0;
}

static int room_kind(int idx) {
    const uint32_t base = psx_mod_read_word(LEVEL_ROOMS);
    if (!base || idx < 0 || idx > 31) return -1;
    return psx_mod_read_byte(base + psx_mod_read_word(base + 4u * (uint32_t)idx) + 5u);
}

/* a door: the run of door cells on a wall (as 0x8005A374 takes them), or
 * the cells inside the room with the same record. Its id: its middle cell. */
typedef struct {
    int kind, c, r, id, wall;           /* wall -1: inside the room */
    int c0, c1, r0, r1;
    int span[4];
    uint32_t rec;
} Door;
#define MAX_CELLS 4096
static Door s_doors[MAX_CELLS];

static int same_record(uint32_t a, uint32_t b) {
    if (a == b) return 1;
    for (uint32_t i = 0; i < 8; i += 2)         /* records are only 2-aligned */
        if (psx_mod_read_half(a + i) != psx_mod_read_half(b + i)) return 0;
    return 1;
}

static int list_doors(const Grid* g) {
    int n = 0;
    for (int wall = 0; wall < 4; ++wall) {
        const int len = wall < 2 ? g->w : g->d, at = wall == 1 ? g->d - 1 : wall == 3 ? g->w - 1 : 0;
        for (int i = 0; i < len && n < MAX_CELLS; ++i) {
            const uint32_t rec = wall < 2 ? door_record(g, i, at) : door_record(g, at, i);
            if (!rec) continue;
            int e = i;
            while (e + 1 < len && (wall < 2 ? door_record(g, e + 1, at) : door_record(g, at, e + 1))) ++e;
            Door* d = &s_doors[n++];
            const int mid = i + ((e + 1 - i) >> 1), half = wall < 2 ? g->w >> 1 : g->d >> 1;
            const int other = (wall < 2 ? (wall ? g->d : 0) - (g->d >> 1) : (wall == 3 ? g->w : 0) - (g->w >> 1)) * 87;
            d->kind = room_kind(psx_mod_read_half(rec));
            d->wall = wall;
            d->rec = rec;
            d->c0 = wall < 2 ? i : at; d->c1 = wall < 2 ? e : at;
            d->r0 = wall < 2 ? at : i; d->r1 = wall < 2 ? at : e;
            d->c = wall < 2 ? mid : at; d->r = wall < 2 ? at : mid;
            if (d->c > d->c1) d->c = d->c1;
            if (d->r > d->r1) d->r = d->r1;
            d->span[0] = wall < 2 ? (i - half) * 87 : other;
            d->span[1] = wall < 2 ? other : (i - half) * 87;
            d->span[2] = wall < 2 ? (e + 1 - half) * 87 : other;
            d->span[3] = wall < 2 ? other : (e + 1 - half) * 87;
            i = e;
        }
    }
    const int walls = n;
    for (int r = 1; r < g->d - 1; ++r)
        for (int c = 1; c < g->w - 1; ++c) {
            const uint32_t rec = door_record(g, c, r);
            if (!rec) continue;
            int k = 0;
            while (k < n && !same_record(s_doors[k].rec, rec)) ++k;
            if (k < walls || n == MAX_CELLS) continue;      /* part of a wall's door */
            Door* d = &s_doors[k];
            if (k == n) {
                ++n;
                d->kind = room_kind(psx_mod_read_half(rec));
                d->wall = -1;
                d->rec = rec;
                d->c0 = d->c1 = c;
                d->r0 = d->r1 = r;
            }
            if (c < d->c0) d->c0 = c;
            if (c > d->c1) d->c1 = c;
            if (r > d->r1) d->r1 = r;
        }
    for (int k = 0; k < n; ++k) {
        Door* d = &s_doors[k];
        if (d->wall < 0) {                                  /* its cell nearest the middle */
            int best = -1;
            for (int r = d->r0; r <= d->r1; ++r)
                for (int c = d->c0; c <= d->c1; ++c) {
                    const uint32_t rec = door_record(g, c, r);
                    if (!rec || !same_record(rec, d->rec)) continue;
                    const int dx = 2 * c - d->c0 - d->c1, dy = 2 * r - d->r0 - d->r1, dd = dx * dx + dy * dy;
                    if (best < 0 || dd < best) { best = dd; d->c = c; d->r = r; }
                }
            d->span[0] = cell_mid_x(g, d->c0) - 43;
            d->span[2] = cell_mid_x(g, d->c1) + 43;
            d->span[1] = d->span[3] = cell_mid_z(g, d->r);
        }
        if (d->span[1] == 0) d->span[1] = 1;                /* 0 would mean no door */
        d->id = d->r * g->w + d->c;
    }
    return n;
}

/* ---- where a match starts ---------------------------------------------------
 * The game puts the characters in fixed places, a third and a fourth stand beside
 * them, and a level's furniture may be right there. Every one keeps its place if
 * nothing is in the way, else takes the free one nearest to it. Counted from the
 * game's memory and the level's files only: the same on every PC online. */
typedef struct { int x0, z0, x1, z1; } Spot;

/* the things standing in a room: the game's own boxes (+140, turned by +26) */
static int room_things(uint32_t room, Spot* b, int max) {
    int n = 0, guard = 0;
    for (uint32_t o = psx_mod_read_word(room + 776u); o && n < max && guard < 200; o = psx_mod_read_word(o + 180u), ++guard) {
        const uint32_t kind = psx_mod_read_byte(o + 237u), flags = psx_mod_read_word(0x80068200u + 4u * kind);
        const uint32_t p = psx_mod_read_word(o + 140u);
        if (!(flags & 0xCu) || kind == 191u || kind == 193u || p < 0x80010000u || p >= 0x80800000u) continue;
        const int ox = (int16_t)psx_mod_read_half(o), oz = (int16_t)psx_mod_read_half(o + 4u);
        const double a = (double)(psx_mod_read_half(o + 26u) & 4095) * (3.14159265358979 / 2048.0), c = cos(a), s = sin(a);
        Spot t = {32767, 32767, -32767, -32767};
        for (uint32_t k = 0; k < 4u; ++k) {
            const int lx = (int16_t)psx_mod_read_half(p + (k & 1u ? 8u : 0u)), lz = (int16_t)psx_mod_read_half(p + (k & 2u ? 12u : 4u));
            const int x = ox + (int)lrint(lx * c + lz * s), z = oz + (int)lrint(lz * c - lx * s);
            if (x < t.x0) t.x0 = x;
            if (x > t.x1) t.x1 = x;
            if (z < t.z0) t.z0 = z;
            if (z > t.z1) t.z1 = z;
        }
        if (t.x1 - t.x0 > 1500 || t.z1 - t.z0 > 1500) continue;     /* no box of a thing */
        b[n++] = t;
    }
    return n;
}

static int far_from(const Spot* b, int x, int z, int r) {
    const int dx = x < b->x0 ? b->x0 - x : x > b->x1 ? x - b->x1 : 0, dz = z < b->z0 ? b->z0 - z : z > b->z1 ? z - b->z1 : 0;
    return dx * dx + dz * dz >= r * r;
}

void tj_free_places(int n) {
    static Spot things[96];
    int px[4], pz[4];
    uint32_t in[4];
    for (int i = 0; i < n && i < 4; ++i) {
        const uint32_t a = tj_actor(i), room = psx_mod_read_word(a + 216u);
        const int idx = (int8_t)psx_mod_read_byte(a + 692u), body = psx_mod_read_byte(a + 693u) & 1 ? 60 : 38;
        const int wx = (int16_t)psx_mod_read_half(a), wz = (int16_t)psx_mod_read_half(a + 4u);
        px[i] = wx; pz[i] = wz; in[i] = room;
        Grid g;
        if (!room_grid(room, &g)) continue;
        const int nt = room_things(room, things, 96), nd = list_doors(&g);
        int found = 0;
        /* a crowded room: a little closer each time */
        for (int close = 0; close < 3 && !found; ++close) {
            const int gap = 25 >> close, doors = 200 >> close, others = close ? 110 : 190;
            long best = 0x7FFFFFFF;
            for (int k = -1; k < 200 * 24; ++k) {
                const int x = k < 0 ? wx : -g.hw + 20 * (k % 200), z = k < 0 ? wz : -g.hd + 25 * (k / 200);
                if (x < body + gap - g.hw || x > g.hw - body - gap || z < body + gap - g.hd || z > g.hd - body - gap) continue;
                const long d = (long)(x - wx) * (x - wx) + 3L * (z - wz) * (z - wz);
                if (d >= best) continue;
                int ok = 1;
                /* not in a thing, nor hidden behind one */
                for (int t = 0; t < nt && ok; ++t)
                    ok = far_from(&things[t], x, z, body + gap) &&
                         (close > 1 || z < things[t].z0 || x + body <= things[t].x0 || x - body >= things[t].x1);
                for (int t = 0; t < nd && ok; ++t) {
                    const int* s = s_doors[t].span;
                    const Spot door = {s[0] < s[2] ? s[0] : s[2], s[1] < s[3] ? s[1] : s[3], s[0] < s[2] ? s[2] : s[0], s[1] < s[3] ? s[3] : s[1]};
                    ok = far_from(&door, x, z, doors);
                }
                for (int j = 0; j < i && ok; ++j)
                    ok = in[j] != room || (x - px[j]) * (x - px[j]) + (z - pz[j]) * (z - pz[j]) >= others * others;
                for (int t = 0; t < s_nsegs && ok; ++t) {
                    const WallSeg* w = &s_segs[t];
                    if (w->room != idx) continue;
                    const double dx = w->x1 - w->x0, dz = w->z1 - w->z0, ll = dx * dx + dz * dz;
                    double f = ll > 0 ? ((x - w->x0) * dx + (z - w->z0) * dz) / ll : 0;
                    f = f < 0 ? 0 : f > 1 ? 1 : f;
                    ok = hypot(x - w->x0 - f * dx, z - w->z0 - f * dz) >= w->half + body + gap;
                }
                if (!ok) continue;
                best = d;
                px[i] = x;
                pz[i] = z;
                found = 1;
                if (k < 0) break;
            }
        }
        if (found) set_pos(a, (float)g.hw, (float)g.hd, (float)px[i], (float)pz[i]);
        fprintf(stdout, "TOMJERRY: player %d starts at %d %d (wanted %d %d), %d things, %d doors%s\n",
                i + 1, px[i], pz[i], wx, wz, nt, nd, found ? "" : ", NO ROOM");
    }
    fflush(stdout);
}


/* does the level have doors the game's table cannot hold? */
static int doors_custom(void) {
    const uint32_t base = psx_mod_read_word(LEVEL_ROOMS);
    if (!base) return 0;
    int rooms = (int)(psx_mod_read_word(base) / 4u) - 1;    /* the list, one more offset, the first room */
    if (rooms > 32) rooms = 32;
    for (int i = 0; i < rooms; ++i) {
        Grid g;
        if (!grid_at(base + psx_mod_read_word(base + 4u * (uint32_t)i), &g) || g.w * g.d > MAX_CELLS) continue;
        int per[4] = {0, 0, 0, 0};
        const int n = list_doors(&g);
        for (int k = 0; k < n; ++k)
            if (s_doors[k].wall < 0 || ++per[s_doors[k].wall] > 2) return 1;
    }
    return 0;
}

static void slot_write(uint32_t room, int s, const Door* d) {
    const uint32_t sp = slot_span(room, s), in = slot_info(room, s);
    for (int i = 0; i < 4; ++i) psx_mod_write_half(sp + 2u * (uint32_t)i, (uint16_t)(int16_t)d->span[i]);
    psx_mod_write_byte(in, (uint8_t)d->kind);
    psx_mod_write_byte(in + 1u, (uint8_t)s);
    psx_mod_write_byte(in + 2u, (uint8_t)d->c);
    psx_mod_write_byte(in + 3u, (uint8_t)d->r);
}

/* a slot's cell. The game's table has a wall's second door one row (column)
 * past the far walls. */
static int slot_cell(uint32_t room, const Grid* g, int s, int* c, int* r) {
    const uint32_t i = slot_info(room, s);
    *c = psx_mod_read_byte(i + 2u);
    *r = psx_mod_read_byte(i + 3u);
    if (*c >= g->w) *c = g->w - 1;
    if (*r >= g->d) *r = g->d - 1;
    return *r * g->w + *c;
}

/* put a door into a slot and return it: one of its wall's two (the game
 * takes the way out from it), any for a door inside; never the one another
 * CPU character in the room is going to */
static int slot_load(uint32_t room, const Door* d, uint32_t actor) {
    const int from = d->wall < 0 ? 0 : 2 * d->wall, to = d->wall < 0 ? 8 : from + 2;
    for (int s = from; s < to; ++s)
        if (slot_used(room, s) && psx_mod_read_byte(slot_info(room, s) + 2u) == d->c && psx_mod_read_byte(slot_info(room, s) + 3u) == d->r) return s;
    int held = 0;
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t o = tj_actor(i);
        if (!o || o == actor || psx_mod_read_word(o + 216u) != room || psx_mod_read_byte(o + 713u) != 1) continue;
        const int mode = psx_mod_read_half(o + 746u);
        const uint32_t s = psx_mod_read_word(o + 748u);
        if ((mode == 1 || mode == 2) && s < 8) held |= 1 << s;
    }
    int pick = -1, rank = 3;
    for (int s = from; s < to; ++s) {
        Grid g;
        int c, r;
        if (held >> s & 1) continue;
        const int k = !slot_used(room, s) ? 0 : room_grid(room, &g) && slot_inside(room, &g, (uint32_t)s, &c, &r) ? 1 : 2;
        if (k < rank) { rank = k; pick = s; }
    }
    if (pick < 0) pick = from;
    slot_write(room, pick, d);
    return pick;
}

/* The table itself: the game's writes a wall's third door over its first
 * two. The same table, with the first two of each wall. */
static int room_doors_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t room = cpu->gpr[4];
    Grid g;
    if (!room_grid(room, &g) || g.w * g.d > MAX_CELLS) return 0;
    const int n = list_doors(&g);
    int per[4] = {0, 0, 0, 0}, over = 0;
    for (int k = 0; k < n; ++k) if (s_doors[k].wall >= 0) over |= ++per[s_doors[k].wall] > 2;
    if (!over) return 0;
    for (uint32_t i = 0; i < 160; i += 4) psx_mod_write_word(room + 8u + i, 0);
    for (int wall = 0; wall < 4; ++wall) {
        const uint32_t e = room + 8u + 40u * (uint32_t)wall;
        const int x0 = wall == 3 ? g.hw : -g.hw, x1 = wall == 2 ? -g.hw : g.hw;
        const int z0 = wall == 1 ? g.hd : -g.hd, z1 = wall == 0 ? -g.hd : g.hd;
        psx_mod_write_half(e + (wall < 2 ? 4u : 0u), (uint16_t)(int16_t)(wall & 1 ? -4096 : 4096));
        psx_mod_write_half(e + 8u, (uint16_t)(int16_t)x0);
        psx_mod_write_half(e + 10u, (uint16_t)(int16_t)z0);
        psx_mod_write_half(e + 12u, (uint16_t)(int16_t)x1);
        psx_mod_write_half(e + 14u, (uint16_t)(int16_t)z1);
        psx_mod_write_word(e + 32u, 0xFFFFFFFFu);
        psx_mod_write_word(e + 36u, 0xFFFFFFFFu);
        per[wall] = 0;
    }
    for (int k = 0; k < n; ++k) {
        const int wall = s_doors[k].wall;
        if (wall >= 0 && per[wall] < 2) { slot_write(room, 2 * wall + per[wall], &s_doors[k]); ++per[wall]; }
    }
    return 1;
}

/* What each CPU character knows: by room kind and door, the room it leads
 * to (-1: never taken), and the door it came in by. */
static struct { int8_t leads[16][MAX_CELLS]; int came_kind, came; } s_know[5];   /* four players, and any other */
static uint32_t s_dice = 0x2545F491u;

static int know_slot(uint32_t a) {
    const int i = door_slot(a);
    return i < 0 || i > 3 ? 4 : i;
}

static int dice(int n) {
    s_dice ^= s_dice << 13; s_dice ^= s_dice >> 17; s_dice ^= s_dice << 5;
    return (int)(s_dice % (uint32_t)n);
}

static int cpu_reset_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const int i = know_slot(cpu->gpr[4]);
    memset(s_know[i].leads, -1, sizeof s_know[i].leads);
    s_know[i].came_kind = s_know[i].came = -1;
    return 0;
}

/* the room's doors, for a choice: 0 if the game's own code is to choose */
static int cpu_doors(uint32_t a, uint32_t* room, int* kind) {
    Grid g;
    *room = psx_mod_read_word(a + 216u);
    *kind = psx_mod_read_byte(a + 692u) & 15;
    if (!doors_custom() || !room_grid(*room, &g) || g.w * g.d > MAX_CELLS) return 0;
    return list_doors(&g);
}

static int s_pool[MAX_CELLS];

/* any door but the one it came in by and those to a room not wanted */
static int choose_any(int who, int kind, int n, int avoid) {
    int m = 0, came = -1;
    for (int k = 0; k < n; ++k) {
        if (s_know[who].came_kind == kind && s_doors[k].id == s_know[who].came) { came = k; continue; }
        if (s_doors[k].kind != avoid) s_pool[m++] = k;
    }
    return m ? s_pool[dice(m)] : came >= 0 ? came : dice(n);
}

static int choose_new(int who, int kind, int n) {
    int m = 0;
    for (int k = 0; k < n; ++k) if (s_know[who].leads[kind][s_doors[k].id] < 0) s_pool[m++] = k;
    return m ? s_pool[dice(m)] : -1;
}

/* the way it knows to a room, through at most depth rooms between; any of
 * the doors that start the shortest one */
static int choose_path(int who, int kind, int n, int want, int depth) {
    int dist[16], m = 0, best = 99;
    if (want < 0 || want > 15) return -1;
    uint16_t next[16] = {0};
    for (int i = 0; i < 16; ++i) {
        dist[i] = i == want ? 0 : 99;
        for (int c = 0; c < MAX_CELLS; ++c) {
            const int to = s_know[who].leads[i][c];
            if (to >= 0 && to < 16) next[i] |= (uint16_t)(1u << to);
        }
    }
    for (int pass = 0; pass < 16; ++pass)
        for (int i = 0; i < 16; ++i)
            for (int j = 0; j < 16; ++j)
                if ((next[i] >> j & 1) && dist[j] + 1 < dist[i]) dist[i] = dist[j] + 1;
    for (int k = 0; k < n; ++k) {
        const int to = s_know[who].leads[kind][s_doors[k].id];
        if (to < 0 || to > 15 || dist[to] > depth || dist[to] > best) continue;
        if (dist[to] < best) { best = dist[to]; m = 0; }
        s_pool[m++] = k;
    }
    return m ? s_pool[dice(m)] : -1;
}

static int cpu_any_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    uint32_t room;
    int kind;
    const int n = cpu_doors(a, &room, &kind);
    if (!n) return 0;
    cpu->gpr[2] = slot_info(room, slot_load(room, &s_doors[choose_any(know_slot(a), kind, n, (int)(cpu->gpr[5] & 0xFF))], a));
    return 1;
}

static int cpu_new_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    uint32_t room;
    int kind;
    const int n = cpu_doors(a, &room, &kind);
    if (!n) return 0;
    const int k = choose_new(know_slot(a), kind, n);
    cpu->gpr[2] = k < 0 ? 8u : (uint32_t)slot_load(room, &s_doors[k], a);
    return 1;
}

static int cpu_path_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    uint32_t room;
    int kind;
    const int n = cpu_doors(a, &room, &kind);
    if (!n) return 0;
    const int k = choose_path(know_slot(a), kind, n, (int)cpu->gpr[6], (int)cpu->gpr[7]);
    cpu->gpr[2] = k < 0 ? 8u : (uint32_t)slot_load(room, &s_doors[k], a);
    return 1;
}

/* Chasing into a room: any of the doors leading there; else the way it
 * knows, else a door never taken, else any. */
static int cpu_to_room_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    const int want = (int)cpu->gpr[5], who = know_slot(a);
    uint32_t room;
    int kind, m = 0;
    const int n = cpu_doors(a, &room, &kind);
    if (!n) return 0;
    for (int k = 0; k < n; ++k) if (s_doors[k].kind == want) s_pool[m++] = k;
    int k = m ? s_pool[dice(m)] : choose_path(who, kind, n, want, (int)psx_mod_read_word(a + 932u));
    if (k < 0) k = choose_new(who, kind, n);
    if (k < 0) k = choose_any(who, kind, n, 15);
    cpu->gpr[2] = slot_info(room, slot_load(room, &s_doors[k], a));
    return 1;
}

/* Running away (as 0x800587DC): the nearest door that is not towards the
 * other character; if all are, the one least so. */
static int cpu_flee_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4], o = psx_mod_read_word(a + 900u);
    uint32_t room;
    int kind, pick = 0;
    const int n = cpu_doors(a, &room, &kind);
    if (!n || !o) return 0;
    const float px = (float)(int16_t)psx_mod_read_half(a + 720u), pz = (float)(int16_t)psx_mod_read_half(a + 724u);
    const float ox = (float)(int16_t)psx_mod_read_half(o + 720u) - px, oz = (float)(int16_t)psx_mod_read_half(o + 724u) - pz;
    const float ol = sqrtf(ox * ox + oz * oz) + 1e-3f;
    float bt = 2.0f, bd = 1e30f;
    for (int k = 0; k < n; ++k) {
        const float dx = (float)(s_doors[k].span[0] + s_doors[k].span[2]) * 0.5f - px;
        const float dz = (float)(s_doors[k].span[1] + s_doors[k].span[3]) * 0.5f - pz;
        const float dl = sqrtf(dx * dx + dz * dz) + 1e-3f, t = (dx * ox + dz * oz) / (dl * ol);
        if ((bt >= 0 && t <= bt) || (t < 0 && dl < bd)) { bt = t; bd = dl; pick = k; }
    }
    cpu->gpr[2] = slot_info(room, slot_load(room, &s_doors[pick], a));
    return 1;
}

/* Going through: the game moves the goal one cell out of the wall, and the
 * door is taken 100 units short of it, so about on the door. Inside a room:
 * one cell past the door, the way it is walking. The game still adds its
 * own step for the slot's wall: taken off here first. */
static int cpu_through_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4], room = psx_mod_read_word(a + 216u), s = psx_mod_read_word(a + 748u);
    Grid g;
    int c, r;
    if (!room_grid(room, &g) || !slot_inside(room, &g, s, &c, &r)) return 0;
    static const int kOut[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    const int px = (int16_t)psx_mod_read_half(a + 720u), pz = (int16_t)psx_mod_read_half(a + 724u);
    const int dx = cell_mid_x(&g, c) - px, dz = cell_mid_z(&g, r) - pz;
    int gc = c, gr = r, best = -0x7FFFFFFF;
    for (int i = 0; i < 4; ++i) {
        const int t = dx * kOut[i][0] + dz * kOut[i][1];
        if (t > best && cell_free(&g, c + kOut[i][0], r + kOut[i][1])) {
            best = t;
            gc = c + kOut[i][0];
            gr = r + kOut[i][1];
        }
    }
    const int* o = kOut[s >> 1];
    psx_mod_write_half(a + 752u, (uint16_t)(int16_t)(gc - o[0]));
    psx_mod_write_half(a + 754u, (uint16_t)(int16_t)(gr - o[1]));
    psx_mod_write_half(a + 756u, (uint16_t)(int16_t)(cell_mid_x(&g, gc) - 87 * o[0]));
    psx_mod_write_half(a + 760u, (uint16_t)(int16_t)(cell_mid_z(&g, gr) - 87 * o[1]));
    return 0;
}

/* the cell, in the room it goes to, that the door it is taking names */
static int s_exit_cell = -1;
static uint32_t s_exit_actor;

static int cpu_change_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4], room = psx_mod_read_word(a + 216u), s = psx_mod_read_word(a + 748u);
    Grid g;
    s_exit_cell = -1;
    if (!room_grid(room, &g) || s > 7 || !slot_used(room, (int)s)) return 0;
    const uint32_t i = slot_info(room, (int)s);
    int c, r;
    (void)slot_cell(room, &g, (int)s, &c, &r);
    const uint32_t rec = door_record(&g, c, r);
    if (!rec || r * g.w + c >= MAX_CELLS) return 0;
    s_exit_cell = psx_mod_read_half(rec + 2u);
    s_exit_actor = a;
    s_know[know_slot(a)].leads[psx_mod_read_byte(a + 692u) & 15][r * g.w + c] = (int8_t)psx_mod_read_byte(i);
    return 0;
}

static int cpu_exit_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t room = cpu->gpr[4];
    const int cell = s_exit_cell;
    Grid g;
    s_exit_cell = -1;
    if (cell < 0 || !doors_custom() || !room_grid(room, &g) || g.w * g.d > MAX_CELLS) return 0;
    const int c = cell % g.w, r = cell / g.w, n = list_doors(&g);
    const uint32_t rec = door_record(&g, c, r);
    if (!rec) return 0;
    int k = 0;                                              /* the run of cells it is in, or the same record */
    while (k < n && !(c >= s_doors[k].c0 && c <= s_doors[k].c1 && r >= s_doors[k].r0 && r <= s_doors[k].r1 &&
                      (s_doors[k].wall >= 0 || same_record(rec, s_doors[k].rec)))) ++k;
    if (k == n) for (k = 0; k < n && !same_record(rec, s_doors[k].rec);) ++k;
    if (k == n) return 0;
    cpu->gpr[2] = slot_info(room, slot_load(room, &s_doors[k], s_exit_actor));
    return 1;
}

/* the cell beside a door where characters come out: its record's x,z */
static void door_out(const Grid* g, int c, int r, int* oc, int* orow) {
    const uint32_t rec = door_record(g, c, r);
    int x = ((int16_t)psx_mod_read_half(rec + 4u) + g->hw) / 87, z = ((int16_t)psx_mod_read_half(rec + 6u) + g->hd) / 87;
    if (x < 0 || x >= g->w) x = c;
    if (z < 0 || z >= g->d) z = r;
    *oc = x;
    *orow = z;
}

/* Coming out of a door inside a room: on the door's cell, facing the cell
 * beside it. The same fields as the game's own, which puts it a step
 * outside the wall, facing in. */
static int cpu_place_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4], slot = cpu->gpr[5], room = psx_mod_read_word(a + 216u);
    Grid g;
    int c, r, oc, orow;
    if (!slot || !room_grid(room, &g)) return 0;
    const uint32_t s = psx_mod_read_byte(slot + 1u);
    if (!slot_inside(room, &g, s, &c, &r) || slot_info(room, (int)s) != slot) return 0;
    door_out(&g, c, r, &oc, &orow);
    const int dc = oc - c, dr = orow - r;
    int angle, fx = 0, fz = 0;
    if (abs(dc) > abs(dr)) { fx = dc > 0 ? 4096 : -4096; angle = dc > 0 ? 3072 : 1024; }
    else { fz = dr > 0 ? 4096 : -4096; angle = dr > 0 ? 2048 : 0; }
    const uint16_t x = (uint16_t)(int16_t)cell_mid_x(&g, c), z = (uint16_t)(int16_t)cell_mid_z(&g, r);
    psx_mod_write_word(a + 904u, 101);
    psx_mod_write_word(a + 808u, 2);
    psx_mod_write_half(a + 746u, 1);
    psx_mod_write_word(a + 748u, s);
    psx_mod_write_half(a + 752u, (uint16_t)c);
    psx_mod_write_half(a + 754u, (uint16_t)r);
    psx_mod_write_half(a + 756u, x);
    psx_mod_write_half(a + 758u, 0);
    psx_mod_write_half(a + 760u, z);
    psx_mod_write_half(a + 728u, 0);
    psx_mod_write_half(a + 730u, (uint16_t)angle);
    psx_mod_write_half(a + 732u, 0);
    psx_mod_write_half(a + 736u, (uint16_t)(int16_t)fx);
    psx_mod_write_half(a + 738u, 0);
    psx_mod_write_half(a + 740u, (uint16_t)(int16_t)fz);
    psx_mod_write_word(a + 320u, cell_addr(&g, c, r));
    psx_mod_write_byte(a + 716u, 0);
    psx_mod_write_byte(a + 717u, 0);
    psx_mod_write_byte(a + 718u, (uint8_t)c);
    psx_mod_write_byte(a + 719u, (uint8_t)r);
    psx_mod_write_half(a + 720u, x);
    psx_mod_write_half(a + 722u, 0);
    psx_mod_write_half(a + 724u, z);
    psx_mod_write_half(a, x);
    psx_mod_write_half(a + 2u, 0);
    psx_mod_write_half(a + 4u, z);
    psx_mod_write_half(a + 24u, 0);
    psx_mod_write_half(a + 26u, (uint16_t)(int16_t)(angle > 2048 ? angle - 4096 : angle));
    psx_mod_write_half(a + 28u, 0);
    psx_mod_write_word(a + 32u, 0);
    return 1;
}

/* Walking in: to the cell beside the door. The game's own aims two cells
 * away from the slot's wall. (State 2, which it leaves, has nothing to
 * undo: its table entry +44 is 0.) */
static int cpu_enter_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4], room = psx_mod_read_word(a + 216u), s = psx_mod_read_word(a + 748u);
    Grid g;
    int c, r, oc, orow;
    if (!room_grid(room, &g)) return 0;
    if (s < 8) {
        const int who = know_slot(a);
        s_know[who].came_kind = psx_mod_read_byte(a + 692u) & 15;
        s_know[who].came = slot_cell(room, &g, (int)s, &c, &r);
    }
    if (psx_mod_read_word(a + 808u) != 2 || !slot_inside(room, &g, s, &c, &r)) return 0;
    door_out(&g, c, r, &oc, &orow);
    psx_mod_write_byte(a + 777u, 0xFF);
    psx_mod_write_byte(a + 765u, 0xFF);
    psx_mod_write_half(a + 746u, 3);
    psx_mod_write_byte(a + 776u, 0);
    psx_mod_write_byte(a + 764u, 0);
    psx_mod_write_half(a + 780u, 0);
    psx_mod_write_half(a + 768u, 0);
    psx_mod_write_word(a + 808u, cpu->gpr[5]);
    psx_mod_write_word(a + 748u, 0);
    psx_mod_write_byte(a + 795u, (uint8_t)s);       /* the door it came by: not the next one it picks */
    psx_mod_write_half(a + 752u, (uint16_t)oc);
    psx_mod_write_half(a + 754u, (uint16_t)orow);
    psx_mod_write_half(a + 756u, (uint16_t)(int16_t)cell_mid_x(&g, oc));
    psx_mod_write_half(a + 758u, 0);
    psx_mod_write_half(a + 760u, (uint16_t)(int16_t)cell_mid_z(&g, orow));
    cpu->gpr[2] = 1;
    return 1;
}

/* What the CPU sees: the game's 0x8005AA38(a0 actor, a1 -> s16 x, _, z of
 * a point: its target's spot, or where it is going) tells whether the
 * straight line from the actor (+720/+724) to the point is clear of the
 * furniture that blocks the view (the table and such: the boxes of the
 * room's objects whose kind has flag 0x8000), returning 1 if so, 0 if not.
 * A wall of pieces blocks it the same way: the CPU sees no one behind it,
 * so it neither throws nor swings at them, and goes round as it does
 * round a table. */
#define FN_SIGHT 0x8005AA38u
static int sight_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_nsegs) return 0;
    const uint32_t a = cpu->gpr[4], p = cpu->gpr[5];
    if (!a || !p) return 0;
    const int room = (int8_t)psx_mod_read_byte(a + 692u);
    const float ax = (float)(int16_t)psx_mod_read_half(a + ACT_MOVE + 4u), az = (float)(int16_t)psx_mod_read_half(a + ACT_MOVE + 8u);
    const float tx = (float)(int16_t)psx_mod_read_half(p), tz = (float)(int16_t)psx_mod_read_half(p + 4u);
    for (int i = 0; i < s_nsegs; ++i) {
        const WallSeg* g = &s_segs[i];
        if (g->room != room) continue;
        if (g->surf == WATER_SIDE) continue;
        if (g->surf >= 0) {     /* a raised edge hides only what is past it and higher up */
            if (seg_seg(ax, az, tx, tz, g->x0, g->z0, g->x1, g->z1) > 0) continue;
            const int slot = tj_actor_slot(a) < 0 ? 1 : tj_actor_slot(a);
            seg_for(slot, a);
            const int stops = seg_stops(g, 0.5f * (g->x0 + g->x1), 0.5f * (g->z0 + g->z1));
            seg_for_none();
            if (!stops) continue;
            cpu->gpr[2] = 0;
            return 1;
        }
        if (seg_seg(ax, az, tx, tz, g->x0, g->z0, g->x1, g->z1) < g->half) {
            cpu->gpr[2] = 0;        /* not seen: the game's own answer skipped */
            return 1;
        }
    }
    return 0;
}

static int break_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (s_hit.obj && cpu->gpr[4] == s_hit.obj) hit_restore();
    return 0;
}

static void lifts_frame(void) {
    ++s_frame;
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t a = tj_actor(i);
        if (!a) continue;
        const int fresh = s_lift[i].obj != a;
        s_lift[i].obj = a;
        lift_step(&s_lift[i], (int8_t)psx_mod_read_byte(a + 692u), (float)(int16_t)psx_mod_read_half(a),
                  (float)(int16_t)psx_mod_read_half(a + 4u), fresh, 1e9f);
    }
}

/* 0x80042D54(object) sets up an object's matrix (camera +128) from its
 * angles and position; what it draws then composes it with the view's
 * (camera +72) into camera +160 and loads that (0x8001FC2C the
 * translation, then the rotation from the same place). The first tells
 * what is being drawn, the second raises it. */
#define FN_OBJ_POS   0x80042D54u
#define FN_SET_TRANS 0x8001FC2Cu
#define FN_CONTACT   0x80045468u
#define KIND_SHADOW  183u
static struct { int on, flat, world, slot; float h, gx, gz; } s_raise;
/* how much the matrix of someone's hand (actor + 592 + 32 * view) was raised
 * when it was drawn in its own view */
static int32_t s_hand[4][3];

static Lift* lift_of(uint32_t o, int make) {
    for (int i = 0; i < tj_players(); ++i)
        if (s_lift[i].obj == o) return &s_lift[i];
    if (!is_loose(o)) return NULL;
    if (!make) {
        for (int i = 0; i < 64; ++i)
            if (s_olift[i].obj == o) return s_frame - s_olift[i].frame <= 2u ? &s_olift[i] : NULL;
        return NULL;
    }
    const uint32_t view = psx_mod_read_word(VIEWS + 4u * (uint32_t)s_view);
    return view ? obj_lift(o, (int8_t)psx_mod_read_byte(view + 692u)) : NULL;
}

static int slope_pos_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    s_raise.on = 0;
    s_raise.slot = -1;
    const uint32_t o = cpu->gpr[4];
    for (int i = 0; i < tj_players(); ++i)
        if (i == s_view + 2 * g_tj_pass && o == tj_actor(i)) {
            s_raise.slot = i;
            memset(s_hand[i], 0, sizeof s_hand[i]);
        }
    if (!s_nsurfs) return 0;
    const int shadow = psx_mod_read_byte(o + 237u) == KIND_SHADOW;
    const uint32_t who = shadow ? psx_mod_read_word(o + 240u) : o;
    if (!who) return 0;
    const Lift* l = lift_of(who, 1);
    if (!l) return 0;
    s_raise.flat = shadow || psx_mod_read_word(o + 184u) == 0x8003F870u;   /* lies on the ground */
    s_raise.world = shadow;
    s_raise.h = l->h;
    s_raise.gx = s_raise.gz = 0;
    if (s_raise.flat) {
        ground(l->room, l->x, l->z, l->h, -1, &s_raise.h, &s_raise.gx, &s_raise.gz);
        if (s_raise.h <= 0) return 0;
        s_raise.h += 1.5f;
        if (shadow) s_raise.h -= s_raise.gx * l->x + s_raise.gz * l->z;    /* drawn in room coordinates */
    } else if (l->h <= 0) return 0;
    s_raise.on = 1;
    return 0;
}

static int slope_trans_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_raise.on) return 0;
    const uint32_t cam = psx_mod_read_word(CAMERA_PTR), m = cam + 160u;
    if (cpu->gpr[4] != m) return 0;
    s_raise.on = 0;
    for (uint32_t r = 0; r < 3u; ++r) {
        const float up = (float)(int16_t)psx_mod_read_half(cam + 72u + 6u * r + 2u) / 4096.0f;
        const uint32_t t = m + 20u + 4u * r;
        const int32_t by = (int32_t)lrintf(up * s_raise.h);
        psx_mod_write_word(t, (uint32_t)((int32_t)psx_mod_read_word(t) - by));
        if (s_raise.slot >= 0) s_hand[s_raise.slot][r] = by;
        if (!s_raise.flat) continue;
        for (uint32_t k = 0; k < 3u; ++k) {
            float ox = k == 0 ? 4096.0f : 0, oz = k == 2 ? 4096.0f : 0;
            if (!s_raise.world) {
                ox = (float)(int16_t)psx_mod_read_half(cam + 128u + 2u * k);
                oz = (float)(int16_t)psx_mod_read_half(cam + 128u + 12u + 2u * k);
            }
            const uint32_t e = m + 6u * r + 2u * k;
            psx_mod_write_half(e, (uint16_t)(int16_t)lrintf((float)(int16_t)psx_mod_read_half(e) - up * (s_raise.gx * ox + s_raise.gz * oz)));
        }
    }
    return 0;
}

/* 0x8004C7AC: an actor (a0) lets go of what it holds (+368). The game takes
 * the place from the matrix the hand was drawn with; the raise is taken out,
 * so that the place is, as in the game, the one over a flat floor, and the
 * object's own height (obj_lift) starts from the actor's. */
static int release_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t who = tj_actor(i);
        if (!who || who != cpu->gpr[4]) continue;
        for (uint32_t r = 0; r < 3u; ++r) {
            const uint32_t m = who + 612u + 32u * (uint32_t)(i & 1) + 4u * r;
            psx_mod_write_word(m, (uint32_t)((int32_t)psx_mod_read_word(m) + s_hand[i][r]));
            s_hand[i][r] = 0;
        }
        const uint32_t o = psx_mod_read_word(who + 368u);
        s_rel[i].obj = s_nsurfs ? o : 0;
        s_rel[i].frame = s_frame;
        s_rel[i].h = s_lift[i].h;
        for (int n = 0; n < 64; ++n)
            if (o && s_olift[n].obj == o) s_olift[n].frame = s_frame - 100u;
    }
    return 0;
}


/* The shadow under a character or an object (0x80052874, a0 the shadow, its
 * owner at +240): a half transparent square on the ground, drawn by the game
 * without depth, which shows through walls and platforms of pieces. In
 * levels with pieces it is drawn here: laid on the surface, depth tested. */
#define FN_SHADOW  0x80052874u
#define SHADOW_OT  0x8006B6B0u
#define SPRITES    0x8006B0F0u   /* their frames; the shadow's at +2128 */
static int shadow_filter(struct CPUState* cpu, uint32_t address) {
    if (s_on) view_columns();
    (void)address;
    if (tj_shadow_hidden(cpu->gpr[4])) return 1;
    if (!s_npieces || !s_on || !psx_mod_native_supported()) return 0;
    const uint32_t o = psx_mod_read_word(cpu->gpr[4] + 240u);
    const uint32_t view = psx_mod_read_word(VIEWS + 4u * (uint32_t)s_view);
    if (!o || !view) return 0;
    const float x = (float)(int16_t)psx_mod_read_half(o), z = (float)(int16_t)psx_mod_read_half(o + 4u);
    int size = psx_mod_read_byte(o + 244u) + (int16_t)psx_mod_read_half(o + 2u) / 10;
    if (size < 20) size = 20;
    const float half = (float)(size >> 1);
    const Lift* l = lift_of(o, 1);
    float h = 0, gx = 0, gz = 0;
    ground((int8_t)psx_mod_read_byte(view + 692u), x, z, l ? l->h : 1e9f, -1, &h, &gx, &gz);
    const uint32_t m = psx_mod_read_word(CAMERA_PTR) + 72u;
    int64_t r[9];
    for (uint32_t k = 0; k < 9u; ++k) r[k] = (int16_t)psx_mod_read_half(m + 2u * k);
    const uint32_t* c = cpu->gte_ctrl;
    const Cam cam = {r, (int32_t)psx_mod_read_word(m + 20u), (int32_t)psx_mod_read_word(m + 24u), (int32_t)psx_mod_read_word(m + 28u),
                     (float)(int32_t)c[24] / 65536.0f, (float)(int32_t)c[25] / 65536.0f, (float)(c[26] & 0xFFFFu), psx_mod_gte_x_scale()};
    const uint32_t f = psx_mod_read_word(SPRITES) + 2128u;
    const uint32_t tx = psx_mod_read_half(f), ty = psx_mod_read_half(f + 2u), cx = psx_mod_read_half(f + 4u), cy = psx_mod_read_half(f + 6u);
    const uint32_t sh = (2u - psx_mod_read_half(f + 12u)) & 31u;
    const uint32_t u0 = (tx & 0x3Fu) << sh, v0 = ty & 0xFFu;
    const uint32_t u1 = u0 + ((uint32_t)psx_mod_read_half(f + 8u) << sh), v1 = v0 + psx_mod_read_half(f + 10u) - 1u;
    PSXModNativePoly p;
    memset(&p, 0, sizeof p);
    p.code = 0x2E;
    p.nverts = 4;
    p.tpage = (uint16_t)(((ty & 0x100u) >> 4) | ((tx & 0x3FFu) >> 6));
    p.clut = (uint16_t)((cy << 6) | ((cx >> 4) & 0x3Fu));
    p.zbias = s_actor_bias - 6.0f;      /* just over the surface (draw_pieces) */
    for (int k = 0; k < 4; ++k) {
        const float dx = (k & 1) ? half : -half, dz = (k & 2) ? half : -half;
        const float w[3] = {x + dx, -(h + gx * dx + gz * dz) - (h > 0 ? 1.0f : 0.0f), z + dz};
        const Vtx v = project_f(&cam, w);
        if (v.z < NEAR_Z) return 1;
        p.v[k].x = v.sx;
        p.v[k].y = v.sy;
        p.v[k].z = v.z;
        p.v[k].u = (uint8_t)((k & 1) ? u1 : u0);
        p.v[k].v = (uint8_t)((k & 2) ? v1 : v0);
        p.v[k].color = 0x808080u;
    }
    const uint32_t prim = psx_mod_read_word(PRIM_PTR);
    psx_mod_write_word(PRIM_PTR, link_poly(prim, psx_mod_read_word(SHADOW_OT) + 4u, &p));
    return 1;
}

/* What is spilt on the floor (+232: 8) is a round blot, but the game's test takes the square
 * round it and the square round the whole character: near a corner one slipped on it a good
 * step away. Here the feet have to be on the blot: the ellipse in its square (the corners as
 * the game has them, turned), and a little for the feet. */
#define CORNERS     144u             /* 4 of 8 bytes: s16 x, y, z from the thing's place */
#define CORNER_WAY  0x8003BF34u      /* u16 x 4: in this order they go round */
#define FEET        20.0f
static int beside_puddle(uint32_t what, uint32_t who) {
    if (!(psx_mod_read_word(what + 232u) & 8u) || tj_actor_slot(who) < 0) return 0;
    const uint32_t kind = psx_mod_read_byte(what + 237u);
    if (kind != 5u && kind != 7u && kind != 24u && kind != 48u) return 0;
    float x[4], z[4], mx = 0, mz = 0;
    for (uint32_t i = 0; i < 4u; ++i) {
        const uint32_t c = what + CORNERS + 8u * (psx_mod_read_half(CORNER_WAY + 2u * i) & 3u);
        x[i] = (float)(int16_t)psx_mod_read_half(c); z[i] = (float)(int16_t)psx_mod_read_half(c + 4u);
        mx += 0.25f * x[i]; mz += 0.25f * z[i];
    }
    const float px = (float)((int16_t)psx_mod_read_half(who) - (int16_t)psx_mod_read_half(what)) - mx;
    const float pz = (float)((int16_t)psx_mod_read_half(who + 4u) - (int16_t)psx_mod_read_half(what + 4u)) - mz;
    float far2 = 0;
    for (int k = 0; k < 2; ++k) {
        const float ex = 0.5f * (x[k + 1] - x[k]), ez = 0.5f * (z[k + 1] - z[k]), l = sqrtf(ex * ex + ez * ez);
        if (l < 1.0f) return 0;
        const float a = (px * ex + pz * ez) / (l * (l + FEET));
        far2 += a * a;
    }
    return far2 > 1.0f;
}

/* 0x80045468(a, b, ..): do two objects touch? Not when one is well above
 * the other */
static int contact_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    /* class 148 (no model of the game has it): ladders, posters and the like
     * from the level's folder, which have no body (tomjerry_memory.c) */
    if (psx_mod_read_byte(cpu->gpr[4] + 237u) == 148 || psx_mod_read_byte(cpu->gpr[5] + 237u) == 148) {
        cpu->gpr[2] = 0;
        return 1;
    }
    if (tj_trap_spares(cpu->gpr[4], cpu->gpr[5])) { cpu->gpr[2] = 0; return 1; }
    if (beside_puddle(cpu->gpr[4], cpu->gpr[5]) || beside_puddle(cpu->gpr[5], cpu->gpr[4])) { cpu->gpr[2] = 0; return 1; }
    const int near = tj_blow_near(cpu->gpr[4], cpu->gpr[5]);
    if (near) cpu->gpr[2] = 1;
    if (!s_nsurfs) return near;
    const Lift* a = lift_of(cpu->gpr[4], 0);
    const Lift* b = lift_of(cpu->gpr[5], 0);
    if (!a || !b) return near;
    /* the game's test is flat: what flies far over a head does not touch it */
    const float ya = is_loose(a->obj) && tj_actor_slot(a->obj) < 0 ? a->h - (float)obj_y(a->obj) : a->h;
    const float yb = is_loose(b->obj) && tj_actor_slot(b->obj) < 0 ? b->h - (float)obj_y(b->obj) : b->h;
    if (fabsf(a->h - b->h) < 90.0f && fabsf(ya - yb) < 260.0f) return near;
    cpu->gpr[2] = 0;
    return 1;
}

/* The camera's limits are this screen's (its width): only what is drawn sees
 * them. The game goes on with its own camera (it follows from where it was),
 * so the game is the same whatever the screen -- online, each PC its own. */
typedef struct { int on; uint16_t logic, shown; uint32_t hand[4]; } CamKeep;
/* Drawing leaves each character's matrix as that view's camera sees it (+592, 32
 * bytes a view), and the game takes from it where a thing let go or thrown
 * starts (0x8004C80C), its own camera put back: so the matrix goes back too. */
#define ACTOR_SEEN_X(who, view) ((who) + 612u + 32u * (view))
#define NOT_DRAWN 0x7FFF7FFFu
/* a camera's x in that matrix: the picture is 512 wide for a 320 screen, and
 * 0x80040DC8 stretches it so, with this rounding */
static int32_t cam_seen_x(int16_t x) {
    return psx_mod_read_half(0x800653E8u) == 512u ? (int32_t)x * 512 / 320 : x;
}
static CamKeep s_cam_keep[2];

static int camera_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    hit_restore();
    const int own = s_nwalls || s_nsurfs;               /* walls or floors of pieces in the level */
    const int idx = (int16_t)(cpu->gpr[4] & 0xFFFFu);
    if (idx == 0 || idx == 1) s_view = idx;
    /* once a frame, after the game moved everyone and before anything is
     * drawn: the characters out of the walls */
    if (own && idx == 0 && !g_tj_pass)
        for (int i = 0; i < tj_players(); ++i) pieces_collide(cpu, tj_actor(i), i);
    if (own && idx == 0 && !g_tj_pass && (cpu->gpr[31] & 0x1FFFFFFFu) == 0x00040D94u) lifts_frame();   /* the camera's own call: once a frame */
    if (idx < 0 || idx > 1) return 0;
    const uint32_t view = psx_mod_read_word(VIEWS + 4u * (uint32_t)idx);
    if (!view) return 0;
    const int room = (int8_t)psx_mod_read_byte(view + 692u);
    const uint32_t rm = room_of(cpu, (uint32_t)room);
    if (!rm) return 0;
    const uint32_t grid = psx_mod_read_word(rm);
    const int w = psx_mod_read_half(grid), d = psx_mod_read_half(grid + 2u);
    const float hw = (float)((w * 87) >> 1), hd = (float)((d * 87) >> 1);
    /* the margin is for 4:3; a wider screen sees more */
    const float xs = psx_mod_gte_x_scale();
    const float wide = 1.0f + (float)psx_mod_widescreen_x_margin() / 256.0f;     /* (native wide does not squeeze: xs is 1) */
    const float m0 = (float)cam_margin(d) * wide / (xs > 0.05f ? xs : 1.0f) * tj_view_share();
    const uint32_t cam = CAMERAS + 32u * (uint32_t)idx;
    const float zc = -(float)(int16_t)psx_mod_read_half(cam + 12u);  /* the camera's depth */
    /* The close-up (caught in a trap, slipped, ..): the game's margins are for the camera
     * where it always stands. Closer it sees less, so it may go further to the sides; kept
     * within them a wide screen's camera went up to the middle of the room, and whoever was
     * hurt was not in the picture. (1: where it always stands.) */
    const float zn = -((float)cam_far(d) + (float)((d * 87) >> 1));
    const float close = zn < hd ? fminf(1.0f, fmaxf(0.2f, (hd - zc) / (hd - zn))) : 1.0f;
    const int closer = close < 0.98f;
    if (w < 13 && !closer) return 0;                    /* the game centres small rooms */
    const float ax = (float)(int16_t)psx_mod_read_half(view), az = (float)(int16_t)psx_mod_read_half(view + 4u);
    const float m = m0 * close;
    float lo = -hw + m, hi = hw - m;                    /* the camera's x range (world): no black past the end walls */
    for (int k = 0; k < s_nwalls; ++k) {
        const Wall* wl = &s_walls[k];
        int right;
        if (wl->surf != -1 || wl->room != room || !wall_closes(wl, hd, ax, az, &right)) continue;
        /* the tightest of its points: what the camera sees at a depth grows
         * with the distance, m at the back of the room */
        for (int i = wl->first; i <= wl->last + 1; ++i) {
            const WallSeg* g = &s_segs[i <= wl->last ? i : wl->last];
            const float px = i <= wl->last ? g->x0 : g->x1, pz = i <= wl->last ? g->z0 : g->z1;
            if (pz < -hd || pz > hd) continue;
            const float see = m * (pz - zc) / (hd - zc);
            if (right) hi = fminf(hi, px - wl->half - see);
            else lo = fmaxf(lo, px + wl->half + see);
        }
    }
    const float game_x = -(float)(int16_t)psx_mod_read_half(cam + 8u);
    float cx = game_x;
    /* the game's own stops short of the room's ends as when it stands far (at 0 in a small
     * room): the closer, the more it goes to the character itself */
    if (closer) cx += (ax - cx) * fminf(1.0f, (1.0f - close) * 3.5f);
    float nx = lo > hi ? 0.5f * (lo + hi) : fminf(fmaxf(cx, lo), hi);
    if (closer) {                                       /* and whoever it is about is in it, whatever the walls */
        const float see = fmaxf(0.0f, m * (az - zc) / (hd - zc) * 0.75f - 40.0f), in = fminf(fmaxf(nx, ax - see), ax + see);
        nx += (in - nx) * fminf(1.0f, (1.0f - close) * 5.0f);     /* bit by bit as it comes closer */
    }
    if (fabsf(nx - game_x) >= 0.5f) {
        CamKeep* k = &s_cam_keep[idx];
        if (!k->on) { k->on = 1; k->logic = psx_mod_read_half(cam + 8u);
            for (int i = 0; i < tj_players(); ++i) {
                const uint32_t at = ACTOR_SEEN_X(tj_actor(i), (uint32_t)idx);
                k->hand[i] = psx_mod_read_word(at);
                psx_mod_write_word(at, NOT_DRAWN);
            }
        }
        k->shown = (uint16_t)(int16_t)lrintf(-nx);
        psx_mod_write_half(cam + 8u, k->shown);
    }
    return 0;
}

/* the game's own camera again, once the views are drawn (and before the
 * camera follows its character, should the end of the drawing be skipped) */
static void cam_keep_back(void) {
    for (uint32_t i = 0; i < 2u; ++i) {
        CamKeep* k = &s_cam_keep[i];
        if (!k->on) continue;
        k->on = 0;
        const uint32_t a = CAMERAS + 32u * i + 8u;
        const int32_t by = cam_seen_x((int16_t)k->logic) - cam_seen_x((int16_t)k->shown);
        if (psx_mod_read_half(a) == k->shown) psx_mod_write_half(a, k->logic);
        for (int p = 0; p < tj_players(); ++p) {
            const uint32_t at = ACTOR_SEEN_X(tj_actor(p), i), v = psx_mod_read_word(at);
            psx_mod_write_word(at, v == NOT_DRAWN ? k->hand[p] : v + (uint32_t)by);
        }
    }
}
void tj_native_cam_back(void) { cam_keep_back(); }
static int cam_back_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    cam_keep_back();
    return 0;
}

/* ---- The next room through a doorway ------------------------------------
 * The game's room models carry a painted stage set behind every doorway: a
 * few panels that look like no room of the level in particular and end where
 * a 4:3 screen stopped seeing them. Here the real next room (its shell, floor,
 * furniture and free pieces, from the level's data) is drawn instead, put
 * against the wall so that the two doors meet and cut along the sight lines
 * through the doorway; the stage set is cut out along the same lines. So it
 * fills the doorway at any aspect ratio and is what one finds on entering.
 * Doors to another storey (stairs) keep the original set, unless a free piece
 * raises the floor up to the door. */
#define SLOT_TAB_BIG  0x80700000u
#define SLOT_TAB_ORIG 0x8006B890u
#define OBJ_TYPES     0x8003BDA8u
#define FLOOR_KINDS   0x800660D0u
#define FLOOR_COLORS  0x8006619Cu
#define PORTAL_HALF   130.0f
#define PORTAL_UP     420.0f
#define PORTAL_Z      0.0f          /* (the far half of the depth range keeps it behind the room itself: PSX_MOD_NATIVE_BEHIND) */
#define MAX_PORTALS   12

typedef struct { float x, y, z, u, v, c[3]; } PV;
typedef struct {
    int wall, kind;
    uint32_t dest;
    float q[4][3];                  /* the doorway, in the room */
    float n[3], d;                  /* its wall: beyond is n.p > d */
    float c, s, t[3];               /* next room -> this room */
} Portal;
typedef struct { uint32_t sect, sig; int n; Portal p[MAX_PORTALS]; } PortalRoom;
static PortalRoom s_portal[32];
#define MAX_DEPTH 3               /* doorways behind one another */
typedef struct { int n; float pl[6 * MAX_DEPTH + 2][4]; } Cone;  /* 4 sight planes, the wall, near; then the doorways before it */
static Cone s_cut[MAX_PORTALS];
/* past the front end of the doorway's wall (the room is open there) the
 * stage set behind it would show round the corner: what of it is on the
 * plane's near side (>= 0) is kept; [3] = 1e30 when the wall has no such end */
static float s_cut_end[MAX_PORTALS][4];
static uint32_t s_words[16000];
static int s_nwords;

static uint32_t level_room(int idx) {
    const uint32_t base = psx_mod_read_word(LEVEL_ROOMS);
    return base + psx_mod_read_word(base + 4u * (uint32_t)idx);
}
static int level_room_count(void) {
    const uint32_t base = psx_mod_read_word(LEVEL_ROOMS);
    if (base < 0x80000000u) return 0;
    const uint32_t first = psx_mod_read_word(base);
    return first < 8u || first > 132u ? 0 : (int)(first - 4u) / 4;
}
static uint32_t slot_model(uint32_t slot) {
    const uint32_t tab = tj_level_slots > 239 ? SLOT_TAB_BIG : SLOT_TAB_ORIG;
    const uint32_t m = psx_mod_read_word(tab + 8u * slot + 4u);
    return m >= 0x80000000u && m < 0x80800000u ? m : 0;
}
static int storey(int kind) { return kind == 9 ? -1 : kind == 14 ? 2 : kind >= 10 ? 1 : 0; }

static void door_mid(const Grid* g, const Door* d, float* x, float* z) {
    *x = d->wall == 2 ? -(float)g->hw : d->wall == 3 ? (float)g->hw : 0.5f * (float)(d->span[0] + d->span[2]);
    *z = d->wall == 0 ? -(float)g->hd : d->wall == 1 ? (float)g->hd : 0.5f * (float)(d->span[1] + d->span[3]);
    if (d->wall < 2) *x = ((float)(d->c0 + d->c1 + 1) - (float)g->w) * 43.5f;
    else *z = ((float)(d->r0 + d->r1 + 1) - (float)g->d) * 43.5f;
}

/* how wide the doorway in the shell is: the gap round `mid` between the faces
 * standing in the wall's plane (axis 0: x = at, 2: z = at), 150 above the door's floor.
 * 0: the wall has no opening there (a ladder before it, say) */
static int door_gap(uint32_t sect, int axis, float at, float mid, float up, float* lo, float* hi) {
    const uint32_t model = slot_model(psx_mod_read_half(sect + 8u));
    if (!model) return 1;
    const float ox = (float)(int16_t)psx_mod_read_half(sect + 10u), oy = (float)(int16_t)psx_mod_read_half(sect + 12u),
                oz = (float)(int16_t)psx_mod_read_half(sect + 14u), y = -up - 150.0f;
    const uint32_t vs = model + psx_mod_read_word(model + 4u) + 8u;
    for (int sec = 0; sec < 4; ++sec) {
        const int nvx = sec & 1 ? 4 : 3;
        const uint32_t s = model + psx_mod_read_word(model + 12u + 4u * (uint32_t)sec);
        const int32_t n = (int16_t)psx_mod_read_half(s + 4u);
        for (int32_t f = 0; f < n; ++f) {
            static const int ring[2][4] = {{0, 1, 2, 2}, {0, 1, 3, 2}};
            float q[4][2], a = 1e9f, b = -1e9f;
            int flat = 1;
            for (int k = 0; k < 4; ++k) {
                const uint32_t v = vs + psx_mod_read_half(s + 8u + (sec & 1 ? 20u : 16u) * (uint32_t)f + 2u * (uint32_t)ring[nvx - 3][k]);
                const float x = (float)(int16_t)psx_mod_read_half(v) + ox, z = (float)(int16_t)psx_mod_read_half(v + 4u) + oz;
                if (fabsf((axis ? z : x) - at) > 40.0f) flat = 0;
                q[k][0] = axis ? x : z;
                q[k][1] = (float)(int16_t)psx_mod_read_half(v + 2u) + oy;
            }
            if (!flat) continue;
            for (int k = 0; k < 4; ++k) {
                const float *c = q[k], *d = q[(k + 1) & 3];
                if ((c[1] < y) == (d[1] < y)) continue;
                const float w = c[0] + (d[0] - c[0]) * (y - c[1]) / (d[1] - c[1]);
                if (w < a) a = w;
                if (w > b) b = w;
            }
            if (a > b) continue;
            if (a <= mid && b >= mid) return 0;
            if (b < mid && b > *lo) *lo = b;
            if (a > mid && a < *hi) *hi = a;
        }
    }
    return 1;
}

/* how far the shell's wall in a plane (axis 0: x = at, 2: z = at) goes along it */
static int wall_span(uint32_t sect, int axis, float at, float* lo, float* hi) {
    const uint32_t model = slot_model(psx_mod_read_half(sect + 8u));
    if (!model) return 0;
    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    const int nv = (int16_t)psx_mod_read_half(vs + 4u);
    const float ox = (float)(int16_t)psx_mod_read_half(sect + 10u), oz = (float)(int16_t)psx_mod_read_half(sect + 14u);
    *lo = 1e9f; *hi = -1e9f;
    for (int i = 0; i < nv && i < 4096; ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        const float x = (float)(int16_t)psx_mod_read_half(e) + ox, z = (float)(int16_t)psx_mod_read_half(e + 4u) + oz;
        if (fabsf((axis ? z : x) - at) > 20.0f) continue;
        const float u = axis ? x : z;
        if (u < *lo) *lo = u;
        if (u > *hi) *hi = u;
    }
    return *lo < *hi;
}

/* does the shell have a painted set behind the doorway? (rooms made in the
 * editor have none) */
static int stage_set(uint32_t sect, const float* n, float at, float mid) {
    const uint32_t model = slot_model(psx_mod_read_half(sect + 8u));
    if (!model) return 0;
    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    const int nv = (int16_t)psx_mod_read_half(vs + 4u);
    const float ox = (float)(int16_t)psx_mod_read_half(sect + 10u), oz = (float)(int16_t)psx_mod_read_half(sect + 14u);
    for (int i = 0; i < nv; ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        const float x = (float)(int16_t)psx_mod_read_half(e) + ox, z = (float)(int16_t)psx_mod_read_half(e + 4u) + oz;
        if (n[0] * x + n[2] * z > at + 45.0f && fabsf((n[2] != 0 ? x : z) - mid) < 220.0f) return 1;
    }
    return 0;
}

/* what a room's doorways were worked out from: a level loaded again (from
 * the menu, say) puts other rooms at the same addresses */
static uint32_t portal_sig(uint32_t sect) {
    return psx_mod_read_word(sect) ^ psx_mod_read_word(sect + 4u) * 31u ^ slot_model(psx_mod_read_half(sect + 8u)) * 7u ^
           psx_mod_read_word(LEVEL_ROOMS) * 131u ^ (uint32_t)level_room_count() * 977u;
}
static const PortalRoom* portals_of(uint32_t sect) {
    const uint32_t sig = portal_sig(sect);
    for (int i = 0; i < s_portal_rooms; ++i)
        if (s_portal[i].sect == sect) {
            if (s_portal[i].sig == sig) return &s_portal[i];
            s_portal_rooms = 0;                     /* all of them again */
            break;
        }
    if (s_portal_rooms >= 32) s_portal_rooms = 0;
    PortalRoom* pr = &s_portal[s_portal_rooms++];
    pr->sect = sect;
    pr->sig = sig;
    pr->n = 0;
    static Door mine[64];
    static const float out[4] = {180, 0, 270, 90};      /* walls F B L R: the way out, degrees from +z */
    Grid g;
    if (!grid_at(sect, &g)) return pr;
    const int kind = psx_mod_read_byte(sect + 5u), rooms = level_room_count();
    int n = list_doors(&g);
    if (n > 64) n = 64;
    memcpy(mine, s_doors, sizeof(Door) * (size_t)n);
    for (int i = 0; i < n && pr->n < MAX_PORTALS; ++i) {
        const Door* a = &mine[i];
        if (a->wall < 1) continue;                      /* the front is open, nothing to see */
        const int to = psx_mod_read_half(a->rec), cell = psx_mod_read_half(a->rec + 2u);
        if (to >= rooms) continue;
        Portal* p = &pr->p[pr->n];
        Grid o;
        p->dest = level_room(to);
        if (!grid_at(p->dest, &o)) continue;
        p->kind = psx_mod_read_byte(p->dest + 5u);
        p->wall = a->wall;
        const int m = list_doors(&o), c = cell % o.w, r = cell / o.w;
        const Door* b = NULL;
        for (int k = 0; k < m && !b; ++k)
            if (s_doors[k].wall >= 0 && c >= s_doors[k].c0 && c <= s_doors[k].c1 && r >= s_doors[k].r0 && r <= s_doors[k].r1) b = &s_doors[k];
        if (!b) continue;
        float ax, az, bx, bz, ha, hb, gx, gz;
        door_mid(&g, a, &ax, &az);
        door_mid(&o, b, &bx, &bz);
        const float nx = a->wall == 2 ? -1.0f : a->wall == 3 ? 1.0f : 0, nz = a->wall == 1 ? 1.0f : 0;
        ground(kind, ax - 20.0f * nx, az - 20.0f * nz, 1000.0f, -1, &ha, &gx, &gz);
        ground(p->kind, bx + (b->wall == 2 ? 20.0f : b->wall == 3 ? -20.0f : 0), bz + (b->wall == 0 ? 20.0f : b->wall == 1 ? -20.0f : 0), 1000.0f, -1, &hb, &gx, &gz);
        const float way[3] = {nx, 0, nz};
        if (storey(kind) != storey(p->kind) && ha == 0 && hb == 0 &&
            stage_set(sect, way, nx * ax + nz * az, nz != 0 ? ax : az)) continue;
        const float th = (out[a->wall] - out[b->wall] + 180.0f) * 3.14159265f / 180.0f;
        p->c = roundf(cosf(th));
        p->s = roundf(sinf(th));
        p->t[0] = ax - (bx * p->c + bz * p->s);
        p->t[1] = hb - ha;
        p->t[2] = az - (-bx * p->s + bz * p->c);
        p->n[0] = nx; p->n[1] = 0; p->n[2] = nz;
        p->d = nx * ax + nz * az + 1.0f;
        const float mid = nz != 0 ? ax : az;
        float lo = mid - 3.0f * PORTAL_HALF, hi = mid + 3.0f * PORTAL_HALF;
        if (!door_gap(sect, nz != 0 ? 2 : 0, nz != 0 ? az : ax, mid, ha, &lo, &hi)) continue;
        if (lo <= mid - 3.0f * PORTAL_HALF) lo = mid - PORTAL_HALF;       /* no edge found */
        if (hi >= mid + 3.0f * PORTAL_HALF) hi = mid + PORTAL_HALF;
        {   /* The doorway's opening is not always at the middle of its cells, nor
             * the same way in both rooms (up to 35 off): the openings must meet,
             * or the next room's jamb stands off the wall with a slit beside it. */
            const float bnz = b->wall == 1 ? 1.0f : b->wall == 0 ? -1.0f : 0;
            const float bmid = bnz != 0 ? bx : bz;
            float blo = bmid - 3.0f * PORTAL_HALF, bhi = bmid + 3.0f * PORTAL_HALF;
            if (hi - lo < 2.0f * PORTAL_HALF + 100.0f &&
                door_gap(p->dest, bnz != 0 ? 2 : 0, bnz != 0 ? bz : bx, bmid, hb, &blo, &bhi) &&
                bhi - blo < 2.0f * PORTAL_HALF + 100.0f) {
                const float pbx = bnz != 0 ? 0.5f * (blo + bhi) : bx, pbz = bnz != 0 ? bz : 0.5f * (blo + bhi);
                const float mx = pbx * p->c + pbz * p->s + p->t[0], mz = -pbx * p->s + pbz * p->c + p->t[2];
                const float shift = 0.5f * (lo + hi) - (nz != 0 ? mx : mz);
                if (fabsf(shift) < 80.0f) p->t[nz != 0 ? 0 : 2] += shift;
            }
        }
        /* not beyond the end of the wall: past it the room is open, and the
         * margin would show the next room round the corner */
        float wlo, whi;
        const int span = wall_span(sect, nz != 0 ? 2 : 0, nz != 0 ? az : ax, &wlo, &whi);
        for (int k = 0; k < 4; ++k) {                   /* round the doorway */
            float w = k == 1 || k == 2 ? hi + 40.0f : lo - 40.0f;    /* the wall covers the margin */
            if (nz == 0 && w < -(float)g.hd) w = -(float)g.hd;
            if (span && w < wlo) w = wlo;
            if (span && w > whi) w = whi;
            p->q[k][0] = (nz != 0 ? w : ax) + nx;
            p->q[k][1] = -ha - (k < 2 ? PORTAL_UP : -14.0f);
            p->q[k][2] = (nz != 0 ? az : w) + nz;
        }
        ++pr->n;
    }
    return pr;
}

/* the sight lines through a doorway, in view space; 0: not to be seen */
static int cone_of(const Portal* p, const Cam* cam, const float* off, Cone* k) {
    float v[4][3], mid[3] = {0, 0, 0};
    const int64_t* r = cam->r;
    const float t[3] = {(float)cam->tx, (float)cam->ty, (float)cam->tz};
    for (int i = 0; i < 4; ++i)
        for (int a = 0; a < 3; ++a) {
            v[i][a] = t[a];
            for (int b = 0; b < 3; ++b) v[i][a] += (float)r[3 * a + b] * (p->q[i][b] - off[b]) / 4096.0f;
            mid[a] += 0.25f * v[i][a];
        }
    if (v[0][2] < NEAR_Z && v[1][2] < NEAR_Z) return 0;
    /* the wall from its own points: the matrix is not a plain rotation (the
     * game stretches x, widescreen too), so the normal cannot just be turned */
    float nv[3], dv = 0, len = 0, way = 0;
    for (int a = 0; a < 3; ++a) {
        const int b = (a + 1) % 3, c = (a + 2) % 3;
        nv[a] = (v[1][b] - v[0][b]) * (v[3][c] - v[0][c]) - (v[1][c] - v[0][c]) * (v[3][b] - v[0][b]);
        len += nv[a] * nv[a];
        way += nv[a] * ((float)r[3 * a] * p->n[0] + (float)r[3 * a + 1] * p->n[1] + (float)r[3 * a + 2] * p->n[2]);
    }
    if (len <= 0) return 0;
    len = (way < 0 ? -1.0f : 1.0f) / sqrtf(len);
    for (int a = 0; a < 3; ++a) { nv[a] *= len; dv += nv[a] * v[0][a]; }
    if (dv <= 1.0f) return 0;                           /* the camera is behind that wall */
    if (v[0][2] >= NEAR_Z && v[1][2] >= NEAR_Z && v[2][2] >= NEAR_Z && v[3][2] >= NEAR_Z) {
        float lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < 4; ++i) {
            const float x = cam->ofx + v[i][0] * cam->h / v[i][2] * cam->xs;
            if (x < lo) lo = x;
            if (x > hi) hi = x;
        }
        if (hi < -8.0f * cam->ofx || lo > 10.0f * cam->ofx) return 0;   /* far off any screen */
    }
    for (int i = 0; i < 4; ++i) {
        const float *a = v[i], *b = v[(i + 1) & 3];
        float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        const float sg = (n[0] * mid[0] + n[1] * mid[1] + n[2] * mid[2] < 0 ? -1.0f : 1.0f) / (l > 0 ? l : 1.0f);
        for (int j = 0; j < 3; ++j) k->pl[i][j] = n[j] * sg;
        k->pl[i][3] = 0;
    }
    for (int j = 0; j < 3; ++j) k->pl[4][j] = nv[j];
    k->pl[4][3] = -dv;
    k->pl[5][0] = k->pl[5][1] = 0; k->pl[5][2] = 1.0f; k->pl[5][3] = -NEAR_Z;
    k->n = 6;
    return 1;
}

static float pl_dist(const float* pl, const PV* p) { return pl[0] * p->x + pl[1] * p->y + pl[2] * p->z + pl[3]; }

/* the part of a polygon on the side sg of a plane */
static int clip_pv(const PV* in, int n, const float* pl, float sg, PV* out) {
    int m = 0;
    for (int i = 0; i < n; ++i) {
        const PV *a = &in[i], *b = &in[(i + 1) % n];
        const float da = sg * pl_dist(pl, a), db = sg * pl_dist(pl, b);
        if (da >= 0) out[m++] = *a;
        if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
            const float f = da / (da - db), *fa = &a->x, *fb = &b->x;
            float* fo = &out[m++].x;
            for (int k = 0; k < 8; ++k) fo[k] = fa[k] + (fb[k] - fa[k]) * f;
        }
    }
    return m;
}

static void put_pv(PSXModNativeVertex* o, const PV* p, const Cam* k) {
    const float f = k->h / p->z;
    float u = p->u, v = p->v;
    u = u < 0 ? 0 : u > 255.99f ? 255.99f : u;
    v = v < 0 ? 0 : v > 255.99f ? 255.99f : v;
    o->x = k->ofx + p->x * f * k->xs;
    o->y = k->ofy + p->y * f;
    o->z = p->z;
    o->u = (uint8_t)u; o->uf = (uint8_t)((u - floorf(u)) * 256.0f);
    o->v = (uint8_t)v; o->vf = (uint8_t)((v - floorf(v)) * 256.0f);
    o->color = (uint32_t)(p->c[0] + 0.5f) | (uint32_t)(p->c[1] + 0.5f) << 8 | (uint32_t)(p->c[2] + 0.5f) << 16;
}

/* queue a convex polygon (corners round it) */
static void queue_pv(const PV* v, int n, const Cam* k, const PSXModNativePoly* tmpl) {
    for (int i = 1; i + 1 < n && s_nwords < (int)(sizeof s_words / sizeof s_words[0]); i += 2) {
        PSXModNativePoly p = *tmpl;
        const int four = i + 2 < n;
        p.nverts = four ? 4 : 3;
        put_pv(&p.v[0], &v[0], k);
        put_pv(&p.v[1], &v[i], k);
        if (four) { put_pv(&p.v[2], &v[i + 2], k); put_pv(&p.v[3], &v[i + 1], k); }
        else put_pv(&p.v[2], &v[i + 1], k);
        if (off_view(&p)) continue;
        const uint32_t w = psx_mod_native_poly(&p);
        if (w) s_words[s_nwords++] = w;
    }
}

static void queue_in_cone(const PV* v, int n, const Cone* c, const Cam* k, const PSXModNativePoly* tmpl) {
    PV a[32], b[32];
    memcpy(a, v, sizeof(PV) * (size_t)n);
    for (int i = 0; i < c->n; ++i) {
        n = clip_pv(a, n, c->pl[i], 1.0f, b);
        if (n < 3) return;
        memcpy(a, b, sizeof(PV) * (size_t)n);
    }
    queue_pv(a, n, k, tmpl);
}

#define FAR_PACKETS 0x807C0000u     /* with 8 MB: 128 KB for each frame buffer */
extern int tj_big_memory(void);
static uint32_t s_far;
static int s_far_view = -1;         /* a lower view index: a new frame */
static int flush_far(int view, uint32_t entry) {
    const uint32_t base = FAR_PACKETS + 0x20000u * (psx_mod_read_word(FRAME_BUF) & 1u);
    if (view <= s_far_view || s_far < base || s_far >= base + 0x20000u) s_far = base;
    s_far_view = view;
    if (s_far + 4u * (uint32_t)(s_nwords + s_nwords / 63 + 1) > base + 0x20000u) return 0;
    for (int w = (s_nwords - 1) / 63 * 63; s_nwords > 0 && w >= 0; w -= 63) {
        const int n = s_nwords - w > 63 ? 63 : s_nwords - w;
        for (int i = 0; i < n; ++i) psx_mod_write_word(s_far + 4u + 4u * (uint32_t)i, s_words[w + i]);
        psx_mod_write_word(s_far, (psx_mod_read_word(entry) & 0xFFFFFFu) | (uint32_t)n << 24);
        psx_mod_write_word(entry, s_far & 0xFFFFFFu);
        s_far += 4u + 4u * (uint32_t)n;
    }
    return 1;
}

/* the queued words as packets (63 to a packet); the last linked is drawn first */
static uint32_t flush_words(uint32_t prim, uint32_t entry) {
    for (int b = 0; b < 2; ++b) {                       /* leave room in the game's packet buffer */
        const uint32_t buf = psx_mod_read_word(0x8006B2C0u + 4u * (uint32_t)b) & 0xFFFFFFu, at = prim & 0xFFFFFFu;
        const uint32_t size = tj_packet_bytes(b);
        if (at < buf || at >= buf + size) continue;
        const int room = ((int)(buf + size - 0x4000u) - (int)at) / 5;
        if (s_nwords > room) s_nwords = room > 0 ? room : 0;
    }
    for (int at = (s_nwords - 1) / 63 * 63; s_nwords > 0 && at >= 0; at -= 63) {
        const int n = s_nwords - at > 63 ? 63 : s_nwords - at;
        for (int i = 0; i < n; ++i) psx_mod_write_word(prim + 4u + 4u * (uint32_t)i, s_words[at + i]);
        psx_mod_write_word(prim, (psx_mod_read_word(entry) & 0xFFFFFFu) | (uint32_t)n << 24);
        psx_mod_write_word(entry, prim);
        prim += 4u + 4u * (uint32_t)n;
    }
    s_nwords = 0;
    return prim;
}

/* a face as polygons: a bent quad in pieces (see emit) */
static int face_pv(const int* vi, int n, const uint16_t* uv, const uint32_t* col, PV out[9][4]) {
    PV c[4];
    for (int k = 0; k < n; ++k) {
        const Vtx* v = &s_v[vi[k]];
        const uint32_t w = col ? col[k] : 0x808080u;
        c[k] = (PV){v->vx, v->vy, v->z, (float)(uv[k] & 0xFF), (float)(uv[k] >> 8),
                    {(float)(w & 0xFF), (float)(w >> 8 & 0xFF), (float)(w >> 16 & 0xFF)}};
    }
    if (n == 3) { memcpy(out[0], c, 3 * sizeof(PV)); return 1; }
    const float e = bend_err(vi, uv);
    const int g = e >= 1.0f ? 3 : e >= 0.25f ? 2 : 1;
    static const int ring[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int j = 0; j < g; ++j)
        for (int i = 0; i < g; ++i)
            for (int k = 0; k < 4; ++k) {
                const float s = (float)(i + ring[k][0]) / (float)g, t = (float)(j + ring[k][1]) / (float)g;
                float* o = &out[j * g + i][k].x;
                for (int f = 0; f < 8; ++f) o[f] = bil((&c[0].x)[f], (&c[1].x)[f], (&c[2].x)[f], (&c[3].x)[f], s, t);
            }
    return g * g;
}

/* which doorways a shell's face is the stage set of (bits): wholly behind that wall */
static int face_cuts(const Cone* cuts, int ncuts, const int* vi, int n) {
    int cut = 0;
    for (int i = 0; i < ncuts; ++i) {
        float lo = 1e9f, hi = -1e9f;
        for (int k = 0; k < n; ++k) {
            const PV v = {s_v[vi[k]].vx, s_v[vi[k]].vy, s_v[vi[k]].z, 0, 0, {0, 0, 0}};
            const float d = pl_dist(cuts[i].pl[4], &v);
            if (d < lo) lo = d;
            if (d > hi) hi = d;
        }
        if (lo > -10.0f && hi > 45.0f) cut |= 1 << i;
    }
    return cut;
}

/* what of a polygon is not seen through those doorways; returns the pieces */
static int cut_out(const Cone* cuts, int ncuts, int cut, const PV* v, int n, PV list[64][16], int* len) {
    PV a[16];
    int count = 1;
    memcpy(list[0], v, sizeof(PV) * (size_t)n);
    len[0] = n;
    for (int i = 0; i < ncuts; ++i) {
        if (!(cut >> i & 1)) continue;
        const int had = count;
        for (int l = 0; l < had; ++l) {                 /* what lies outside each sight plane stays */
            PV in[16];
            int m = len[l];
            memcpy(in, list[l], sizeof(PV) * (size_t)m);
            len[l] = 0;
            for (int k = 0; k < 4 && m >= 3; ++k) {
                const int o = clip_pv(in, m, cuts[i].pl[k], -1.0f, a);
                if (o >= 3 && count < 64) { memcpy(list[count], a, sizeof(PV) * (size_t)o); len[count++] = o; }
                m = clip_pv(in, m, cuts[i].pl[k], 1.0f, a);
                memcpy(in, a, sizeof(PV) * (size_t)m);
            }
        }
    }
    return count;
}

/* The shell of a room: a face of the stage set behind a doorway loses what
 * is seen through it. 0: not such a face, draw it as ever. */
static Cam s_shell_cam;
static uint32_t shell_poly(uint32_t prim, uint32_t entry, const PSXModNativePoly* tmpl, const int* vi,
                           const uint16_t* uv, const uint32_t* col) {
    PV part[9][4], list[64][16];
    int len[64];
    const int n = tmpl->nverts, cut = face_cuts(s_cut, s_ncuts, vi, n);
    if (!cut) return 0;
    s_nwords = 0;
    const int parts = face_pv(vi, n, uv, col, part);
    for (int q = 0; q < parts; ++q) {
        const int count = cut_out(s_cut, s_ncuts, cut, part[q], n, list, len);
        for (int l = 0; l < count; ++l) {
            PV b[16];
            for (int i = 0; i < s_ncuts && len[l] >= 3; ++i) {
                if (!(cut >> i & 1) || s_cut_end[i][3] > 1e29f) continue;
                len[l] = clip_pv(list[l], len[l], s_cut_end[i], 1.0f, b);
                memcpy(list[l], b, sizeof(PV) * (size_t)len[l]);
            }
            if (len[l] >= 3) queue_pv(list[l], len[l], &s_shell_cam, tmpl);
        }
    }
    return flush_words(prim, entry);
}

static void room_cuts(PSXModNativeRoom* o, int ncuts) {
    o->ncuts = ncuts;
    for (int i = 0; i < ncuts; ++i) {
        memcpy(o->cuts[i], s_cut[i].pl, 5 * sizeof o->cuts[i][0]);
        memcpy(o->cuts[i][5], s_cut_end[i], sizeof o->cuts[i][5]);
    }
}

static int64_t s_shell_r[9];
static void shell_begin(struct CPUState* cpu, uint32_t model) {
    s_ncuts = 0;
    s_bd_on[0] = s_bd_on[1] = 0;
    const int rooms = level_room_count();
    for (int i = 0; i < rooms; ++i) {
        const uint32_t sect = level_room(i);
        if (!psx_mod_read_byte(sect + 4u) || slot_model(psx_mod_read_half(sect + 8u)) != model) continue;
        const uint32_t* c = cpu->gte_ctrl;
        for (int k = 0; k < 9; ++k) s_shell_r[k] = (int16_t)(k & 1 ? c[k >> 1] >> 16 : c[k >> 1]);
        s_shell_cam = (Cam){s_shell_r, (int32_t)c[5], (int32_t)c[6], (int32_t)c[7], s_proj.ofx, s_proj.ofy, s_proj.h, s_proj.xs};
        const float off[3] = {(float)(int16_t)psx_mod_read_half(sect + 10u), (float)(int16_t)psx_mod_read_half(sect + 12u),
                              (float)(int16_t)psx_mod_read_half(sect + 14u)};
        const PortalRoom* pr = portals_of(sect);
        for (int k = 0; k < pr->n; ++k) {
            const Portal* pp = &pr->p[k];
            if (!cone_of(pp, &s_shell_cam, off, &s_cut[s_ncuts])) continue;
            float* e = s_cut_end[s_ncuts];
            e[3] = 1e30f;
            float wlo, whi;
            if (pp->n[0] != 0 && wall_span(sect, 0, pp->q[0][0] - pp->n[0], &wlo, &whi)) {
                /* the wall's front end, a vertical line, and the doorway's middle, in the camera's space */
                float a[2][3], mid[3] = {0, 0, 0};
                for (int j = 0; j < 2; ++j) {
                    const float w[3] = {pp->q[0][0] - pp->n[0] - off[0], (j ? -400.0f : 0.0f) - off[1], wlo - off[2]};
                    for (int x = 0; x < 3; ++x) {
                        a[j][x] = (float)(x == 0 ? s_shell_cam.tx : x == 1 ? s_shell_cam.ty : s_shell_cam.tz);
                        for (int y = 0; y < 3; ++y) a[j][x] += (float)s_shell_r[3 * x + y] * w[y] / 4096.0f;
                    }
                }
                for (int i2 = 0; i2 < 4; ++i2)
                    for (int x = 0; x < 3; ++x) {
                        float v = (float)(x == 0 ? s_shell_cam.tx : x == 1 ? s_shell_cam.ty : s_shell_cam.tz);
                        for (int y = 0; y < 3; ++y) v += (float)s_shell_r[3 * x + y] * (pp->q[i2][y] - off[y]) / 4096.0f;
                        mid[x] += 0.25f * v;
                    }
                float nn[3] = {a[0][1] * a[1][2] - a[0][2] * a[1][1], a[0][2] * a[1][0] - a[0][0] * a[1][2], a[0][0] * a[1][1] - a[0][1] * a[1][0]};
                const float sd = nn[0] * mid[0] + nn[1] * mid[1] + nn[2] * mid[2];
                if (sd != 0) {
                    for (int x = 0; x < 3; ++x) e[x] = sd < 0 ? -nn[x] : nn[x];
                    e[3] = 0;
                }
            }
            ++s_ncuts;
        }
        /* each side wall's front end: scenery out past the wall shows only
         * on this side of the line through it (else a wide picture sees it
         * beside the room, the lawn out past the laundry's window) */
        Grid g;
        if (grid_at(sect, &g)) {
            const uint32_t vs = model + psx_mod_read_word(model + 4u);
            const int nv = (int16_t)psx_mod_read_half(vs + 4u);
            for (int side = 0; side < 2 && nv > 0 && nv <= 4096; ++side) {
                const float X = (side ? (float)g.hw : -(float)g.hw) - off[0];
                float zf, xo, ys, xl, zfs[2];
                if (!side_front(model, X, &zf, &xo, &ys, &xl, zfs)) continue;
                zf = zfs[0];
                const float in[3] = {-off[0], -100.0f, zf + 200.0f};
                if (front_plane(&s_shell_cam, xo, zf, in, s_bd_pl[side])) {
                    s_bd_on[side] = 1;
                    s_bd_x[side] = X + (side ? 30.0f : -30.0f);
                }
            }
        }
        return;
    }
}

static uint32_t backdrop_poly(uint32_t prim, uint32_t entry, const PSXModNativePoly* tmpl, const int* vi,
                              const uint16_t* uv, const uint32_t* col) {
    const int n = tmpl->nverts;
    for (int side = 0; side < 2; ++side) {
        if (!s_bd_on[side]) continue;
        int beyond = 1;
        for (int k = 0; k < n && beyond; ++k)
            beyond = side ? s_mx[vi[k]] > s_bd_x[side] : s_mx[vi[k]] < s_bd_x[side];
        if (!beyond) continue;
        PV part[9][4], b[16];
        s_nwords = 0;
        const int parts = face_pv(vi, n, uv, col, part);
        for (int q = 0; q < parts; ++q) {
            const int m = clip_pv(part[q], n, s_bd_pl[side], 1.0f, b);
            if (m >= 3) queue_pv(b, m, &s_shell_cam, tmpl);
        }
        return s_nwords ? flush_words(prim, entry) : prim;   /* nothing left: drawn (as nothing) */
    }
    return 0;
}

/* one model of the next room (shell 2: only the faces deeper than `deep`); m: model -> view (3 x 3, then the position) */
/* Faces left out of a room seen through a doorway (the room itself keeps
 * them): a model (counts), section, face. */
typedef struct { int nv, n0, n1, sec, face, last; } PreviewHide;
static const PreviewHide k_pv_hide[] = {
    /* the garden: a lone flat triangle at knee height out past the lawn's
     * left end, a ledge's top; from the kitchen it lies across the doorway
     * as a pale line in front of the pot */
    {207, 178, 31, 0, 82, 82},
    {141, 105, 29, 0, 96, 96},   /* the same ledge in the other garden (GARDEN04) */
};
static int preview_hidden(int nv, uint32_t model, int sec, int face) {
    for (size_t a = 0; a < sizeof k_pv_hide / sizeof k_pv_hide[0]; ++a) {
        const PreviewHide* h = &k_pv_hide[a];
        if (nv != h->nv || sec != h->sec || face < h->face || face > h->last) continue;
        if ((int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u) == h->n0 &&
            (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u) == h->n1) return 1;
    }
    return 0;
}
static void portal_model(uint32_t model, const float* m, const Cone* cone, const Cam* cam, int shell, float back,
                         const Cone* cuts, int ncuts, float deep) {
    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    int32_t nv = (int16_t)psx_mod_read_half(vs + 4u);
    if (nv < 0) nv = 0;
    if (nv > MAX_VERTS) nv = MAX_VERTS;
    int dx;
    const int dz = model_shift(model, nv, &dx);
    const KeptRoom* kept = kept_room(model, vs, nv, dx, dz, 1);
    float ylo = 1e9f, yhi = -1e9f;
    for (int32_t i = 0; i < nv; ++i) {
        if (kept && !kept->loose) { /* only the model's height is wanted */
            const float y = (float)(int16_t)psx_mod_read_half(vs + 10u + 8u * (uint32_t)i);
            if (y < ylo) ylo = y;
            if (y > yhi) yhi = y;
            continue;
        }
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        int64_t ix = (int16_t)psx_mod_read_half(e), iy = (int16_t)psx_mod_read_half(e + 2u),
                iz = (int16_t)psx_mod_read_half(e + 4u);
        ix += dx;
        iz += dz;
        const float x = (float)ix, y = (float)iy, z = (float)iz;
        s_v[i].vx = m[0] * x + m[1] * y + m[2] * z + m[9];
        s_v[i].vy = m[3] * x + m[4] * y + m[5] * z + m[10];
        s_v[i].z = m[6] * x + m[7] * y + m[8] * z + m[11];
        if (y < ylo) ylo = y;
        if (y > yhi) yhi = y;
    }
    const float layer = PORTAL_Z + back + (shell ? 600.0f : yhi - ylo <= 6.0f ? 5000.0f : 0.0f);
    if (kept && (kept->id || kept->fine) && s_nwords + 2 < (int)(sizeof s_words / sizeof s_words[0])) {
        int out = 0;                                /* its box wholly outside one plane: not to be seen */
        for (int i = 0; i < cone->n && !out; ++i) {
            out = 1;
            for (int c = 0; c < 8 && out; ++c) {
                const float x = c & 1 ? kept->hi[0] : kept->lo[0], y = c & 2 ? kept->hi[1] : kept->lo[1], z = c & 4 ? kept->hi[2] : kept->lo[2];
                const PV v = {m[0] * x + m[1] * y + m[2] * z + m[9], m[3] * x + m[4] * y + m[5] * z + m[10],
                              m[6] * x + m[7] * y + m[8] * z + m[11], 0, 0, {0, 0, 0}};
                if (pl_dist(cone->pl[i], &v) > 0) out = 0;
            }
        }
        if (!out) {
            PSXModNativeRoom o;
            memset(&o, 0, offsetof(PSXModNativeRoom, cone));
            for (int a = 0; a < 3; ++a) {
                memcpy(o.m[a], m + 3 * a, 3 * sizeof(float));
                o.m[a][3] = m[9 + a];
            }
            o.ofx = cam->ofx; o.ofy = cam->ofy; o.h = cam->h; o.xs = cam->xs;
            o.bias = layer;
            o.behind = 1;
            /* furniture stands flush against walls and walls end in the floor: in the same
             * plane rounding would choose, in stripes, so the furniture wins, then the wall */
            o.nearer = shell ? 0.001f : 0.002f;
            o.slice = shell == 2; o.slice_z = deep; o.slice_d = 90.0f;
            o.ncone = cone->n;
            memcpy(o.cone, cone->pl, sizeof o.cone[0] * (size_t)cone->n);
            o.ncuts = shell ? ncuts : 0;
            for (int i = 0; i < o.ncuts; ++i) {
                memcpy(o.cuts[i], cuts[i].pl, 5 * sizeof o.cuts[i][0]);
                o.cuts[i][5][0] = o.cuts[i][5][1] = o.cuts[i][5][2] = 0; o.cuts[i][5][3] = 1e30f;
            }
            const uint32_t w = kept->id ? psx_mod_native_room(kept->id, &o) : 0, wf = kept->fine ? fine_word(kept->fine, &o, dx, dz) : 0;
            if (w) s_words[s_nwords++] = w;
            if (wf) s_words[s_nwords++] = wf;
            const uint32_t wp = kept->part ? fine_word(kept->part, &o, dx, dz) : 0;
            if (wp) s_words[s_nwords++] = wp;
        }
    }
    const uint32_t colors = model + 8u + psx_mod_read_word(model + 28u);
    int lay_base[4];
    s_last_layers = NULL;
    const uint8_t* lay = layered_faces(model, vs, nv, lay_base);
    const uint16_t (*uvfix)[5] = s_last_layers && lay ? (const uint16_t(*)[5])s_last_layers->uv : NULL;
    for (int sec = 0; sec < (kept && !kept->loose ? 0 : 4); ++sec) {
        const int quad = sec & 1, shaded = sec >> 1, nvx = quad ? 4 : 3;
        const uint32_t s = model + psx_mod_read_word(model + 12u + 4u * (uint32_t)sec);
        const int32_t n = (int16_t)psx_mod_read_half(s + 4u);
        for (int32_t f = 0; f < n; ++f) {
            const uint32_t e = s + 8u + (quad ? 20u : 16u) * (uint32_t)f;
            const int stays = kept ? fine_keeps(kept->fine, sec, f) : 1;
            if (!stays || preview_hidden(nv, model, sec, f)) continue;
            int vi[4], ok = 1;
            for (int k = 0; k < nvx; ++k) {
                vi[k] = psx_mod_read_half(e + 2u * (uint32_t)k) >> 3;
                if (vi[k] >= nv) ok = 0;
                else if (shell == 2) {
                    const float z = (float)(int16_t)psx_mod_read_half(vs + 12u + 8u * (uint32_t)vi[k]);
                    if (z < deep || z > deep + 90.0f) ok = 0;
                }
            }
            if (!ok) continue;
            const Vtx *a = &s_v[vi[0]], *b = &s_v[vi[1]], *c = &s_v[vi[2]];
            /* facing us: the sign of NCLIP, without projecting */
            if (a->vx * (b->vy * c->z - b->z * c->vy) - a->vy * (b->vx * c->z - b->z * c->vx) +
                a->z * (b->vx * c->vy - b->vy * c->vx) >= 0) continue;
            int in = 1;
            float zz = 0;
            for (int i = 0; i < cone->n && in; ++i) {   /* wholly outside one plane */
                in = 0;
                for (int k = 0; k < nvx && !in; ++k) {
                    const PV v = {s_v[vi[k]].vx, s_v[vi[k]].vy, s_v[vi[k]].z, 0, 0, {0, 0, 0}};
                    in = pl_dist(cone->pl[i], &v) > 0;
                }
            }
            if (!in) continue;
            for (int k = 0; k < nvx; ++k) zz += s_v[vi[k]].z / (float)nvx;
            const uint32_t w8 = psx_mod_read_word(e + 8u), w12 = psx_mod_read_word(e + 12u);
            uint16_t uv[4] = {(uint16_t)w8, (uint16_t)w12, 0, 0};
            if (quad) { uv[2] = psx_mod_read_half(e + 16u); uv[3] = psx_mod_read_half(e + 18u); }
            else uv[2] = psx_mod_read_half(e + 6u);
            uint32_t w8c = w8;
            if (uvfix && uvfix[lay_base[sec] + f][4]) {
                for (int k = 0; k < nvx; ++k) uv[k] = uvfix[lay_base[sec] + f][k];
                w8c = (w8 & 0xFFFFu) | (uint32_t)uvfix[lay_base[sec] + f][4] << 16;
            }
            solid_speck(uv, nvx);
            uint32_t col[4];
            if (shaded) for (int k = 0; k < nvx; ++k) col[k] = psx_mod_read_word(colors + 4u * (uint32_t)vi[k]);
            PSXModNativePoly p;
            memset(&p, 0, sizeof p);
            p.code = !quad && !shaded ? (uint8_t)(w12 >> 24) : quad ? (shaded ? 0x3C : 0x2C) : 0x34;
            p.clut = (uint16_t)(w8c >> 16);
            p.tpage = (uint16_t)(w12 >> 16);
            /* as in the room itself: the ordering table only for faces laid on others */
            p.flags = (stays != 2 && (!lay || lay[lay_base[sec] + f]) ? PSX_MOD_NATIVE_ORDERED : PSX_MOD_NATIVE_EXACT) | PSX_MOD_NATIVE_BEHIND;
            p.zorder = layer + zz;
            p.zbias = p.flags & PSX_MOD_NATIVE_EXACT ? 0.0f : layer;   /* true depth: nothing to lean on */
            PV part[9][4];
            const int parts = face_pv(vi, nvx, uv, shaded ? col : NULL, part);
            const int cut = shell && ncuts ? face_cuts(cuts, ncuts, vi, nvx) : 0;
            for (int i = 0; i < parts; ++i) {
                if (!cut) { queue_in_cone(part[i], nvx, cone, cam, &p); continue; }
                static PV list[64][16];
                int len[64];
                const int count = cut_out(cuts, ncuts, cut, part[i], nvx, list, len);
                for (int l = 0; l < count; ++l) if (len[l] >= 3) queue_in_cone(list[l], len[l], cone, cam, &p);
            }
        }
    }
    /* the sides a model lacks (k_own), as in the room itself */
    if (nv + 4 > MAX_VERTS || shell == 2) return;
    const int n0 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u);
    const int n1 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u);
    for (size_t q = 0; q < sizeof k_own / sizeof k_own[0]; ++q) {
        const OwnFace* o = &k_own[q];
        if (nv != o->nv || n0 != o->n0 || n1 != o->n1) continue;
        const int vi[4] = {nv, nv + 1, nv + 2, nv + 3};
        float zz = 0;
        for (int k = 0; k < 4; ++k) {
            const float x = o->at[k][0], y = o->at[k][1], z = o->at[k][2];
            Vtx* v = &s_v[nv + k];
            v->vx = m[0] * x + m[1] * y + m[2] * z + m[9];
            v->vy = m[3] * x + m[4] * y + m[5] * z + m[10];
            v->z = m[6] * x + m[7] * y + m[8] * z + m[11];
            zz += v->z / 4.0f;
        }
        const Vtx *a = &s_v[nv], *b = a + 1, *c = a + 2;
        if (a->vx * (b->vy * c->z - b->z * c->vy) - a->vy * (b->vx * c->z - b->z * c->vx) +
            a->z * (b->vx * c->vy - b->vy * c->vx) >= 0) continue;
        PSXModNativePoly p;
        memset(&p, 0, sizeof p);
        p.code = 0x2C;
        p.clut = o->clut;
        p.tpage = o->tpage;
        p.flags = PSX_MOD_NATIVE_EXACT | PSX_MOD_NATIVE_BEHIND;
        p.zorder = layer + zz;
        PV part[9][4];
        const int parts = face_pv(vi, 4, o->uv, NULL, part);
        for (int i = 0; i < parts; ++i) queue_in_cone(part[i], 4, cone, cam, &p);
    }
}

/* view matrix of something at (x, y, z) turned by (c, s) in the next room */
static void portal_matrix(const Portal* p, const Cam* cam, float c, float s, float x, float y, float z, float* m) {
    const float cc = c * p->c - s * p->s, ss = s * p->c + c * p->s;     /* both turns */
    const float o[9] = {cc, 0, ss, 0, 1, 0, -ss, 0, cc};
    const float at[3] = {x * p->c + z * p->s + p->t[0], y + p->t[1], -x * p->s + z * p->c + p->t[2]};
    float t[3] = {(float)cam->tx, (float)cam->ty, (float)cam->tz}, r[9];
    for (int i = 0; i < 9; ++i) r[i] = (float)cam->r[i] / 4096.0f;
    if (s_topping) { memcpy(r, s_top_r, sizeof r); memcpy(t, s_top_t, sizeof t); }      /* (finer steps than the game's) */
    for (int i = 0; i < 3; ++i) {
        m[9 + i] = t[i];
        for (int j = 0; j < 3; ++j) {
            m[3 * i + j] = 0;
            for (int k = 0; k < 3; ++k) m[3 * i + j] += r[3 * i + k] * o[3 * k + j];
            m[9 + i] += r[3 * i + j] * at[j];
        }
    }
}

/* The kitchen cooker's oven door is not furniture of the level: the game
 * makes it (it drops open) when the kitchen comes alive, 295 right, 23 up and
 * 65 forward of the cooker. A doorway into an empty kitchen shows the level's
 * furniture, so the door is added here. The door model: the one the shift
 * table knows, looked up among the level's models. */
static uint32_t cooker_door(uint32_t model) {
    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    if ((int16_t)psx_mod_read_half(vs + 4u) != 225 ||
        (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u) != 136 ||
        (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u) != 33) return 0;
    static uint32_t s_door;
    if (s_door && model_shift(s_door, (int16_t)psx_mod_read_half(s_door + psx_mod_read_word(s_door + 4u) + 4u), NULL)) return s_door;
    s_door = 0;
    static const uint32_t tabs[2] = {SLOT_TAB_BIG, SLOT_TAB_ORIG};
    for (int t = 0; t < 2 && !s_door; ++t)
        for (uint32_t slot = 0; slot < (t ? 512u : (uint32_t)tj_level_slots) && !s_door; ++slot) {
            const uint32_t d = psx_mod_read_word(tabs[t] + 8u * slot + 4u);
            if (d < 0x80000000u || d >= 0x807FF000u || d == model) continue;
            const uint32_t dvs = d + psx_mod_read_word(d + 4u);
            if (dvs < 0x80000000u || dvs >= 0x807FF000u) continue;
            if (model_shift(d, (int16_t)psx_mod_read_half(dvs + 4u), NULL)) s_door = d;
        }
    return s_door;
}

/* test (TJ_PREVIEW_LOG): what is drawn as it stands now in the room beyond a doorway, when that changes */
static void preview_seen(int room, uint32_t o, uint32_t model, uint32_t how) {
    static int on = -1;
    static struct { uint32_t o, model, how; } was[32][96], now[96];
    static int nwas[32], n;
    if (on < 0) on = getenv("TJ_PREVIEW_LOG") != NULL;
    if (!on) return;
    if (o) { if (n < 96) { now[n].o = o; now[n].model = model; now[n++].how = how; } return; }
    const int r = room & 31;
    for (int way = 0; way < 2; ++way)
        for (int i = 0; i < (way ? nwas[r] : n); ++i) {
            int same = 0;
            for (int k = 0; k < (way ? n : nwas[r]); ++k) same |= !memcmp(way ? &now[k] : &was[r][k], way ? &was[r][i] : &now[i], sizeof now[0]);
            const uint32_t *e = way ? &was[r][i].o : &now[i].o;
            if (!same) printf("PREVIEW room %d %s kind %u state %u model %08X\n", room, way ? "gone" : "live", psx_mod_read_byte(e[0] + 237u), e[2], e[1]);
        }
    memcpy(was[r], now, sizeof now);
    nwas[r] = n;
    n = 0;
    fflush(stdout);
}

#define FLOOR_SINK 3.0f    /* the floor seen through a doorway lies this far under the things on it */
#define FLOOR_TUCK 12.0f   /* world units the floor goes on under the walls */
static void portal_floor(const Portal* p, const Cone* cone, const Cam* cam, float back) {
    Grid g;
    if (!grid_at(p->dest, &g)) return;
    uint32_t cells = 0;
    for (uint32_t t = FLOOR_KINDS; (int8_t)psx_mod_read_byte(t) >= 0 && t < FLOOR_COLORS; t += 12u)
        if (psx_mod_read_byte(t) == (uint8_t)p->kind) { cells = psx_mod_read_word(t + 4u); break; }
    float m[12];
    portal_matrix(p, cam, 1, 0, 0, 0, 0, m);
    int own_tiles = s_npieces != 0;
    for (int i = 0; i < s_ntiles; ++i) own_tiles |= s_tiles[i].room == p->kind;
    FineModel* const fine = own_tiles ? NULL : fine_floor(p->kind, g.w, g.d);
    if (fine && s_nwords < (int)(sizeof s_words / sizeof s_words[0])) {
        PSXModNativeRoom o;
        memset(&o, 0, offsetof(PSXModNativeRoom, cone));
        for (int a = 0; a < 3; ++a) {
            memcpy(o.m[a], m + 3 * a, 3 * sizeof(float));
            o.m[a][3] = m[9 + a] + m[3 * a + 1] * FLOOR_SINK;
        }
        o.ofx = cam->ofx; o.ofy = cam->ofy; o.h = cam->h; o.xs = cam->xs;
        o.behind = 1;
        o.ncone = cone->n;
        memcpy(o.cone, cone->pl, sizeof o.cone[0] * (size_t)cone->n);
        const uint32_t w = fine_word(fine, &o, 0, 0);
        if (w) { s_words[s_nwords++] = w; return; }
    }
    PSXModNativePoly poly;
    memset(&poly, 0, sizeof poly);
    poly.code = 0x28;
    poly.flags = PSX_MOD_NATIVE_ORDERED;
    static const int ring[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int r = 0; r < g.d; ++r)
        for (int c = 0; c < g.w; ++c) {
            uint32_t w = 0;
            if (cells) w = psx_mod_read_word(FLOOR_COLORS + 4u * psx_mod_read_byte(cells + (uint32_t)((r + 1) * g.w + c)));
            w = tile_word(p->kind, c, r, w);
            PV v[4];
            for (int k = 0; k < 4; ++k) {
                float x = (float)((c + ring[k][0]) * 87 - g.hw), z = (float)((r + ring[k][1]) * 87 - g.hd);
                /* on under the back and side walls, as in the room itself:
                 * else a hair of what is behind shows along their foot */
                if (c + ring[k][0] == 0) x -= FLOOR_TUCK;
                if (c + ring[k][0] == g.w) x += FLOOR_TUCK;
                if (r + ring[k][1] == g.d) z += FLOOR_TUCK;
                if (r + ring[k][1] == 0) z -= FLOOR_TUCK;
                /* a hair under its true height: drawn at true depth, it would
                 * fight the door sills and rugs lying on it (and hide them) */
                const float y = FLOOR_SINK;
                v[k] = (PV){m[0] * x + m[1] * y + m[2] * z + m[9], m[3] * x + m[4] * y + m[5] * z + m[10],
                            m[6] * x + m[7] * y + m[8] * z + m[11], 0, 0,
                            {(float)(w & 0xFF), (float)(w >> 8 & 0xFF), (float)(w >> 16 & 0xFF)}};
            }
            poly.zorder = PORTAL_Z + back + 12000.0f;
            /* at its true depth, as the room's own floor hides what lies
             * under it: the kitchen's cellar stairs go down past its edge,
             * and their walls and landing, drawn after it, came out over it
             * as white and brown bands */
            poly.flags = PSX_MOD_NATIVE_EXACT | PSX_MOD_NATIVE_BEHIND;
            queue_in_cone(v, 4, cone, cam, &poly);
        }
}

/* a doorway of the next room, as seen from this one */
static Portal portal_behind(const Portal* a, const Portal* b) {
    Portal o = *b;
    for (int k = 0; k < 4; ++k) {
        const float x = b->q[k][0], z = b->q[k][2];
        o.q[k][0] = x * a->c + z * a->s + a->t[0];
        o.q[k][1] = b->q[k][1] + a->t[1];
        o.q[k][2] = -x * a->s + z * a->c + a->t[2];
    }
    o.n[0] = b->n[0] * a->c + b->n[2] * a->s;
    o.n[2] = -b->n[0] * a->s + b->n[2] * a->c;
    o.d = b->d + o.n[0] * a->t[0] + o.n[2] * a->t[2];
    o.c = b->c * a->c - b->s * a->s;
    o.s = b->s * a->c + b->c * a->s;
    o.t[0] = b->t[0] * a->c + b->t[2] * a->s + a->t[0];
    o.t[1] = b->t[1] + a->t[1];
    o.t[2] = -b->t[0] * a->s + b->t[2] * a->c + a->t[2];
    return o;
}

/* is anything of the doorway p inside the cone? */
static int portal_in(const Portal* p, const Cone* cone, const Cam* cam) {
    PV a[32], b[32];
    int n = 4;
    for (int i = 0; i < 4; ++i) {
        float v[3] = {(float)cam->tx, (float)cam->ty, (float)cam->tz};
        for (int x = 0; x < 3; ++x)
            for (int y = 0; y < 3; ++y) v[x] += (float)cam->r[3 * x + y] * p->q[i][y] / 4096.0f;
        a[i] = (PV){v[0], v[1], v[2], 0, 0, {0, 0, 0}};
    }
    for (int i = 0; i < cone->n && n >= 3; ++i) {
        n = clip_pv(a, n, cone->pl[i], 1.0f, b);
        memcpy(a, b, sizeof(PV) * (size_t)n);
    }
    return n >= 3;
}

/* All of the level's rooms and furniture, as they are drawn in their room and as they
 * are seen through a doorway, put on the card before anybody sees them: some 20 ms of
 * it each time. 1: nothing is left (tomjerry_ready.c) */
static void prepare_model(uint32_t model) {
    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    int nv = (int16_t)psx_mod_read_half(vs + 4u), dx;
    if (nv <= 0) return;
    if (nv > MAX_VERTS) nv = MAX_VERTS;
    const int dz = model_shift(model, nv, &dx);
    for (int back = 0; back < 2; ++back) {
        const KeptRoom* k = kept_room(model, vs, nv, dx, dz, back);
        if (k && k->id) psx_mod_native_room_prepare(k->id);
        const uint32_t fine = k && k->fine ? fine_id(k->fine) : 0;
        if (fine) psx_mod_native_room_prepare(fine);
        for (int f = 0; k && k->part && f < 64; ++f) {
            FineModel* const p = fine_part(k->fine, f);
            const uint32_t id = p ? fine_id(p) : 0;
            if (!p) break;
            if (id) psx_mod_native_room_prepare(id);
        }
    }
}
static double ms_now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}
int tj_rooms_prepare(int restart, int* done, int* all) {
    static int s_room, s_k, s_n;
    static int s_slow;               /* test (TJ_READY_SLOW): a PC that takes so many ms for each */
    if (restart) {
        const char* v = getenv("TJ_READY_SLOW");
        s_slow = v ? atoi(v) : 0;
        s_new_log = getenv("TJ_READY_LOG") != NULL;
        s_room = s_k = s_n = 0;
        return 0;
    }
    const int rooms = s_on && psx_mod_native_supported() ? level_room_count() : 0;
    int total = 0;
    for (int i = 0; i < rooms; ++i) total += 1 + psx_mod_read_byte(level_room(i) + 4u);
    const double from = ms_now();
    while (s_room < rooms && ms_now() - from < 20.0) {
        const uint32_t sect = level_room(s_room);
        if (s_k == 0) (void)portals_of(sect);
        else {
            const uint32_t model = slot_model(psx_mod_read_half(sect + 8u + 12u * (uint32_t)(s_k - 1)));
            const uint32_t door = model ? cooker_door(model) : 0;
            if (model) prepare_model(model);
            if (door) prepare_model(door);
        }
        for (const double t = ms_now(); s_slow > 0 && ms_now() - t < s_slow;) {}
        ++s_n;
        if (++s_k > psx_mod_read_byte(sect + 4u)) { s_k = 0; ++s_room; }
    }
    *done = s_n; *all = total;
    return s_room >= rooms;
}

static void draw_behind(struct CPUState* cpu, const Portal* p, const Cone* cone, const Cam* cam, int depth) {
    static const float none[3] = {0, 0, 0};
    const float back = s_topping ? 0.0f : 4000.0f * (float)depth;
    Cone cuts[MAX_PORTALS];
    int ncuts = 0;
    float m[12];
    if (depth + 1 < MAX_DEPTH) {
        const PortalRoom next = *portals_of(p->dest);
        for (int i = 0; i < next.n; ++i) {
            const Portal q = portal_behind(p, &next.p[i]);
            Cone c;
            if (!cone_of(&q, cam, none, &c) || !portal_in(&q, cone, cam)) continue;
            cuts[ncuts++] = c;
            for (int k = 0; k < cone->n; ++k)
                if (k != 5) memcpy(c.pl[c.n++], cone->pl[k], sizeof c.pl[0]);
            draw_behind(cpu, &q, &c, cam, depth + 1);
        }
    }
    portal_floor(p, cone, cam, back);
    /* The rooms have no front wall, the camera looks in there. Come in by a
     * side door and one sees it: the back wall stands in for it, turned round
     * (from outside, where a front door is looked through, it does not show) */
    const uint32_t shell = slot_model(psx_mod_read_half(p->dest + 8u));
    Grid pg;
    /* the doorway's middle in the next room: on its open front side (z low)
     * the turned wall would stand in the doorway itself, and what of it faces
     * this way (the tops of its skirting, its door's posts) hangs in the air */
    float mx = 0, mz = 0;
    for (int k = 0; k < 4; ++k) { mx += 0.25f * (p->q[k][0] - p->t[0]); mz += 0.25f * (p->q[k][2] - p->t[2]); }
    const float dz_next = mx * p->s + mz * p->c;
    if (shell && !s_topping && grid_at(p->dest, &pg) && dz_next > 60.0f - (float)pg.hd) {
        portal_matrix(p, cam, -1, 0, 0, 0, 0, m);
        portal_model(shell, m, cone, cam, 2, back + 300.0f, NULL, 0, (float)pg.hd - 45.0f);
    }
    const uint32_t live = room_of(cpu, (uint32_t)p->kind);
    int drawn = 0;
    if (live) {                                     /* somebody is there: its furniture as it stands now */
        uint32_t o = psx_mod_read_word(live + 776u);
        for (int guard = 0; o >= 0x80000000u && guard < 512; ++guard, o = psx_mod_read_word(o + 180u)) {
            const uint32_t fn = psx_mod_read_word(o + 184u), model = psx_mod_read_word(o + 176u);
            const uint32_t how = psx_mod_read_byte(o + 236u);
            if (model < 0x80000000u || (fn != 0x8003F5D4u && fn != 0x8003F870u)) continue;
            /* the kinds the game draws where they stand (0x8003F618: the
             * shell; 0x8003F660: furniture, traps, weapons lying about);
             * not one held in a hand (0x8003F69C) or not drawn */
            const uint32_t kind_fn = how > 12u ? 0 : psx_mod_read_word(OBJ_TYPES + 4u * how);
            if (fn == 0x8003F5D4u && kind_fn != 0x8003F618u && kind_fn != 0x8003F660u) continue;
            /* what lies about and what somebody has placed is found out on going in: seen from
             * here it gave away the traps, and what there is to pick up */
            if (model != shell && (tj_trap_part(o) || (is_loose(o) && (!s_topping || how == 5u)))) continue;      /* (5: put down) */
            const float a = (float)(int16_t)psx_mod_read_half(o + 26u) * 3.14159265f / 2048.0f;
            portal_matrix(p, cam, cosf(a), sinf(a), (float)(int16_t)psx_mod_read_half(o), (float)(int16_t)psx_mod_read_half(o + 2u),
                          (float)(int16_t)psx_mod_read_half(o + 4u), m);
            portal_model(model, m, cone, cam, model == shell, back, cuts, ncuts, 0);
            preview_seen(p->kind, o, model, how);
            ++drawn;
        }
    }
    preview_seen(p->kind, 0, 0, 0);
    /* nobody there -- or the room is being set up or let go as one goes
     * through a door (its list still empty): the level's own furniture. What is
     * also a trap (the kitchen's units, the fridge, the radio, ..) always comes from
     * here, still: that one has set it (it blinks), or sprung it, does not show */
    const int n = psx_mod_read_byte(p->dest + 4u);
    for (int k = 0; k < n; ++k) {
        const uint32_t o = p->dest + 8u + 12u * (uint32_t)k, model = slot_model(psx_mod_read_half(o));
        const int trap = k ? tj_trap_slot(psx_mod_read_half(o)) : 0;
        if (!model || (drawn && !trap)) continue;
        const float a = (float)(int16_t)psx_mod_read_half(o + 8u) * 3.14159265f / 180.0f;
        portal_matrix(p, cam, cosf(a), sinf(a), (float)(int16_t)psx_mod_read_half(o + 2u), (float)(int16_t)psx_mod_read_half(o + 4u),
                      (float)(int16_t)psx_mod_read_half(o + 6u), m);
        portal_model(model, m, cone, cam, k == 0, back, cuts, ncuts, 0);
        const uint32_t door = cooker_door(model);
        if (door) {                             /* the game adds it when the room comes alive */
            const float c = cosf(a), sn = sinf(a), ox = 295.0f, oz = -65.0f;
            portal_matrix(p, cam, c, sn, (float)(int16_t)psx_mod_read_half(o + 2u) + ox * c + oz * sn,
                          (float)(int16_t)psx_mod_read_half(o + 4u) - 23.0f,
                          (float)(int16_t)psx_mod_read_half(o + 6u) - ox * sn + oz * c, m);
            portal_model(door, m, cone, cam, 0, back, cuts, ncuts, 0);
        }
    }
    portal_matrix(p, cam, 1, 0, 0, 0, 0, m);
    for (int k = 0; k < s_npieces; ++k) {
        const Piece* pc = &s_pieces[k];
        if (pc->room != p->kind) continue;
        PV v[3];
        for (int q = 0; q < 3; ++q) {
            const float* f = pc->v[q];
            v[q] = (PV){m[0] * f[0] + m[1] * f[1] + m[2] * f[2] + m[9], m[3] * f[0] + m[4] * f[1] + m[5] * f[2] + m[10],
                        m[6] * f[0] + m[7] * f[1] + m[8] * f[2] + m[11], f[3], f[4], {128, 128, 128}};
        }
        PSXModNativePoly t;
        memset(&t, 0, sizeof t);
        t.code = 0x24;
        t.tpage = pc->tpage;
        t.clut = pc->clut;
        t.flags = PSX_MOD_NATIVE_ORDERED | PSX_MOD_NATIVE_BEHIND;
        t.zorder = PORTAL_Z + back + 100.0f + (v[0].z + v[1].z + v[2].z) / 3.0f;
        queue_in_cone(v, 3, cone, cam, &t);
    }
}

/* Daylight behind all that is seen through a doorway: the next room's windows
 * have their painted garden only where the game's own camera looks. */
static void portal_sky(const Portal* p, const Cone* cone, const Cam* cam) {
    PV v[4];
    for (int i = 0; i < 4; ++i) {
        float a[3] = {(float)cam->tx, (float)cam->ty, (float)cam->tz};
        /* not down to the ground (as room_sky): under the doorway the next
         * room's floor ends, and sky there showed as a pale line along its
         * edge (the garden's door step, the foot of its fence) */
        float q[3] = {p->q[i][0], p->q[i][1], p->q[i][2]};
        if (i >= 2) q[1] -= 30.0f;
        for (int x = 0; x < 3; ++x)
            for (int y = 0; y < 3; ++y) a[x] += (float)cam->r[3 * x + y] * q[y] / 4096.0f;
        /* on the same sight lines, beyond the wall */
        v[i] = (PV){a[0] * 1.2f, a[1] * 1.2f, a[2] * 1.2f, 0, 0, {0, 0, 0}};
        static const float up[3] = {144, 168, 240}, low[3] = {208, 224, 248};
        memcpy(v[i].c, i < 2 ? up : low, sizeof up);
    }
    PSXModNativePoly s;
    memset(&s, 0, sizeof s);
    s.code = 0x38;
    s.flags = PSX_MOD_NATIVE_ORDERED | PSX_MOD_NATIVE_BEHIND;
    s.zorder = PORTAL_Z + 30000.0f;
    queue_in_cone(v, 4, cone, cam, &s);
}

/* is there a board of ours (end_caps) on this model's wall at x? then the
 * front reaches 71 further out */
static float cap_out(uint32_t model, float x) {
    const int nv = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 4u) + 4u);
    const int n0 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 12u) + 4u);
    const int n1 = (int16_t)psx_mod_read_half(model + psx_mod_read_word(model + 16u) + 4u);
    for (size_t a = 0; a < sizeof k_caps / sizeof k_caps[0]; ++a)
        if (k_caps[a].nv == nv && k_caps[a].n0 == n0 && k_caps[a].n1 == n1 && fabsf((float)k_caps[a].x - x) < 5.0f)
            return x + (x < 0 ? -71.0f : 71.0f);
    return x;
}
/* A side wall's front end, in the model's coordinates, from the grid's edge
 * X: its depth (the nearest tall corner on or a little past that line: the
 * wall, a bay window's post) and how far out its front reaches there. */
static int side_front(uint32_t model, float X, float* zf, float* xo, float* ystep, float* xlow, float* zfs) {
    const uint32_t vs = model + psx_mod_read_word(model + 4u);
    const int nv = (int16_t)psx_mod_read_half(vs + 4u);
    const float sg = X < 0 ? -1.0f : 1.0f;
    float z0 = 1e9f;
    for (int i = 0; i < nv && nv <= 4096; ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        const float x = (float)(int16_t)psx_mod_read_half(e), y = (float)(int16_t)psx_mod_read_half(e + 2u),
                    z = (float)(int16_t)psx_mod_read_half(e + 4u), out = sg * (x - X);
        if (out < -40.0f || out > 160.0f || y > -250.0f) continue;
        if (z < z0) z0 = z;
    }
    if (z0 > 1e8f) return 0;
    float best = X;
    int found = 0;
    for (int i = 0; i < nv && nv <= 4096; ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        const float x = (float)(int16_t)psx_mod_read_half(e), z = (float)(int16_t)psx_mod_read_half(e + 4u), out = sg * (x - X);
        if (out < -30.0f || out > 100.0f || fabsf(z - z0) > 40.0f) continue;
        if (sg * (x - best) > 0 || !found) best = x;
        found = 1;
    }
    *zf = z0;
    /* the wall's own face (no board, a post or a frame past it): the board
     * drawn there (end_caps) reaches 71 out */
    *xo = found && sg * (best - X) > 0 ? best : cap_out(model, best);
    /* a bay window's post reaches out only down to the sill: under it the
     * front is the wall's, further in */
    float yb = -1e9f, xl = -1e9f;
    for (int i = 0; i < nv && nv <= 4096; ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        const float x = (float)(int16_t)psx_mod_read_half(e), y = (float)(int16_t)psx_mod_read_half(e + 2u),
                    z = (float)(int16_t)psx_mod_read_half(e + 4u);
        if (fabsf(z - z0) > 40.0f || fabsf(x - *xo) > 4.0f) continue;
        if (y > yb) yb = y;
    }
    *ystep = yb;
    for (int i = 0; i < nv && nv <= 4096; ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        const float x = (float)(int16_t)psx_mod_read_half(e), y = (float)(int16_t)psx_mod_read_half(e + 2u),
                    z = (float)(int16_t)psx_mod_read_half(e + 4u), out = sg * (x - X);
        if (fabsf(z - z0) > 40.0f || y <= yb + 4.0f || out < -30.0f || out > 100.0f) continue;
        if (xl < -1e8f || sg * (x - xl) > 0) xl = x;
    }
    *xlow = xl < -1e8f || yb > -20.0f ? *xo : (sg * (xl - X) > 0 ? xl : cap_out(model, xl));
    /* the line goes through the corner itself: at its own depth */
    float za = 1e9f, zb = 1e9f;
    const float xa = best, xb = xl < -1e8f ? xa : xl;
    for (int i = 0; i < nv && nv <= 4096; ++i) {
        const uint32_t e = vs + 8u + 8u * (uint32_t)i;
        const float x = (float)(int16_t)psx_mod_read_half(e), z = (float)(int16_t)psx_mod_read_half(e + 4u);
        if (fabsf(z - z0) > 40.0f) continue;
        if (fabsf(x - xa) < 1.0f && z < za) za = z;
        if (fabsf(x - xb) < 1.0f && z < zb) zb = z;
    }
    zfs[0] = za < 1e8f ? za : z0;
    zfs[1] = zb < 1e8f ? zb : zfs[0];
    return 1;
}
/* The plane through the camera and a side wall's front end (the vertical
 * line at x, z), facing the point "inside" (all in the room's coordinates).
 * The rooms have no front wall: past that line a wide picture sees out of
 * the room, where nothing seen through the wall may show. */
static int front_plane(const Cam* cam, float x, float zf, const float* inside, float* pl) {
    float a[3][3];
    const float w[3][3] = {{x, 0, zf}, {x, -400.0f, zf}, {inside[0], inside[1], inside[2]}};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            a[j][i] = (float)(i == 0 ? cam->tx : i == 1 ? cam->ty : cam->tz);
            for (int k = 0; k < 3; ++k) a[j][i] += (float)cam->r[3 * i + k] * w[j][k] / 4096.0f;
        }
    float n[3] = {a[0][1] * a[1][2] - a[0][2] * a[1][1], a[0][2] * a[1][0] - a[0][0] * a[1][2], a[0][0] * a[1][1] - a[0][1] * a[1][0]};
    const float sd = n[0] * a[2][0] + n[1] * a[2][1] + n[2] * a[2][2];
    if (sd == 0) return 0;
    for (int i = 0; i < 3; ++i) pl[i] = sd < 0 ? -n[i] : n[i];
    pl[3] = 0;
    return 1;
}

/* The same daylight behind the room one is in. Its windows show the painted
 * garden only where the PS1 camera looked; wider, the rest of the glass was
 * the black of nothing drawn, while seen from the next room (portal_sky) it
 * is sky. Planes on the room's own walls, at the far depth: they show only
 * where the walls have holes. */
static void room_sky(uint32_t sect, const Cam* cam) {
    Grid g;
    const uint32_t shell = slot_model(psx_mod_read_half(sect + 8u));
    if (!shell || !grid_at(sect, &g)) return;
    const float ox = (float)(int16_t)psx_mod_read_half(sect + 10u), oy = (float)(int16_t)psx_mod_read_half(sect + 12u),
                oz = (float)(int16_t)psx_mod_read_half(sect + 14u);
    /* the walls stand round the floor's grid (left, right, back; the front is
     * open). What of each the shell fills: the span along it and the height,
     * from its corners in that plane (the stage sets stand further out) */
    static uint32_t s_model, s_sect;
    static float span[3][4], plane[3];
    if (shell != s_model || sect != s_sect) {
        const uint32_t vs = shell + psx_mod_read_word(shell + 4u);
        const int nv = (int16_t)psx_mod_read_half(vs + 4u);
        if (nv <= 0 || nv > 4096) return;
        plane[0] = -(float)g.hw; plane[1] = (float)g.hw; plane[2] = (float)g.hd;
        for (int w = 0; w < 2; ++w) {
            /* a side wall off the grid's edge (the dining room's bay stands
             * out past it, nothing of the shell on that line): the plane of
             * its tallest stretch a little further out */
            const float sg = w ? 1.0f : -1.0f;
            int on = 0;
            float best = 0, longest = 0;
            for (int i = 0; i < nv; ++i) {
                const uint32_t e = vs + 8u + 8u * (uint32_t)i;
                const float x = (float)(int16_t)psx_mod_read_half(e) + ox, y = (float)(int16_t)psx_mod_read_half(e + 2u) + oy;
                if (fabsf(x - plane[w]) <= 20.0f) on = 1;
                const float out = sg * (x - plane[w]);
                if (out <= 20.0f || out >= 160.0f || y >= -300.0f) continue;
                float lo = 1e9f, hi = -1e9f;   /* how long a stretch of wall stands on this line */
                for (int j = 0; j < nv; ++j) {
                    const uint32_t f = vs + 8u + 8u * (uint32_t)j;
                    if ((float)(int16_t)psx_mod_read_half(f) + ox != x) continue;
                    const float z = (float)(int16_t)psx_mod_read_half(f + 4u);
                    if (z < lo) lo = z;
                    if (z > hi) hi = z;
                }
                if (hi - lo > longest) { longest = hi - lo; best = x; }
            }
            if (!on && longest > 0) plane[w] = best;
        }
        for (int w = 0; w < 3; ++w) {
            const int ax = w < 2 ? 0 : 2, along = w < 2 ? 2 : 0;
            const float o[3] = {ox, oy, oz};
            span[w][0] = span[w][2] = 1e9f; span[w][1] = span[w][3] = -1e9f;
            for (int i = 0; i < nv; ++i) {
                const uint32_t e = vs + 8u + 8u * (uint32_t)i;
                if (fabsf((float)(int16_t)psx_mod_read_half(e + 2u * (uint32_t)ax) + o[ax] - plane[w]) > 20.0f) continue;
                const float u = (float)(int16_t)psx_mod_read_half(e + 2u * (uint32_t)along) + o[along], y = (float)(int16_t)psx_mod_read_half(e + 2u) + oy;
                if (u < span[w][0]) span[w][0] = u;
                if (u > span[w][1]) span[w][1] = u;
                if (y < span[w][2]) span[w][2] = y;
                if (y > span[w][3]) span[w][3] = y;
            }
        }
        s_model = shell;
        s_sect = sect;
    }
    Cone near;
    near.n = 1;
    near.pl[0][0] = near.pl[0][1] = 0; near.pl[0][2] = 1.0f; near.pl[0][3] = -NEAR_Z;
    PSXModNativePoly t;
    memset(&t, 0, sizeof t);
    t.code = 0x38;
    t.flags = PSX_MOD_NATIVE_ORDERED | PSX_MOD_NATIVE_BEHIND;
    t.zorder = PORTAL_Z + 30000.0f;
    for (int w = 0; w < 3; ++w) {
        if (span[w][1] - span[w][0] < 1.0f || span[w][3] - 30.0f - span[w][2] < 1.0f) continue;
        /* a side wall's window reaches its front end, and its deep sill is
         * seen past it at a slant: the sky goes on toward the front, but not
         * past the line where the wall ends (out of the room); in two bands
         * where that line steps in under a bay window's sill */
        float zf = 0, xo = 0, ys = 1e9f, xl = 0, zfs[2] = {0, 0};
        const int cut = w < 2 && side_front(shell, (w ? (float)g.hw : -(float)g.hw) - ox, &zf, &xo, &ys, &xl, zfs);
        const float ytop = span[w][2], ybot = span[w][3] - 30.0f;
        /* the band's edge a little over the sill: the sky lies further back
         * than the sill's front, at that height it shows lower down, past
         * the post's foot */
        ys -= 25.0f;
        for (int band = 0; band < 2; ++band) {
            const float y0 = band ? (cut && ys + oy > ytop && ys + oy < ybot ? ys + oy : ybot) : ytop;
            const float y1 = band ? ybot : (cut && ys + oy > ytop && ys + oy < ybot ? ys + oy : ybot);
            if (y1 - y0 < 1.0f) continue;
            Cone sc = near;
            float lo_along = span[w][0];
            if (cut) {
                const float in[3] = {plane[w] * 0.5f, -100.0f, zf + oz + 200.0f};
                if (front_plane(cam, (band ? xl : xo) + ox, zfs[band] + oz, in, sc.pl[sc.n])) { ++sc.n; lo_along -= 400.0f; }
            }
            PV q[4];
            for (int i = 0; i < 4; ++i) {
                /* not down to the ground: the floor has no depth, the sky would
                 * lie over its far edge, a pale line along a fence's foot; no
                 * window comes that low */
                const float u = i == 1 || i == 2 ? span[w][1] : lo_along, y = i < 2 ? y0 : y1;
                /* grid coordinates, as the shell's corners above; to the model's */
                const float p3[3] = {(w < 2 ? plane[w] : u) - ox, y - oy, (w < 2 ? u : plane[w]) - oz};
                float v[3] = {(float)cam->tx, (float)cam->ty, (float)cam->tz};
                for (int a2 = 0; a2 < 3; ++a2)
                    for (int b2 = 0; b2 < 3; ++b2) v[a2] += (float)cam->r[3 * a2 + b2] * (p3[b2] + (b2 == 0 ? ox : b2 == 1 ? oy : oz)) / 4096.0f;
                /* the colour from the height, the same in both bands */
                static const float up[3] = {144, 168, 240}, low[3] = {208, 224, 248};
                const float f = ybot > ytop ? (y - ytop) / (ybot - ytop) : 0.0f;
                q[i] = (PV){v[0], v[1], v[2], 0, 0, {0, 0, 0}};
                for (int c = 0; c < 3; ++c) q[i].c[c] = up[c] + (low[c] - up[c]) * f;    /* y grows downwards */
            }
            queue_in_cone(q, 4, &sc, cam, &t);
        }
    }
}

static uint32_t draw_portals(struct CPUState* cpu, uint32_t prim, uint32_t entry, int view, int kind, const Cam* cam) {
    const int rooms = level_room_count();
    uint32_t sect = 0;
    for (int i = 0; i < rooms && !sect; ++i)
        if (psx_mod_read_byte(level_room(i) + 5u) == (uint8_t)kind) sect = level_room(i);
    if (!sect) return prim;
    static const float none[3] = {0, 0, 0};
    const PortalRoom here = *portals_of(sect), *pr = &here;
    s_nwords = 0;
    {   /* no room drawn for a while (the menus, a level loading): work the
         * doorways out afresh, from the rooms as they are once it is in */
        static clock_t s_seen;
        const clock_t now = clock();
        if (now - s_seen > CLOCKS_PER_SEC / 2) s_portal_rooms = 0;
        s_seen = now;
    }
    room_sky(sect, cam);
    for (int i = 0; i < pr->n; ++i) {
        const Portal* p = &pr->p[i];
        Cone cone;
        if (!cone_of(p, cam, none, &cone)) continue;
        float wlo, whi;
        if (p->n[0] != 0 && wall_span(sect, 0, p->q[0][0] - p->n[0], &wlo, &whi)) {
            float in[3] = {0, 0, 0};
            for (int k = 0; k < 4; ++k) for (int a = 0; a < 3; ++a) in[a] += 0.25f * p->q[k][a];
            if (front_plane(cam, p->q[0][0] - p->n[0], wlo, in, cone.pl[cone.n])) ++cone.n;
        }
        portal_sky(p, &cone, cam);
        draw_behind(cpu, p, &cone, cam, 0);
    }
    static int most, full;
    if (s_nwords > most + 500) {
        most = s_nwords;
        fprintf(stdout, "TOMJERRY DOORS: up to %d polygons seen through doorways\n", most);
        fflush(stdout);
    }
    if (tj_big_memory() && flush_far(view + 2 * g_tj_pass, entry)) return prim;
    if (!full++) { fprintf(stdout, "TOMJERRY DOORS: %d polygons in the game's own buffer\n", s_nwords); fflush(stdout); }
    return flush_words(prim, entry);
}

#include "tomjerry_top.h"

static int floor_filter(struct CPUState* cpu, uint32_t address) {
    if (s_on) view_columns();
    (void)address;
    if (!s_on || !psx_mod_native_supported()) return 0;
    const uint32_t view = psx_mod_read_word(VIEWS + 4u * (cpu->gpr[4] & 0xFFFFu));
    const int kind = (int8_t)psx_mod_read_byte(view + 692u);
    const uint32_t room = room_of(cpu, (uint32_t)kind);
    if (!room) return 0;
    const uint32_t grid = psx_mod_read_word(room);
    const int w = psx_mod_read_half(grid), d = psx_mod_read_half(grid + 2u);
    if ((w + 1) * (d + 1) > MAX_GRID) return 0;
    if (s_unshown) return 1;
    const uint32_t tiles = psx_mod_read_word(view + 312u + 4u * psx_mod_read_word(FRAME_BUF));
    /* every column: the game's window round the camera (even widened) left
     * the floor short of a side wall at the edge of a wide picture, the sky
     * showing in a strip along the wall's foot. The buffer holds them all. */
    const int lo = 0, hi = w, cnt = hi - lo;

    const uint32_t* c = cpu->gte_ctrl;
    const int64_t r[9] = {
        (int16_t)c[0], (int16_t)(c[0] >> 16), (int16_t)c[1],
        (int16_t)(c[1] >> 16), (int16_t)c[2], (int16_t)(c[2] >> 16),
        (int16_t)c[3], (int16_t)(c[3] >> 16), (int16_t)c[4]};
    const int64_t tx = (int32_t)c[5], ty = (int32_t)c[6], tz = (int32_t)c[7];
    const float ofx = (float)(int32_t)c[24] / 65536.0f, ofy = (float)(int32_t)c[25] / 65536.0f;
    const float h = (float)(c[26] & 0xFFFFu), xs = psx_mod_gte_x_scale();
    const uint32_t verts = psx_mod_read_word(room + 4u);
    for (int row = 0; row <= d; ++row)
        for (int col = lo; col <= hi && cnt >= 0; ++col) {
            const uint32_t e = verts + 8u * (uint32_t)(row * (w + 1) + col);
            int64_t X = (int16_t)psx_mod_read_half(e), Y = (int16_t)psx_mod_read_half(e + 2u), Z = (int16_t)psx_mod_read_half(e + 4u);
            /* The floor stops on the line where the walls stand: drawn with
             * the walls' own corners there, a hair of background stays
             * between them at high resolution. Under the back and side walls
             * it goes on a little; the walls cover it. */
            const int nb[4][2] = {{row == d && d > 0 ? row - 1 : -1, col}, {row, col == 0 && w > 0 ? 1 : -1}, {row, col == w && w > 0 ? w - 1 : -1},
                                  {row == 0 && d > 0 ? 1 : -1, col}};   /* row 0: the far edge, at the back wall or fence */
            for (int k = 0; k < 4; ++k) {
                if (nb[k][0] < 0 || nb[k][1] < 0) continue;
                const uint32_t f = verts + 8u * (uint32_t)(nb[k][0] * (w + 1) + nb[k][1]);
                const float ax = (float)(X - (int16_t)psx_mod_read_half(f)), az = (float)(Z - (int16_t)psx_mod_read_half(f + 4u));
                const float len = sqrtf(ax * ax + az * az);
                if (len > 1.0f) { X += (int64_t)lrintf(ax * FLOOR_TUCK / len); Z += (int64_t)lrintf(az * FLOOR_TUCK / len); }
            }
            s_grid[row * (w + 1) + col] = project(r, tx, ty, tz, ofx, ofy, h, xs, X, Y, Z);
        }
#define G(rr, cc) (&s_grid[(rr) * (w + 1) + (cc)])

    const uint32_t ot = psx_mod_read_word(FLOOR_OT);
    uint32_t prim = psx_mod_read_word(PRIM_PTR);
    PSXModNativePoly p;
    int own_tiles = s_npieces != 0;
    for (int i = 0; i < s_ntiles; ++i) own_tiles |= s_tiles[i].room == kind;
    FineModel* const fine = own_tiles ? NULL : fine_floor(kind, w, d);
    if (getenv("TJ_ROOMS_LOG")) {
        static int said;
        if (said++ == 400)
            for (int row = 0; row <= d; ++row)
                for (int col = 0; col <= w; ++col) {
                    const uint32_t e = verts + 8u * (uint32_t)(row * (w + 1) + col);
                    printf("TJ FLOOR %d %d %d %d %d %06X\n", row, col, (int16_t)psx_mod_read_half(e), (int16_t)psx_mod_read_half(e + 2u), (int16_t)psx_mod_read_half(e + 4u),
                           row && col < w ? psx_mod_read_word(tiles + 24u * (uint32_t)(w * row + col) + 4u) & 0xFFFFFFu : 0);
                }
        fflush(stdout);
    }
    const uint32_t fine_floor_id = fine && prim_room(prim) ? fine_id(fine) : 0;
    if (fine_floor_id) {
        PSXModNativeRoom o;
        room_camera(&o, r, tx, ty, tz, ofx, ofy, h, xs);
        o.bias = 60000.0f;             /* behind the rugs, and those behind all the rest */
        prim = link_word(prim, ot + 8u, fine_word(fine, &o, 0, 0));
    }
    for (int row = fine_floor_id ? 0 : d; row >= 1; --row)
        for (int k = 0; k < cnt; ++k) {
            const int col = lo + k;
            const uint32_t word = tile_word(kind, col, row - 1, psx_mod_read_word(tiles + 24u * (uint32_t)(w * row + col) + 4u));
            const Vtx* q[4] = {G(row, col), G(row, col + 1), G(row - 1, col), G(row - 1, col + 1)};
            if (q[0]->z < NEAR_Z || q[1]->z < NEAR_Z || q[2]->z < NEAR_Z || q[3]->z < NEAR_Z) continue;
            memset(&p, 0, sizeof p);
            p.code = (uint8_t)(word >> 24) & ~0x04u;   /* flat colour */
            p.nverts = 4;
            p.flags = PSX_MOD_NATIVE_NO_DEPTH;
            for (int v = 0; v < 4; ++v) set_vtx(&p.v[v], q[v], word & 0xFFFFFFu);
            prim = link_poly(prim, ot + 8u, &p);
        }
    /* the front edge: a textured strip hanging from each front vertex */
    const uint32_t edge = psx_mod_read_word(view + 1056u);
    const uint32_t uvclut = psx_mod_read_word(edge + 12u), wh = psx_mod_read_word(edge + 16u);
    const uint16_t tp = (uint16_t)psx_mod_read_word(edge);
    const float ew = (float)(wh & 0xFFFFu), eh = (float)(wh >> 16);
    for (int k = 0; k < cnt; ++k) {
        const Vtx* a = G(0, lo + k);
        if (a->z < NEAR_Z) continue;
        memset(&p, 0, sizeof p);
        p.code = 0x2C;   /* textured quad, colour 0x606060 as the game's sprite */
        p.nverts = 4;
        p.flags = PSX_MOD_NATIVE_NO_DEPTH;
        p.clut = (uint16_t)(uvclut >> 16);
        p.tpage = tp;
        const uint8_t u0 = (uint8_t)uvclut, v0 = (uint8_t)(uvclut >> 8);
        const float dx[4] = {0, ew, 0, ew}, dy[4] = {0, 0, eh, eh};
        for (int v = 0; v < 4; ++v) {
            p.v[v].x = a->sx + dx[v];
            p.v[v].y = a->sy + dy[v];
            p.v[v].z = a->z;
            p.v[v].u = (uint8_t)(u0 + (dx[v] > 0 ? ew - 1.0f : 0.0f));
            p.v[v].v = (uint8_t)(v0 + (dy[v] > 0 ? eh - 1.0f : 0.0f));
            p.v[v].color = 0x606060u;
        }
        prim = link_poly(prim, ot + 8u, &p);
    }
    /* their texture page, as the game sets it (DR_TPAGE, SetDrawTPage(p,0,0,tp)) */
    psx_mod_write_word(prim + 4u, 0xE1000000u | (tp & 0x09FFu));
    psx_mod_write_word(prim, psx_mod_read_word(ot + 8u) | 0x01000000u);
    psx_mod_write_word(ot + 8u, prim);
    prim += 8u;
    /* strips in front of the front row's door cells (screen-space mirror of
     * the first row, done in 3D here) */
    const uint32_t cells = grid + psx_mod_read_half(grid + 6u);
    for (int k = 0; k < cnt; ++k) {
        const int col = lo + k;
        if (col < 0 || col >= (int16_t)psx_mod_read_half(grid) || (int16_t)psx_mod_read_half(grid + 2u) <= 0) continue;
        if ((psx_mod_read_half(cells + 8u * (uint32_t)col) & 0x7Fu) != 1) continue;     /* (a door, whatever mark something left on it) */
        uint32_t word = tile_word(kind, col, -1, psx_mod_read_word(tiles + 24u * (uint32_t)(w * d + col) + 4u));
        if (fine_floor_id && kind == 7) word = 0x3C9C48u;      /* the new lawn's green, not the bright one */
        Vtx ext[2];
        for (int e = 0; e < 2; ++e) {
            const uint32_t v0 = verts + 8u * (uint32_t)(col + e), v1 = verts + 8u * (uint32_t)((w + 1) + col + e);
            ext[e] = project(r, tx, ty, tz, ofx, ofy, h, xs,
                2 * (int16_t)psx_mod_read_half(v0) - (int16_t)psx_mod_read_half(v1),
                2 * (int16_t)psx_mod_read_half(v0 + 2u) - (int16_t)psx_mod_read_half(v1 + 2u),
                2 * (int16_t)psx_mod_read_half(v0 + 4u) - (int16_t)psx_mod_read_half(v1 + 4u));
        }
        const Vtx* q[4] = {G(0, col), &ext[0], G(0, col + 1), &ext[1]};
        if (q[0]->z < NEAR_Z || q[1]->z < NEAR_Z || q[2]->z < NEAR_Z || q[3]->z < NEAR_Z) continue;
        memset(&p, 0, sizeof p);
        p.code = 0x28;
        p.nverts = 4;
        p.flags = PSX_MOD_NATIVE_NO_DEPTH;
        for (int v = 0; v < 4; ++v) set_vtx(&p.v[v], q[v], word & 0xFFFFFFu);
        prim = link_poly(prim, ot + 4u, &p);
    }
#undef G
    /* The original has a strip of board along the front edge that stops at the doors: that is how
     * one knows of them, the front wall is never seen. In high detail a board of the same kind,
     * a little into the room, as in many views the edge itself lies under the picture's end. */
    for (int col = 0, gw = (int16_t)psx_mod_read_half(grid); fine_floor_id && col < gw;) {
        int n = 0;
        while (col + n < gw && (psx_mod_read_half(cells + 8u * (uint32_t)(col + n)) & 0x7Fu) != 1) ++n;
        FineModel* const board = n ? fine_band(n) : NULL;
        if (board && prim_room(prim)) {
            const uint32_t v0 = verts + 8u * (uint32_t)col, v1 = v0 + 8u * (uint32_t)n;
            PSXModNativeRoom o;
            room_camera(&o, r, tx, ty, tz, ofx, ofy, h, xs);
            o.bias = 30000.0f;             /* as the rugs */
            prim = link_word(prim, ot + 4u, fine_word(board, &o, ((int16_t)psx_mod_read_half(v0) + (int16_t)psx_mod_read_half(v1)) / 2, (int16_t)psx_mod_read_half(v0 + 4u)));
        }
        col += n ? n : 1;
    }
    {
        const Cam cam = {r, tx, ty, tz, ofx, ofy, h, xs};
        prim = draw_portals(cpu, prim, ot + 4u, (int)(cpu->gpr[4] & 0xFFFFu), kind, &cam);
    }
    /* the free pieces of this room, depth-tested, after the floor (the
     * door strips' entry: drawn after the floor's) */
    if (s_npieces) {
        const Cam cam = {r, tx, ty, tz, ofx, ofy, h, xs};
        prim = draw_pieces(prim, ot + 4u, (int8_t)psx_mod_read_byte(view + 692u), &cam);
    }
    psx_mod_write_word(PRIM_PTR, prim);
    return 1;
}

/* ---- Tom and Jerry: GAME.OVL 0x800785E8 (model, OT, attach matrix, colours)
 * Bones: for each bone the animation frame's matrix is combined with the
 * camera (CompMatrix, EXE 0x8001FA0C) and the bone's vertices are projected
 * into the table at 0x80032820 (SXY, SZ per vertex; other code reads it, so
 * it is filled with the GTE's own integer results). The 10th bone's matrix is
 * copied to the attach matrix (held weapons). Then the shaded textured faces
 * go to the OT at their farthest vertex. */
#define ACTOR_TABLE  0x80032820u
#define ACTOR_SEMI   0x800785E4u   /* s8: semi-transparent codes */
#define ACTOR_NOFACE 0x800785E5u   /* s8: vertices only */
#define ACTOR_ATTACH 0x800785D8u
#define ACTOR_CODE3  0x800785DCu
#define ACTOR_CODE4  0x800785E0u
#define ACTOR_COUNT  0x8006D2D0u
#define ANIM_FRAME   0x800653F8u

/* EXE 0x8001FA0C: out = a * b (matrix and translation), with the GTE */
static void comp_matrix(struct CPUState* cpu, uint32_t a, uint32_t b, uint32_t out) {
    for (uint8_t k = 0; k < 5; ++k) gte_write_ctrl(cpu, k, psx_mod_read_word(a + 4u * k));
    uint32_t ir[3][3];
    for (int col = 0; col < 3; ++col) {
        /* column col of b: m[0][col], m[1][col], m[2][col] */
        const uint32_t v0 = psx_mod_read_half(b + 2u * (uint32_t)col) |
                            ((uint32_t)psx_mod_read_half(b + 6u + 2u * (uint32_t)col) << 16);
        gte_write_data(cpu, 0, v0);
        gte_write_data(cpu, 1, (uint32_t)(int16_t)psx_mod_read_half(b + 12u + 2u * (uint32_t)col));
        gte_execute(cpu, 0x00486012u);
        for (int r = 0; r < 3; ++r) ir[col][r] = gte_read_data(cpu, (uint8_t)(9 + r));
    }
    /* out.m[r][c] = ir[c][r] */
    psx_mod_write_word(out + 0u, (ir[0][0] & 0xFFFFu) | (ir[1][0] << 16));
    psx_mod_write_word(out + 4u, (ir[2][0] & 0xFFFFu) | (ir[0][1] << 16));
    psx_mod_write_word(out + 8u, (ir[1][1] & 0xFFFFu) | (ir[2][1] << 16));
    psx_mod_write_word(out + 12u, (ir[0][2] & 0xFFFFu) | (ir[1][2] << 16));
    psx_mod_write_word(out + 16u, ir[2][2]);   /* swc2 IR3: the whole word */
    /* translation: a.m * b.t (16-bit packed as the original) + a.t */
    gte_write_data(cpu, 0, psx_mod_read_half(b + 20u) | (psx_mod_read_word(b + 24u) << 16));
    gte_write_data(cpu, 1, psx_mod_read_word(b + 28u));
    gte_execute(cpu, 0x00486012u);
    for (uint32_t r = 0; r < 3; ++r)
        psx_mod_write_word(out + 20u + 4u * r,
                           gte_read_data(cpu, (uint8_t)(25 + r)) + psx_mod_read_word(a + 20u + 4u * r));
}

/* ---- a whole character in place of the game's reduced one (personal use) ---- */
#include "tomjerry_cast_hd.h"
#include <emmintrin.h>
#define HD_SPRING_WIDE 0.9f       /* tomjerry_outfit_build.h's */
#define HD_SPRING_TALL 0.62f
static const int8_t k_hd_parent[2][HD_BONES] = {
    {-1, 0, 1, 2, 3, 3, 5, 6, 7, 8, 9, 8, 3, 12, 13, 14, 15, 16, 15, 4, 4, 0, 21, 22, 23, 0, 25, 26, 27, 0, 29, 30, 31},
    {-1, 0, 1, 2, 3, 3, 5, 6, 7, 8, 9, 8, 3, 12, 13, 14, 15, 16, 15, 0, 19, 20, 21, 0, 23, 24, 25, 0, 27, 28, 29}};
static const int16_t k_hd_own[2][HD_BONES][3] = {     /* Jerry's joints, Tom's */
    {{0,-20,0},{0,-29,0},{0,-37,0},{0,-46,0},{0,-56,-1},{-3,-53,0},{-8,-53,0},{-19,-52,0},{-29,-51,0},{-34,-51,0},{-38,-50,0},{-32,-49,-2},
     {4,-53,0},{9,-53,0},{19,-52,0},{29,-51,0},{34,-50,0},{38,-50,0},{33,-49,-2},{10,-74,11},{-10,-75,11},{-7,-20,0},{-7,-13,0},{-6,-5,0},{-6,-1,-5},
     {7,-20,0},{7,-13,0},{6,-5,0},{6,-1,-5},{0,-21,7},{0,-18,13},{0,-17,21},{0,-17,30}},
    {{0,-58,0},{0,-79,1},{0,-104,0},{0,-130,1},{0,-159,1},{-8,-152,4},{-20,-151,4},{-56,-151,5},{-86,-153,5},{-99,-154,5},{-109,-155,5},{-98,-152,-7},
     {9,-151,4},{20,-151,5},{56,-151,6},{86,-153,6},{100,-154,5},{110,-154,5},{98,-152,-7},{-15,-55,-1},{-15,-35,-3},{-14,-10,5},{-18,-6,-18},
     {14,-54,-1},{15,-35,-3},{14,-9,5},{18,-6,-18},{0,-59,21},{0,-53,39},{0,-52,56},{0,-51,73}}};
/* bone: each of the game's bones in this pose (3 x 3, then where it is); cam: the
 * object's matrix to the view. hand: his own hand's place in the view (out). */
static const float* s_hd_top;        /* for the picture from above: that matrix instead of cam, and its word there */
static uint32_t hd_draw(uint32_t prim, uint32_t ot, const HdBody* w, const HdTexel* tx, float bone[HD_BONES][12], uint32_t cam,
                        float ofx, float ofy, float hh, float xs, float tint) {
    float cm[9], ct[3], at[HD_BONES][3], m[HD_BONES][12];
    const int8_t* parent = k_hd_parent[w->tom];
    const int16_t (*own_at)[3] = k_hd_own[w->tom];
    for (int k = 0; k < 9; ++k) cm[k] = (float)(int16_t)psx_mod_read_half(cam + 2u * (uint32_t)k) / 4096.0f;
    for (int k = 0; k < 3; ++k) ct[k] = (float)(int32_t)psx_mod_read_word(cam + 20u + 4u * (uint32_t)k);
    if (s_hd_top) { memcpy(cm, s_hd_top, sizeof cm); memcpy(ct, s_hd_top + 9, sizeof ct); }
    if (tx->spring) {                                     /* his head on the last fold, as cb_spring sits the others' */
        const float neck = w->neck, by[3] = {HD_SPRING_WIDE, HD_SPRING_TALL, HD_SPRING_WIDE};
        for (int r = 0; r < 3; ++r) {
            m[4][9 + r] = ct[r];
            for (int k = 0; k < 3; ++k) m[4][9 + r] += cm[3 * r + k] * bone[6][9 + k];
            for (int c = 0; c < 3; ++c) {
                float g = 0.0f;
                for (int k = 0; k < 3; ++k) g += cm[3 * r + k] * bone[6][3 * k + c];
                m[4][3 * r + c] = g * by[c];
                if (c == 1) m[4][9 + r] += g * (-5.0f - neck * by[1]);
            }
        }
    }
    for (int b = 0; b < w->bones && !tx->spring; ++b) {
        const int p = parent[b];
        const float* t = bone[b] + 9;
        for (int r = 0; r < 3; ++r) {
            if (p < 0) { at[b][r] = t[r] + w->joint[b][r] - own_at[b][r]; continue; }
            const float* q = bone[p];
            float own = 0.0f;                             /* his bone's length and, with it, Tom's stretch in this pose */
            for (int c = 0; c < 3; ++c) {
                float tom = (float)(own_at[b][c] - own_at[p][c]);
                if (tx->burnt && b == 4) tom -= c == 1 ? 11.0f : c == 2 ? 17.0f : 0.0f;   /* TOMVP.M3D's head hangs from a point higher and further forward */
                own += q[3 * r + c] * (w->joint[b][c] - w->joint[p][c] - tom);
            }
            at[b][r] = at[p][r] + own + t[r] - q[9 + r];
        }
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                m[b][3 * r + c] = 0.0f;
                for (int k = 0; k < 3; ++k) m[b][3 * r + c] += cm[3 * r + k] * bone[b][3 * k + c];
            }
        }
        for (int r = 0; r < 3; ++r) {
            m[b][9 + r] = ct[r];
            for (int k = 0; k < 3; ++k) m[b][9 + r] += cm[3 * r + k] * at[b][k] - m[b][3 * r + k] * w->joint[b][k];
        }
    }
    /* what he holds goes with his hand */
    if (!tx->spring && !s_hd_top) {
        const uint32_t dst = psx_mod_read_word(ACTOR_ATTACH) + 20u;
        for (int r = 0; r < 3; ++r) {
            float v = ct[r];
            for (int k = 0; k < 3; ++k) v += cm[3 * r + k] * at[9][k];
            psx_mod_write_word(dst + 4u * (uint32_t)r, (uint32_t)(int32_t)lrintf(v));
        }
    }
    if (!w->nf || (s_unshown && !s_hd_top)) return prim;
    /* Thousands of points and triangles for each view that sees him, so four at a
     * time and in one piece (psx_mod_native_mesh_*), never polygon by polygon. */
    static _Alignas(16) float q[HD_POINTS + 4][4], u[HD_POINTS + 4][4];     /* in the view: place, normal */
    static float light[2][HD_POINTS + 4];                                   /* eyes and the rest, fur */
    static uint32_t seen, used;
    /* many players and windows: without the patterns, the ring of polygons is not endless */
    static uint32_t last;
    if (seen != (psx_mod_read_word(FRAME_BUF) & 1u) || prim < last) { seen = psx_mod_read_word(FRAME_BUF) & 1u; used = 0; }      /* another picture */
    last = prim;
    const int low = used > 60000u, nv = w->nv, all = low ? nv : nv + w->nm;
    __m128 col[HD_BONES][4];
    for (int b = 0; b < w->bones; ++b) {
        if (tx->spring && b != 4) continue;
        for (int k = 0; k < 3; ++k) col[b][k] = _mm_setr_ps(m[b][k], m[b][3 + k], m[b][6 + k], 0.0f);
        col[b][3] = _mm_setr_ps(m[b][9], m[b][10], m[b][11], 0.0f);
    }
    for (int i = 0; i < nv; ++i) {
        const HdPoint* v = &w->v[i];
        if (tx->spring && (v->b0 != 4 || v->w < 1.0f)) { _mm_store_ps(q[i], _mm_setr_ps(0, 0, -1e6f, 0)); _mm_store_ps(u[i], _mm_setzero_ps()); continue; }
#define TURN(c, p) _mm_add_ps(_mm_add_ps(_mm_mul_ps((c)[0], _mm_set1_ps((p)[0])), _mm_mul_ps((c)[1], _mm_set1_ps((p)[1]))), _mm_mul_ps((c)[2], _mm_set1_ps((p)[2])))
        const __m128* a = col[v->b0];
        __m128 at_ = _mm_add_ps(TURN(a, v->p), a[3]), up = TURN(a, v->n);
        if (v->w < 1.0f) {
            const __m128 g = _mm_set1_ps(v->w), h = _mm_set1_ps(1.0f - v->w);
            a = col[v->b1];
            at_ = _mm_add_ps(_mm_mul_ps(at_, g), _mm_mul_ps(_mm_add_ps(TURN(a, v->p), a[3]), h));
            up = _mm_add_ps(_mm_mul_ps(up, g), _mm_mul_ps(TURN(a, v->n), h));
        }
#undef TURN
        _mm_store_ps(q[i], at_);
        _mm_store_ps(u[i], up);
    }
    const __m128 half = _mm_set1_ps(0.5f);
    for (int i = nv; i < all; ++i) {
        const int a = w->mid[i - nv][0], b = w->mid[i - nv][1];
        _mm_store_ps(q[i], _mm_mul_ps(_mm_add_ps(_mm_load_ps(q[a]), _mm_load_ps(q[b])), half));
        _mm_store_ps(u[i], _mm_mul_ps(_mm_add_ps(_mm_load_ps(u[a]), _mm_load_ps(u[b])), half));
    }
    for (int i = all; i & 3; ++i) { _mm_store_ps(q[i], _mm_load_ps(q[all - 1])); _mm_store_ps(u[i], _mm_load_ps(u[all - 1])); }
    __m128 most = _mm_setzero_ps();
    const float full = tint * 128.0f / 255.0f;
    for (int i = 0; i < all; i += 4) {                    /* on the screen, and how much light */
        __m128 x = _mm_load_ps(q[i]), y = _mm_load_ps(q[i + 1]), z = _mm_load_ps(q[i + 2]), o = _mm_load_ps(q[i + 3]);
        _MM_TRANSPOSE4_PS(x, y, z, o);
        most = _mm_max_ps(most, z);
        const __m128 k = _mm_div_ps(_mm_set1_ps(hh), z);
        x = _mm_add_ps(_mm_set1_ps(ofx), _mm_mul_ps(_mm_mul_ps(x, k), _mm_set1_ps(xs)));
        y = _mm_add_ps(_mm_set1_ps(ofy), _mm_mul_ps(y, k));
        _MM_TRANSPOSE4_PS(x, y, z, o);
        _mm_store_ps(q[i], x); _mm_store_ps(q[i + 1], y); _mm_store_ps(q[i + 2], z); _mm_store_ps(q[i + 3], o);
        __m128 a = _mm_load_ps(u[i]), b = _mm_load_ps(u[i + 1]), c = _mm_load_ps(u[i + 2]), e = _mm_load_ps(u[i + 3]);
        _MM_TRANSPOSE4_PS(a, b, c, e);
        const __m128 l = _mm_sqrt_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(a, a), _mm_mul_ps(b, b)), _mm_mul_ps(c, c)));
        __m128 d = _mm_sub_ps(_mm_mul_ps(a, _mm_set1_ps(0.45f)), _mm_add_ps(_mm_mul_ps(b, _mm_set1_ps(0.60f)), _mm_mul_ps(c, _mm_set1_ps(0.66f))));
        d = _mm_max_ps(_mm_div_ps(d, _mm_max_ps(l, _mm_set1_ps(1e-12f))), _mm_setzero_ps());
        _mm_storeu_ps(light[0] + i, _mm_mul_ps(_mm_add_ps(_mm_set1_ps(0.62f), _mm_mul_ps(_mm_set1_ps(0.42f), d)), _mm_set1_ps(full)));
        _mm_storeu_ps(light[1] + i, _mm_mul_ps(_mm_add_ps(_mm_set1_ps(0.80f), _mm_mul_ps(_mm_set1_ps(1.30f), _mm_mul_ps(d, d))), _mm_set1_ps(full)));
    }
    most = _mm_max_ps(most, _mm_movehl_ps(most, most));
    const int slot = (int)_mm_cvtss_f32(_mm_max_ss(most, _mm_shuffle_ps(most, most, 1))) >> 2;
    if (!s_hd_top && slot != 2 && (slot < 50 || slot > 767)) return prim;
    const uint32_t entry = ot + 4u * (uint32_t)slot;
    if (!s_hd_top && !prim_room(prim)) return prim;
    const int from = low ? w->nf : 0, to = low ? w->nf + w->nlow : w->nf;
    PSXModMeshVertex* out = psx_mod_native_mesh_begin((uint32_t)(to - from) + 1u);      /* (one more: written, then taken back) */
    if (!out) return prim;
    uint32_t n = 0;
    const __m128 near_z = _mm_set1_ps(NEAR_Z), round = _mm_set1_ps(0.5f);
    for (int i = from; i < to; ++i) {
        const HdTri* f = &w->f[i];
        const __m128 a = _mm_load_ps(q[f->i[0]]), b = _mm_load_ps(q[f->i[1]]), c = _mm_load_ps(q[f->i[2]]);
        const __m128 e = _mm_sub_ps(b, a), g = _mm_sub_ps(c, a);
        const __m128 lo = _mm_min_ps(_mm_min_ps(a, b), c), hi = _mm_max_ps(_mm_max_ps(a, b), c);
        const __m128 area = _mm_mul_ps(e, _mm_shuffle_ps(g, g, _MM_SHUFFLE(3, 2, 0, 1)));
        /* the front ones, in the columns this view shows. Half of them are not,
         * in no order a CPU could guess: all are written, those are counted */
        const uint32_t keep = (uint32_t)((~_mm_movemask_ps(_mm_cmplt_ps(lo, near_z)) >> 2) & _mm_comilt_ss(area, _mm_shuffle_ps(area, area, 1)) &
                                         _mm_comige_ss(hi, _mm_set_ss(s_col_lo)) & _mm_comile_ss(lo, _mm_set_ss(s_col_hi)));
        const uint8_t* own = tx->rgb[i];
        __m128 rgb = _mm_cvtepi32_ps(_mm_setr_epi32(own[0], own[1], own[2], 0));
        if (tx->burnt && f->kind != 2) rgb = _mm_add_ps(_mm_set1_ps(14.0f), _mm_mul_ps(rgb, _mm_set1_ps(0.16f)));     /* soot, but for the eyes */
        const float* s = light[f->kind == 1];
#define LIT(k) _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(rgb, _mm_set1_ps(s[f->i[k]])), round))
        const __m128i third = LIT(2), c8 = _mm_packus_epi16(_mm_packs_epi32(LIT(0), LIT(1)), _mm_packs_epi32(third, third));
#undef LIT
        PSXModMeshVertex* o = &out[3u * n];
        _mm_storeu_ps(&o[0].x, a); _mm_storeu_ps(&o[1].x, b); _mm_storeu_ps(&o[2].x, c);
        o[0].color = (uint32_t)_mm_cvtsi128_si32(c8);
        o[1].color = (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(c8, 4));
        o[2].color = (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(c8, 8));
        n += keep;
    }
    /* one packet and one word for the whole of him */
    if (s_hd_top) { top_add(psx_mod_native_mesh_end_behind(n, tx->tpage, 0.0f)); used += n; return prim; }
    const uint32_t word = psx_mod_native_mesh_end(n, tx->tpage, s_zbias);
    used += n;
    if (word) {
        psx_mod_write_word(prim + 4u, word);
        psx_mod_write_word(prim, (psx_mod_read_word(entry) & 0xFFFFFFu) | 1u << 24);
        psx_mod_write_word(entry, prim);
        prim += 8u;
    }
    return prim;
}

static int draw_actor_filter(struct CPUState* cpu, uint32_t address) {
    if (s_on) view_columns();
    (void)address;
    if (!s_on || !psx_mod_native_supported()) return 0;
    const uint32_t model = cpu->gpr[4], ot = cpu->gpr[5], colors = cpu->gpr[7] + 8u;
    set_layer_bias(ot);
    s_flags = 0;
    if (s_zbias > 0.0f) s_actor_bias = s_zbias;
    psx_mod_write_word(ACTOR_ATTACH, cpu->gpr[6]);
    const int semi = (int8_t)psx_mod_read_byte(ACTOR_SEMI) != 0;
    const uint32_t code3 = semi ? 0x36000000u : 0x34000000u, code4 = semi ? 0x3E000000u : 0x3C000000u;
    psx_mod_write_word(ACTOR_CODE3, code3);
    psx_mod_write_word(ACTOR_CODE4, code4);
    gte_write_ctrl(cpu, 29, 0x11Eu);
    const uint32_t verts = model + psx_mod_read_word(model + 4u) + 4u;
    uint32_t idx = model + psx_mod_read_word(model + 8u) + 8u;
    uint32_t counts = model + psx_mod_read_word(model + 12u) + 4u;
    const uint32_t bones = model + psx_mod_read_word(model + 16u) + 8u;
    const uint32_t tri = model + psx_mod_read_word(model + 20u) + 4u;
    const uint32_t quad = model + psx_mod_read_word(model + 24u) + 4u;
    uint32_t frames = bones + psx_mod_read_word(bones) + 4u;
    const uint32_t stride = (uint32_t)(int16_t)psx_mod_read_half(frames) * 24u;
    const int now = (int16_t)psx_mod_read_half(ANIM_FRAME), was = tj_half_pose(model, now);
    uint32_t before = frames + 4u + (uint32_t)(was < 0 ? now : was) * 24u;
    frames += 4u + (uint32_t)now * 24u;
    const uint32_t cam = psx_mod_read_word(CAMERA_PTR);
    HdTexel hd_tx;
    const HdBody* hd = tj_hd_body(model, &hd_tx);
    float hd_bone[HD_BONES][12], hd_p[4] = {0};
    int hd_n = 0;
    psx_mod_write_half(ACTOR_COUNT, 10);
    float fx[MAX_VERTS / 2], fy[MAX_VERTS / 2], fz[MAX_VERTS / 2];   /* by table index (offset / 8) */
    static float ax[MAX_VERTS / 2], ay[MAX_VERTS / 2];               /* (in the view, for the picture from above) */
    const int above = top_player(cpu->gpr[6]);
    for (int guard = 0; guard < 256; ++guard) {
        int32_t n = (int16_t)psx_mod_read_half(counts);
        if (n == 0) break;
        /* the bone matrix goes through the scratchpad as in the original */
        /* (60 fps: in the picture between two steps, halfway between two poses) */
        uint16_t b[12];
        for (uint32_t k = 0; k < 12u; ++k) {
            b[k] = psx_mod_read_half(frames + 2u * k);
            if (was >= 0) b[k] = (uint16_t)(((int16_t)b[k] + (int16_t)psx_mod_read_half(before + 2u * k)) >> 1);
        }
        if (hd && hd_n < HD_BONES) {
            for (int k = 0; k < 9; ++k) hd_bone[hd_n][k] = (float)(int16_t)b[k] / 4096.0f;
            for (int k = 0; k < 3; ++k) hd_bone[hd_n][9 + k] = (float)(int16_t)b[9 + k];
            ++hd_n;
        }
        for (uint32_t k = 0; k < 4u; ++k) psx_mod_write_word(0x1F800000u + 4u * k, b[2u * k] | (uint32_t)b[2u * k + 1u] << 16);
        for (uint32_t k = 0; k < 4u; ++k) psx_mod_write_word(0x1F800010u + 4u * k, (uint32_t)(int16_t)b[8u + k]);
        comp_matrix(cpu, cam + 160u, 0x1F800000u, cam + 304u);
        const uint16_t left = (uint16_t)(psx_mod_read_half(ACTOR_COUNT) - 1u);
        psx_mod_write_half(ACTOR_COUNT, left);
        if (left == 0) {
            const uint32_t dst = psx_mod_read_word(ACTOR_ATTACH);
            hand_drawn(dst);
            for (uint32_t k = 0; k < 32u; k += 4u) psx_mod_write_word(dst + k, psx_mod_read_word(cam + 304u + k));
        }
        for (uint8_t k = 0; k < 8; ++k) gte_write_ctrl(cpu, k, psx_mod_read_word(cam + 304u + 4u * k));
        counts += 2u;
        frames += stride;
        before += stride;
        const uint32_t* c = cpu->gte_ctrl;
        const int64_t r[9] = {
            (int16_t)c[0], (int16_t)(c[0] >> 16), (int16_t)c[1],
            (int16_t)(c[1] >> 16), (int16_t)c[2], (int16_t)(c[2] >> 16),
            (int16_t)c[3], (int16_t)(c[3] >> 16), (int16_t)c[4]};
        const int64_t tx = (int32_t)c[5], ty = (int32_t)c[6], tz = (int32_t)c[7];
        const float ofx = (float)(int32_t)c[24] / 65536.0f, ofy = (float)(int32_t)c[25] / 65536.0f;
        const float hh = (float)(c[26] & 0xFFFFu), xs = psx_mod_gte_x_scale();
        hd_p[0] = ofx; hd_p[1] = ofy; hd_p[2] = hh; hd_p[3] = xs;
        for (; n > 0; n -= 3) {
            uint32_t off[3];
            for (int k = 0; k < 3; ++k) off[k] = (uint32_t)(int16_t)psx_mod_read_half(idx + 2u * (uint32_t)k);
            idx += 6u;
            for (int k = 0; k < 3; ++k) {
                gte_write_data(cpu, (uint8_t)(2 * k), psx_mod_read_word(verts + off[k]));
                gte_write_data(cpu, (uint8_t)(2 * k + 1), psx_mod_read_word(verts + off[k] + 4u));
            }
            gte_execute(cpu, 0x00280030u);
            for (int k = 0; k < 3; ++k) {
                psx_mod_write_word(ACTOR_TABLE + off[k], gte_read_data(cpu, (uint8_t)(12 + k)));
                psx_mod_write_word(ACTOR_TABLE + off[k] + 4u, gte_read_data(cpu, (uint8_t)(17 + k)));
                const uint32_t vi = off[k] >> 3;
                if (vi >= MAX_VERTS / 2) continue;
                const uint32_t w0 = psx_mod_read_word(verts + off[k]), w1 = psx_mod_read_word(verts + off[k] + 4u);
                const int64_t x = (int16_t)w0, y = (int16_t)(w0 >> 16), z = (int16_t)w1;
                const float vx = (float)(tx * 4096 + r[0] * x + r[1] * y + r[2] * z) / 4096.0f;
                const float vy = (float)(ty * 4096 + r[3] * x + r[4] * y + r[5] * z) / 4096.0f;
                fz[vi] = (float)(tz * 4096 + r[6] * x + r[7] * y + r[8] * z) / 4096.0f;
                ax[vi] = vx; ay[vi] = vy;
                if (fz[vi] >= NEAR_Z) {
                    fx[vi] = ofx + vx * hh / fz[vi] * xs;
                    fy[vi] = ofy + vy * hh / fz[vi];
                }
            }
        }
    }
    if (above >= 0 && (int8_t)psx_mod_read_byte(ACTOR_NOFACE) == 0) {
        top_now()->have |= 1 << above;
        if (!hd || hd_n != hd->bones || hd_tx.spring) top_actor(above, tri, quad, colors, ax, ay, fz);
        float a[12], b[12], m[12];
        if (hd && (hd_n == hd->bones || (hd_n == 7 && hd_tx.spring)) && view_to_top((int8_t)psx_mod_read_byte(tj_actor(above) + 692u), a)) {
            for (uint32_t k = 0; k < 9u; ++k) b[k] = (float)(int16_t)psx_mod_read_half(cam + 160u + 2u * k) / 4096.0f;
            for (uint32_t k = 0; k < 3u; ++k) b[9 + k] = (float)(int32_t)psx_mod_read_word(cam + 180u + 4u * k);
            chain(a, b, m);
            s_hd_top = m;
            top_open();
            (void)hd_draw(0, ot, hd, &hd_tx, hd_bone, cam + 160u, s_top_cam.ofx, s_top_cam.ofy, s_top_cam.h, s_top_cam.xs, 1.0f);
            top_close();
            s_hd_top = NULL;
        }
    }
    if ((int8_t)psx_mod_read_byte(ACTOR_NOFACE) != 0 || (s_unshown && !hd)) return 1;

    uint32_t prim = psx_mod_read_word(PRIM_PTR) & 0x00FFFFFFu;
    if (hd && hd_n == hd->bones && !hd_tx.spring) {
        prim = hd_draw(prim, ot, hd, &hd_tx, hd_bone, cam + 160u, hd_p[0], hd_p[1], hd_p[2], hd_p[3], 1.0f);
        psx_mod_write_word(PRIM_PTR, prim);
        return 1;
    }
    for (int q = 0; q < 2 && !s_unshown; ++q) {
        const uint32_t sec = q ? quad : tri;
        const int nvx = q ? 4 : 3;
        const int32_t n = (int16_t)psx_mod_read_half(sec);
        for (int32_t f = 0; f < n; ++f) {
            const uint32_t e = sec + 4u + (q ? 24u : 20u) * (uint32_t)f;
            uint32_t off[4];
            if (q) {
                const uint32_t a = psx_mod_read_word(e), b = psx_mod_read_word(e + 4u);
                off[0] = a & 0xFFFFu; off[1] = a >> 16; off[2] = b & 0xFFFFu; off[3] = b >> 16;
            } else {
                for (int k = 0; k < 3; ++k) off[k] = psx_mod_read_half(e + 2u * (uint32_t)k);
            }
            int vi[4];
            uint32_t col[4], maxsz = 0;
            for (int k = 0; k < nvx; ++k) {
                vi[k] = (int)(off[k] >> 3);
                if ((uint32_t)vi[k] >= MAX_VERTS / 2) vi[k] = MAX_VERTS;   /* rejected by emit */
                else {
                    s_v[vi[k]].sx = fx[vi[k]];
                    s_v[vi[k]].sy = fy[vi[k]];
                    s_v[vi[k]].z = fz[vi[k]];
                }
                col[k] = psx_mod_read_word(colors + (off[k] >> 1));
                const uint32_t sz = psx_mod_read_word(ACTOR_TABLE + off[k] + 4u);
                if (sz > maxsz) maxsz = sz;
            }
            uint16_t uv[4];
            const uint32_t w12 = psx_mod_read_word(e + (q ? 12u : 12u)), w16 = psx_mod_read_word(e + 16u);
            uv[0] = (uint16_t)w12;
            uv[1] = (uint16_t)w16;
            if (q) {
                const uint32_t w20 = psx_mod_read_word(e + 20u);
                uv[2] = (uint16_t)(w20 >> 16);
                uv[3] = (uint16_t)w20;
            } else {
                uv[2] = psx_mod_read_half(e + 6u);
            }
            prim = emit(prim, ot, (int)((int32_t)maxsz >> 2), vi, nvx, MAX_VERTS,
                        (uint8_t)((q ? code4 : code3) >> 24), (uint16_t)(w12 >> 16),
                        (uint16_t)(w16 >> 16), uv, col);
        }
    }
    if (hd && hd_n == 7 && hd_tx.spring)
        prim = hd_draw(prim, ot, hd, &hd_tx, hd_bone, cam + 160u, hd_p[0], hd_p[1], hd_p[2], hd_p[3], 1.0f);
    psx_mod_write_word(PRIM_PTR, prim);
    return 1;
}

/* what of this file is part of the game's state */
static void native_state(void) {
    static int done;
    if (done++) return;
#define ADD(x) tj_state_add(&(x), sizeof(x))
    ADD(s_was); ADD(s_plan); ADD(s_lift); ADD(s_olift); ADD(s_frame); ADD(s_view); ADD(s_hit); ADD(s_rel);
    ADD(s_door); ADD(s_know); ADD(s_dice); ADD(s_exit_cell); ADD(s_exit_actor); ADD(s_raise); ADD(s_hand); ADD(s_actor_bias);
#undef ADD
}
void tj_native_heights(float h[4]) { for (int i = 0; i < 4; ++i) h[i] = s_lift[i].h; }
void tj_native_heights_mid(const float was[4]) {
    for (int i = 0; i < 4; ++i)
        if (fabsf(s_lift[i].h - was[i]) < 130.0f) s_lift[i].h = 0.5f * (s_lift[i].h + was[i]);
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_native_plugin) {
    tj_state_add_local(&s_top_of, sizeof s_top_of, NULL, NULL);
    (void)psx_mod_register_activation_plugin("tomjerry.native", native_activate);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_DRAW_MODEL, draw_model_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_VIEW, view_begin_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_DRAW_FLAT, draw_model_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_DRAW_ACTOR, draw_actor_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_FLOOR, floor_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CAMERA_SET, camera_filter);
    {   /* after the views (lights, pause, the match's end); the camera's step */
        static const uint32_t back[] = {0x800502E4u, 0x8003E1C0u, 0x8003DB18u, 0x80040A48u};
        for (unsigned i = 0; i < sizeof back / sizeof *back; ++i)
            (void)psx_mod_register_function_filter_plugin("tomjerry.native", back[i], cam_back_filter);
    }
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_OBJ_POS, slope_pos_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_SET_TRANS, slope_trans_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CONTACT, contact_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_SHADOW, shadow_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_THROWN, thrown_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", 0x8004C7ACu, release_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_BOUNCE, bounce_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_BREAK, break_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_SIGHT, sight_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_MOVE_ALL, move_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_PLAYER_DOORS, door_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_ROOM_DOORS, room_doors_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_RESET, cpu_reset_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_ANY, cpu_any_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_FLEE, cpu_flee_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_NEW, cpu_new_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_PATH, cpu_path_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_THROUGH, cpu_through_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_CHANGE, cpu_change_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_EXIT, cpu_exit_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_PLACE, cpu_place_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_ENTER, cpu_enter_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_CPU_TO_ROOM, cpu_to_room_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.native", FN_ROOM_CHANGE, room_change_filter);
}
