/* Tom and Jerry in House Trap: Spike's kennel in the garden is a trap (own idea,
 * not in the original).
 *
 * It works as the telly, the radio and the fridge do, with the game's own code: X
 * with empty hands in front of it sets it (+236 = 6 -> 7, it blinks 45 steps, -> 8),
 * and whoever walks past then springs it (9). Spike's head shoots out of the door
 * on a long neck and bites; then the kennel can be set again.
 *
 * The head is an object of the game's, made with its room as the fridge's door is,
 * and in the list of what is drawn only while it is out. Its model is built from
 * SPIKE.M3D (the head's polygons, whose pictures every level has), with the mouth
 * shut and open and the neck in six lengths. All is in the game's memory, and done
 * in its own steps: the same on every PC online. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_cast_build.h"
#include "tomjerry_state.h"

#define PLUGIN      "tomjerry.bigmemory"
#define FN_PRESS    0x8004E71Cu      /* (actor): X was pressed; sets the trap of the tile it is on */
#define FN_SET      0x8004E7BCu      /* (actor, trap) */
#define FN_SCORE    0x80059D34u      /* (actor, trap, 1 set / 0 sprung) */
#define FN_NEW      0x800143C8u      /* (bytes) */
#define FN_OBJECT   0x8003FBB0u      /* (object, room): empty */
#define FN_BODY     0x8003FC54u      /* (object): its size from its model */
#define FN_IN_ALL   0x80045B08u      /* (object, room): into the room's lists */
#define FN_IN_DRAW  0x80045A68u
#define FN_IN_STEP  0x80045A88u
#define FN_IN_MOVE  0x80045AA8u
#define FN_OUT_DRAW 0x80045C48u
#define FN_REACT    0x800465C0u      /* (actor, animation) */
#define FN_DAMAGE   0x8004AA18u
#define FN_SOUND    0x8003DE58u
#define FN_PICK     0x80054864u      /* (actor, power-up): it has touched it */
#define DOG_BELL    53u
#define TOUCH       45               /* half a body, half a star and a step: the trap is sprung, and its stars seen, as one touches their outline, not with one's middle inside */
#define TIPTOE      1u               /* the animation, +247 */
#define GRIDS       0x8006B0FCu      /* the rooms' floors, and how many */
#define ID_KINDS    ((rw(0x80064C4Cu) << 16) + (uint32_t)(int16_t)rw(0x80064C54u))      /* 8 bytes each: the kind of a trap; tomjerry_memory.c moves the table, so as the game has it */
#define STARS       0x800768C0u      /* two of 28 bytes: the rectangles of stars being drawn */
#define NOTHING     0x8004E9D8u      /* jr ra */
#define KENNEL      133u
#define PASSES      148u             /* a class nothing touches (contact_filter) */
#define SNEAK       0x0800u          /* R1 held: on tiptoe no trap goes off */

#define ROOM        0x807B8000u      /* (CUSTOM_END in tomjerry_memory.c) the trap's table entry, where everybody was, the models */
#define WAS         (ROOM + 32u)
#define STARRED     (ROOM + 48u)     /* a byte each: it is in the place of a trap (its stars were shown, or not) */
#define BELL        (ROOM + 52u)     /* who rang for the dog, from 1 */
#define KEPT        (ROOM + 56u)     /* 4 of 4 bytes: a room + 1, what its kennel was like, who had set it */
#define MODELS      (ROOM + 256u)
#define MODEL_BYTES 2560u
#define NECKS       6
#define NECK_STEP   50
#define MODEL(open, neck) (MODELS + MODEL_BYTES * (uint32_t)((neck) + NECKS * (open)))
_Static_assert(256u + MODEL_BYTES * 2u * NECKS <= 0x8000u, "the room for the models");

#define HEAD_BONE   3
#define BIG         1.2f
#define T_HIT       2                /* steps: out (who sprang it is hurt at the first, where it is, as by the other traps), */
#define T_BACK      20               /* chewing till here, */
#define T_END       27               /* and in again */
#define REACH       330.0f
#define BITE        34u              /* what a mousetrap does to who steps in it */
#define OUT         37u              /* the sound of the fridge springing open */
#define HURTS       150u             /* as the fridge */
#define CRY         76u              /* Jerry's side's, then Tom's (0x8004E138) */

const char* tj_data_folder(void);
int tj_gone(int i);

static uint32_t rw(uint32_t a) { return psx_mod_read_word(a); }
static uint32_t rb(uint32_t a) { return psx_mod_read_byte(a); }
static int rs(uint32_t a) { return (int16_t)psx_mod_read_half(a); }
static void wh(uint32_t a, int v) { psx_mod_write_half(a, (uint16_t)(int16_t)v); }

/* ---- the models --------------------------------------------------------------- */
static uint8_t s_model[2 * NECKS][MODEL_BYTES];
static uint32_t s_size;              /* 0: not made yet, 1: cannot be */

/* the open mouth: the chin's two polygons go, and these come (in the head's own
 * coordinates; -1 the left corner of the upper lip, -2 its middle, -3 the right) */
