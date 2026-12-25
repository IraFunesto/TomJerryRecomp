/* Builds a model that takes Tom's or Jerry's place out of another character's
 * parts, for tomjerry_cast.c (and tools/res/cast_test.c, which writes the
 * models to files).
 *
 * The game's boned models (.M3D) hold, for every frame of every animation, one
 * matrix per bone, already in the model's space; a vertex is relative to its
 * bone. All of them were built in the same pose (upright, arms out) with the
 * same axes, so a part of one character put on the matching bone of another
 * moves right with no conversion: only the joints' distances differ. The new
 * model keeps its actor's frames, bone for bone (the game also reads where the
 * hands are from them), with the joints moved to the new proportions and the
 * lowest point put back at the height the original has in that frame.
 *
 * Quackers is whole. Spike was made lying down, with nothing under his belly:
 * he is stood up and the belly closed. Toodles was made sitting, from the front
 * only, her legs one piece with the seat: those are Tom's, in her colour. */
#ifndef TOMJERRY_CAST_BUILD_H
#define TOMJERRY_CAST_BUILD_H
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { CAST_OWN, CAST_QUACKERS, CAST_SPIKE, CAST_TOODLES, CAST_COUNT };

#define CB_BONES 33
#define CB_VERTS 400
#define CB_POLYS 700

