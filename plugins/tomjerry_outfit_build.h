/* The costumes, for tomjerry_cast.c (and tools/res/outfit_test.c): the policeman
 * and the thief of the game's copyright picture, the Tyrolean and the Frenchman of
 * the language picture; the others are those Tom, Jerry, Spike and Quackers wear in
 * War of the Whiskers, made again from how they look (nothing of that game is here).
 *
 * The body stays the game's. Its polygons are one flat colour each, too few for
 * stripes or buttons, so the dressed ones get a small picture instead: the body
 * seen from the front, from behind and along the arms, first in the colours it
 * had, then with the clothes painted over. A stripe crosses from one polygon to
 * the next because both read the same picture. Hats are new polygons on the
 * head's bone.
 *
 * A picture is 128 x 61 texels of 16 colours and three rows of palettes: a
 * quarter of a part of video memory no level uses (544..575, 256..511). */
#ifndef TOMJERRY_OUTFIT_BUILD_H
#define TOMJERRY_OUTFIT_BUILD_H
#include "tomjerry_cast_build.h"

/* who, after CAST_COUNT */
enum { OUT_THIEF = CAST_COUNT, OUT_FRENCH, OUT_POLICE, OUT_TYROL,
       OUT_MUSKET_J, OUT_BATHER, OUT_WINTER, OUT_SAILOR,          /* Jerry */
       OUT_MUSKET_T, OUT_SWIMSUIT, OUT_HOLIDAY, OUT_COWBOY,       /* Tom */
       OUT_SHERIFF, OUT_DEVIL, OUT_SKIER, OUT_PILOT,              /* Spike, Quackers */
       OUT_BEACH, OUT_EXPLORER, OUT_GALA, OUT_END };              /* Toodles */
static int cb_outfit(int who) { return who >= OUT_THIEF && who < OUT_END; }
/* whose body: CAST_OWN (Jerry's or Tom's) or another's */
static int cb_base(int who) { return !cb_outfit(who) ? who : who >= OUT_BEACH ? CAST_TOODLES : who >= OUT_SKIER ? CAST_QUACKERS : who >= OUT_SHERIFF ? CAST_SPIKE : CAST_OWN; }
/* on Tom's bones, in Tom's place */
static int cb_outfit_tom(int who) { return who == OUT_POLICE || who == OUT_TYROL || (who >= OUT_MUSKET_T && who <= OUT_DEVIL) || who >= OUT_BEACH; }

#define OUT_X        544
#define OUT_Y(slot)  (256 + 64 * (slot))
#define OUT_W        32              /* halfwords */
#define OUT_H        64
#define OUT_TPAGE    0x18u
#define OUT_CLUT(slot, k) (uint16_t)((OUT_Y(slot) + 61 + (k) / 2) << 6 | (OUT_X + 16 * ((k) & 1)) >> 4)
#define OUT_ROWS_FRONT 28
#define OUT_ROWS_BACK  16
#define OUT_ROWS_ARM   14
#define OUT_SWATCH     59            /* the row of plain colours, 8 texels each */

/* colours of the pictures: 0 is never drawn */
/* each one's costumes in the order Square shows them: Jerry, Quackers, Tom, Spike, Toodles */
static const uint8_t k_cast_wear[5][7] = {{OUT_THIEF, OUT_FRENCH, OUT_MUSKET_J, OUT_BATHER, OUT_WINTER, OUT_SAILOR}, {OUT_SKIER, OUT_PILOT},
                                          {OUT_POLICE, OUT_TYROL, OUT_MUSKET_T, OUT_SWIMSUIT, OUT_HOLIDAY, OUT_COWBOY}, {OUT_SHERIFF, OUT_DEVIL}, {OUT_BEACH, OUT_EXPLORER, OUT_GALA}};
enum { OC_NONE, OC_BLACK, OC_WHITE, OC_MAIN, OC_DARK, OC_LIGHT, OC_GOLD, OC_RED, OC_MORE, OC_BASE };
typedef struct {
    uint8_t px[OUT_H - 3][128];
    uint8_t rgb[16][3];
    int n;                           /* colours in use */
    uint16_t eye[4];                 /* a mask: the eyes' palettes to change, */
    uint16_t image[OUT_H][OUT_W];    /* everything, as video memory has it */
} CbOutfitPic;

typedef struct { const uint8_t *page, *cluts; } CbArt;      /* TPAGE008.RAW, TPAGE015.RAW */

static uint16_t cb_rgb15(const uint8_t* c) { return (uint16_t)(c[0] >> 3 | c[1] >> 3 << 5 | c[2] >> 3 << 10); }
static uint16_t cb_art_clut(const CbArt* a, uint16_t clut, int i) {
    const int x = (clut & 63) * 16 + i - 960, y = clut >> 6;
    return x >= 0 && x < 64 && y < 256 ? cb_u16(a->cluts + 128 * y + 2 * x) : 0;
}
static uint16_t cb_art_texel(const CbArt* a, uint16_t clut, int u, int v) {
    return cb_art_clut(a, clut, a->page[128 * v + u / 2] >> (4 * (u & 1)) & 15);
}

typedef struct {
    int tom;
    float top, len;                  /* the body: from here, this long */
    float wide, arm0, arm1, armtop, armlen;
    int hand0, hand1, foot, tail;    /* bones */
    float shoulder, back;            /* the arms are farther out than this; the tail is behind this */
} CbShape;
static const CbShape k_shape[5] = {{0, -58, 58, 15, 9, 42, -57, 10, 8, 15, 23, 29, 13, 5}, {1, -160, 160, 36, 20, 100, -160, 18, 8, 15, 21, 27, 33, 14},
                                   {1, -149, 170, 38, 34, 108, -142, 40, 8, 15, 21, 27, 44, 26}, {0, -52, 52, 15, 7, 38, -47, 8, 8, 15, 23, 29, 14, 26},
                                   {1, -135, 135, 28, 24, 94, -131, 18, 8, 15, 21, 27, 25, 20}};
static const CbShape* cb_shape(int who) { const int b = cb_base(who); return &k_shape[b == CAST_SPIKE ? 2 : b == CAST_QUACKERS ? 3 : b == CAST_TOODLES ? 4 : cb_outfit_tom(who)]; }
/* the joints of that body, building pose */
static float s_joint[CB_BONES][3];
static void cb_pose(int who) {
    const int tom = cb_outfit_tom(who), n = tom ? 31 : 33;
    const int8_t* parent = tom ? k_tom_parent : k_jerry_parent;
    const int16_t (*jt)[3] = tom ? k_tom_joint : k_jerry_joint;
    int nj;
    const CbJoint* js = cb_joints(cb_base(who), &nj);
    for (int b = 0; b < n; ++b) {
        const int up = parent[b];
        const CbJoint* j = NULL;
        for (int i = 0; i < nj; ++i) if (js[i].bone == b) j = &js[i];
        for (int k = 0; k < 3; ++k)
            s_joint[b][k] = (up < 0 ? (float)jt[b][k] : s_joint[up][k]) + (j ? k == 0 ? j->x : k == 1 ? j->y : j->z : up < 0 ? 0.0f : (float)(jt[b][k] - jt[up][k]));
    }
}

/* the clothes at a point of the building pose; -1: none there.
 * `side`: 0 front, 1 back, 2 arm (x: from the middle outwards) */