#define CHIN 134
static const int8_t k_mouth[][3] = {
    {-15, 27, -25}, {1, 30, -37}, {17, 27, -25}, {1, 40, -24}, {1, 15, -12},            /* 0-2 lower lip, 3 chin, 4 throat */
    {-10, 28, -31}, {12, 28, -31}, {1, 15, -20},                                        /* 5 the tongue */
    {-12, 6, -35}, {-5, 6, -39}, {-9, 15, -38}, {7, 6, -39}, {14, 6, -35}, {11, 15, -38},          /* 8, 11 fangs above, */
    {-13, 27, -29}, {-7, 28, -33}, {-11, 19, -32}, {9, 28, -33}, {15, 27, -29}, {13, 19, -32},     /* 14, 17 below */
};
enum { LIP, DARK, TONGUE, TOOTH };
static const uint16_t k_paint[4][2] = {{0x5B13, 0x207D}, {0xCA1B, 0x1E3F}, {0x649D, 0x213D}, {0xA906, 0x1E7F}};     /* a texel of that one colour, its clut */
static const int8_t k_mouth_face[][4] = {
    {0, 1, 3, LIP}, {1, 2, 3, LIP},
    {-1, -2, 4, DARK}, {-2, -3, 4, DARK}, {-3, 2, 4, DARK}, {2, 1, 4, DARK}, {1, 0, 4, DARK}, {0, -1, 4, DARK},
    {5, 6, 7, TONGUE}, {8, 9, 10, TOOTH}, {11, 12, 13, TOOTH}, {14, 15, 16, TOOTH}, {17, 18, 19, TOOTH},
};
static const uint8_t k_lip[3] = {127, 116, 115};
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
static void corner(uint8_t* to, float x, float y, float z, int open) {
    if (open) {                      /* thrown back a little */
        const float dz = z + 4.0f;
        z = -4.0f + dz * .976f - y * .218f; y = y * .976f + dz * .218f;
    }
    cb_w16(to, (int)lrintf(x * BIG)); cb_w16(to + 2, (int)lrintf(y * BIG)); cb_w16(to + 4, (int)lrintf(z * BIG));
}

static uint32_t make(uint8_t* o, const CbModel* m, int open, int neck) {
    int16_t to[CB_VERTS];
    int nv = 0, nf = 0;
    memset(o, 0, MODEL_BYTES);
    uint8_t* v = o + 40;
    for (int i = 0; i < m->nv; ++i) {
        to[i] = -1;
        if (m->owner[i] != HEAD_BONE) continue;
        to[i] = (int16_t)nv;
        corner(v + 8 * nv, (float)cb_s16(m->vert + 8 * i), (float)cb_s16(m->vert + 8 * i + 2), (float)cb_s16(m->vert + 8 * i + 4), open);
        ++nv;
    }
    const int ring = nv;
    for (int e = 0; e < 2; ++e) for (int k = 0; k < 6; ++k, ++nv) {
        const float a = (float)k * 1.0471976f + .5235988f;
        cb_w16(v + 8 * nv, (int)lrintf(26 * cosf(a))); cb_w16(v + 8 * nv + 2, (int)lrintf(-24 + 26 * sinf(a))); cb_w16(v + 8 * nv + 4, e ? 20 + NECK_STEP * neck : 4);
    }
    const int mouth = nv;
    for (int k = 0; open && k < COUNT(k_mouth); ++k, ++nv) corner(v + 8 * nv, k_mouth[k][0], k_mouth[k][1], k_mouth[k][2], 1);
    while (nv % 3) ++nv;             /* the game's own drawer takes them by threes */
    uint8_t* fr = v + 8 * nv;
    memcpy(o, ".S3D", 4); cb_w32(o + 4, 32); memcpy(o + 32, "VERT", 4); cb_w16(o + 36, nv);
    memcpy(fr, "FRMS", 4); cb_w16(fr + 4, 1);
    uint8_t *ft = fr + 12, *f = ft + 8;
    memcpy(ft, "FT3 ", 4);
    const uint8_t* const end = o + MODEL_BYTES - 64;
    for (int i = 0; i < m->ntri; ++i) {
        const uint8_t* e = m->tri + 20 * i;
        int c[3], ok = 1;
        for (int k = 0; k < 3; ++k) { c[k] = cb_u16(e + 2 * k) >> 3; ok = ok && c[k] < m->nv && to[c[k]] >= 0; }
        if (!ok || (open && (c[0] == CHIN || c[1] == CHIN || c[2] == CHIN))) continue;
        if (f + 16 > end) return 0;
        for (int k = 0; k < 3; ++k) cb_w16(f + 2 * k, to[c[k]] << 3);
        memcpy(f + 6, e + 6, 2); memcpy(f + 8, e + 12, 6);
        f[14] = e[18]; f[15] = 0x24;
        f += 16; ++nf;
    }
    for (int k = 0; k < 6; ++k) for (int s = 0; s < 2; ++s) {        /* the neck, in the fur of the head's back */
        const int a = ring + k, b = ring + (k + 1) % 6, q[2][3] = {{a, b, a + 6}, {b, b + 6, a + 6}};
        if (f + 16 > end) return 0;
        for (int j = 0; j < 3; ++j) cb_w16(f + 2 * j, q[s][j] << 3);
        cb_w16(f + 6, 0x5A02); cb_w16(f + 8, 0x5A02); cb_w16(f + 10, 0x203F); cb_w16(f + 12, 0x5C02);
        f[14] = 8; f[15] = 0x24;
        f += 16; ++nf;
    }
    for (int i = 0; open && i < COUNT(k_mouth_face); ++i) {
        int c[3];
        if (f + 16 > end) return 0;
        for (int k = 0; k < 3; ++k) { const int n = k_mouth_face[i][k]; c[k] = n < 0 ? to[k_lip[-1 - n]] : mouth + n; if (c[k] < 0) return 0; }
        const uint8_t *p = v + 8 * c[0], *q = v + 8 * c[1], *w = v + 8 * c[2];
        if ((cb_s16(q) - cb_s16(p)) * (cb_s16(w + 2) - cb_s16(p + 2)) > (cb_s16(q + 2) - cb_s16(p + 2)) * (cb_s16(w) - cb_s16(p))) { const int t = c[1]; c[1] = c[2]; c[2] = t; }
        for (int k = 0; k < 3; ++k) cb_w16(f + 2 * k, c[k] << 3);
        const uint16_t* t = k_paint[k_mouth_face[i][3]];
        cb_w16(f + 6, t[0]); cb_w16(f + 8, t[0]); cb_w16(f + 10, t[1]); cb_w16(f + 12, t[0]);
        f[14] = 8; f[15] = 0x24;
        f += 16; ++nf;
    }
    cb_w16(ft + 4, nf);
    cb_w32(o + 8, (uint32_t)(fr - o)); cb_w32(o + 12, (uint32_t)(ft - o));
    static const char k_none[3][5] = {"FT4 ", "GT3 ", "GT4 "};
    for (int k = 0; k < 3; ++k, f += 8) { cb_w32(o + 16 + 4 * k, (uint32_t)(f - o)); memcpy(f, k_none[k], 4); }
    cb_w32(o + 28, (uint32_t)(f - o));
    memcpy(f, "EXTS", 4); cb_w16(f + 4, 2);
    static const int16_t k_box[6] = {-52, -95, -66, 52, 50, 60};
    for (int k = 0; k < 6; ++k) cb_w16(f + 8 + 2 * k + (k > 2 ? 2 : 0), k_box[k]);
    return (uint32_t)(f + 24 - o);
}
static int models(void) {
    if (s_size) return s_size > 1;
    s_size = 1;
    char path[1200];
    snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/SPIKE.M3D", tj_data_folder());
    FILE* f = tj_data_folder()[0] ? fopen(path, "rb") : NULL;
    if (!f) return 0;
    static uint8_t d[1 << 18];
    const uint32_t n = (uint32_t)fread(d, 1, sizeof d, f);
    fclose(f);
    CbModel m;
    int ok = cb_open(&m, d, n);
    for (int i = 0; ok && i < 2 * NECKS; ++i) ok = make(s_model[i], &m, i / NECKS, i % NECKS) != 0;
    if (ok) s_size = MODEL_BYTES;
    return ok;
}
static void models_put(void) {
    for (int i = 0; i < 2 * NECKS; ++i) for (uint32_t k = 0; k < MODEL_BYTES; k += 4u)
        psx_mod_write_word(MODELS + MODEL_BYTES * (uint32_t)i + k, cb_u32(s_model[i] + k));
    psx_mod_write_word(ROOM, KENNEL); psx_mod_write_word(ROOM + 4u, NOTHING); psx_mod_write_word(ROOM + 8u, NOTHING); psx_mod_write_word(ROOM + 12u, NOTHING);
}