static uint16_t cb_u16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static int cb_s16(const uint8_t* p) { return (int16_t)cb_u16(p); }
static uint32_t cb_u32(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void cb_w16(uint8_t* p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void cb_w32(uint8_t* p, uint32_t v) { cb_w16(p, (int)(v & 0xFFFFu)); cb_w16(p + 2, (int)(v >> 16)); }

typedef struct {
    const uint8_t* d;
    uint32_t size;
    int frames, bones, nv, ntri, nquad;
    const uint8_t *vert, *frame, *tri, *quad;
    int8_t owner[CB_VERTS];                         /* a vertex's bone, -1: a joint's mark, not drawn */
} CbModel;

static int cb_open(CbModel* m, const uint8_t* d, uint32_t size) {
    memset(m, 0, sizeof *m);
    if (!d || size < 0x130u || cb_u32(d) != 0x44334D2Eu) return 0;      /* ".M3D" */
    uint32_t at[7];
    for (int i = 1; i < 7; ++i) if ((at[i] = cb_u32(d + 4 * i)) + 16u > size) return 0;
    m->d = d;
    m->size = size;
    m->vert = d + at[1] + 4;
    m->nv = (int)(at[2] - at[1] - 4u) / 8;
    const uint8_t* mt = d + at[4] + 8;
    mt += cb_u32(mt) * 0u + 4u;                     /* the one chunk's size, then "MTRX" */
    const uint8_t* fr = d + at[4] + 8 + cb_u32(d + at[4] + 8) + 4;
    if (fr + 4 > d + size) return 0;
    m->frames = cb_s16(fr);
    m->bones = cb_s16(fr + 2);
    m->frame = fr + 4;
    (void)mt;
    m->tri = d + at[5] + 8;
    m->ntri = cb_s16(d + at[5] + 4);
    m->quad = d + at[6] + 8;
    m->nquad = cb_s16(d + at[6] + 4);
    if (m->nv <= 0 || m->nv > CB_VERTS || m->bones <= 0 || m->bones > CB_BONES || m->frames <= 0) return 0;
    if (m->frame + 24 * m->bones * m->frames > d + size || m->tri + 20 * m->ntri > d + size || m->quad + 24 * m->nquad > d + size) return 0;
    memset(m->owner, -1, sizeof m->owner);
    const uint8_t *idx = d + at[2] + 8, *cnt = d + at[3] + 4;
    for (int b = 0; b < m->bones; ++b) {
        const int n = cb_s16(cnt + 2 * b);
        for (int i = 0; i < n; ++i, idx += 2) {
            const int v = cb_u16(idx) >> 3;
            if (v < m->nv) m->owner[v] = (int8_t)b;
        }
    }
    return 1;
}

/* a part: bone `from` of the source goes on bone `to`, scaled about its joint, moved */
/* (turned by `lean` degrees about x, by `roll` about z, then by `yaw` about y) */
typedef struct { int8_t from, to; float sx, sy, sz, dx, dy, dz, lean, roll, yaw; } CbPart;
typedef struct { uint16_t clut, to_clut; uint8_t u, v; } CbPaint;       /* every polygon with `clut`: one flat colour (clut 0: all) */
typedef struct { int8_t bone; float x, y, z; } CbJoint;                 /* a joint's place from its parent's, building pose */
typedef struct {
    const CbPart* part; int nparts;
    const CbPaint* paint; int npaint;
    int both; const CbPaint* back; int nback;        /* its other side too, in these colours */
    int light;                                       /* painted white: lighter shading */
    uint32_t pink;                                  /* paint with no clut: this one, clut << 16 | uv */
} CbSource;

static const int8_t k_tom_parent[31] = {-1, 0, 1, 2, 3, 3, 5, 6, 7, 8, 9, 8, 3, 12, 13, 14, 15, 16, 15, 0, 19, 20, 21, 0, 23, 24, 25, 0, 27, 28, 29};
static const int8_t k_jerry_parent[33] = {-1, 0, 1, 2, 3, 3, 5, 6, 7, 8, 9, 8, 3, 12, 13, 14, 15, 16, 15, 4, 4, 0, 21, 22, 23, 0, 25, 26, 27, 0, 29, 30, 31};
static const int16_t k_tom_joint[31][3] = {
    {0,-58,0},{0,-79,1},{0,-104,0},{0,-130,1},{0,-159,1},{-8,-152,4},{-20,-151,4},{-56,-151,5},{-86,-153,5},{-99,-154,5},{-109,-155,5},{-98,-152,-7},
    {9,-151,4},{20,-151,5},{56,-151,6},{86,-153,6},{100,-154,5},{110,-154,5},{98,-152,-7},{-15,-55,-1},{-15,-35,-3},{-14,-10,5},{-18,-6,-18},
    {14,-54,-1},{15,-35,-3},{14,-9,5},{18,-6,-18},{0,-59,21},{0,-53,39},{0,-52,56},{0,-51,73}};
static const int16_t k_jerry_joint[33][3] = {
    {0,-20,0},{0,-29,0},{0,-37,0},{0,-46,0},{0,-56,-1},{-3,-53,0},{-8,-53,0},{-19,-52,0},{-29,-51,0},{-34,-51,0},{-38,-50,0},{-32,-49,-2},
    {4,-53,0},{9,-53,0},{19,-52,0},{29,-51,0},{34,-50,0},{38,-50,0},{33,-49,-2},{10,-74,11},{-10,-75,11},{-7,-20,0},{-7,-13,0},{-6,-5,0},{-6,-1,-5},
    {7,-20,0},{7,-13,0},{6,-5,0},{6,-1,-5},{0,-21,7},{0,-18,13},{0,-17,21},{0,-17,30}};

/* ---- Quackers, on Jerry's bones ---- */
static const CbPart k_duck[] = {
    {0,0,1,1,1},{1,1,1,1,1},{2,2,1,1,1},{3,3,1,1,1},{4,3,1,1,1,0,-3,0},{5,4,1,1,1},
    {6,5,1,1,1},{7,6,1,1,1},{8,7,1,1,1},{9,8,1,1,1},{10,9,1,1,1},{11,10,1,1,1},
    {12,12,1,1,1},{13,13,1,1,1},{14,14,1,1,1},{15,15,1,1,1},{16,16,1,1,1},{17,17,1,1,1},
    {18,21,1,1,1},{19,22,1,1,1},{20,23,1,1,1},{25,24,1,1,1},{21,25,1,1,1},{22,26,1,1,1},{23,27,1,1,1},{26,28,1,1,1},{24,29,1,1,1}};
static const CbJoint k_duck_joint[] = {
    {0,0,-1,14},{1,0,-6,-12},{2,0,-10,-8},{3,0,-7,-1},{4,0,-9,0},
    {5,-4,-1,3},{6,-3,1,0},{7,-13,0,0},{8,-12,1,0},{9,-4,0,0},{10,-2,0,0},
    {12,5,-1,3},{13,2,1,0},{14,14,0,0},{15,11,1,0},{16,4,0,0},{17,3,0,0},
    {21,-6,10,-8},{22,1,3,0},{23,0,6,2},{24,-2,2,-8},{25,6,10,-8},{26,0,3,0},{27,-1,6,2},{28,2,2,-8},{29,0,-7,7}};

/* ---- Toodles: hers down to the waist, straightened up (she leans on one side);
 * Tom's hips, legs and tail made slender. She was only made seen from the
 * front, so every part gets its other side too. ---- */
static const CbPart k_toodles_own[] = {
    {1,1,1,1,1,0,0,0,0,-30},{2,2,1,1,1,0,0,0,0,-22},{3,3,1,1,1,0,0,0,0,-6},{18,4,1,1,1},
    {4,5,1,1,1},{5,6,1,1,1},{6,7,1,1,1},{7,8,1,1,1},{8,9,1,1,1},{9,10,1,1,1},{10,11,1,1,1},
    {11,12,1,1,1},{12,13,1,1,1},{13,14,1,1,1},{14,15,1,1,1},{15,16,1,1,1},{16,17,1,1,1},{17,18,1,1,1}};
static const CbPaint k_toodles_back[] = {{0x1F3C,0x1F3D,58,10},{0x1F3D,0x1F3D,58,10},{0x1FBE,0x1F3D,58,10}};
static const CbPaint k_toodles_all[] = {{0,0x1F3D,58,10}};
static const CbPart k_toodles_body[] = {
    {0,0,.85f,1,.8f},{1,1,.6f,.8f,.55f},
    {19,19,.8f,1,.8f},{20,20,.66f,1,.66f},{21,21,.8f,1,.8f},{22,22,.8f,1,.8f},{23,23,.8f,1,.8f},{24,24,.66f,1,.66f},{25,25,.8f,1,.8f},{26,26,.8f,1,.8f},
    {27,27,.8f,.8f,1},{28,28,.8f,.8f,1},{29,29,.8f,.8f,1},{30,30,.8f,.8f,1}};
static const CbPaint k_toodles_paint[] = {{0x21FC,0x1F3D,58,10},{0x21FD,0x1F3D,58,10},{0x21FE,0x1F3D,58,10}};
static const CbJoint k_toodles_joint[] = {
    {1,0,-14,-2},{2,0,-17,2},{3,0,-21,3},{4,0,-27,2},
    {5,-11,-16,7},{6,-11,-1,0},{7,-36,6,0},{8,-27,1,-1},{9,-13,1,0},{10,-7,1,0},{11,-10,1,-7},
    {12,13,-14,7},{13,9,-2,0},{14,34,5,0},{15,28,2,-1},{16,13,1,0},{17,7,1,0},{18,10,0,-7}};

/* ---- Spike: all his, put on his feet: made lying on his belly with the chest
 * raised, so each length of his back turns by what it lacks to be upright ---- */
/* He is made far bigger than Tom, mostly in the chest (the head joint 218 high to
 * Tom's 159, the hands 140 from the middle to 86) on short legs: played like that
 * he hides what he stands before, and since the game takes the place of a blow
 * from the hand, he reaches over who is near. So: chest and arms made smaller,
 * the legs longer, his joints about where Tom's are.
 * (parts turned by 90: y is the depth, z the height) */
#define BX .52f      /* chest: width, height, depth */
#define BY .57f
#define BZ .54f
#define HD .70f      /* head */
#define AX .64f      /* arms: length, thickness */
#define AT .66f
#define LW .74f      /* legs: thickness, length of thigh and shin (as Tom's: a long thigh, always bent, put his feet before his shadow) */
#define LT .85f
#define LL 2.0f      /* (his feet, made pointing sideways, are turned forward) */
static const CbPart k_spike[] = {
    {0,0,BX,BZ,.44f,0,-4,0,90},{1,1,BX,BZ,BY,0,0,0,74},{2,3,BX,BY,BZ,0,0,0,24},{3,4,HD,HD,HD},
    {4,5,AT,AT,AT},{5,6,AX,AT,AT},{6,7,AX,AT,AT},{7,8,AT,AT,AT},{8,9,AT,AT,AT},{9,10,AT,AT,AT},
    {10,12,AT,AT,AT},{11,13,AX,AT,AT},{12,14,AX,AT,AT},{13,15,AT,AT,AT},{14,16,AT,AT,AT},{15,17,AT,AT,AT},
    {16,19,LW,LW,LT,0,0,0,90},{17,20,LW,LW,LL,0,0,0,90},{18,21,LW,LW,LW,0,0,0,90,0,-40},{19,22,LW,LW,LW,0,0,0,90,0,-40},
    {20,23,LW,LW,LT,0,0,0,90},{21,24,LW,LW,LL,0,0,0,90},{22,25,LW,LW,LW,0,0,0,90,0,40},{23,26,LW,LW,LW,0,0,0,90,0,40},
    {24,27,BX,BX,BX,0,0,0,90},{25,28,BX,BX,BX,0,0,0,90}};
static const CbPaint k_spike_fur[] = {{0x21FC,0x203F,2,93},{0x21FD,0x207C,9,92},{0x21FE,0x207D,19,94}};
static const CbPaint k_spike_pink[] = {{0x203F,0,0,0},{0x207C,0,0,0}};
static const CbJoint k_spike_joint[] = {      /* (the hips stay where Tom's are, but for his chest, thicker in front: moved along the body they put every blow off when it leans) */
    {0,0,0,12},{1,0,-65*BY,0},{2,0,-24*BY,0},{3,0,-24*BY,0},{4,0,-43*BY,0},
    {5,-31*BX,-22*BY,2*BZ},{6,-24*AT,8*AT,0},{7,-50*AX,16*AT,0},{8,-44*AX,10*AT,2*AT},{9,-21*AT,5*AT,0},{10,-20*AT,3*AT,0},
    {12,32*BX,-22*BY,2*BZ},{13,25*AT,8*AT,0},{14,50*AX,16*AT,0},{15,42*AX,11*AT,1*AT},{16,21*AT,5*AT,0},{17,20*AT,2*AT,0},
    {19,-17*LW,-5,-1},{20,-3,35*LT,-4},{21,1,22*LL,9},{22,-10*LW,5*LW,-35*LW},
    {23,19*LW,-5,-1},{24,3,36*LT,-4},{25,-1,21*LL,9},{26,9*LW,5*LW,-34*LW},
    {27,0,8*BY,26*BZ},{28,0,5*BY,10*BZ}};
#undef BX
#undef BY
#undef BZ
#undef HD
#undef AX
#undef AT
#undef LW
#undef LT
#undef LL

#define CB_N(a) ((int)(sizeof(a) / sizeof *(a)))

typedef struct {
    int nv, ntri, nquad;
    struct { int16_t x, y, z; int8_t bone; uint8_t rgb[4]; } v[CB_VERTS];
    struct { uint16_t i[4]; uint8_t w[16]; } tri[CB_POLYS], quad[CB_POLYS / 4];   /* w: colour, clut, uv.. as in the file */
    uint16_t face[2 * CB_POLYS];                    /* source polygon -> new one (triangles, then quads), 0xFFFF: gone */
    int face_quads;
    int16_t from[CB_VERTS];                         /* source vertex -> new one, -1: gone (as `face`) */
} CbMesh;

static void cb_paint(uint8_t* w, int q, uint16_t clut, const CbPaint* paint, int n, uint32_t pink) {
    for (int c = 0; c < n; ++c) {
        if (paint[c].clut && paint[c].clut != clut) continue;
        const int own = paint[c].to_clut != 0;
        if (!own && !pink) continue;
        const int uv = own ? paint[c].u | paint[c].v << 8 : (int)(pink & 0xFFFFu), to = own ? paint[c].to_clut : (int)(pink >> 16);
        if (q) { cb_w16(w + 4, uv); cb_w16(w + 6, to); cb_w16(w + 8, uv); cb_w16(w + 12, uv); cb_w16(w + 14, uv); }
        else   { cb_w16(w, uv); cb_w16(w + 6, uv); cb_w16(w + 8, to); cb_w16(w + 10, uv); }
    }
}

/* adds the parts of `m` (colours: its .VCT); faces != 0: remember where its polygons went */
static int cb_add(CbMesh* o, const CbModel* m, const uint8_t* vct, uint32_t vct_size, const CbSource* s, int faces) {
    const CbPart* on[CB_BONES] = {0};
    int16_t to[CB_VERTS];
    for (int i = 0; i < s->nparts; ++i) if (s->part[i].from < m->bones) on[s->part[i].from] = &s->part[i];
    memset(to, -1, sizeof to);
    if (faces) { memset(o->face, 0xFF, sizeof o->face); o->face_quads = m->ntri; }
    for (int q = 0; q < 2; ++q) {
        const int n = q ? m->nquad : m->ntri, k = q ? 4 : 3;
        for (int f = 0; f < n; ++f) {
            const uint8_t* e = q ? m->quad + 24 * f : m->tri + 20 * f;
            const uint16_t clut = cb_u16(e + (q ? 14 : 14));
            int ok = 1, vi[4];
            for (int c = 0; c < k && ok; ++c) {
                vi[c] = cb_u16(e + 2 * c) >> 3;
                ok = vi[c] < m->nv && m->owner[vi[c]] >= 0 && on[m->owner[vi[c]]];
            }
            if (!ok) continue;
            uint16_t idx[4] = {0};
            for (int c = 0; c < k; ++c) {
                if (to[vi[c]] < 0) {
                    if (o->nv >= CB_VERTS) return 0;
                    const CbPart* p = on[m->owner[vi[c]]];
                    const uint8_t* v = m->vert + 8 * vi[c];
                    to[vi[c]] = (int16_t)o->nv;
                    const float cl = cosf(p->lean * 0.0174533f), sl = sinf(p->lean * 0.0174533f), cr = cosf(p->roll * 0.0174533f), sr = sinf(p->roll * 0.0174533f);
                    const float x = (float)cb_s16(v) * p->sx, y = (float)cb_s16(v + 2) * p->sy, z = (float)cb_s16(v + 4) * p->sz;
                    const float yl = y * cl + z * sl, zl = z * cl - y * sl;
                    const float cy = cosf(p->yaw * 0.0174533f), sy = sinf(p->yaw * 0.0174533f), xr = x * cr + yl * sr;
                    o->v[o->nv].x = (int16_t)lrintf(xr * cy + zl * sy + p->dx);
                    o->v[o->nv].y = (int16_t)lrintf(yl * cr - x * sr + p->dy);
                    o->v[o->nv].z = (int16_t)lrintf(zl * cy - xr * sy + p->dz);
                    o->v[o->nv].bone = p->to;
                    uint8_t* rgb = o->v[o->nv].rgb;
                    if (8u + 4u * (uint32_t)vi[c] + 4u <= vct_size) memcpy(rgb, vct + 8 + 4 * vi[c], 4);
                    if (s->light) {
                        /* Tom's shading is made for his dark fur: as light as hers */
                        const int l = 0x70 + (rgb[0] + rgb[1] + rgb[2]) / 3 / 4;
                        rgb[0] = rgb[1] = rgb[2] = (uint8_t)(l > 0x96 ? 0x96 : l);
                    }
                    ++o->nv;
                }
                idx[c] = (uint16_t)(to[vi[c]] << 3);
            }
            for (int side = 0; side <= s->both; ++side) {
                if (q ? o->nquad >= CB_POLYS / 4 : o->ntri >= CB_POLYS) return 0;
                uint16_t* i = q ? o->quad[o->nquad].i : o->tri[o->ntri].i;
                uint8_t* w = q ? o->quad[o->nquad].w : o->tri[o->ntri].w;
                memcpy(i, idx, 8);
                memcpy(w, e + (q ? 8 : 6), q ? 16 : 14);
                int head = 1;                       /* (the head keeps its fur) */
                for (int c = 0; c < k; ++c) head &= on[m->owner[vi[c]]]->to == 4;
                cb_paint(w, q, clut, s->paint, s->npaint, head ? 0u : s->pink);
                if (side) {
                    /* the first two corners change places, with what is on them */
                    i[0] = idx[1]; i[1] = idx[0];
                    if (q) { i[2] = idx[3]; i[3] = idx[2]; }
                    uint8_t *u0 = q ? w + 4 : w + 6, *u1 = q ? w + 8 : w + 10, x[2];
                    memcpy(x, u0, 2); memcpy(u0, u1, 2); memcpy(u1, x, 2);
                    if (q) { memcpy(x, w + 12, 2); memcpy(w + 12, w + 14, 2); memcpy(w + 14, x, 2); }
                    if (head || !s->pink) cb_paint(w, q, clut, s->back, s->nback, 0u);
                }
                if (faces && !side && f + (q ? m->ntri : 0) < 2 * CB_POLYS) o->face[f + (q ? m->ntri : 0)] = (uint16_t)(q ? o->nquad : o->ntri);
                if (q) ++o->nquad; else ++o->ntri;
            }
        }
    }
    if (faces) memcpy(o->from, to, sizeof o->from);
    return 1;
}

/* the mesh of a character; `body` is the actor's own model (its variant's colours stay if plain) */
static int cb_mesh(CbMesh* o, int who, const CbModel* own, const uint8_t* own_vct, uint32_t own_vct_size,
                   const CbModel* body, const uint8_t* body_vct, uint32_t body_vct_size, int plain) {
    memset(o, 0, sizeof *o);
    memset(o->face, 0xFF, sizeof o->face);
#define ADD(M, V, VS, PARTS, PAINT, NP, BOTH, BACK, NB, F) \
    do { const CbSource s_ = {PARTS, CB_N(PARTS), PAINT, NP, BOTH, BACK, NB, (M) != own && who == CAST_TOODLES, pink}; if (!cb_add(o, M, V, VS, &s_, F)) return 0; } while (0)
    /* Tom after the hot things: no fur. Its pink, from his arm */
    uint32_t pink = 0;
    for (int f = 0; plain && f < body->ntri; ++f) {
        const uint8_t* e = body->tri + 20 * f;
        const int v0 = cb_u16(e) >> 3, v1 = cb_u16(e + 2) >> 3, v2 = cb_u16(e + 4) >> 3;
        if (v0 < body->nv && v1 < body->nv && v2 < body->nv && body->owner[v0] >= 6 && body->owner[v0] <= 7 && body->owner[v1] >= 6 && body->owner[v1] <= 7 &&
            body->owner[v2] >= 6 && body->owner[v2] <= 7) { pink = (uint32_t)cb_u16(e + 14) << 16 | cb_u16(e + 12); break; }
    }
    if (who == CAST_QUACKERS) {
        ADD(own, own_vct, own_vct_size, k_duck, NULL, 0, 0, NULL, 0, 1);
    } else if (body->bones != 31) {                  /* the concertina */
        static CbPart same[CB_BONES];
        for (int i = 0; i < CB_BONES; ++i) same[i] = (CbPart){(int8_t)i, (int8_t)i, 1, 1, 1};
        const CbPaint* fur = who == CAST_SPIKE ? k_spike_fur : k_toodles_paint;
        ADD(body, body_vct, body_vct_size, same, fur, 3, 0, NULL, 0, 0);
    } else if (who == CAST_TOODLES) {
        pink = 0;                                   /* where Tom loses his fur and stands in his shorts, she keeps hers */
        ADD(own, own_vct, own_vct_size, k_toodles_own, NULL, 0, 1, k_toodles_back, CB_N(k_toodles_back), 1);
        ADD(body, body_vct, body_vct_size, k_toodles_body, plain ? k_toodles_all : k_toodles_paint, plain ? 1 : CB_N(k_toodles_paint), 0, NULL, 0, 0);
    } else if (who == CAST_SPIKE) {
        ADD(own, own_vct, own_vct_size, k_spike, k_spike_pink, CB_N(k_spike_pink), 1, NULL, 0, 1);
        /* his belly lay on the ground: closed from side to side, between his own corners */
        /* (not to the thighs, or it hangs between them like a skirt), then the inside of each thigh */
        static const int16_t belly[][4] = {{14,47,9,48},{9,48,8,54},{9,8,10,6},{48,54,51,52}};
        for (int k = 0; k < 2 * CB_N(belly); ++k) {
            int16_t at[4];
            for (int c = 0; c < 4; ++c) at[c] = o->from[belly[k / 2][k & 1 ? c ^ 1 : c]];
            if (o->nquad >= CB_POLYS / 4 || at[0] < 0 || at[1] < 0 || at[2] < 0 || at[3] < 0) return 0;
            for (int c = 0; c < 4; ++c) o->quad[o->nquad].i[c] = (uint16_t)(at[c] << 3);
            uint8_t* w = o->quad[o->nquad++].w;
            cb_w32(w, 0x2C808080u); cb_w16(w + 10, 0x3408);
            static const CbPaint skin[] = {{1,0x207C,9,92}}, fur[] = {{1,0x203F,2,93}};
            cb_paint(w, 1, 1, k < 4 ? skin : fur, 1, 0);
            if (pink) cb_paint(w, 1, 0x207C, k_spike_pink, CB_N(k_spike_pink), pink);
        }
    } else return 0;
#undef ADD
    return o->nv > 0;
}

static const CbJoint* cb_joints(int who, int* n) {
    switch (who) {
    case CAST_QUACKERS: *n = CB_N(k_duck_joint); return k_duck_joint;
    case CAST_SPIKE: *n = CB_N(k_spike_joint); return k_spike_joint;
    case CAST_TOODLES: *n = CB_N(k_toodles_joint); return k_toodles_joint;
    default: *n = 0; return k_toodles_joint;
    }
}

/* writes the model (frames of `body`, mesh `o`); returns its size, 0 if it does not fit.
 * far: not NULL to have the polygons there, far_at bytes from the model's start
 * (a model's parts are found by their distance from it) */
static uint32_t cb_write(uint8_t* out, uint32_t cap, const CbModel* body, const CbMesh* o, int who, uint8_t* far, uint32_t far_at) {
    const int B = body->bones, F = body->frames, jerry = B == 33;
    if (!jerry && B != 31 && B != 7) return 0;
    const int8_t* parent = jerry ? k_jerry_parent : k_tom_parent;
    const int16_t (*jt)[3] = jerry ? k_jerry_joint : k_tom_joint;
    float move[CB_BONES][3] = {{0}};
    int nj;
    const CbJoint* js = cb_joints(who, &nj);
    if (B == 7) nj = 0;                             /* (the concertina: seven folds, as they are) */
    for (int i = 0; i < nj; ++i) {
        const int b = js[i].bone, p = parent[b];
        const float was[3] = {(float)(p < 0 ? 0 : jt[b][0] - jt[p][0]), (float)(p < 0 ? 0 : jt[b][1] - jt[p][1]), (float)(p < 0 ? 0 : jt[b][2] - jt[p][2])};
        move[b][0] = js[i].x - was[0];
        move[b][1] = js[i].y - was[1];
        move[b][2] = js[i].z - was[2];
    }

    /* the vertices of each bone, in threes */
    int nidx = 0, cnt[CB_BONES] = {0};
    for (int i = 0; i < o->nv; ++i) ++cnt[o->v[i].bone];
    for (int b = 0; b < B; ++b) { if (!cnt[b]) cnt[b] = 1; cnt[b] = (cnt[b] + 2) / 3 * 3; nidx += cnt[b]; }
    const uint32_t nv = (uint32_t)o->nv;            /* a bone with none does vertex 0 of its own: a spare one */
    const uint32_t a_vert = 0x124u, a_off = a_vert + 4u + 8u * (nv + 1u), a_cnt = a_off + 8u + ((2u * (uint32_t)nidx + 3u) & ~3u),
                   a_mtx = a_cnt + 4u + ((2u * (uint32_t)B + 2u + 3u) & ~3u), head = (uint32_t)(body->frame - (body->d + cb_u32(body->d + 16))),
                   a_end = a_mtx + head + 24u * (uint32_t)(B * F), a_tri = far ? far_at : a_end, a_quad = a_tri + 8u + 20u * (uint32_t)o->ntri,
                   end = far ? a_end : a_quad + 8u + 24u * (uint32_t)o->nquad;
    uint8_t* const poly = far ? far : out + a_tri;
    if (end > cap) return 0;
    memcpy(out, body->d, 0x124u);
    memset(out + a_vert, 0, a_mtx - a_vert);
    const uint32_t at[6] = {a_vert, a_off, a_cnt, a_mtx, a_tri, a_quad};
    for (int i = 0; i < 6; ++i) {
        cb_w32(out + 4 + 4 * i, at[i]);
        memcpy(i < 4 ? out + at[i] : poly + (at[i] - a_tri), body->d + cb_u32(body->d + 4 + 4 * i), 4);     /* the section's name */
    }
    cb_w32(out + a_off + 4, nv + 1u);
    uint8_t *pi = out + a_off + 8, *pc = out + a_cnt + 4;
    for (int i = 0; i < o->nv; ++i) {
        uint8_t* p = out + a_vert + 4 + 8 * i;
        cb_w16(p, o->v[i].x); cb_w16(p + 2, o->v[i].y); cb_w16(p + 4, o->v[i].z);
    }
    for (int b = 0; b < B; ++b) {
        int n = 0, last = o->nv;
        cb_w16(pc + 2 * b, cnt[b]);
        for (int i = 0; i < o->nv; ++i) if (o->v[i].bone == b) { cb_w16(pi, i << 3); pi += 2; last = i; ++n; }
        for (; n < cnt[b]; ++n) { cb_w16(pi, last << 3); pi += 2; }
    }
    memcpy(out + a_mtx, body->d + cb_u32(body->d + 16), head);
    uint8_t* fr = out + a_mtx + head;
    memcpy(fr, body->frame, 24u * (uint32_t)(B * F));
    for (int f = 0; f < F; ++f) {
        float t[CB_BONES][3], low = -1e9f, low0 = -1e9f;
        for (int b = 0; b < B; ++b) {
            const uint8_t* m = body->frame + 24 * (b * F + f);
            const int p = B == 7 ? -1 : parent[b];
            const uint8_t* pm = p < 0 ? m : body->frame + 24 * (p * F + f);
            for (int k = 0; k < 3; ++k) {
                const float turned = ((float)cb_s16(pm + 6 * k) * move[b][0] + (float)cb_s16(pm + 6 * k + 2) * move[b][1] + (float)cb_s16(pm + 6 * k + 4) * move[b][2]) / 4096.0f;
                const float own = (float)cb_s16(m + 18 + 2 * k);
                t[b][k] = turned + (p < 0 ? own : t[p][k] + own - (float)cb_s16(pm + 18 + 2 * k));
            }
        }
        for (int i = 0; i < body->nv; ++i) {
            if (body->owner[i] < 0) continue;
            const uint8_t *m = body->frame + 24 * (body->owner[i] * F + f), *v = body->vert + 8 * i;
            const float y = (float)cb_s16(m + 20) + (float)(cb_s16(m + 6) * cb_s16(v) + cb_s16(m + 8) * cb_s16(v + 2) + cb_s16(m + 10) * cb_s16(v + 4)) / 4096.0f;
            if (y > low0) low0 = y;
        }
        for (int i = 0; i < o->nv; ++i) {
            const uint8_t* m = body->frame + 24 * (o->v[i].bone * F + f);
            const float y = t[o->v[i].bone][1] + (float)(cb_s16(m + 6) * o->v[i].x + cb_s16(m + 8) * o->v[i].y + cb_s16(m + 10) * o->v[i].z) / 4096.0f;
            if (y > low) low = y;
        }
        for (int b = 0; b < B; ++b) {
            uint8_t* m = fr + 24 * (b * F + f);
            for (int k = 0; k < 3; ++k) cb_w16(m + 18 + 2 * k, (int)lrintf(t[b][k] + (k == 1 ? low0 - low : 0.0f)));
        }
    }
    for (int q = 0; q < 2; ++q) {
        uint8_t* s = poly + (q ? a_quad - a_tri : 0u) + 4;
        const int n = q ? o->nquad : o->ntri;
        cb_w16(s, n); cb_w16(s + 2, n);
        s += 4;
        for (int i = 0; i < n; ++i) {
            for (int k = 0; k < (q ? 4 : 3); ++k, s += 2) cb_w16(s, q ? o->quad[i].i[k] : o->tri[i].i[k]);
            memcpy(s, q ? o->quad[i].w : o->tri[i].w, q ? 16 : 14);
            s += q ? 16 : 14;
        }
    }
    return end;
}

/* the vertices' colours (.VCT) */
static uint32_t cb_write_colours(uint8_t* out, uint32_t cap, const uint8_t* like, const CbMesh* o) {
    const uint32_t size = 8u + 4u * (uint32_t)(o->nv + 1);
    if (size > cap) return 0;
    memcpy(out, like, 8);
    cb_w16(out + 4, o->nv + 1);
    for (int i = 0; i < o->nv; ++i) memcpy(out + 8 + 4 * i, o->v[i].rgb, 4);
    memcpy(out + 8 + 4 * o->nv, "\0\0\0\xEE", 4);
    return size;
}

/* The blinking (.M3A): {"FRMS", states, how many triangles.., then each one's
 * {polygon, clut, tpage, 3 x uv} and, for every other state, {clut, tpage,
 * added to u, to v}}. The polygons are found again in the new model; the
 * states are put in Tom's order, open first (Toodles has them shut first). */
static uint32_t cb_write_eyes(uint8_t* out, uint32_t cap, const uint8_t* d, uint32_t size, const CbMesh* o, int reverse) {
    if (size < 12u) return 0;
    const int st = cb_u16(d + 4), n = d[7];
    if (d[6] || d[8] || d[9] || st < 2 || 12u + 12u * (uint32_t)n + 6u * (uint32_t)(n * (st - 1)) > size || size > cap) return 0;
    memcpy(out, d, size);
    int k = 0;
    const uint8_t *e = d + 12, *more = e + 12 * n;
    for (int i = 0; i < n; ++i, e += 12) {
        const int f = cb_u16(e);
        if (f >= CB_POLYS || o->face[f] == 0xFFFFu) return 0;
        uint8_t* w = out + 12 + 12 * k++;
        cb_w16(w, o->face[f]);
        if (!reverse) continue;
        /* the last state becomes the first: its colours and place in the entry, the others counted from there */
        const uint8_t* x = more + 6 * (n * (st - 2) + i);
        const int du = x[4], dv = x[5];
        cb_w16(w + 2, cb_u16(x));
        for (int c = 0; c < 3; ++c) { w[6 + 2 * c] = (uint8_t)(e[6 + 2 * c] + du); w[7 + 2 * c] = (uint8_t)(e[7 + 2 * c] + dv); }
        for (int s = 1; s < st; ++s) {
            uint8_t* y = out + 12 + 12 * n + 6 * (n * (s - 1) + i);
            const int from = st - 1 - s;             /* 0: the entry itself */
            const uint8_t* z = more + 6 * (n * (from - 1) + i);
            cb_w16(y, from ? cb_u16(z) : cb_u16(e + 2));
            y[4] = (uint8_t)((from ? z[4] : 0) - du);
            y[5] = (uint8_t)((from ? z[5] : 0) - dv);
        }
    }
    return size;
}

/* ---- the face beside the health bar ----------------------------------------
 * The sheet of small pictures (ONE512.BOT: 512 x 256 halfwords of video memory
 * from (512, 256); ONE.INF: {x, y, palette x, y, width / 4, height, ..}) has
 * eight faces of 40 x 28 for each player: hurt more and more, in pairs. It also
 * has Quackers (78, 32 x 20) and Spike (84, 85), from their levels; Toodles has
 * none there, so hers is drawn from her model. */
#define CB_FACE_W 40
#define CB_FACE_H 28
#define CB_SHEET_W 512
typedef struct { uint8_t px[CB_FACE_H][CB_FACE_W]; uint16_t pal[16]; } CbFace;

static int cb_face_at(const uint8_t* inf, int n, int* x, int* y, int* px, int* py, int* w, int* h) {
    const uint8_t* e = inf + 16 * n;
    *x = cb_u16(e) - 512; *y = cb_u16(e + 2) - 256; *px = cb_u16(e + 4) - 512; *py = cb_u16(e + 6) - 256;
    *w = cb_u16(e + 8); *h = cb_u16(e + 10);
    return *x >= 0 && *y >= 0 && *px >= 0 && *py >= 0 && *w > 0 && *w <= CB_FACE_W / 4 && *h > 0 && *h <= CB_FACE_H && *x + *w <= CB_SHEET_W &&
           *y + *h <= 256 && *px + 16 <= CB_SHEET_W && *py < 256 && cb_u16(e + 12) == 0;
}
static int cb_face_read(CbFace* f, const uint8_t* sheet, const uint8_t* inf, int n) {
    int x, y, px, py, w, h;
    if (!cb_face_at(inf, n, &x, &y, &px, &py, &w, &h)) return 0;
    memset(f, 0, sizeof *f);
    for (int i = 0; i < 16; ++i) f->pal[i] = cb_u16(sheet + 2 * (py * CB_SHEET_W + px + i));
    int none = 0;
    while (none < 15 && f->pal[none]) ++none;           /* the see-through colour */
    memset(f->px, none, sizeof f->px);
    for (int j = 0; j < h; ++j) for (int i = 0; i < 4 * w; ++i)
        f->px[j + (CB_FACE_H - h) / 2][i + (CB_FACE_W - 4 * w) / 2] =
            (uint8_t)(cb_u16(sheet + 2 * ((y + j) * CB_SHEET_W + x + i / 4)) >> 4 * (i & 3) & 15);
    return 1;
}
static int cb_face_write(uint8_t* sheet, const uint8_t* inf, int n, const CbFace* f) {
    int x, y, px, py, w, h;
    if (!cb_face_at(inf, n, &x, &y, &px, &py, &w, &h) || w != CB_FACE_W / 4 || h != CB_FACE_H) return 0;
    for (int i = 0; i < 16; ++i) cb_w16(sheet + 2 * (py * CB_SHEET_W + px + i), f->pal[i]);
    for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i)
        cb_w16(sheet + 2 * ((y + j) * CB_SHEET_W + x + i), f->px[j][4 * i] | f->px[j][4 * i + 1] << 4 | f->px[j][4 * i + 2] << 8 | f->px[j][4 * i + 3] << 12);
    return 1;
}

/* A head (bone `bone` of `m`) turned by `yaw`, drawn from its polygons;
 * page: its texture page, cluts: page 15 (64 x 256 halfwords each); eyes: its
 * .M3A and which of its states. */
#define CB_SS 6
/* a costume's own picture and palettes (tomjerry_outfit_build.h): 32 x 64
 * halfwords that will be at (544, s_dress_y) */
static const uint16_t (*s_dress)[32];
static int s_dress_y;
static int cb_head_texel(const uint8_t* page, int tpage, int u, int v) {
    if (s_dress && (tpage & 31) == 0x18) return u >= 128 && v >= s_dress_y - 256 && v < s_dress_y - 192 ? s_dress[v - (s_dress_y - 256)][(u - 128) / 4] >> 4 * (u & 3) & 15 : 0;
    return cb_u16(page + 2 * (64 * v + u / 4)) >> 4 * (u & 3) & 15;
}
static uint16_t cb_head_colour(const uint8_t* cluts, int clut, int t) {
    if (s_dress && clut >> 6 >= 256) return s_dress[(clut >> 6) - s_dress_y & 63][((clut & 63) * 16 - 544 + t) & 31];
    return cb_u16(cluts + 2 * (64 * (clut >> 6 & 255) + ((clut & 63) * 16 - 960) + t));
}
static int cb_head_draw(float* out, int pw, int ph, const CbModel* m, const uint8_t* vct, int bone, float yaw, const uint8_t* page, const uint8_t* cluts,
                        const uint8_t* eyes, int state) {
    const int W = pw * CB_SS, H = ph * CB_SS;
    float* z = malloc(sizeof(float) * (size_t)(W * H));
    uint8_t* c = calloc(4u, (size_t)(W * H));
    if (!z || !c) { free(z); free(c); return 0; }
    for (int i = 0; i < W * H; ++i) z[i] = 1e9f;
    static float v[CB_VERTS][3];
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    const float cy = cosf(yaw), sy = sinf(yaw);
    for (int i = 0; i < m->nv; ++i) {
        const float x = (float)cb_s16(m->vert + 8 * i), zz = (float)cb_s16(m->vert + 8 * i + 4);
        v[i][0] = x * cy + zz * sy; v[i][1] = (float)cb_s16(m->vert + 8 * i + 2); v[i][2] = zz * cy - x * sy;
        if (m->owner[i] == bone) for (int k = 0; k < 2; ++k) { if (v[i][k] < lo[k]) lo[k] = v[i][k]; if (v[i][k] > hi[k]) hi[k] = v[i][k]; }
    }
    if (hi[0] <= lo[0] || hi[1] <= lo[1]) { free(z); free(c); return 0; }
    const float sx = (float)(W - 2 * CB_SS) / (hi[0] - lo[0]), syy = (float)(H - 2 * CB_SS) / (hi[1] - lo[1]), sc = sx < syy ? sx : syy;
    const int ne = eyes ? eyes[7] : 0, ns = eyes ? cb_u16(eyes + 4) : 0;
    for (int q = 0; q < 2; ++q) for (int p = 0; p < 2 * (q ? m->nquad : m->ntri); ++p) {
        const int n = p / 2;
        if (!q && (p & 1)) continue;
        const uint8_t* e = q ? m->quad + 24 * n : m->tri + 20 * n;
        const int pick[2][3] = {{0, 1, 2}, {1, 3, 2}};
        int vi[4], uv[4];
        for (int k = 0; k < (q ? 4 : 3); ++k) vi[k] = cb_u16(e + 2 * k) >> 3;
        int clut = cb_u16(e + 14);
        if (q) { uv[0] = cb_u16(e + 12); uv[1] = cb_u16(e + 16); uv[2] = cb_u16(e + 22); uv[3] = cb_u16(e + 20); }
        else { uv[0] = cb_u16(e + 12); uv[1] = cb_u16(e + 16); uv[2] = cb_u16(e + 6); uv[3] = 0; }
        for (int i = 0; !q && i < ne && state > 0 && state < ns; ++i) {
            const uint8_t *a = eyes + 12 + 12 * i, *b = eyes + 12 + 12 * ne + 6 * (ne * (state - 1) + i);
            if (cb_u16(a) != n) continue;
            clut = cb_u16(b);
            for (int k = 0; k < 3; ++k) uv[k] = (uint8_t)(a[6 + 2 * k] + b[4]) | (uint8_t)(a[7 + 2 * k] + b[5]) << 8;
        }
        float s[3][2], d[3], tu[3], tv[3], l[3];
        int ok = 1;
        for (int k = 0; k < 3; ++k) {
            const int i = pick[q ? p & 1 : 0][k], w = vi[i];
            if (w >= m->nv || m->owner[w] != bone) { ok = 0; break; }
            s[k][0] = (v[w][0] - (lo[0] + hi[0]) / 2) * sc + (float)W / 2.0f; s[k][1] = (v[w][1] - (lo[1] + hi[1]) / 2) * sc + (float)H / 2.0f;
            d[k] = v[w][2]; tu[k] = (float)(uv[i] & 255); tv[k] = (float)(uv[i] >> 8); l[k] = 0.62f + (float)vct[8 + 4 * w] / 380.0f;
        }
        if (!ok) continue;
        const float area = (s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (s[1][1] - s[0][1]);
        if (area >= -0.01f) continue;
        int i0 = W, i1 = 0, j0 = H, j1 = 0;
        for (int k = 0; k < 3; ++k) {
            const int a = (int)s[k][0], b = (int)s[k][1];
            if (a < i0) i0 = a < 0 ? 0 : a;
            if (a + 2 > i1) i1 = a + 2 > W ? W : a + 2;
            if (b < j0) j0 = b < 0 ? 0 : b;
            if (b + 2 > j1) j1 = b + 2 > H ? H : b + 2;
        }
        for (int j = j0; j < j1; ++j) for (int i = i0; i < i1; ++i) {
            const float x = (float)i + 0.5f, y = (float)j + 0.5f;
            const float b1 = ((x - s[0][0]) * (s[2][1] - s[0][1]) - (s[2][0] - s[0][0]) * (y - s[0][1])) / area,
                        b2 = ((s[1][0] - s[0][0]) * (y - s[0][1]) - (x - s[0][0]) * (s[1][1] - s[0][1])) / area, b0 = 1.0f - b1 - b2;
            if (b0 < -0.001f || b1 < -0.001f || b2 < -0.001f) continue;
            const float zz = b0 * d[0] + b1 * d[1] + b2 * d[2];
            if (zz >= z[j * W + i]) continue;
            const int u = (int)(b0 * tu[0] + b1 * tu[1] + b2 * tu[2] + 0.5f) & 255, w = (int)(b0 * tv[0] + b1 * tv[1] + b2 * tv[2] + 0.5f) & 255;
            const uint16_t col = cb_head_colour(cluts, clut, cb_head_texel(page, cb_u16(e + 18), u, w));
            if (!col) continue;
            const float li = b0 * l[0] + b1 * l[1] + b2 * l[2];
            z[j * W + i] = zz;
            uint8_t* px = c + 4 * (j * W + i);
            for (int k = 0; k < 3; ++k) { const float g = (float)(col >> 5 * k & 31) * 8.2f * (li > 1.0f ? 1.0f : li); px[k] = (uint8_t)g; }
            px[3] = 1;
        }
    }
    memset(out, 0, sizeof(float) * 4u * (size_t)(pw * ph));      /* r, g, b sums and how many of the CB_SS x CB_SS */
    for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) {
        const uint8_t* px = c + 4 * (j * W + i);
        if (!px[3]) continue;
        float* o = out + 4 * (j / CB_SS * pw + i / CB_SS);
        for (int k = 0; k < 3; ++k) o[k] += px[k];
        o[3] += 1.0f;
    }
    free(z); free(c);
    return 1;
}
/* 1: a point just outside the head: a black line goes there, as the drawn faces have */
static int cb_head_edge(const float* a, int w, int h, int i, int j) {
    const float half = CB_SS * CB_SS / 2.0f;
    for (int d = 0; d < 4; ++d) {
        const int y = j + (d == 0) - (d == 1), x = i + (d == 2) - (d == 3);
        if (y >= 0 && y < h && x >= 0 && x < w && a[4 * (y * w + x) + 3] >= half) return 1;
    }
    return 0;
}

/* r, g, b sums and how many a pixel (cb_head_draw) -> a small picture; line: a black one round it */
static int cb_face_make(CbFace* f, const float* a, int line) {
    /* down to the picture's size, with a black line round it as the others have */
    int col[CB_FACE_H * CB_FACE_W][4], ncol = 0;        /* r, g, b, how many */
    static int16_t at[CB_FACE_H][CB_FACE_W];
    const float half = CB_SS * CB_SS / 2.0f;
    for (int j = 0; j < CB_FACE_H; ++j) for (int i = 0; i < CB_FACE_W; ++i) {
        int rgb[3] = {0, 0, 0};
        at[j][i] = -1;
        if (a[4 * (j * CB_FACE_W + i) + 3] >= half) for (int k = 0; k < 3; ++k) rgb[k] = (int)(a[4 * (j * CB_FACE_W + i) + k] / a[4 * (j * CB_FACE_W + i) + 3]) >> 3;
        else {
            if (!line || !cb_head_edge(a, CB_FACE_W, CB_FACE_H, i, j)) continue;
        }
        int k = 0;
        while (k < ncol && (col[k][0] != rgb[0] || col[k][1] != rgb[1] || col[k][2] != rgb[2])) ++k;
        if (k == ncol) { memcpy(col[ncol], rgb, sizeof rgb); col[ncol++][3] = 0; }
        ++col[k][3];
        at[j][i] = (int16_t)k;
    }
    /* 15 colours: the two whose joining costs least become one, until they fit */
    int left = ncol;
    static int16_t to[CB_FACE_H * CB_FACE_W];
    for (int i = 0; i < ncol; ++i) to[i] = (int16_t)i;
    while (left > 15) {
        int bi = -1, bj = -1; float best = 1e18f;
        for (int i = 0; i < ncol; ++i) if (col[i][3]) for (int j = i + 1; j < ncol; ++j) if (col[j][3]) {
            float e = 0;
            for (int k = 0; k < 3; ++k) e += (float)((col[i][k] - col[j][k]) * (col[i][k] - col[j][k]));
            e *= (float)col[i][3] * (float)col[j][3] / (float)(col[i][3] + col[j][3]);
            if (e < best) { best = e; bi = i; bj = j; }
        }
        for (int k = 0; k < 3; ++k) col[bi][k] = (col[bi][k] * col[bi][3] + col[bj][k] * col[bj][3] + (col[bi][3] + col[bj][3]) / 2) / (col[bi][3] + col[bj][3]);
        col[bi][3] += col[bj][3]; col[bj][3] = 0;
        for (int i = 0; i < ncol; ++i) if (to[i] == bj) to[i] = (int16_t)bi;
        --left;
    }
    memset(f, 0, sizeof *f);
    int slot[CB_FACE_H * CB_FACE_W], used = 1;
    for (int i = 0; i < ncol; ++i) if (col[i][3]) { slot[i] = used; f->pal[used++] = (uint16_t)(col[i][0] | col[i][1] << 5 | col[i][2] << 10 | 0x8000); }
    for (int j = 0; j < CB_FACE_H; ++j) for (int i = 0; i < CB_FACE_W; ++i) f->px[j][i] = at[j][i] < 0 ? 0 : (uint8_t)slot[to[at[j][i]]];
    return ncol > 0;
}

static int cb_face_draw(CbFace* f, const CbModel* m, const uint8_t* vct, int bone, float yaw, const uint8_t* page, const uint8_t* cluts,
                        const uint8_t* eyes, int state) {
    static float a[CB_FACE_H][CB_FACE_W][4];
    return cb_head_draw(&a[0][0][0], CB_FACE_W, CB_FACE_H, m, vct, bone, yaw, page, cluts, eyes, state) && cb_face_make(f, &a[0][0][0], 1);
}

/* ---- the portraits of the TWO PLAYER page -----------------------------------
 * The menu's sheet (FEONE.BOT: 704 x 256 halfwords from (320, 256)) has two
 * pictures of 100 x 100 in 256 colours, one under the other at (960, 256): Jerry
 * and Tom in a ring over the frame of the health bar; palettes at (704, 487 and
 * 488). The others' are made here: the same frame, a clean ring, the head. */
#define CB_PIC 100
#define CB_MENU_W 704
typedef struct { uint8_t px[CB_PIC][CB_PIC]; uint16_t pal[256]; } CbPortrait;

static void cb_portrait_read(CbPortrait* o, const uint8_t* sheet, int role) {
    for (int i = 0; i < 256; ++i) o->pal[i] = cb_u16(sheet + 2 * ((231 + role) * CB_MENU_W + 384 + i));
    for (int j = 0; j < CB_PIC; ++j) for (int i = 0; i < CB_PIC; ++i)
        o->px[j][i] = sheet[2 * ((role * CB_PIC + j) * CB_MENU_W + 640) + i];
}
static void cb_portrait_colours(CbPortrait* o, uint16_t (*pic)[CB_PIC]) {
    /* 255 colours: as many bits as it takes */
    for (int bits = 5; bits > 1; --bits) {
        const uint16_t keep = (uint16_t)((0x1F << (5 - bits) & 0x1F) * 0x421 | 0x8000);
        int n = 1, ok = 1;
        o->pal[0] = 0;
        for (int j = 0; ok && j < CB_PIC; ++j) for (int i = 0; i < CB_PIC; ++i) {
            const uint16_t c = pic[j][i];
            if (!c) { o->px[j][i] = 0; continue; }
            const uint16_t q = (uint16_t)((c & keep) | ((c & 0x7FFF) ? 0 : 0x8000));
            int k = 1;
            while (k < n && o->pal[k] != q) ++k;
            if (k == n) { if (n == 256) { ok = 0; break; } o->pal[n++] = q; }
            o->px[j][i] = (uint8_t)k;
        }
        if (ok) { for (; n < 256; ++n) o->pal[n] = 0; return; }
    }
}
/* head: cb_head_draw's, CB_HEAD_W x CB_HEAD_H */
#define CB_HEAD_W 78
#define CB_HEAD_H 68
static void cb_portrait_make(CbPortrait* o, const uint8_t* sheet, int role, const float* head) {
    static CbPortrait was;
    static uint16_t pic[CB_PIC][CB_PIC];
    static const uint16_t k_ring[2] = {0x02FF, 0x7E00}, k_in[2] = {0x7E00, 0x03BE}, k_navy = 0x2080, k_line = 0x8421;
    cb_portrait_read(&was, sheet, role);
    for (int j = 0; j < CB_PIC; ++j) for (int i = 0; i < CB_PIC; ++i) {
        uint16_t c = 0;
        if (j < 71) {
            const float d = hypotf((float)i - 49.5f, (float)j - 52.5f);
            c = d > 41.0f ? 0 : d > 40.0f ? k_line : d > 35.0f ? k_ring[role] : d > 34.0f ? k_line : k_in[role];
            const int x = i - (CB_PIC - CB_HEAD_W) / 2, y = j - 5;
            if (x >= 0 && x < CB_HEAD_W && y >= 0 && y < CB_HEAD_H) {
                const float* a = head + 4 * (y * CB_HEAD_W + x);
                if (a[3] >= CB_SS * CB_SS / 2.0f) {
                    c = 0;
                    for (int k = 0; k < 3; ++k) { const int v = (int)(a[k] / a[3]) >> 3; c |= (uint16_t)((v > 31 ? 31 : v) << 5 * k); }
                    c |= 0x8000;
                } else if (cb_head_edge(head, CB_HEAD_W, CB_HEAD_H, x, y)) c = k_line;
            }
        } else if (role && j < 93 && i > 9 && i < 88) {      /* Tom's chin is over the frame there */
            c = j < 75 || j > 90 || i < 13 || i > 85 ? k_navy : 0;
        } else c = was.pal[was.px[j][i]];
        pic[j][i] = c;
    }
    cb_portrait_colours(o, pic);
}
#endif