static int cb_cloth(int who, int side, float x, float y) {
    switch (who) {
    case OUT_THIEF:
        if (side == 2 ? x > 23 : y > -20.5f) return -1;
        return ((int)floorf((side == 2 ? x + 1.5f : y + 60) / 3.6f) & 1) ? OC_BLACK : OC_WHITE;
    case OUT_FRENCH:
        if (side == 2) return x > 23 ? -1 : x > 21 ? OC_WHITE : ((int)floorf((x + 1) / 5.2f) & 1) ? OC_MAIN : OC_WHITE;
        if (y > -20.5f) return -1;
        return y > -22 ? OC_WHITE : ((int)floorf((y + 60) / 5.2f) & 1) ? OC_MAIN : OC_WHITE;
    case OUT_POLICE:
        if (side == 2) return x > 97 ? -1 : x > 90 ? OC_GOLD : x > 87 ? OC_DARK : OC_MAIN;
        if (y > -9) return -1;
        if (y < -88 || (y > -76 && y < -58)) {          /* the jacket */
            if (side) return OC_MAIN;
            if (y < -140 && x < (y + 158) * -.2f + 6) return OC_LIGHT;
            if (y > -136 && y < -88) for (int b = 0; b < 3; ++b) {
                const float dx = (x - 7) / 3.0f, dy = (y + 130 - 15 * b) / 4.0f;
                if (dx * dx + dy * dy < 1) return OC_GOLD;
            }
            return x < 1.4f ? OC_DARK : OC_MAIN;
        }
        if (y <= -76) {                                  /* the belt */
            if (!side && x < 9 && y > -90 && y < -74) return x < 5 && y > -86 && y < -79 ? OC_BLACK : OC_GOLD;
            return OC_BLACK;
        }
        return !side && y > -50 && x < 1 ? OC_BLACK : OC_DARK;
    case OUT_TYROL:
        if (side == 2) return -1;
        if (y > -34) return -1;
        if (y > -39) return OC_DARK;                     /* the hem */
        if (y > -82) {                                   /* leather trousers */
            if (y < -76) return OC_DARK;
            if (x > 18 && x < 25) return x < 19.3f || x > 23.7f ? OC_GOLD : (y > -72 && y < -66) || (y > -54 && y < -48) ? OC_WHITE : OC_RED;
            return OC_MAIN;
        }
        if (y < -151) return -1;
        if (y > -124 && y < -112 && x < 20 && !side) return y < -122 || y > -114 ? OC_DARK : x < 5 ? OC_RED : OC_MAIN;
        if (x > 12 && x < 20) return x < 13.2f || x > 18.8f ? OC_DARK : OC_MAIN;      /* the braces */
        return -1;
    case OUT_MUSKET_J:                                   /* a tabard: a long piece before, one behind */
        if (side == 2 || x > 8.2f || y > -15) return -1;
        if (!side && y < -50 && x < (y + 58) * .75f + 1) return -1;
        if (x > 6.6f || y > -17.5f) return OC_WHITE;
        if (!side && y > -44 && y < -31 && (x < .9f || (y < -36 && y > -41 && x > 1.8f && x < 3.4f) || (y > -37.5f && y < -35.5f && x < 3.4f))) return OC_WHITE;     /* a lily */
        return OC_MAIN;
    case OUT_BATHER:
        if (side == 2 || y < -29 || y > -10) return -1;
        return y < -26 ? OC_DARK : x > 11.5f ? OC_LIGHT : OC_MAIN;
    case OUT_WINTER:
        if (side == 2) return x > 28 ? OC_RED : -1;      /* the mittens' cuffs */
        return y < -52 ? OC_RED : y > -5 ? OC_LIGHT : -1;       /* the neck; the boots' tops */
    case OUT_SAILOR:
        if (side == 2) return x > 25 ? -1 : (x > 18 && x < 20) || (x > 21.5f && x < 23.5f) ? OC_MAIN : OC_WHITE;
        if (y > -21) return -1;
        if (side ? y < -45 && x < 11 : y < -43 && x < 9 && x > (y + 43) * -.5f - .5f) return (side ? y > -47.5f : x < (y + 43) * -.5f + 1.2f) ? OC_LIGHT : OC_MAIN;      /* the collar */
        if (!side && y < -43 && x <= (y + 43) * -.5f - .5f) return -1;
        return y > -23.5f ? OC_MAIN : OC_WHITE;
    case OUT_MUSKET_T:
        if (side == 2 || x > 19 || y > -42) return -1;
        if (!side && y < -134 && x < (y + 134) * -.75f && y > -158) return OC_WHITE;        /* the collar */
        if (x > 15.5f || y > -47) return OC_GOLD;
        if (!side && y > -126 && y < -98 && x < 8.5f - (y > -108 ? (y + 108) * .8f : 0)) return x < 2.2f || (y > -118 && y < -113) ? OC_GOLD : OC_LIGHT;     /* the coat of arms */
        return OC_MAIN;
    case OUT_SWIMSUIT:
        if (side == 2) return x > 47 ? -1 : x > 41 ? OC_WHITE : OC_MAIN;
        if (y > -33) return -1;
        if (y < (side ? -150 : -128) && x < 12 && x * x / 144 + (y + 160) * (y + 160) / (side ? 100 : 900) < 1) return -1;     /* the neck */
        return y > -39 ? OC_WHITE : OC_MAIN;
    case OUT_HOLIDAY:
        if (side == 2) return x > 46 ? -1 : x > 42 ? OC_DARK : OC_MAIN;
        if (y > -36) return -1;
        if (y < -148 && x < 10) return OC_DARK;
        return y > -40 ? OC_DARK : OC_MAIN;
    case OUT_COWBOY:
        if (side == 2) return x < 30 ? OC_LIGHT : x < 33 ? OC_MORE : x > 95 ? OC_RED : -1;
        if (y > -12) return OC_DARK;
        if (y > -76) return OC_MAIN;
        if (y > -88) return !side && x < 5 && y > -86 && y < -78 ? OC_GOLD : OC_DARK;
        if (!side && x < 9) return -1;                   /* the waistcoat is open */
        return (!side && x < 11.5f) || y > -92 ? OC_MORE : OC_LIGHT;
    case OUT_SHERIFF:
        if (side == 2) return x > 104 ? -1 : OC_MAIN;
        if (y > 4) return OC_DARK;
        if (y > -72) return -1;
        if (y > -86) return !side && x < 6 && y < -74 && y > -84 ? OC_GOLD : OC_DARK;
        return OC_MAIN;
    case OUT_DEVIL:
        return OC_MAIN;
    case OUT_SKIER:
        if (side == 2) return x < 15 ? OC_MAIN : x < 17 ? OC_WHITE : -1;
        if (y > -10) return OC_WHITE;                    /* the socks */
        if (y > -19 || (!side && x < 4.5f)) return -1;
        return y > -21.5f || (!side && x < 6) ? OC_WHITE : OC_MAIN;
    case OUT_PILOT:
        if (side == 2) return x < 18 ? OC_MAIN : x < 21 ? OC_LIGHT : -1;
        if (y > -20) return -1;
        if (y > -24 || y < -47) return OC_LIGHT;
        return !side && x < 1.2f ? OC_DARK : OC_MAIN;
    case OUT_BEACH:                                      /* a blouse knotted in front, and shorts */
        if (side == 2) return x < 42 ? OC_MAIN : x < 46 ? OC_LIGHT : -1;
        if (y > -40) return -1;
        if (y > -80) return y < -76 || y > -44 ? OC_LIGHT : OC_MAIN;
        if (!side && x < 7 && y > -108 && y < -97) return x < 2 || y < -106 ? OC_LIGHT : OC_MAIN;
        if (y > -101 || (!side && x < (-108 - y) * .5f)) return -1;
        return y > -104 ? OC_LIGHT : OC_MAIN;
    case OUT_EXPLORER: {                                 /* two cartridge belts */
        const float d = x - fabsf(y + 104) * .72f;
        if (side == 2 || y > -72 || d < -5 || d > 5) return -1;
        return d < -3.6f || d > 3.6f || ((int)floorf(y / 4 + 100) & 1) ? OC_DARK : fabsf(d) < 1.4f ? OC_LIGHT : OC_GOLD;
    }
    case OUT_GALA:
        if (side == 2) return x > 56 ? OC_DARK : -1;
        if (y < -98 && x < 13 && x * x / 169 + (y + 135) * (y + 135) / (side ? 100 : 420) < 1) return -1;
        return y > -88 && y < -82 ? OC_DARK : OC_MAIN;
    }
    return -1;
}
/* gloves and shoes: one colour; 0: as they are */
static int cb_glove(int who) {
    return who == OUT_WINTER || who == OUT_SKIER ? OC_RED : who == OUT_COWBOY ? OC_WHITE : who == OUT_SHERIFF ? OC_LIGHT : who == OUT_DEVIL ? OC_MAIN : who == OUT_GALA ? OC_DARK : 0;
}
static int cb_shoe(int who) {
    return who == OUT_WINTER ? OC_LIGHT : who == OUT_SKIER || who == OUT_BEACH ? OC_RED : who == OUT_GALA || who == OUT_COWBOY || who == OUT_SHERIFF ? OC_DARK : who == OUT_DEVIL ? OC_MAIN : 0;
}