/* ---- the trap ------------------------------------------------------------------- */
static int call(struct CPUState* cpu, uint32_t fn, uint32_t a, uint32_t b, uint32_t c, int n) {
    const uint32_t args[3] = {a, b, c};
    return tj_call(cpu, fn, args, n);
}
static uint32_t kennel_in(uint32_t room) {
    int n = 0;
    for (uint32_t o = rw(room + 816u); o >= 0x80000000u && n < 200; o = rw(o + 212u), ++n) if (rb(o + 237u) == KENNEL) return o;
    return 0;
}
/* (a new one may lie exactly where the old one was, with its old words: its state is 0) */
static int ours(uint32_t k) { const uint32_t h = rw(k + 264u); return rb(k + 236u) >= 6u && rw(k + 220u) == ROOM && h >= 0x80100000u && h < 0x80800000u && rw(h + 264u) == k && rb(h + 237u) == PASSES; }
/* in front of the door? (more: or so near to that place) */
static int before(uint32_t k, uint32_t a, int wide, int more) {
    const double t = rs(k + 26u) * (3.14159265358979 / 2048.0), dx = rs(a) - rs(k), dz = rs(a + 4u) - rs(k + 4u);
    const double front = -dx * sin(t) - dz * cos(t), side = dx * cos(t) - dz * sin(t);
    return front > 80 - more && front < 265 + more && fabs(side) < wide + more;
}
/* ---- the stars on the floor -------------------------------------------------------
 * Who goes on tiptoe into the place of a trap that is set sees stars all round it, in
 * its own view (0x800649C4). The game does it from the floor's tiles, for its two
 * players only: here for the kennel, which has none, and for players 3 and 4. */