static int cb_pic_colour(CbOutfitPic* p, const uint8_t* rgb) {
    for (int i = 1; i < p->n; ++i) if (!memcmp(p->rgb[i], rgb, 3)) return i;
    if (p->n > 15) return OC_BASE;
    memcpy(p->rgb[p->n], rgb, 3);
    return p->n++;
}

typedef struct { float x, y, z; } CbVec;
static CbVec cb_where(const CbMesh* o, int v) {
    const float* j = s_joint[o->v[v].bone];
    return (CbVec){o->v[v].x + j[0], o->v[v].y + j[1], o->v[v].z + j[2]};
}
static float cb_facing(const CbVec* p, int axis) {       /* > 0: outwards along the axis' positive side */
    const float ax = p[1].x - p[0].x, ay = p[1].y - p[0].y, az = p[1].z - p[0].z, bx = p[2].x - p[0].x, by = p[2].y - p[0].y, bz = p[2].z - p[0].z;
    return axis == 0 ? ay * bz - az * by : axis == 1 ? az * bx - ax * bz : ax * by - ay * bx;
}

/* where a corner is in the picture */
static void cb_pic_uv(const CbShape* s, int side, int across, const CbVec* p, float* u, float* v) {
    const float x = across ? 2.6f : fabsf(p->x);     /* (across the middle: the middle's colour) */
    if (side == 2) {
        *u = (x - s->arm0) / (s->arm1 - s->arm0) * 127;
        *v = OUT_ROWS_FRONT + OUT_ROWS_BACK + (p->y - s->armtop) / s->armlen * (OUT_ROWS_ARM - 1);
    } else {
        *u = (p->y - s->top) / s->len * 127;
        *v = side ? OUT_ROWS_FRONT + x / s->wide * (OUT_ROWS_BACK - 1) : x / s->wide * (OUT_ROWS_FRONT - 1);
    }
    const float lo = side == 0 ? .5f : side == 1 ? OUT_ROWS_FRONT + .5f : OUT_ROWS_FRONT + OUT_ROWS_BACK + .5f;
    const float hi = side == 0 ? OUT_ROWS_FRONT - 1.5f : side == 1 ? OUT_ROWS_FRONT + OUT_ROWS_BACK - 1.5f : OUT_ROWS_FRONT + OUT_ROWS_BACK + OUT_ROWS_ARM - 1.5f;
    *u = *u < .5f ? .5f : *u > 126.5f ? 126.5f : *u;
    *v = *v < lo ? lo : *v > hi ? hi : *v;
}