static int stars(uint32_t a, int x0, int x1, int z0, int z1) {
    for (uint32_t s = STARS; s < STARS + 56u; s += 28u) {
        const uint32_t who = rw(s);              /* (one left behind in another room is never done) */
        if (rs(s + 4u) && who >= 0x80000000u && rw(s + 24u) == rb(who + 692u)) continue;
        psx_mod_write_word(s, a);
        wh(s + 4u, 1); wh(s + 6u, 0);
        wh(s + 8u, (x0 + x1) / 2); wh(s + 10u, 0); wh(s + 12u, (z0 + z1) / 2);
        psx_mod_write_word(s + 16u, (uint32_t)((x1 - x0) / 2));
        psx_mod_write_word(s + 20u, (uint32_t)((z1 - z0) / 2));
        psx_mod_write_word(s + 24u, rb(a + 692u));
        return 1;
    }
    return 0;
}
static uint32_t tile_at(uint32_t g, int x, int z) {
    const int w = rs(g), d = rs(g + 2u);
    return x < 0 || z < 0 || x >= w || z >= d ? 0u : g + psx_mod_read_half(g + 6u) + 8u * (uint32_t)(z * w + x);
}
static int trap_tile(uint32_t g, int x, int z) { const uint32_t t = tile_at(g, x, z); return t && (psx_mod_read_half(t) & 0x78u); }
/* 1: an actor is in the place of a trap, 2: which is set; and the place */
static int in_trap(uint32_t a, int box[4]) {
    const uint32_t base = rw(GRIDS);
    uint32_t g = 0;
    for (uint32_t i = 0; i < rb(GRIDS + 4u) && !g; ++i) if (rb(base + rw(base + 4u * i) + 5u) == rb(a + 692u)) g = base + rw(base + 4u * i);
    if (!g) return 0;
    const int w = rs(g), d = rs(g + 2u), px = rs(a) + w * 87 / 2, pz = rs(a + 4u) + d * 87 / 2;
    if (px < 0 || pz < 0) return 0;
    int x0 = px / 87, z0 = pz / 87;
    const uint32_t t = tile_at(g, x0, z0), flags = t ? psx_mod_read_half(t) : 0u;
    if (!(flags & 0x78u)) return 0;
    if (!(flags & 0x28u)) return 1;
    const uint32_t which = psx_mod_read_half(t + psx_mod_read_half(t + (flags & 8u ? 2u : 4u)));
    const uint32_t kind = psx_mod_read_half(ID_KINDS + 8u * psx_mod_read_half(g + 8u + 12u * which));
    uint32_t o = rw(rw(a + 216u) + 808u);
    for (int n = 0; o >= 0x80000000u && n < 200 && rb(o + 237u) != kind; ++n) o = rw(o + 208u);
    if (o < 0x80000000u || rb(o + 237u) != kind || (rb(o + 236u) != 7u && rb(o + 236u) != 8u)) return 1;
    while (trap_tile(g, x0 - 1, z0)) --x0;
    while (trap_tile(g, x0, z0 - 1)) --z0;
    int x1 = x0, z1 = z0;
    while (trap_tile(g, x1 + 1, z0)) ++x1;
    while (trap_tile(g, x1, z1 + 1)) ++z1;
    box[0] = (2 * x0 - w) * 87 / 2; box[1] = (2 * (x1 + 1) - w) * 87 / 2;
    box[2] = (2 * z0 - d) * 87 / 2; box[3] = (2 * (z1 + 1) - d) * 87 / 2;
    return 2;
}
static void show_stars(void) {
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t a = tj_actor(i), room = rw(a + 216u);
        const uint32_t k = room >= 0x80000000u ? kennel_in(room) : 0u;
        int box[4], in = 0;
        if (k && ours(k) && before(k, a, 135, TOUCH)) {
            const double t = rs(k + 26u) * (3.14159265358979 / 2048.0);
            box[0] = box[2] = 32767; box[1] = box[3] = -32768;
            for (int c = 0; c < 4; ++c) {            /* the corners of before() */
                const double f = c & 1 ? 265 : 80, s = c & 2 ? 135 : -135;
                const int x = rs(k) + (int)lrint(s * cos(t) - f * sin(t)), z = rs(k + 4u) + (int)lrint(-f * cos(t) - s * sin(t));
                if (x < box[0]) box[0] = x;
                if (x > box[1]) box[1] = x;
                if (z < box[2]) box[2] = z;
                if (z > box[3]) box[3] = z;
            }
            in = 1 + (rb(k + 236u) == 7u || rb(k + 236u) == 8u);
        } else if (i > 1 && room >= 0x80000000u) in = in_trap(a, box);
        const uint32_t seen = STARRED + (uint32_t)i;
        if (!in) psx_mod_write_byte(seen, 0);
        else if (!rb(seen)) {        /* as one comes in, and never again till it has left */
            if (in == 2 && rb(a + 247u) == TIPTOE) (void)stars(a, box[0], box[1], box[2], box[3]);
            psx_mod_write_byte(seen, 1);
        }
    }
}

/* When the last player leaves a room the game throws it away, and notes only what
 * its own traps were like (0x8004FF28): the kennel was found not set again. So here
 * too, for as long as the game remembers its own (tj_kennel_forget). */
static uint32_t kept_of(uint32_t room, int add) {
    const uint32_t id = (rb(room + 831u) + 1u) & 255u;
    uint32_t none = 0;
    for (uint32_t e = KEPT; e < KEPT + 16u; e += 4u) {
        if (rb(e) == id) return e;
        if (!rb(e) && !none) none = e;
    }
    if (add && none) psx_mod_write_byte(none, (uint8_t)id);
    return add ? none : 0u;
}
static void keep(uint32_t k) {
    const uint32_t e = kept_of(rw(k + 216u), 1), state = rb(k + 236u);
    if (!e) return;
    psx_mod_write_byte(e + 1u, state == 7u || state == 8u ? 8u : 6u);
    psx_mod_write_byte(e + 2u, (uint8_t)rb(k + 246u));
}
void tj_kennel_forget(void) {
    if (tj_big_memory()) for (uint32_t e = KEPT; e < KEPT + 16u; e += 4u) psx_mod_write_word(e, 0);
}
/* the kennel of a room just entered: a trap, with a head inside */
static int prepare(struct CPUState* cpu, uint32_t k) {
    const uint32_t room = rw(k + 216u);
    models_put();
    if (!call(cpu, FN_NEW, 300u, 0, 0, 1)) return 0;
    const uint32_t h = g_tj_ret;
    if (h < 0x80100000u) return 1;
    if (!call(cpu, FN_OBJECT, h, room, 0, 2)) return 0;
    psx_mod_write_byte(h + 237u, PASSES);
    psx_mod_write_byte(h + 236u, 0);
    psx_mod_write_word(h + 232u, 4u);
    psx_mod_write_word(h + 176u, MODEL(0, 0));
    psx_mod_write_word(h + 264u, k);
    psx_mod_write_half(h + 272u, 0);
    wh(h, rs(k)); wh(h + 2u, -50); wh(h + 4u, rs(k + 4u));
    if (!call(cpu, FN_BODY, h, 0, 0, 1) || !call(cpu, FN_IN_ALL, h, room, 0, 2) ||
        !call(cpu, FN_IN_STEP, k, room, 0, 2) || !call(cpu, FN_IN_MOVE, k, room, 0, 2)) return 0;
    psx_mod_write_word(k + 192u, 0); psx_mod_write_word(k + 200u, 0);
    psx_mod_write_word(k + 264u, h);
    psx_mod_write_word(k + 220u, ROOM);
    psx_mod_write_byte(k + 236u, 6u);
    const uint32_t e = kept_of(room, 0);
    if (e && rb(e + 1u) == 8u) { psx_mod_write_byte(k + 236u, 8u); psx_mod_write_byte(k + 246u, (uint8_t)rb(e + 2u)); }
    return 1;
}
/* ---- the traps one puts down (mousetraps, mines, banana skins, ..) ----------------
 * The game refuses them on the floor of a doorway, and has them blink for 45 steps, not
 * touching anybody. Here a doorway takes them too, and they work at once: only who put
 * one down sees it blink, and is not caught nor takes it up again, however it moves,
 * until it is off it; from then on it is a trap for that one too. So for anybody who was
 * standing right there. And it lies where that one stands, not in the middle of the tile. (The CPU does not
 * look for places in doorways, 0x8005CFE4: it stays so.) */
#define PUT_BLINKS   0x800480D8u     /* (trap): the step of one just put down; then it can be touched */
#define PUT_STEPS    45
#define FN_PUT       0x800483A0u     /* (actor, trap): 1, it is on the floor */
#define FN_EMPTY     0x80043160u     /* (actor): its hand, and that place among its things */
#define PUT_CLASS    8u              /* of +232: what X puts down */
#define DOOR_CELL    1u
#define ITEM_CELL    4u              /* where things turn up: refused as well, one stood there and it stayed in the hand */
#define TRAP_KINDS   0x80068120u     /* 16 bytes each: the kind of a trap of the rooms, .. */
static struct { uint32_t trap, cell; int8_t who, left; uint8_t door, on; } s_put[8];      /* door: the flags taken off the tile meanwhile; on: a bit for each player still on it since it was put down */

/* The game marks the tile of a trap, and never takes the mark off when the trap is taken
 * up: nothing could be put there again, not even where the level had one of its own from the
 * start. No level has marks in its file, they all come from traps: here only a trap put
 * down that is really under one's feet counts (state 0: the level's, there to be taken). */
#define TAKEN     0x4000u
#define TRAPS_OF  776u                             /* room -> its traps; +180: the next */
static int still_on(uint32_t a, uint32_t o);
static int trap_under(uint32_t room, uint32_t cell, uint32_t a) {
    int n = 0;
    for (uint32_t o = rw(room + TRAPS_OF); o >= 0x80000000u && n < 64; o = rw(o + 180u), ++n)
        if (rw(o + 264u) == cell && o != rw(a + 368u) && rb(o + 236u) && still_on(a, o)) return 1;
    return 0;
}
/* A doorway again, as it was. Without the mark: the game knows a doorway at a room's edge
 * by flags of exactly 1 (0x800423C4, 0x800426FC: may one walk out there; 0x80043C6C: the
 * floor goes on over the brown front edge), and with it the edge was drawn across. */