static void cb_pic_fill(CbOutfitPic* p, const float* u, const float* v, int colour) {
    const float a = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
    if (fabsf(a) < .01f) return;
    for (int y = 0; y < OUT_SWATCH - 1; ++y) for (int x = 0; x < 128; ++x) {
        const float px = (float)x, py = (float)y;
        const float w1 = ((px - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (py - v[0])) / a, w2 = ((u[1] - u[0]) * (py - v[0]) - (px - u[0]) * (v[1] - v[0])) / a;
        if (w1 >= -.04f && w2 >= -.04f && w1 + w2 <= 1.04f) p->px[y][x] = (uint8_t)colour;
    }
}

/* ---- hats: rings of eight corners about an axis, one over the other ---- */
typedef struct { float x, y, z, rx, rz, tilt; uint8_t colour, light; } CbRing;     /* tilt: how much higher (y less) the front is */
#define RING_N 10
static float s_hat_down;             /* the undressed Tom's head is made lower */
static int s_hat_bone = 4, s_skirt;     /* a skirt goes with the hips above, with thighs and shins below */
static int cb_hat_vertex(CbMesh* o, const CbShape* s, CbVec p, int light) {
    if (o->nv >= CB_VERTS - 1) return -1;
    if (s_skirt) s_hat_bone = p.y < -52 ? 0 : (p.x < 0 ? 19 : 23) + (p.y > -28);
    const float* j = s_joint[s_hat_bone];
    (void)s;
    o->v[o->nv].x = (int16_t)lrintf(p.x - j[0]);
    o->v[o->nv].y = (int16_t)lrintf(p.y + s_hat_down - j[1]);
    o->v[o->nv].z = (int16_t)lrintf(p.z - j[2]);
    o->v[o->nv].bone = (int8_t)s_hat_bone;
    o->v[o->nv].rgb[0] = o->v[o->nv].rgb[1] = o->v[o->nv].rgb[2] = (uint8_t)light;
    o->v[o->nv].rgb[3] = 0;
    return o->nv++;
}
static int cb_hat_tri(CbMesh* o, int slot, int a, int b, int c, int colour, const uint8_t* like) {
    if (a < 0 || b < 0 || c < 0 || o->ntri >= CB_POLYS) return 0;
    uint16_t* i = o->tri[o->ntri].i;
    uint8_t* w = o->tri[o->ntri++].w;
    i[0] = (uint16_t)(a << 3); i[1] = (uint16_t)(b << 3); i[2] = (uint16_t)(c << 3);
    memcpy(w, like, 14);
    const int uv = (128 + 8 * colour + 4) | (64 * slot + OUT_SWATCH) << 8;
    cb_w16(w, uv); cb_w16(w + 6, uv); cb_w16(w + 8, OUT_CLUT(slot, 0)); cb_w16(w + 10, uv);
    cb_w16(w + 12, (cb_u16(w + 12) & ~0x1F) | (int)OUT_TPAGE);
    return 1;
}
/* n rings; `closed`: the last ends in a point at its middle */
static int cb_hat_rings(CbMesh* o, const CbShape* s, int slot, const CbRing* r, int n, int closed, const uint8_t* like) {
    int last[RING_N] = {0}, ok = 1;
    for (int k = 0; k < n && ok; ++k) {
        int now[RING_N];
        for (int i = 0; i < RING_N; ++i) {
            const float a = 6.2831853f * (float)i / RING_N, c = cosf(a), f = sinf(a);
            now[i] = cb_hat_vertex(o, s, (CbVec){r[k].x + r[k].rx * c, r[k].y - r[k].tilt * f, r[k].z - r[k].rz * f}, r[k].light + (int)(14 * f));
            ok &= now[i] >= 0;
        }
        for (int i = 0; k && ok && i < RING_N; ++i) {
            const int j = (i + 1) % RING_N;
            ok = cb_hat_tri(o, slot, last[i], now[i], last[j], r[k].colour, like) && cb_hat_tri(o, slot, last[j], now[i], now[j], r[k].colour, like);
        }
        memcpy(last, now, sizeof now);
    }
    if (ok && closed) {
        const CbRing* e = &r[n - 1];
        const int m = cb_hat_vertex(o, s, (CbVec){e->x, e->y - e->tilt * .1f - e->rx * .06f, e->z}, e->light + 6);
        for (int i = 0; ok && i < RING_N; ++i) ok = cb_hat_tri(o, slot, last[i], m, last[(i + 1) % RING_N], e->colour, like);
    }
    return ok;
}
/* a flat piece of corners in a fan, seen from both sides */
static int cb_hat_flat(CbMesh* o, const CbShape* s, int slot, const CbVec* p, int n, int colour, int under, int light, const uint8_t* like) {
    int v[12], ok = 1;
    for (int i = 0; i < n; ++i) ok &= (v[i] = cb_hat_vertex(o, s, p[i], light)) >= 0;
    for (int i = 1; ok && i + 1 < n; ++i) ok = cb_hat_tri(o, slot, v[0], v[i], v[i + 1], colour, like) && cb_hat_tri(o, slot, v[0], v[i + 1], v[i], under, like);
    return ok;
}
static int cb_hat(CbMesh* o, const CbShape* s, int slot, int who, const uint8_t* like) {
    switch (who) {
    case OUT_POLICE: {
        static const CbRing cap[] = {
            {0,-200,-4,24,28.5f,0,OC_DARK,0x80}, {0,-210,-4,24,27,3,OC_BLACK,0x84}, {0,-211,-4,24,27,3,OC_DARK,0x84},
            {0,-222,-4,31,32,7,OC_MAIN,0x80}, {0,-227,-3,24,24,7,OC_MAIN,0x94}};
        static const CbVec visor[] = {{-20,-202,-19},{-16,-196,-35},{0,-194,-42},{16,-196,-35},{20,-202,-19},{0,-203,-30}};
        static const CbVec badge[] = {{0,-228,-36},{6,-224,-35.5f},{4,-216,-33},{0,-212,-32},{-4,-216,-33},{-6,-224,-35.5f}};
        return cb_hat_rings(o, s, slot, cap, CB_N(cap), 1, like) && cb_hat_flat(o, s, slot, visor, CB_N(visor), OC_BLACK, OC_BLACK, 0x90, like) &&
               cb_hat_flat(o, s, slot, badge, CB_N(badge), OC_GOLD, OC_GOLD, 0x90, like);
    }
    case OUT_TYROL: {
        static const CbRing brim[] = {
            {0,-205,-3,19,21,0,OC_DARK,0x60}, {0,-207,-3,31,35,-3,OC_DARK,0x60}, {0,-211,-3,33,37,-4,OC_MAIN + 100,0x90}, {0,-209,-3,20,22,-1,OC_MAIN + 100,0x80}};
        static const CbRing crown[] = {
            {0,-209,-3,20,22,-1,OC_RED,0x80}, {0,-215,-2,19,20.5f,-1,OC_RED,0x86}, {0,-215.5f,-2,19,20.5f,-1,OC_MAIN + 100,0x84},
            {0,-233,2,12,14,-5,OC_MAIN + 100,0x88}, {0,-230,1,5,9,-4,OC_MAIN + 100,0x70}};
        static const CbVec feather[] = {{19,-211,2},{24,-222,8},{29,-240,18},{29,-250,27},{23,-238,21},{19,-222,10}};
        CbRing b[5], c[5];                               /* (+ 100: the hat's green, not the leather) */
        memcpy(b, brim, sizeof brim); memcpy(c, crown, sizeof crown);
        for (int i = 0; i < 5; ++i) { if (i < CB_N(brim) && b[i].colour > 99) b[i].colour = OC_LIGHT; if (c[i].colour > 99) c[i].colour = OC_LIGHT; }
        b[0].colour = b[1].colour = OC_LIGHT;
        return cb_hat_rings(o, s, slot, b, CB_N(brim), 0, like) && cb_hat_rings(o, s, slot, c, CB_N(crown), 1, like) &&
               cb_hat_flat(o, s, slot, feather, CB_N(feather), OC_GOLD, OC_GOLD, 0x98, like);
    }
    case OUT_THIEF: {
        static const CbRing cap[] = {
            {0,-80,-4,13.5f,14.5f,0,OC_DARK,0x60}, {0,-83,-4,16,16.5f,0,OC_MAIN,0x70}, {0,-89,-3,15.5f,16,-1,OC_MAIN,0x84}, {0,-94,-2,9,10,-1,OC_MAIN,0x94}};
        static const CbVec peak[] = {{-10,-82.5f,-14},{-8,-81.5f,-22},{0,-81,-25},{8,-81.5f,-22},{10,-82.5f,-14}};
        return cb_hat_rings(o, s, slot, cap, CB_N(cap), 1, like) && cb_hat_flat(o, s, slot, peak, CB_N(peak), OC_DARK, OC_DARK, 0x88, like);
    }
    case OUT_FRENCH: {
        static const CbRing beret[] = {
            {0,-80,-3,13.5f,14.5f,-1.5f,OC_BLACK,0x68}, {1,-84.5f,-3,18,18,-2,OC_BLACK,0x70}, {2,-90,-3,18,17.5f,-.5f,OC_BLACK,0x98}, {3,-94.5f,-3,10,10,1,OC_BLACK,0xB8}};
        static const CbVec stalk[] = {{2,-94,-3},{4,-94,-3},{5.5f,-99,-2},{4,-99,-2}};
        return cb_hat_rings(o, s, slot, beret, CB_N(beret), 1, like) && cb_hat_flat(o, s, slot, stalk, CB_N(stalk), OC_BLACK, OC_BLACK, 0x90, like);
    }
    case OUT_MUSKET_T: {
        static const CbRing brim[] = {{0,-206,-3,19,21,0,OC_BLACK,0x60}, {0,-208,-3,40,44,-3,OC_BLACK,0x68}, {0,-211,-3,41,45,-4,OC_BLACK,0x98}, {0,-210,-3,20,22,-1,OC_BLACK,0x88}},
                            crown[] = {{0,-210,-3,20,22,-1,OC_DARK,0x88}, {0,-215,-3,19.5f,21,-1,OC_DARK,0x90}, {0,-215.5f,-3,19.5f,21,-1,OC_BLACK,0x98}, {0,-229,-2,18,19,-2,OC_BLACK,0xA0}, {0,-230,-2,14,15,-2,OC_BLACK,0xB0}};
        static const CbVec feather[] = {{17,-212,-4},{23,-224,-6},{31,-236,2},{36,-240,16},{36,-232,30},{31,-222,34},{27,-218,22},{22,-212,8}};
        return cb_hat_rings(o, s, slot, brim, CB_N(brim), 0, like) && cb_hat_rings(o, s, slot, crown, CB_N(crown), 1, like) &&
               cb_hat_flat(o, s, slot, feather, CB_N(feather), OC_WHITE, OC_WHITE, 0x7C, like);
    }
    case OUT_MUSKET_J: {
        static const CbRing brim[] = {{0,-80,-3,13.5f,14.5f,0,OC_DARK,0x60}, {0,-81.5f,-3,24,25,-1,OC_DARK,0x68}, {0,-83,-3,24.5f,25.5f,-1.5f,OC_DARK,0x94}, {0,-82,-3,14,15,-.5f,OC_DARK,0x84}},
                            crown[] = {{0,-82,-3,14,15,-.5f,OC_BLACK,0x88}, {0,-85,-3,13.5f,14.5f,-.5f,OC_BLACK,0x88}, {0,-85.3f,-3,13.5f,14.5f,-.5f,OC_DARK,0x90}, {0,-94,-2,12,12.5f,-1,OC_DARK,0xA0}, {0,-95,-2,9,9.5f,-1,OC_DARK,0xB0}};
        static const CbVec feather[] = {{12,-84,-4},{16,-92,-5},{21,-100,0},{25,-102,9},{25,-97,18},{21,-91,20},{18,-88,12},{15,-84,4}};
        return cb_hat_rings(o, s, slot, brim, CB_N(brim), 0, like) && cb_hat_rings(o, s, slot, crown, CB_N(crown), 1, like) &&
               cb_hat_flat(o, s, slot, feather, CB_N(feather), OC_LIGHT, OC_LIGHT, 0x84, like);
    }
    case OUT_WINTER: {
        static const CbRing cap[] = {{0,-78,-3,14.5f,15.5f,0,OC_GOLD,0x60}, {0,-79,-3,16,17,0,OC_GOLD,0x74}, {0,-84,-3,15.5f,16.5f,0,OC_GOLD,0x88}, {0,-84.3f,-3,14.5f,15.5f,0,OC_MAIN,0x80},
                                     {0,-91,-2,12.5f,13,0,OC_MAIN,0x90}, {0,-97,-1,6.5f,7,0,OC_MAIN,0xA0}, {0,-98.5f,-1,3,3,0,OC_MAIN,0xA0}},
                            ball[] = {{0,-97.5f,-1,2.5f,2.5f,0,OC_GOLD,0x70}, {0,-100,-1,4.6f,4.6f,0,OC_GOLD,0x7C}, {0,-103,-1,4.4f,4.4f,0,OC_GOLD,0x90}, {0,-105.5f,-1,2,2,0,OC_GOLD,0xA0}};
        return cb_hat_rings(o, s, slot, cap, CB_N(cap), 1, like) && cb_hat_rings(o, s, slot, ball, CB_N(ball), 1, like);
    }
    case OUT_SAILOR: {
        static const CbRing cap[] = {{0,-80,-3,13,14,0,OC_MAIN,0x68}, {0,-83,-3,13.5f,14.5f,0,OC_MAIN,0x78}, {0,-84,-3,17,18,1,OC_WHITE,0x70}, {0,-88.5f,-3,17.5f,18.5f,1,OC_WHITE,0x86}, {0,-89.5f,-3,14,15,1,OC_WHITE,0x90}};
        return cb_hat_rings(o, s, slot, cap, CB_N(cap), 1, like);
    }
    case OUT_HOLIDAY: {                                  /* a straw boater */
        static const CbRing hat[] = {{0,-206,-3,19,21,0,OC_LIGHT,0x60}, {0,-208,-3,31,34,0,OC_LIGHT,0x6C}, {0,-210.5f,-3,31,34,0,OC_LIGHT,0x88}, {0,-211,-3,21,23,0,OC_LIGHT,0x8C},
                                     {0,-216,-3,21,23,0,OC_DARK,0x90}, {0,-216.3f,-3,20.8f,22.8f,0,OC_LIGHT,0x84}, {0,-223,-3,20.5f,22.5f,0,OC_LIGHT,0x90}, {0,-223.5f,-3,17,19,0,OC_LIGHT,0x98}};
        return cb_hat_rings(o, s, slot, hat, CB_N(hat), 1, like);
    }
    case OUT_COWBOY: {
        static const CbRing hat[] = {{0,-205,-3,19,21,0,OC_MORE,0x60}, {0,-208,-3,44,40,-5,OC_LIGHT,0x70}, {0,-211,-3,45,41,-6,OC_LIGHT,0x8C}, {0,-209,-3,22,24,-2,OC_LIGHT,0x84},
                                     {0,-215,-3,21.5f,23.5f,-2,OC_RED,0x8C}, {0,-215.4f,-3,21.3f,23.3f,-2,OC_LIGHT,0x84}, {0,-231,-2,17,19,-4,OC_LIGHT,0x92}, {0,-235,-2,9,15,-4,OC_LIGHT,0x98}, {0,-230,-2,3,9,-3,OC_LIGHT,0x78}};
        return cb_hat_rings(o, s, slot, hat, CB_N(hat), 1, like);
    }
    case OUT_SHERIFF: {
        static const CbRing hat[] = {{0,-180,3,21,21,0,OC_BLACK,0x60}, {0,-183,3,44,42,-3,OC_BLACK,0x68}, {0,-186,3,45,43,-4,OC_BLACK,0x9C}, {0,-185,3,25,25,-1,OC_BLACK,0x84},
                                     {0,-191,3,24.5f,24.5f,-1,OC_RED,0x88}, {0,-191.4f,3,24.3f,24.3f,-1,OC_BLACK,0x90}, {0,-208,4,19,20,-3,OC_BLACK,0xA0}, {0,-213,4,11,16,-3,OC_BLACK,0xB0}, {0,-207,4,4,9,-2,OC_BLACK,0x88}};
        CbVec star[12];
        star[0] = (CbVec){13, -122, -20};
        for (int i = 0; i < 11; ++i) { const float a = 6.2831853f * (float)i / 10, r = i & 1 ? 3.6f : 8.5f; star[1 + i] = (CbVec){13 + r * sinf(a), -122 - r * cosf(a), -19}; }
        if (!cb_hat_rings(o, s, slot, hat, CB_N(hat), 1, like)) return 0;
        s_hat_bone = 3;
        const int ok = cb_hat_flat(o, s, slot, star, 12, OC_GOLD, OC_GOLD, 0x98, like);
        s_hat_bone = 4;
        return ok;
    }
    case OUT_DEVIL: {
        static const CbRing horn[] = {{12,-192,-4,5.5f,5.5f,0,OC_BLACK,0x80}, {15,-202,-5,4,4,0,OC_BLACK,0x98}, {16,-209,-8,1.8f,1.8f,0,OC_BLACK,0xB0}};
        CbRing other[3];
        memcpy(other, horn, sizeof horn);
        for (int i = 0; i < 3; ++i) other[i].x = -other[i].x;
        return cb_hat_rings(o, s, slot, horn, 3, 1, like) && cb_hat_rings(o, s, slot, other, 3, 1, like);
    }
    case OUT_SKIER: case OUT_PILOT: {
        static const CbRing cap[] = {{0,-78,-4,16.5f,18,3,OC_DARK,0x64}, {0,-80,-4,18,19.5f,3,OC_DARK,0x78}, {0,-84,-4,17.5f,19,3,OC_DARK,0x88}, {0,-84.3f,-4,17,18.5f,3,OC_MORE,0x80},
                                     {0,-91,-3,14,15,2,OC_MORE,0x92}, {0,-95.5f,-3,8,8.5f,1,OC_MORE,0xA0}};
        static const CbVec glass[] = {{1,-88,-23.5f},{4,-92,-21},{8.5f,-92,-19},{11.5f,-88,-19.5f},{8.5f,-84,-22},{4,-84,-24}};
        CbVec left[6];
        for (int i = 0; i < 6; ++i) { left[i] = glass[5 - i]; left[i].x = -left[i].x; }
        return cb_hat_rings(o, s, slot, cap, CB_N(cap), 1, like) &&
               (who != OUT_PILOT || (cb_hat_flat(o, s, slot, glass, 6, OC_GOLD, OC_GOLD, 0x90, like) && cb_hat_flat(o, s, slot, left, 6, OC_GOLD, OC_GOLD, 0x90, like)));
    }
    case OUT_BEACH:                                      /* sunglasses */
        for (int e = -1; e < 2; e += 2) {
            static const CbVec rim[] = {{1,-163,-19},{9,-169,-18},{19,-175,-13},{20,-164,-12},{15,-154,-14},{7,-152,-18},{2,-156,-19}},
                               glass[] = {{3,-161.5f,-20},{9,-165.5f,-19},{16.5f,-169.5f,-15},{17.5f,-163,-14},{14,-156,-15.5f},{8,-154.5f,-19},{4,-157,-20}},
                               arm[] = {{19,-172,-13},{27,-168,4},{27,-165,4},{20,-167,-12}};
            CbVec v[7];
            for (int k = 0; k < 3; ++k) {
                const CbVec* from = k == 0 ? rim : k == 1 ? glass : arm;
                const int n = k < 2 ? 7 : 4, colour = k == 1 ? OC_BLACK : OC_RED;
                for (int i = 0; i < n; ++i) { v[i] = from[e < 0 ? n - 1 - i : i]; v[i].x *= (float)e; }
                if (!cb_hat_flat(o, s, slot, v, n, colour, colour, k == 1 ? 0xA0 : 0x88, like)) return 0;
            }
        }
        return 1;
    case OUT_EXPLORER: {
        static const CbRing hat[] = {{0,-178,2,20,21,0,OC_RED,0x60}, {0,-172,2,43,43,-3,OC_RED,0x70}, {0,-175,2,44,44,-3,OC_MAIN,0x84}, {0,-180,2,25,26,-1,OC_MAIN,0x7C},
                                     {0,-185,2,24.5f,25.5f,-1,OC_RED,0x84}, {0,-185.4f,2,24,25,-1,OC_MAIN,0x84}, {0,-197,2,18,19,-1,OC_MAIN,0x90}, {0,-201,2,9,10,-1,OC_MAIN,0x98}};
        return cb_hat_rings(o, s, slot, hat, CB_N(hat), 1, like);
    }
    case OUT_GALA: {                                     /* the skirt, and the scarf's ends */
        static const CbRing skirt[] = {{0,-5,-1,31,25,0,OC_MAIN,0x70}, {0,-24,-1,27,21,0,OC_MAIN,0x7C}, {0,-46,0,26.5f,21,0,OC_MAIN,0x84}, {0,-66,0,26,20.5f,0,OC_MAIN,0x88}, {0,-82,-1,20,14,0,OC_MAIN,0x80}};
        static const CbVec end[2][4] = {{{4,-133,-14},{13,-132,-12},{16,-92,-17},{7,-90,-18}}, {{-12,-132,-12},{-3,-133,-14},{-5,-102,-18},{-14,-104,-17}}};
        s_skirt = 1;
        int ok = cb_hat_rings(o, s, slot, skirt, CB_N(skirt), 0, like);
        s_skirt = 0;
        s_hat_bone = 3;
        for (int i = 0; ok && i < 2; ++i) ok = cb_hat_flat(o, s, slot, end[i], 4, OC_LIGHT, OC_LIGHT, 0x84, like);
        s_hat_bone = 4;
        return ok;
    }
    case OUT_BATHER: case OUT_SWIMSUIT:
        return 1;
    }
    return 0;
}

/* the mask: the eyes' palettes with the fur in the mask's colour (the eyes'
 * four states), 1.. of the picture's palettes */
static const uint16_t k_eye_clut[4] = {0x1E7F, 0x1EBE, 0x1EBF, 0x1EFC};
static const uint16_t k_devil_clut[5] = {0x20BF, 0x20BD, 0x207E, 0x20FD, 0x20FE};     /* Spike's drawn pieces: muzzle, brows, the eyes' states */
static uint16_t cb_mask_clut(int who, int slot, uint16_t clut) {
    for (int i = 0; who == OUT_DEVIL && i < 5; ++i) if (clut == k_devil_clut[i]) return OUT_CLUT(slot, 1 + i);
    for (int i = 0; who == OUT_THIEF && i < 4; ++i) if (clut == k_eye_clut[i]) return OUT_CLUT(slot, 1 + i);
    return clut;
}

/* Jerry's forehead is in the eyes' picture too, from its top row on: no mask there */
static int cb_forehead(int v0, int v1, int v2) { return v0 < 159 || v1 < 159 || v2 < 159; }

static void cb_outfit_colours(CbOutfitPic* p, int who) {
    static const uint8_t k[OUT_END - OUT_THIEF][9][3] = {      /* black white main dark light gold red more */
        {{0,0,0},{34,34,40},{248,248,248},{150,112,66},{112,80,46},{40,52,104},{232,184,40},{200,40,40}},      /* the thief: cap; the mask */
        {{0,0,0},{30,30,36},{248,248,248},{36,92,150},{24,60,104},{80,140,190},{232,184,40},{200,40,40}},
        {{0,0,0},{26,26,32},{248,248,248},{62,82,164},{44,58,120},{92,114,196},{248,200,48},{200,40,40}},
        {{0,0,0},{26,26,32},{248,248,248},{178,116,44},{122,76,28},{32,150,64},{248,208,56},{224,40,40}},      /* light: the hat's green */
        {{0,0,0},{60,20,24},{240,240,232},{44,104,190},{104,24,32},{170,166,160},{248,200,48},{200,40,40}},
        {{0,0,0},{26,26,32},{248,248,248},{48,128,196},{28,92,152},{120,184,232},{248,200,48},{200,40,40}},
        {{0,0,0},{26,26,32},{248,248,248},{32,124,150},{24,92,116},{36,104,48},{128,112,96},{224,48,32}},       /* light: the boots; gold: the wool */
        {{0,0,0},{26,26,32},{248,248,244},{36,60,136},{24,40,96},{176,196,232},{248,200,48},{200,40,40}},
        {{0,0,0},{30,28,34},{244,236,216},{216,32,24},{96,20,24},{40,104,200},{248,196,32},{200,40,40}},
        {{0,0,0},{26,26,32},{248,240,232},{196,24,40},{150,16,30},{224,60,70},{248,200,48},{200,40,40}},
        {{0,0,0},{26,26,32},{248,248,248},{56,128,208},{28,56,112},{224,200,144},{248,200,48},{200,40,40}},     /* light: the straw */
        {{0,0,0},{26,26,32},{232,244,244},{240,180,24},{112,64,32},{216,196,152},{248,208,56},{208,36,36},{72,160,56}},
        {{0,0,0},{34,28,30},{248,248,248},{232,150,128},{118,70,38},{216,204,172},{248,216,96},{176,28,28}},
        {{0,0,0},{30,24,28},{248,248,248},{206,22,20},{150,12,14},{226,56,44},{248,200,40},{206,22,20}},
        {{0,0,0},{26,26,32},{248,248,240},{32,96,188},{120,120,124},{176,176,180},{248,200,48},{212,32,36},{188,28,34}},
        {{0,0,0},{26,26,32},{248,248,240},{112,62,34},{76,46,28},{232,216,176},{168,208,224},{200,40,40},{132,96,64}},
        {{0,0,0},{26,20,28},{248,248,248},{246,216,40},{200,160,24},{255,236,120},{248,200,48},{220,36,44}},
        {{0,0,0},{26,26,32},{248,248,248},{176,220,96},{112,64,40},{112,152,196},{240,160,56},{120,164,60},{124,60,200}},     /* red: the hat's shade; more: the bow */
        {{0,0,0},{26,26,32},{248,248,248},{56,84,208},{32,44,120},{160,84,240},{248,200,48},{200,40,40},{124,56,208}}};
    memcpy(p->rgb, k[who - OUT_THIEF], sizeof k[0]);
    p->n = OC_BASE;
}

/* Tom squeezed to a concertina: seven folds, too few corners for a picture: plain
 * colours, up to where the clothes come */
static void cb_swatch(uint8_t* w, int q, int slot, int colour) {
    static const int at[2][4] = {{0, 6, 10, 10}, {4, 8, 12, 14}};
    const int uv = (128 + 8 * colour + 4) | (64 * slot + OUT_SWATCH) << 8;
    for (int k = 0; k < 4; ++k) cb_w16(w + at[q][k], uv);
    cb_w16(w + (q ? 6 : 8), OUT_CLUT(slot, 0));
    cb_w16(w + (q ? 10 : 12), (cb_u16(w + (q ? 10 : 12)) & ~0x1F) | (int)OUT_TPAGE);
}

/* the devil's fur: greys turn red, line and teeth stay */
static uint16_t cb_devil(uint16_t c) {
    const int r = (c & 31) << 3, g = (c >> 5 & 31) << 3, b = (c >> 10 & 31) << 3, hi = r > g ? r > b ? r : b : g > b ? g : b, lo = r < g ? r < b ? r : b : g < b ? g : b;
    if (hi < 32 || hi > 234 || hi - lo > 32) return c;
    const uint8_t to[3] = {(uint8_t)(hi * 1.5f > 224 ? 224 : hi * 1.5f), (uint8_t)(hi * .17f), (uint8_t)(hi * .16f)};
    return (uint16_t)(cb_rgb15(to) | (c & 0x8000));
}

static int cb_dress_mesh(CbMesh* o, CbOutfitPic* p, int who, int slot, int bones, const CbArt* art, int paint, int bare);
/* the actor's own body dressed: mesh `o`; the picture `p` is made if `paint`;
 * `bare`: Tom in his underwear, with the hat only */
static int cb_dress(CbMesh* o, CbOutfitPic* p, int who, int slot, const CbModel* body, const uint8_t* vct, uint32_t vct_size, const CbArt* art, int paint, int bare) {
    static CbPart same[CB_BONES];
    for (int i = 0; i < CB_BONES; ++i) same[i] = (CbPart){(int8_t)i, (int8_t)i, 1, 1, 1};
    memset(o, 0, sizeof *o);
    memset(o->face, 0xFF, sizeof o->face);
    const CbSource src = {same, CB_BONES, NULL, 0, 0, NULL, 0, 0, 0};
    return cb_add(o, body, vct, vct_size, &src, 1) && cb_dress_mesh(o, p, who, slot, body->bones, art, paint, bare);
}
/* the same on a mesh that is there (Spike's and Quackers': cb_mesh) */
static int cb_dress_mesh(CbMesh* o, CbOutfitPic* p, int who, int slot, int bones, const CbArt* art, int paint, int bare) {
    if (bones != 31 && bones != 33) return 1;                 /* (cb_spring does that one) */
    const CbShape* s = cb_shape(who);
    const int base_who = cb_base(who);
    cb_pose(who);
    if (paint) {
        memset(p, 0, sizeof *p);
        cb_outfit_colours(p, who);
        static const uint8_t fur[5][3] = {{200, 136, 72}, {128, 136, 144}, {120, 120, 120}, {248, 200, 56}, {248, 248, 248}};
        const int base = cb_pic_colour(p, fur[s - k_shape]);
        for (int y = 0; y < OUT_SWATCH - 1; ++y) memset(p->px[y], base, 128);
    }
    uint8_t like[16] = {0};
    for (int pass = paint ? 0 : 1; pass < 2; ++pass) for (int q = 0; q < 2; ++q) for (int f = 0; f < (q ? o->nquad : o->ntri); ++f) {
        const uint16_t* i = q ? o->quad[f].i : o->tri[f].i;
        uint8_t* w = q ? o->quad[f].w : o->tri[f].w;
        static const int at[2][4] = {{6, 10, 0, 0}, {4, 8, 14, 12}};
        const int n = q ? 4 : 3, clut_at = q ? 6 : 8, page_at = q ? 10 : 12;
        CbVec c[4], mid = {0, 0, 0};
        int head = 1, hand = 1, foot = 1, tail = 1, neck = 0;
        for (int k = 0; k < n; ++k) {
            const int v = i[k] >> 3, b = o->v[v].bone;
            c[k] = cb_where(o, v);
            mid.x += c[k].x / (float)n; mid.y += c[k].y / (float)n; mid.z += c[k].z / (float)n;
            neck |= b == 4;
            head &= b == 4 || (!s->tom && base_who == CAST_OWN && (b == 19 || b == 20));
            hand &= (b >= s->hand0 && b < s->hand0 + 4) || (b >= s->hand1 && b < s->hand1 + 4);
            foot &= b == s->foot || b == s->foot + 1 || b == s->foot + 4 || b == s->foot + 5;
            tail &= b >= s->tail || (b == 0 && c[k].z > s->back);
        }
        if (base_who == CAST_TOODLES && mid.y > -14) foot = 1;
        if (!q && !like[2] && !head) memcpy(like, w, 14);
        const uint16_t clut = cb_u16(w + clut_at);
        const uint16_t rgb = cb_art_texel(art, clut, w[at[q][0]], w[at[q][0] + 1]);
        int flat = (cb_u16(w + page_at) & 0x1F) == 8;
        for (int k = 1; k < n; ++k) flat &= cb_art_texel(art, clut, w[at[q][k]], w[at[q][k] + 1]) == rgb;
        if (who == OUT_DEVIL && pass) {                  /* everything */
            if (clut == 0x20BC) { cb_swatch(w, q, slot, OC_BLACK); continue; }
            for (int k = 0; !flat && k < CB_N(k_devil_clut); ++k) if (clut == k_devil_clut[k]) cb_w16(w + clut_at, OUT_CLUT(slot, 1 + k));
            if (flat && (head || hand || foot || tail)) {
                const uint16_t red = cb_devil(rgb);
                if (red != rgb) cb_swatch(w, q, slot, (rgb & 31) > 22 ? OC_LIGHT : OC_MAIN);
            }
            if (head || hand || foot || tail) continue;
        }
        if (clut == 0x20BC && base_who == CAST_SPIKE) continue;      /* his collar */
        if (base_who == CAST_TOODLES && (clut == 0x1F3E || clut == 0x1F3F || clut == 0x1F7C)) {       /* her bow */
            if (!pass) continue;
            if (who == OUT_BEACH && neck) {              /* no bow: what holds it is her neck */
                for (int k = 0; k < n; ++k) if (o->v[i[k] >> 3].bone == 3 && (fabsf(c[k].x) > 24 || c[k].z > 24)) {
                    o->v[i[k] >> 3].x = (int16_t)lrintf((c[k].x < 0 ? -11 : 11) - s_joint[3][0]);
                    o->v[i[k] >> 3].y = (int16_t)lrintf(-133 - s_joint[3][1]);
                    o->v[i[k] >> 3].z = (int16_t)lrintf(13 - s_joint[3][2]);
                }
                cb_swatch(w, q, slot, OC_WHITE);
            }
            else if (who == OUT_BEACH) { uint16_t* x = q ? o->quad[f].i : o->tri[f].i; for (int k = 1; k < n; ++k) x[k] = x[0]; }
            else cb_swatch(w, q, slot, clut != 0x1F7C ? OC_MORE : who == OUT_GALA ? OC_LIGHT : OC_MORE);
            continue;
        }
        if (head) {
            if (pass && who == OUT_THIEF) {
                if (q || !cb_forehead(w[7], w[11], w[1])) cb_w16(w + clut_at, cb_mask_clut(who, slot, clut));
                /* the fur beside the eyes */
                if (flat && clut == 0x1E7C && mid.z < -5 && mid.y > -81 && mid.y < -68 && fabsf(mid.x) > 5) {
                    cb_swatch(w, q, slot, OC_LIGHT);
                }
            }
            /* the brow under the policeman's cap: the game sorts whole triangles, it would come through */
            if (pass && who == OUT_POLICE && flat && !bare) {
                int under = 1;
                for (int k = 0; k < n; ++k) under &= c[k].y < -190 && fabsf(c[k].x) < 21;
                if (under) {
                    cb_swatch(w, q, slot, mid.y < -207 ? OC_MAIN : OC_BLACK);
                }
            }
            continue;
        }
        if (pass && !bare && ((hand && cb_glove(who)) || (foot && cb_shoe(who)))) { cb_swatch(w, q, slot, hand ? cb_glove(who) : cb_shoe(who)); continue; }
        if (!flat || hand || foot || tail || bare || (neck && who >= OUT_MUSKET_J && who != OUT_WINTER && who != OUT_DEVIL)) continue;
        const int arm = fabsf(mid.x) > s->shoulder && mid.y < s->armtop + s->armlen + 4, side = arm ? 2 : cb_facing(c, 2) < 0 ? 0 : 1;
        float u[4], v[4], left = 0, right = 0;
        for (int k = 0; k < n; ++k) { left = c[k].x < left ? c[k].x : left; right = c[k].x > right ? c[k].x : right; }
        for (int k = 0; k < n; ++k) cb_pic_uv(s, side, !arm && left < -2 && right > 2, &c[k], &u[k], &v[k]);
        if (!pass) {
            const uint8_t col[3] = {(uint8_t)((rgb & 31) << 3), (uint8_t)((rgb >> 5 & 31) << 3), (uint8_t)((rgb >> 10 & 31) << 3)};
            const int ci = cb_pic_colour(p, col);
            cb_pic_fill(p, u, v, ci);
            if (q) { const float u2[3] = {u[1], u[3], u[2]}, v2[3] = {v[1], v[3], v[2]}; cb_pic_fill(p, u2, v2, ci); }
        } else {
            for (int k = 0; k < n; ++k) cb_w16(w + at[q][k], (128 + (int)u[k]) | (64 * slot + (int)v[k]) << 8);
            cb_w16(w + clut_at, OUT_CLUT(slot, 0));
            cb_w16(w + page_at, (cb_u16(w + page_at) & ~0x1F) | (int)OUT_TPAGE);
        }
    }
    if (paint) {
        for (int k = 0; who == OUT_DEVIL && k < CB_N(k_devil_clut); ++k) for (int i = 0; i < 16; ++i)
            p->image[OUT_H - 3 + (1 + k) / 2][16 * ((1 + k) & 1) + i] = cb_devil(cb_art_clut(art, k_devil_clut[k], i));
        memcpy(p->px[0], p->px[2], 128); memcpy(p->px[1], p->px[2], 128); memcpy(p->px[OUT_ROWS_FRONT], p->px[OUT_ROWS_FRONT + 1], 128);
        for (int y = 0; y < OUT_SWATCH - 1; ++y) for (int x = 0; x < 128; ++x) {
            const int side = y < OUT_ROWS_FRONT ? 0 : y < OUT_ROWS_FRONT + OUT_ROWS_BACK ? 1 : 2;
            const float along = (float)x / 127;
            const int c = side == 2 ? cb_cloth(who, 2, s->arm0 + along * (s->arm1 - s->arm0), 0)
                                    : cb_cloth(who, side, (float)(side ? y - OUT_ROWS_FRONT : y) / (float)((side ? OUT_ROWS_BACK : OUT_ROWS_FRONT) - 1) * s->wide, s->top + along * s->len);
            if (c >= 0) p->px[y][x] = (uint8_t)c;
        }
        for (int y = OUT_SWATCH - 1; y < OUT_H - 3; ++y) for (int x = 0; x < 128; ++x) p->px[y][x] = (uint8_t)(x / 8);
        for (int y = 0; y < OUT_H - 3; ++y) for (int x = 0; x < OUT_W; ++x)
            p->image[y][x] = (uint16_t)(p->px[y][4 * x] | p->px[y][4 * x + 1] << 4 | p->px[y][4 * x + 2] << 8 | p->px[y][4 * x + 3] << 12);
        for (int i = 1; i < p->n; ++i) p->image[OUT_H - 3][i] = cb_rgb15(p->rgb[i]);
        for (int e = 0; who == OUT_THIEF && e < 4; ++e) for (int i = 0; i < 16; ++i) {
            const uint16_t was = cb_art_clut(art, k_eye_clut[e], i);
            const int r = was & 31, g = was >> 5 & 31, b = was >> 10 & 31;
            /* fur and what is between fur and lines: more red than blue */
            const float f = r > b + 3 ? (float)r / 25.0f : 0;
            uint8_t m[3];
            for (int k = 0; k < 3; ++k) m[k] = (uint8_t)(f > 1 ? p->rgb[OC_LIGHT][k] : (float)p->rgb[OC_LIGHT][k] * f);
            p->image[OUT_H - 3 + (1 + e) / 2][16 * ((1 + e) & 1) + i] = f > 0 ? cb_rgb15(m) : (uint16_t)(was | (g < 0));
        }
    }
    int top = 0;
    for (int i = 0; i < o->nv; ++i) if (o->v[i].bone == 4 && abs(o->v[i].x) < 6 && o->v[i].y < top) top = o->v[i].y;
    s_hat_down = base_who == CAST_OWN ? (float)(top + (s->tom ? k_tom_joint[4][1] + 213 : k_jerry_joint[4][1] + 89)) : 0;
    return cb_hat(o, s, slot, who, like);
}

#define SPRING_WIDE 0.9f
#define SPRING_TALL 0.62f
/* Tom squeezed to a concertina and springing up: seven bones, six folds of the
 * body and the head. The folds get the colours the character has at their height
 * (fold 0: the feet), and in the place of Tom's head comes that of `full`, the
 * character's whole mesh as it stands, hat and all. */
static int cb_spring(CbMesh* o, const CbMesh* full, int who, int slot) {
    const int base = cb_base(who), worn = cb_outfit(who), as = worn ? who : base == CAST_SPIKE ? OUT_SHERIFF : OUT_BEACH;
    static const uint16_t fur[4][2][2] = {{{0}}, {{0}}, {{0x203F, 2 | 93 << 8}, {0x207C, 9 | 92 << 8}}, {{0x1F3D, 0}, {0x1F3D, 0}}};     /* {palette, texel}: all round, the belly */
    const CbShape* s = cb_shape(as);
    cb_pose(as);
    uint16_t white = 0;                                  /* a flat texel of hers */
    for (int f = 0; f < full->ntri && !white; ++f) {
        const uint8_t* w = full->tri[f].w;
        if (cb_u16(w + 8) == 0x1F3D && cb_u16(w) == cb_u16(w + 6) && cb_u16(w) == cb_u16(w + 10)) white = (uint16_t)cb_u16(w);
    }
    for (int q = 0; q < 2; ++q) {
        int n = 0;
        for (int f = 0; f < (q ? o->nquad : o->ntri); ++f) {
            const uint16_t* x = q ? o->quad[f].i : o->tri[f].i;
            uint8_t* w = q ? o->quad[f].w : o->tri[f].w;
            int low = 9, high = 0;
            float z = 0;
            for (int k = 0; k < 3 + q; ++k) { const int b = o->v[x[k] >> 3].bone; low = b < low ? b : low; high = b > high ? b : high; z += o->v[x[k] >> 3].z; }
            if (low == 6) continue;
            const int fold = low, belly = cb_u16(w + (q ? 6 : 8)) == 0x233C;
            const float y = s->top + s->len * (1 - ((float)fold + 0.6f) / 6);
            int c = worn ? fold ? cb_cloth(who, z < 0 ? 0 : 1, s->wide * 0.4f, y) : cb_shoe(who) ? cb_shoe(who) : -1 : -1;
            if (who == OUT_DEVIL) c = OC_MAIN;
            if (c >= 0) cb_swatch(w, q, slot, c);
            else if (base) {
                static const int at[2][4] = {{0, 6, 10, 10}, {4, 8, 12, 14}};
                const uint16_t* to = fur[base][belly];
                for (int k = 0; k < 4; ++k) cb_w16(w + at[q][k], base == CAST_TOODLES ? white : to[1]);
                cb_w16(w + (q ? 6 : 8), to[0]);
                cb_w16(w + (q ? 10 : 12), (cb_u16(w + (q ? 10 : 12)) & ~0x1F) | 8);
            } else if (high == 6 || (fold == 5 && !belly)) {    /* Tom's chin was there */
                for (int k = 0; k < o->ntri; ++k) if (cb_u16(o->tri[k].w + 8) == 0x233C) { cb_w16(w, cb_u16(o->tri[k].w)); cb_w16(w + 6, cb_u16(o->tri[k].w)); cb_w16(w + 10, cb_u16(o->tri[k].w)); cb_w16(w + 8, 0x233C); cb_w16(w + 12, cb_u16(o->tri[k].w + 12)); break; }
            }
            if (q) o->quad[n++] = o->quad[f]; else o->tri[n++] = o->tri[f];
        }
        if (q) o->nquad = n; else o->ntri = n;
    }
    static int16_t to[CB_VERTS];
    memset(to, -1, sizeof to);
    float neck = -1e9f;
    for (int i = 0; i < full->nv; ++i) if (full->v[i].bone == 4 && cb_where(full, i).y > neck) neck = cb_where(full, i).y;
    for (int q = 0; q < 2; ++q) for (int f = 0; f < (q ? full->nquad : full->ntri); ++f) {
        const uint16_t* x = q ? full->quad[f].i : full->tri[f].i;
        int head = 1;
        for (int k = 0; k < 3 + q; ++k) head &= full->v[x[k] >> 3].bone == 4;
        if (!head) continue;
        if (q ? o->nquad >= CB_POLYS / 4 : o->ntri >= CB_POLYS) return 0;
        uint16_t* i = q ? o->quad[o->nquad].i : o->tri[o->ntri].i;
        for (int k = 0; k < 3 + q; ++k) {
            const int v = x[k] >> 3;
            if (to[v] < 0) {
                if (o->nv >= CB_VERTS) return 0;
                const CbVec p = cb_where(full, v);
                to[v] = (int16_t)o->nv;
                o->v[o->nv] = full->v[v];
                o->v[o->nv].x = (int16_t)lrintf(p.x * SPRING_WIDE); o->v[o->nv].y = (int16_t)lrintf((p.y - neck) * SPRING_TALL + 4); o->v[o->nv].z = (int16_t)lrintf(p.z * SPRING_WIDE);
                o->v[o->nv++].bone = 6;
            }
            i[k] = (uint16_t)(to[v] << 3);
        }
        if (q) memcpy(o->quad[o->nquad++].w, full->quad[f].w, 16); else memcpy(o->tri[o->ntri++].w, full->tri[f].w, sizeof o->tri[0].w);
    }
    return 1;
}

/* the head alone (ears and hat with it) as a model of one bone, 4, for the
 * pictures of the menu and beside the health bar; vct: its corners' colours */
static void cb_dress_head(CbModel* m, uint8_t* vct, const CbMesh* o, int tom) {
    static uint8_t vert[8 * CB_VERTS], tri[20 * CB_POLYS], quad[24 * (CB_POLYS / 4)];
    memset(m, 0, sizeof *m);
    m->vert = vert; m->tri = tri; m->quad = quad;
    m->nv = o->nv; m->ntri = o->ntri; m->nquad = o->nquad;
    const float* j = s_joint[4];
    for (int i = 0; i < o->nv; ++i) {
        const int b = o->v[i].bone;
        const CbVec p = cb_where(o, i);
        m->owner[i] = b == 4 || (!tom && (b == 19 || b == 20)) ? 4 : -1;
        cb_w16(vert + 8 * i, (int)(p.x - j[0])); cb_w16(vert + 8 * i + 2, (int)(p.y - j[1])); cb_w16(vert + 8 * i + 4, (int)(p.z - j[2]));
        memcpy(vct + 8 + 4 * i, o->v[i].rgb, 4);
    }
    for (int i = 0; i < o->ntri; ++i) { memcpy(tri + 20 * i, o->tri[i].i, 6); memcpy(tri + 20 * i + 6, o->tri[i].w, 14); }
    for (int i = 0; i < o->nquad; ++i) { memcpy(quad + 24 * i, o->quad[i].i, 8); memcpy(quad + 24 * i + 8, o->quad[i].w, 16); }
}

/* the blinking of the dressed one */
static uint32_t cb_dress_eyes(uint8_t* out, uint32_t cap, const uint8_t* d, uint32_t size, const CbMesh* o, int who, int slot) {
    if (!cb_write_eyes(out, cap, d, size, o, 0)) return 0;
    const int st = cb_u16(d + 4), n = d[7];
    for (int i = 0; i < n * st; ++i) {
        const uint8_t* of = d + 12 + 12 * (i % n);
        if (who == OUT_THIEF && cb_forehead(of[7], of[9], of[11])) continue;
        uint8_t* e = i < n ? out + 12 + 12 * i + 2 : out + 12 + 12 * n + 6 * (i - n);
        cb_w16(e, cb_mask_clut(who, slot, cb_u16(e)));
    }
    return size;
}
#endif