static void door_back(int i) {
    if (!s_put[i].door) return;
    const uint32_t f = psx_mod_read_half(s_put[i].cell) | s_put[i].door;
    psx_mod_write_half(s_put[i].cell, (uint16_t)(s_put[i].door & DOOR_CELL ? f & ~TAKEN : f));
    s_put[i].door = 0;
}
static void put_down(uint32_t a, int who) {        /* X: just before the game does it */
    const uint32_t o = rw(a + 368u), room = rw(a + 216u);
    if (o < 0x80000000u || (rw(o + 232u) & 0x1FFu) != PUT_CLASS || room < 0x80000000u) return;
    const uint32_t g = rw(room);
    if (g < 0x80000000u) return;
    const int w = rs(g), d = rs(g + 2u), x = rs(a) + (w * 87 >> 1), z = rs(a + 4u) + (d * 87 >> 1);
    if (x < 0 || z < 0 || x / 87 >= w || z / 87 >= d) return;
    int i = 0;
    for (int k = 0; k < 8; ++k) if (s_put[k].trap == o) s_put[k].trap = 0;     /* taken again before it had stopped blinking */
    while (i < 8 && s_put[i].trap) ++i;
    if (i == 8) return;
    s_put[i].trap = o;
    s_put[i].cell = g + psx_mod_read_half(g + 6u) + 8u * (uint32_t)(z / 87 * w + x / 87);
    s_put[i].who = (int8_t)who;
    s_put[i].left = -1;
    s_put[i].on = 0;
    uint32_t f = psx_mod_read_half(s_put[i].cell);
    if (f & TAKEN && !trap_under(room, s_put[i].cell, a)) psx_mod_write_half(s_put[i].cell, (uint16_t)(f &= ~TAKEN));
    s_put[i].door = f & TAKEN || (f & DOOR_CELL && f & 0x7Au) ? 0 : (uint8_t)(f & (DOOR_CELL | ITEM_CELL));     /* else the game refuses it */
    if (s_put[i].door) psx_mod_write_half(s_put[i].cell, (uint16_t)(f & ~(uint32_t)s_put[i].door));
}
/* are the two still in touch: the corners the game's own test takes (0x80045468), and a
 * little more, for they turn with the body */
#define CORNERS   144u                             /* 4 of 8 bytes: x, y, z from its place */
static int still_on(uint32_t a, uint32_t o) {
    int lo[2][2], hi[2][2];
    for (int k = 0; k < 2; ++k) for (uint32_t axis = 0; axis < 2u; ++axis) {
        const uint32_t from = k ? o : a;
        lo[k][axis] = 32767; hi[k][axis] = -32768;
        for (uint32_t c = 0; c < 4u; ++c) {
            const int v = rs(from + 4u * axis) + rs(from + CORNERS + 8u * c + 4u * axis);
            if (v < lo[k][axis]) lo[k][axis] = v;
            if (v > hi[k][axis]) hi[k][axis] = v;
        }
    }
    for (int axis = 0; axis < 2; ++axis) if (lo[0][axis] > hi[1][axis] + 10 || lo[1][axis] > hi[0][axis] + 10) return 0;
    return 1;
}
/* Whatever left the mark on a doorway at a room's edge (another trap taken up or gone off
 * there, a room entered again), it is no use there and draws the brown edge across it. */
static void ways_clear(uint32_t room) {
    const uint32_t g = rw(room);
    if (g < 0x80000000u) return;
    const int w = rs(g), d = rs(g + 2u);
    if (w < 1 || d < 1 || w > 128 || d > 128) return;
    const uint32_t cells = g + psx_mod_read_half(g + 6u);
    for (int z = 0; z < d; ++z)
        for (int x = 0; x < w; x += z && z < d - 1 && w > 1 ? w - 1 : 1) {
            const uint32_t at = cells + 8u * (uint32_t)(z * w + x), f = psx_mod_read_half(at);
            if ((f & 0x407Fu) == (TAKEN | DOOR_CELL)) psx_mod_write_half(at, (uint16_t)(f & ~TAKEN));
        }
}
static void put_step(void) {
    /* a room entered again: the game marks the tiles of its traps (0x800510B8), doorways too */
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t room = rw(tj_actor(i) + 216u);
        int n = 0;
        if (room >= 0x80000000u) ways_clear(room);
        if (room >= 0x80000000u) for (uint32_t o = rw(room + TRAPS_OF); o >= 0x80000000u && n < 64; o = rw(o + 180u), ++n) {
            const uint32_t cell = rw(o + 264u);
            if ((rw(o + 232u) & 0x1FFu) != PUT_CLASS || cell < 0x80000000u || cell & 1u) continue;
            const uint32_t f = psx_mod_read_half(cell);
            if ((f & 0x407Fu) == (TAKEN | DOOR_CELL)) psx_mod_write_half(cell, (uint16_t)(f & ~TAKEN));
        }
    }
    for (int i = 0; i < 8; ++i) {
        const uint32_t o = s_put[i].trap;
        if (!o) continue;
        const uint32_t a = tj_actor(s_put[i].who);
        door_back(i);
        const int there = rw(o + 264u) == s_put[i].cell && rb(o + 246u) == rb(a + 715u) && rw(a + 368u) != o;
        if (s_put[i].left < 0) {
            if (!there || rw(o + 200u) != PUT_BLINKS) { s_put[i].trap = 0; continue; }
            psx_mod_write_byte(o + 284u, 0);        /* its next step is the last of the blinking */
            s_put[i].left = PUT_STEPS;
            s_put[i].on = 15u;
        } else if (s_put[i].left > 1) --s_put[i].left;     /* 1: no more blinking, but somebody still on it */
        if (!there) { s_put[i].trap = 0; continue; }
        for (int j = 0; j < 4; ++j)
            if (s_put[i].on >> j & 1 && (j >= tj_players() || tj_gone(j) || rw(tj_actor(j) + 216u) != rw(o + 216u) || !still_on(tj_actor(j), o))) s_put[i].on &= (uint8_t)~(1u << j);
        if (!(s_put[i].on >> s_put[i].who & 1)) s_put[i].left = 1;
        if (!s_put[i].on) s_put[i].trap = 0;
    }
}
/* The puffs of smoke behind who runs fast: 8 of 36 bytes, {age, room, ..}, gone at 20. The
 * game makes them older only while it draws the view of a character of Tom's kind (0x80063D48),
 * so with two of Jerry's, or with that view not drawn, one stayed on the floor for good, and
 * with two of Tom's they went twice as fast. Here one for every step, whatever is drawn. */
#define PUFFS     0x80076D98u
#define PUFF_AGES 20
static uint8_t s_puff[8];
static void puffs_step(void) {
    for (uint32_t i = 0; i < 8u; ++i) {
        const int age = rs(PUFFS + 36u * i);
        if (age <= 0) { s_puff[i] = 0; continue; }
        s_puff[i] = (uint8_t)(s_puff[i] + 1u);
        wh(PUFFS + 36u * i, s_puff[i] < PUFF_AGES ? s_puff[i] : 0);
    }
}
/* X with a trap in the hand: as the game does it (0x80045FC0), then to its place.
 * 0: the game did not come back */
static int put_here(struct CPUState* cpu, uint32_t a) {
    const uint32_t o = rw(a + 368u);
    if (o < 0x80000000u || (rw(o + 232u) & 0x1FFu) != PUT_CLASS || rb(a + 237u) == 195u) return 1;
    if (!call(cpu, FN_PUT, a, o, 0, 2)) return 0;
    for (int i = 0; i < 8; ++i) if (s_put[i].trap == o) door_back(i);
    if (g_tj_ret != 1u) return 1;
    if (!call(cpu, FN_EMPTY, a, 0, 0, 1)) return 0;
    psx_mod_write_byte(o + 236u, 5u);
    psx_mod_write_half(o, (uint16_t)rs(a));
    psx_mod_write_half(o + 4u, (uint16_t)rs(a + 4u));
    psx_mod_write_byte(o + 298u, (uint8_t)(200 * (rs(a + 4u) + 696) / 1392));   /* how far back it is drawn */
    return 1;
}
/* 1: it does nothing to who put it down, nor to who was already standing there: going up to
 * somebody and putting it down under it could not be escaped. Off it once, and it works */
int tj_trap_spares(uint32_t a, uint32_t b) {
    for (int i = 0; i < 8; ++i) {
        if (!s_put[i].trap || (s_put[i].trap != a && s_put[i].trap != b)) continue;
        const int who = tj_actor_slot(s_put[i].trap == a ? b : a);
        return who >= 0 && (s_put[i].left < 0 || (s_put[i].on >> who & 1));
    }
    return 0;
}
int tj_trap_unseen(uint32_t object, int viewer) {
    for (int i = 0; i < 8; ++i)
        if (s_put[i].trap == object && object) return s_put[i].who == viewer && s_put[i].left > 0 && !(s_put[i].left & 1);
    return 0;
}
static int trap_kind(uint32_t kind) {
    if (kind == KENNEL) return 1;
    for (uint32_t at = TRAP_KINDS; at < TRAP_KINDS + 13u * 16u; at += 16u) if (psx_mod_read_half(at) == kind) return 1;
    return 0;
}
int tj_trap_slot(uint32_t slot) { return trap_kind(psx_mod_read_half(ID_KINDS + 8u * slot)); }
int tj_trap_part(uint32_t object) {
    if (trap_kind(rb(object + 237u))) return 1;
    const uint32_t of = rw(object + 264u);          /* the kennel's head, the cooker's door */
    if (of < 0x80010000u || of >= 0x80800000u || of & 3u || rw(of + 264u) != object) return 0;
    return trap_kind(rb(of + 237u));
}

/* a step of the bite */
static int bite(struct CPUState* cpu, uint32_t k) {
    const uint32_t h = rw(k + 264u), room = rw(k + 216u), v = tj_actor((int)rb(h + 273u) & 3);
    const int t = (int)rb(h + 272u) + 1, here = rw(v + 216u) == room;
    psx_mod_write_byte(h + 272u, (uint8_t)t);
    if (t >= T_END) {
        psx_mod_write_byte(h + 272u, 0);
        psx_mod_write_byte(k + 236u, 6u);
        return call(cpu, FN_OUT_DRAW, h, room, 0, 2);
    }
    const float turn = (float)rs(k + 26u) * (3.14159265f / 2048.0f);
    if (t <= T_HIT && here) { wh(h + 268u, rs(v)); wh(h + 270u, rs(v + 4u)); }
    float dx = (float)(rs(h + 268u) - rs(k)), dz = (float)(rs(h + 270u) - rs(k + 4u)), far_ = hypotf(dx, dz);
    if (far_ < 1.0f) { dx = -sinf(turn); dz = -cosf(turn); far_ = 1.0f; }
    dx /= far_; dz /= far_;
    float reach = far_ - 40.0f;
    if (reach > REACH) reach = REACH;
    if (reach < 120.0f) reach = 120.0f;
    static const float k_out[T_HIT + 1] = {0, .7f, 1};
    const float part = t <= T_HIT ? k_out[t] : t < T_BACK ? 1.0f : 1.0f - (float)(t - T_BACK + 1) / (float)(T_END - T_BACK);
    const float at = 25.0f + (reach - 25.0f) * part, high = 50.0f + ((rb(v + 237u) == 190u ? 54.0f : 96.0f) - 50.0f) * part;
    int neck = (int)(at / NECK_STEP);
    if (neck >= NECKS) neck = NECKS - 1;
    const int open = t < T_HIT || (t < T_BACK && ((t - T_HIT) & 3) > 1);
    const int z = (int)lrintf((float)rs(k + 4u) + dz * at);
    int row = (z + 696) * 25 / 174;
    wh(h, (int)lrintf((float)rs(k) + dx * at)); wh(h + 2u, -(int)high); wh(h + 4u, z);
    wh(h + 26u, (int)lrintf(atan2f(-dx, -dz) * (2048.0f / 3.14159265f)));
    psx_mod_write_byte(h + 298u, (uint8_t)(row < 0 ? 0 : row > 199 ? 199 : row));
    psx_mod_write_word(h + 176u, MODEL(open, neck));
    if (t == 1 && (!call(cpu, FN_IN_DRAW, h, room, 0, 2) || !call(cpu, FN_SOUND, OUT, 0, 0, 1))) return 0;
    if (t != 1 || !here || rs(v + 684u) <= 0 || far_ > REACH + 80.0f) return 1;
    return call(cpu, FN_SOUND, CRY + (rb(v + 237u) != 190u), 0, 0, 1) &&
        call(cpu, FN_REACT, v, BITE, 0, 2) && call(cpu, FN_DAMAGE, v, HURTS, 0, 2);
}
/* (tomjerry_four.c calls it: a plugin has one filter for each address) */
int tj_kennel_step(struct CPUState* cpu) {
    if (g_tj_half == 2) return 0;
    put_step();
    puffs_step();
    if (!tj_big_memory()) return 0;
    uint32_t done[4] = {0};
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t room = rw(tj_actor(i) + 216u);
        int seen = room < 0x80000000u || !models();
        for (int j = 0; j < i; ++j) seen |= done[j] == room;
        done[i] = room;
        const uint32_t k = seen ? 0u : kennel_in(room);
        if (!k) continue;
        if (!ours(k)) { if (!prepare(cpu, k)) return 1; continue; }
        keep(k);
        const uint32_t state = rb(k + 236u);
        if (state == 9u) { if (!bite(cpu, k)) return 1; continue; }
        for (int j = 0; state == 8u && j < tj_players() && j < 4; ++j) {
            const uint32_t a = tj_actor(j), pad = rw(a + 672u);
            if (rw(a + 216u) != room || rs(a + 684u) <= 0 || rb(a + 711u) || tj_gone(j) || !before(k, a, 135, TOUCH)) continue;
            if (rw(WAS + 4u * (uint32_t)j) == (rw(a) & 0xFFFFu) + (rw(a + 4u) << 16)) continue;       /* stands still */
            if (pad >= 0x80000000u && (rw(pad) & SNEAK)) continue;
            const uint32_t h = rw(k + 264u);
            if (!call(cpu, FN_SCORE, a, k, 0, 3)) return 1;
            psx_mod_write_byte(k + 236u, 9u);
            psx_mod_write_byte(k + 246u, (uint8_t)rb(a + 715u));
            psx_mod_write_byte(h + 272u, 0);
            psx_mod_write_byte(h + 273u, (uint8_t)j);
            if (!bite(cpu, k)) return 1;
            break;
        }
    }
    show_stars();
    for (int i = 0; i < tj_players() && i < 4; ++i) psx_mod_write_word(WAS + 4u * (uint32_t)i, (rw(tj_actor(i)) & 0xFFFFu) + (rw(tj_actor(i) + 4u) << 16));
    return 0;
}
static int press_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    if (tj_actor_slot(a) >= 0) {
        const uint32_t held = rw(a + 368u);
        put_down(a, tj_actor_slot(a));
        if (!put_here(cpu, a) || rw(a + 368u) != held) return 1;     /* (else X would now set the trap of the room there) */
    }
    if (!tj_big_memory() || tj_actor_slot(a) < 0 || rw(a + 368u) || rw(a + 216u) < 0x80000000u) return 0;
    const uint32_t k = kennel_in(rw(a + 216u));
    if (!k || !ours(k) || rb(k + 236u) != 6u || !before(k, a, 135, 0)) return 0;
    (void)call(cpu, FN_SET, a, k, 0, 2);
    return 1;
}

/* who rings for the dog: only for the time shown by its HUD */
int tj_dog_rung_by(void) { return tj_big_memory() ? (int)rb(BELL) - 1 : -1; }
static int pick_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (tj_big_memory() && rb(cpu->gpr[5] + 237u) == DOG_BELL) psx_mod_write_byte(BELL, (uint8_t)(tj_actor_slot(cpu->gpr[4]) + 1));
    return 0;
}

PSX_MOD_CONSTRUCTOR(tomjerry_kennel_register) {
    tj_state_add_more(s_put, sizeof s_put);
    tj_state_add_more(s_puff, sizeof s_puff);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_PICK, pick_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_PRESS, press_filter);
}
