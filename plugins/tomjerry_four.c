/* Tom and Jerry in House Trap: matches with 3 and 4 players, and with 2 who
 * are not one of Jerry's side against one of Tom's: here each player has the
 * own struct, view and health bar, whoever the character.
 *
 * The game knows two characters, two views, two cameras. The third and the
 * fourth live in the 8 MB RAM (feature big-memory, whose patches move the table
 * of the rooms in use there, made by tools/res/roompatch.py):
 *
 *   0x806F0000  the rooms in use: 5 slots of 1664 bytes
 *   0x806F2100  the characters of players 3 and 4, as the game's two (0x428)
 *   0x806F2A00  their cameras; 0x806F2B00 their pads
 *   0x806F2C00  packets: each view's place on the screen
 *   0x806F2D00  their WIN and LOSE texts
 *   0x806F3000  their ordering tables
 *
 * Everything a character does by itself is the game's: it goes by the list of
 * the room it is in. What asks "who is it", "who is the other one" or "is the
 * match over" is answered here. A character's byte +715 is its tag: Jerry's
 * kind for the first, Tom's for the second, 202 and 203 for these.
 *
 * The views: after the game has drawn its two, its view pointers, cameras and
 * ordering tables are exchanged with those of players 3 and 4 and the same
 * functions run again (g_tj_pass = 1). The lists are then put one after the
 * other, each with its rows (GP0 E3-E5) and its columns (gpu.c, GP0 0x1D). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#define PLUGIN      "tomjerry.bigmemory"
#define JERRY       0x8006CA28u
#define TOM         0x8006CE50u
#define NPC         0x8006DF80u
#define VIEWS       0x8006CA20u
#define CAMERAS     0x8006C780u
#define VIEW_NOW    0x8006B108u
#define TABLES      0x8006B670u      /* 6 x {[buffer][view] pointers, now, length} */
#define ENVS        0x8006B708u      /* 64 bytes, [buffer][view] */
#define FRAME_BUF   0x8006B700u
#define PLAYERS     0x8003264Cu
#define DEMO        0x8003263Eu
#define RUNNING     0x80067F0Cu
#define DEAD_STEPS  0x80067F10u
#define PACK_TOM    0x8006B23Cu
#define PACK_JERRY  0x8006B240u

#define ROOMS_BIG   0x806F0000u
#define ROOM_SLOTS  5u
#define ROOM_BYTES  1664u
#define EXTRA(i)    (0x806F2100u + 0x428u * (uint32_t)((i) - 2))
#define EXTRA_CAM   0x806F2A00u
#define EXTRA_PAD(i) (0x806F2B00u + 32u * (uint32_t)((i) - 2))   /* stick (8), held, pressed, touched */
#define NO_PAD      0x806F2B40u
#define TEST_PADS   0x806F2B60u      /* TJ4_TEST: {'TJ4P', buttons 3, buttons 4} */
#define PLACES      0x806F2C00u      /* 32 bytes, [buffer][view] */
#define EXTRA_TEXTS 0x806F2D00u
#define EXTRA_OT    0x806F3000u
#define MARK_XY(x, y) ((uint32_t)(uint16_t)(int16_t)(y) << 16 | (uint16_t)(int16_t)(x))
#define TAG         715u
#define TAG_EXTRA   202u

#define FN_PLAYERS_MADE 0x8004DD30u
#define RA_PLAYERS_MADE 0x80041638u
#define FN_WHO      0x80042E1Cu
#define FN_BY_KIND  0x80042E5Cu
#define FN_OTHER    0x8004C4F8u
#define FN_ENTER    0x8004F4A8u
#define FN_LIST_OUT 0x8004FEBCu
#define FN_HIT      0x8004428Cu
#define FN_HURT     0x8004DEF0u
#define FN_DAMAGE   0x8004AA18u   /* (whom, how much): every weapon, throw and trap */
#define FN_PROTECT  0x80041EECu
#define FN_LINK     0x8003EAB4u
#define FN_HUD      0x8004A358u
#define FN_RESULT   0x8004B110u
#define FN_END      0x8003DB18u
#define FN_FREE_ALL 0x80043380u
#define FN_CLOSE    0x8005E33Cu
#define FN_STEP     0x80050150u
#define FN_MARGIN   0x8004103Cu

int g_tj_pass, g_tj_making;
int ws_nw_extra(void);
int gpu_ws_display_width(void);
TjFour g_tj_four = {2, 0, {0, 2, 1, 3}};
static struct { int32_t on; uint32_t pack[4]; uint32_t victim, by; int32_t goals[4]; } s_m;
static uint32_t s_views[2];
static int s_in, s_test;

static uint32_t rw(uint32_t a) { return psx_mod_read_word(a); }
static uint32_t rb(uint32_t a) { return psx_mod_read_byte(a); }
static int rs(uint32_t a) { return (int16_t)psx_mod_read_half(a); }
static void ww(uint32_t a, uint32_t v) { psx_mod_write_word(a, v); }
static void copy(uint32_t to, uint32_t from, uint32_t n) { for (uint32_t i = 0; i < n; i += 4u) ww(to + i, rw(from + i)); }

/* ---- who plays ------------------------------------------------------------- */
static int iabs(int v) { return v < 0 ? -v : v; }
int tj_four_wanted(void) {
    if (!tj_big_memory() || rs(PLAYERS) != 2 || psx_mod_read_half(DEMO) == 1u) return 0;
    if (g_tj_four.n > 2) return 1;
    return g_tj_four.pick[0] > 1 || g_tj_four.pick[1] < 2;      /* not the game's own pair */
}
int tj_four_on(void) { return s_m.on; }
int tj_players(void) { return s_m.on ? g_tj_four.n : 2; }
uint32_t tj_actor(int i) {
    if (i < 2) return g_tj_pass ? s_views[i] : rw(VIEWS + 4u * (uint32_t)i);
    return i < tj_players() ? EXTRA(i) : 0u;
}
int tj_actor_slot(uint32_t a) {
    if (a == JERRY) return 0;
    if (a == TOM) return 1;
    for (int i = 2; i < tj_players(); ++i) if (a == EXTRA(i)) return i;
    return -1;
}
/* the slots of the rooms in use: the game's own table without the patches */
uint32_t tj_room_slot(int k) {
    const int big = rw(0x8004FA8Cu) == 0x3C02806Fu;
    if (k >= (big ? (int)ROOM_SLOTS : 3)) return 0;
    return big ? ROOMS_BIG + ROOM_BYTES * (uint32_t)k : 0x8006D588u + 832u * (uint32_t)k;
}

/* a character's kind and body: 0 Jerry, 1 Quackers, 2 Tom, 3 Spike, 4 Toodles */
int tj_four_kind(int slot) { return g_tj_four.pick[slot] < 2 ? 190 : 189; }
int tj_four_cast(int slot) {
    static const int k[5] = {0, 1, 0, 2, 3};
    const int p = g_tj_four.pick[slot], s = g_tj_four.skin[slot];
    const int wear = tj_cast_wear(p, s);             /* (the costumes: tomjerry_outfit_build.h) */
    return wear ? wear : k[p];
}
static uint32_t pack_of(int slot) { return rw(tj_four_kind(slot) == 190 ? PACK_JERRY : PACK_TOM); }
#define PLACE_JERRY 0x8006C8F0u      /* the sides' places in the levels with things to bring, 304 bytes */
#define PLACE_TOM   0x8006C7C0u
static uint32_t s_place_was[76], s_place_at;
/* (actor, kind): each struct gets the character its player chose */
static int make_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    g_tj_making = a == TOM ? 1 : a == EXTRA(2) ? 2 : a == EXTRA(3) ? 3 : 0;
    if (!tj_four_wanted()) return 0;
    if (g_tj_making == 1) s_m.pack[0] = pack_of(0);      /* two of a kind: the second's takes its place */
    if (a == JERRY || a == TOM) cpu->gpr[5] = (uint32_t)tj_four_kind(g_tj_making);
    /* the side's place is made again: as it was, once the player is ready */
    s_place_at = 0;
    for (int j = 0; j < g_tj_making; ++j) if (tj_four_kind(j) == tj_four_kind(g_tj_making)) s_place_at = tj_four_kind(j) == 190 ? PLACE_JERRY : PLACE_TOM;
    for (uint32_t i = 0; s_place_at && i < 76u; ++i) s_place_was[i] = rw(s_place_at + 4u * i);
    return 0;
}

int tj_four_teams(void) {
    int side = 0;
    for (int i = 0; i < g_tj_four.n; ++i) side |= g_tj_four.pick[i] < 2 ? 1 : 2;
    return g_tj_four.n > 2 && g_tj_four.teams && side == 3;
}
static void pad_of(int player, PSXModPad* p) {
    if (!tj_online_pad(player, p)) (void)psx_mod_read_player_pad(player, p);
}
uint32_t tj_four_buttons(int player) {
    PSXModPad p;
    pad_of(player, &p);
    if (s_test && player > 1 && rw(TEST_PADS) == 0x50344A54u) return rw(TEST_PADS + 4u * (uint32_t)(player - 1)) & 0xFFFFu;
    return (uint16_t)~p.buttons;
}
static int alive(int i) { return rs(tj_actor(i) + 684u) > 0; }
static int mates(int a, int b) {
    return tj_four_teams() && (rb(tj_actor(a) + 237u) == 190u) == (rb(tj_actor(b) + 237u) == 190u);
}
/* over: nobody left to fight. *win: someone still standing, or -1 */
static int match_over(int* win) {
    int last = -1, fight = 0;
    for (int i = 0; i < tj_players(); ++i) {
        if (!alive(i)) continue;
        if (last >= 0 && !mates(last, i)) fight = 1;
        last = i;
    }
    *win = last;
    return !fight;
}
static int won(int i, int win) { return win >= 0 && (i == win || mates(i, win)); }

static int by_tag(uint32_t t) {
    if (t >= TAG_EXTRA && t < TAG_EXTRA + 2u && (int)(t - TAG_EXTRA) + 2 < tj_players()) return (int)(t - TAG_EXTRA) + 2;
    return t == 190u ? 0 : t == 189u || t == 195u ? 1 : -1;
}
static void set_tag(uint32_t a) {
    const int i = tj_actor_slot(a), many = s_m.on || tj_four_wanted();
    uint32_t t = rb(a + 237u);
    if (a == EXTRA(2) || a == EXTRA(3)) t = TAG_EXTRA + (a == EXTRA(3));
    else if (many && i == 0) t = 190u;
    else if (many && i == 1) t = 189u;
    psx_mod_write_byte(a + TAG, (uint8_t)t);
}

static int who_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t a = cpu->gpr[4];
    if (a != EXTRA(2) && a != EXTRA(3)) return 0;
    cpu->gpr[2] = a;
    return 1;
}
/* by tag. The patched places (roompatch.py) took anything else for Tom */
static int kind_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t t = cpu->gpr[4] & 0xFFFFu;
    const int i = by_tag(t);
    if (i < 0) {
        switch (cpu->gpr[31] | 0x80000000u) {
        case 0x8003F6ACu: case 0x80044308u: case 0x800451F0u: case 0x8004BED8u: cpu->gpr[2] = TOM; return 1;
        default:
            fprintf(stdout, "TOMJERRY: nobody has the tag %u (asked at %08X)\n", t, cpu->gpr[31]);
            fflush(stdout);
            return 0;
        }
    }
    cpu->gpr[2] = i == 0 ? JERRY : i == 1 ? TOM : EXTRA(i);
    return 1;
}
/* the other one: the nearest to fight */
/* No aiming: as a blow starts the game (0x8004CC2C) turned whoever strikes to the
 * nearest opponent in front, up to 609 away, and sent him there. Told that the other is
 * himself, at no distance, it leaves him the way he was going. (The CPU still aims: that is how it plays.) */
#define AIM_RETURN  0x0004CC54u
#define THROW_RETURN  0x0004C7D8u    /* what flies, let go: it goes to him if he is within 45 degrees of the thrower's front, */
#define THROW_RETURN2 0x0004C614u    /* else straight on. The nearest at one side must not hide who is in front */
static int other_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] & 0x1FFFFFFFu) == AIM_RETURN) {
        if (tj_actor_slot(cpu->gpr[4]) >= 0 && rb(cpu->gpr[4] + 713u) != 1u) { cpu->gpr[2] = cpu->gpr[4]; return 1; }
    }
    if (!s_m.on) return 0;
    const uint32_t a = cpu->gpr[4];
    const int me = tj_actor_slot(a);
    if (me < 0) return 0;
    const uint32_t ra = cpu->gpr[31] & 0x1FFFFFFFu;
    if (a == s_m.victim && s_m.by && s_m.by != a && ra >= 0x4AA18u && ra < 0x4AB10u) { cpu->gpr[2] = s_m.by; return 1; }
    int64_t best = INT64_MAX;
    int pick = me ? 0 : 1;
    const int throws = ra == THROW_RETURN || ra == THROW_RETURN2;
    const double turn = rs(a + 26u) * (3.14159265358979 / 2048.0), fx = -sin(turn), fz = -cos(turn);
    for (int i = 0; i < tj_players(); ++i) {
        if (i == me) continue;
        const uint32_t o = tj_actor(i);
        const int64_t dx = rs(o) - rs(a), dz = rs(o + 4u) - rs(a + 4u);
        int64_t d = dx * dx + dz * dz + (rb(o + 692u) != rb(a + 692u) ? 1ll << 34 : 0) +
                          (!alive(i) ? 1ll << 36 : 0) + (mates(me, i) ? 1ll << 38 : 0);
        if (throws) {                /* of those in front, the nearest, the more the better aimed at */
            const double along = (double)dx * fx + (double)dz * fz, far2 = (double)(dx * dx + dz * dz);
            if (along <= 0 || along * along < far2 * 0.5) d += 1ll << 35;
            else d += (int64_t)(far2 * far2 / (along * along) - far2);
        }
        if (d < best) { best = d; pick = i; }
    }
    cpu->gpr[2] = tj_actor(pick);
    return 1;
}

static int enter_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    set_tag(cpu->gpr[5]);
    for (uint32_t i = 0; s_place_at && i < 76u; ++i) ww(s_place_at + 4u * i, s_place_was[i]);
    s_place_at = 0;
    return 0;
}
/* (character, room): out of the room's list; the count is already one less */
static int list_out_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t room = cpu->gpr[5], tag = rb(cpu->gpr[4] + TAG), list = room + 840u;
    if (rw(0x8004FA8Cu) != 0x3C02806Fu) return 0;
    const uint32_t n = (psx_mod_read_half(room + 824u) + 1u) & 0xFFFFu;
    uint32_t to = 0;
    for (uint32_t i = 0; i < n && i < 8u; ++i) {
        const uint16_t t = psx_mod_read_half(list + 2u * i);
        if (t == tag && to == i) continue;
        psx_mod_write_half(list + 2u * to++, t);
    }
    return 1;
}

/* ---- who is out ---------------------------------------------------------------
 * With three or four the others fight on, and the body stayed where it fell: in a
 * narrow place nobody could pass any more. Nothing touches it any more; it lies a
 * moment, flashes as after a hit, and is gone, its shadow too. The last to fall stays
 * in sight: the match is over. */
#define OUT_LIES    75               /* steps in one place and one movement: the fall takes some 45 of them */
#define OUT_FLASH   40
#define OUT_MOST    300              /* it never fell (its PC left the game) */
static struct { int32_t down, still, frame; } s_out[4];
int tj_gone(int i) { return i >= 0 && i < 4 && s_m.on && s_out[i].still > OUT_LIES + OUT_FLASH; }
/* nothing touches it from the very blow that knocked it out (the user's wish) */
static int fallen(int i) { return i >= 0 && i < 4 && s_m.on && tj_players() > 2 && (s_out[i].down || !alive(i)); }
static void out_step(int i) {
    const uint32_t a = tj_actor(i);
    int win;
    if (!s_out[i].down && (alive(i) || match_over(&win))) return;
    const int now = (int)(rw(a + 256u) ^ rw(a) * 31u ^ (uint32_t)rs(a + 4u) * 977u);     /* its movement, where it is */
    s_out[i].still = s_out[i].still > OUT_LIES || ++s_out[i].down > OUT_MOST || now == s_out[i].frame ? s_out[i].still + 1 : 0;
    s_out[i].frame = now;
    if (s_out[i].still <= OUT_LIES) return;
    if (tj_gone(i)) s_out[i].still = OUT_LIES + OUT_FLASH + 1;
    psx_mod_write_byte(a + 711u, 1u);
    psx_mod_write_byte(a + 712u, tj_gone(i) || (s_out[i].still & 1) ? 32u : 31u);      /* one is taken off before it is drawn: odd, not seen */
}

/* ---- hits ------------------------------------------------------------------- */
/* What strikes of a swung weapon is its far end only: with the long ones (the board, 138
 * units away) who stands right in front of the attacker was passed over, and nothing could
 * hit them. The way from the attacker to that end strikes as well. */
#define NEAR_WIDE 15                /* units to each side of that way */
/* What flies: the game looks if the two outlines cross, on the ground, where they will be
 * after the step. Something small well inside the other's outline crosses nothing, and a
 * step is as long as somebody is wide: the better aimed, the more it went right through.
 * All of the step's way counts. */
#define FLYING 4u                    /* +236, since it was let go */
static int throw_lands(uint32_t whom, uint32_t thing) {
    if (rb(thing + 236u) != FLYING || rb(thing + 237u) >= 81u || by_tag(rb(thing + 246u)) == tj_actor_slot(whom)) return 0;
    if (!rs(thing + 8u) && !rs(thing + 12u)) return 0;
    int lo[2], hi[2], from[2], way[2];
    for (uint32_t c = 0; c < 2u; ++c) {
        int l[2] = {32767, 32767}, h[2] = {-32768, -32768};
        for (uint32_t k = 0; k < 4u; ++k) for (int w = 0; w < 2; ++w) {
            const int v = rs((w ? whom : thing) + 144u + 8u * k + 4u * c);
            if (v < l[w]) l[w] = v;
            if (v > h[w]) h[w] = v;
        }
        lo[c] = l[1] - h[0]; hi[c] = h[1] - l[0];
        from[c] = rs(thing + 4u * c) - rs(whom + 4u * c);
        way[c] = rs(thing + 8u + 4u * c) - rs(whom + 8u + 4u * c);
    }
    for (int k = 0; k <= 16; ++k) {
        const int x = from[0] + way[0] * k / 16, z = from[1] + way[1] * k / 16;
        if (x > lo[0] && x < hi[0] && z > lo[1] && z < hi[1]) return 1;
    }
    return 0;
}
int tj_blow_near(uint32_t a, uint32_t b) {
    const int whom_a = tj_actor_slot(a) >= 0;
    const uint32_t whom = whom_a ? a : b, thing = whom_a ? b : a;
    if (whom_a == (tj_actor_slot(b) >= 0)) return 0;
    if (throw_lands(whom, thing)) return 1;
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t by = tj_actor(i);
        if (by == whom || rw(by + 368u) != thing || rb(by + 247u) < 35u || rb(by + 247u) > 37u) continue;
        int lo[2] = {32767, 32767}, hi[2] = {-32768, -32768}, end[2] = {0, 0};
        for (uint32_t k = 0; k < 4u; ++k) for (uint32_t c = 0; c < 2u; ++c) {
            const int v = rs(whom + 144u + 8u * k + 4u * c);
            if (v < lo[c]) lo[c] = v;
            if (v > hi[c]) hi[c] = v;
            end[c] += rs(thing + 144u + 8u * k + 4u * c);
        }
        for (int k = 3; k <= 16; ++k) {
            int in = 1;
            for (uint32_t c = 0; c < 2u; ++c) {
                const int from = rs(by + 4u * c), at = from + (rs(thing + 4u * c) + end[c] / 4 - from) * k / 16 - rs(whom + 4u * c);
                if (at < lo[c] - NEAR_WIDE || at > hi[c] + NEAR_WIDE) in = 0;
            }
            if (in) return 1;
        }
    }
    return 0;
}
static void next_blow_lands(uint32_t a, uint32_t b);
/* (a, b, room): two things of a room touch */
static int hit_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    s_m.victim = s_m.by = 0;
    next_blow_lands(cpu->gpr[4], cpu->gpr[5]);
    if (!s_m.on) return 0;
    const int a = tj_actor_slot(cpu->gpr[4]), b = tj_actor_slot(cpu->gpr[5]);
    if (fallen(a) || fallen(b)) { cpu->gpr[2] = 0; return 1; }
    if ((a < 0) == (b < 0)) return 0;
    const int who = a < 0 ? b : a, by = by_tag(rb((a < 0 ? cpu->gpr[4] : cpu->gpr[5]) + 246u));
    s_m.victim = tj_actor(who);
    if (by >= 0) s_m.by = tj_actor(by);
    if (alive(who) && (by < 0 || by == who || !mates(by, who))) return 0;
    cpu->gpr[2] = 0;
    return 1;
}
/* (who hit, whom, with what, dead) */
static int hurt_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_m.on) return 0;
    const int by = by_tag(rb(cpu->gpr[6] + 246u));
    if (by >= 0 && tj_actor(by) != cpu->gpr[5]) cpu->gpr[4] = tj_actor(by);
    /* Who knocks someone out cheers at once, and for good: right with two players.
     * While others still fight, whoever fell stands for the winner too: the game
     * then starts the same fall twice, and the other one goes on playing. */
    int win;
    if ((cpu->gpr[7] & 0xFFu) == 1u && tj_actor_slot(cpu->gpr[5]) >= 0 && !match_over(&win)) cpu->gpr[4] = cpu->gpr[5];
    return 0;
}

/* ---- the second of flashing after a hit ------------------------------------- */
/* While it lasts no swing lands. The game starts it when the attacker's three
 * swings cannot go on, but by the mark "it has hit" on the weapon, which the
 * script of the swing wipes when it hits early: always with Tom's first swing,
 * and with everybody's third. So Jerry hardly ever had it, and throws and traps
 * gave none. Here it is the same for everybody: at once for throws and traps;
 * for a swing as soon as no other one can follow (the three still land). */
static struct { int32_t by, swing, held; } s_owed[4];   /* by: attacker + 1; held: steps of the reaction so far + 1 */
/* A character that flashes is not drawn every other step: begun at the hit it hid half
 * of the flight, the fall and the getting up. So whoever was hit is protected at once,
 * but seen whole until free to move again; the second counts from there. */
#define FLASH_STEPS 30u
#define HELD_MOST   150

static void protect(uint32_t whom) {
    psx_mod_write_byte(whom + 711u, 1u);
    psx_mod_write_byte(whom + 712u, FLASH_STEPS);
    const int me = tj_actor_slot(whom);
    if (me >= 0 && me < 4) s_owed[me].held = 1;
}
static int is_swing(int anim) { return anim >= 35 && anim <= 37; }
/* Who reels from a blow has 1 in +236, and what is swung passes through that; the script
 * of the reeling takes it off again. Tom's does just before the next blow, Jerry's just
 * after it: nobody could follow up on Jerry, nor on Quackers who has his moves (the game
 * never had a Jerry strike a Jerry). The next blow of the same three always lands. */
static void next_blow_lands(uint32_t a, uint32_t b) {
    const int who = tj_actor_slot(a) >= 0 ? tj_actor_slot(a) : tj_actor_slot(b);
    if (who < 0 || who >= 4 || !s_owed[who].by) return;
    const uint32_t by = tj_actor(s_owed[who].by - 1), whom = tj_actor(who), thing = whom == a ? b : a;
    const int anim = rb(by + 247u);
    if (thing && thing == rw(by + 368u) && is_swing(anim) && anim > s_owed[who].swing && rb(whom + 236u) == 1u) psx_mod_write_byte(whom + 236u, 0u);
}
static int damage_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t whom = cpu->gpr[4], level = rb(0x8006B101u);
    const int me = tj_actor_slot(whom);
    if (me < 0 || me >= 4) return 0;
    s_owed[me].by = 0;
    uint32_t much = cpu->gpr[5] & 0xFFFFu;
    if (rb(whom + 710u) == 1u) much = much * 120u / 100u;
    if (level != 5u && level != 10u && level != 15u && rs(whom + 684u) <= (int)much) return 0;     /* knocked out */
    if ((cpu->gpr[31] & 0x1FFFFFFFu) == 0x44A1Cu) {      /* the weapon in someone's hand */
        const int by = s_m.on ? (s_m.by ? tj_actor_slot(s_m.by) : -1) : me ^ 1;
        const int anim = by < 0 ? 0 : rb(tj_actor(by) + 247u);
        if (by >= 0 && is_swing(anim)) { s_owed[me].by = by + 1; s_owed[me].swing = anim; return 0; }
    }
    protect(whom);
    return 0;
}
/* The three swings. The next one comes if, at the end of this one, the weapon
 * says "it has hit" (+266) and "pressed again" (+265); both are wiped when the time
 * for it opens (+264), late in the swing: it lasts 2 steps (0.07 s) with Tom's first,
 * and Tom's first swing hits before that, so nothing could follow it. One had to
 * hammer the button and be lucky: who pressed in time with the blows seen, one press
 * a blow, came too late. Here, for people, it is two quick blows and a third in time:
 * the second comes if the first has hit and there was one more press, at any moment of
 * it or while the character comes back from it (animation 38, some 0.3 s). The third is
 * the slow, strong one: a press apart from the others, THIRD_GAP steps or more after the
 * last one, from the very end of the first blow to the way back from the second. A
 * closer press loses it: hammering ends at two. (People press the third some 0.35 s
 * after the second, just as they see the second blow start: a time that began at its
 * end never let them.) */
#define SECOND_LATE 9               /* steps of the way back a press still counts in */
#define THIRD_LATE  9
#define THIRD_GAP   7
#define FN_FOLLOW   0x80046F2Cu     /* (actor, animation): the next swing, if the weapon says so */
#define PRESS_EARLY 4               /* for the CPU: its presses count as much as they did */
static struct {
    int32_t swing, step, back;      /* the blow, its steps, those of the way back from it */
    int32_t open, pressed, hit;     /* pressed: steps ago */
    int32_t wanted, lost, since;    /* the next one: to come, thrown away; since: steps from the last press */
    int32_t third;                  /* pressed for already, the second yet to start: 1 in time, 2 hammered */
} s_combo[4];
static int combo_late(int i) {      /* another one can still come, on the way back */
    return s_combo[i].swing && s_combo[i].swing < 37 && s_combo[i].hit && !s_combo[i].lost && s_combo[i].back <= (s_combo[i].swing == 35 ? SECOND_LATE : THIRD_LATE);
}
static int follow(struct CPUState* cpu, uint32_t by, uint32_t weapon, int swing) {
    const uint32_t next[2] = {by, (uint32_t)swing};
    for (uint32_t k = 264u; k < 267u; ++k) psx_mod_write_byte(weapon + k, 1u);
    return tj_call(cpu, FN_FOLLOW, next, 2);
}
static int combo_step(struct CPUState* cpu) {
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t by = tj_actor(i), weapon = rw(by + 368u), pad = rw(by + 676u);
        const int anim = rb(by + 247u), person = rb(by + 713u) != 1u;
        const int press = pad >= 0x80000000u && (rw(pad) & 0x4000u) != 0, gap = s_combo[i].since + 1;
        s_combo[i].since = press ? 0 : gap < 999 ? gap : 999;
        if (!weapon || pad < 0x80000000u || (!is_swing(anim) && anim != 38)) { s_combo[i].swing = 0; continue; }
        if (is_swing(anim) && anim != s_combo[i].swing) {
            const int since = s_combo[i].since, third = anim != 36 ? 0 : !press ? s_combo[i].third : gap >= THIRD_GAP && s_combo[i].third != 2 ? 1 : 2;   /* (a press in this very step too) */
            memset(&s_combo[i], 0, sizeof s_combo[i]);
            s_combo[i].since = since;
            s_combo[i].wanted = third == 1;
            s_combo[i].lost = third == 2;
            s_combo[i].swing = anim;
            s_combo[i].pressed = 99;                     /* (the press that started it is no new one) */
        } else if (!s_combo[i].swing) continue;
        else {
            if (press) s_combo[i].pressed = 0;
            else if (s_combo[i].pressed < 99) ++s_combo[i].pressed;
            if (anim == 38) ++s_combo[i].back; else ++s_combo[i].step;
            if (person && press && s_combo[i].swing == 35 && s_combo[i].wanted) s_combo[i].third = gap >= THIRD_GAP && s_combo[i].third != 2 ? 1 : 2;
            else if (person && press && s_combo[i].swing == 36 && s_combo[i].wanted && gap < THIRD_GAP) { s_combo[i].wanted = 0; s_combo[i].lost = 1; }
            else if (person && press && !s_combo[i].wanted && !s_combo[i].lost) {
                if (s_combo[i].swing == 35) s_combo[i].wanted = s_combo[i].back <= SECOND_LATE;
                else if (s_combo[i].back <= THIRD_LATE && gap >= THIRD_GAP) s_combo[i].wanted = 1;
                else s_combo[i].lost = 1;
            }
        }
        for (int k = 0; k < 4; ++k) if (s_owed[k].by == i + 1 && s_owed[k].swing == s_combo[i].swing) s_combo[i].hit = 1;
        if (anim == 38) {
            if (!person || !s_combo[i].wanted || !s_combo[i].hit || s_combo[i].swing >= 37) continue;
            const int next = s_combo[i].swing + 1;
            s_combo[i].wanted = 0;
            s_combo[i].lost = 1;
            if (!follow(cpu, by, weapon, next)) return 0;
            continue;
        }
        if (rb(weapon + 266u)) s_combo[i].hit = 1;
        const int open = rb(weapon + 264u) != 0;
        if (open && s_combo[i].hit) psx_mod_write_byte(weapon + 266u, 1u);
        if (person) {                                    /* (else the game takes any press of its own two steps) */
            if (!s_combo[i].wanted) psx_mod_write_byte(weapon + 264u, 0u);
            else if (open) psx_mod_write_byte(weapon + 265u, 1u);
        } else if (open && !s_combo[i].open && s_combo[i].pressed <= PRESS_EARLY) psx_mod_write_byte(weapon + 265u, 1u);
        s_combo[i].open = open;
    }
    return 1;
}
static void held_step(int i) {
    const uint32_t whom = tj_actor(i);
    if (!s_owed[i].held) return;
    const int begun = s_owed[i].held > 3;                /* (the reaction starts a step or two after the hit) */
    if (!alive(i) || !rb(whom + 711u) || ++s_owed[i].held > HELD_MOST || (begun && (rb(whom + 249u) || is_swing(rb(whom + 247u))))) { s_owed[i].held = 0; return; }
    psx_mod_write_byte(whom + 712u, FLASH_STEPS + 1u);   /* one is taken off before it is drawn: even, seen */
}
static void owed_step(void) {
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        held_step(i);
        if (!s_owed[i].by) continue;
        const uint32_t by = tj_actor(s_owed[i].by - 1), weapon = rw(by + 368u);
        const int anim = rb(by + 247u);
        if (alive(i) && anim == 38 && combo_late(s_owed[i].by - 1)) continue;
        if (alive(i) && is_swing(anim) && weapon && (anim != s_owed[i].swing || rb(weapon + 266u) || !rb(weapon + 264u))) continue;      /* another may follow */
        s_owed[i].by = 0;
        if (alive(i)) protect(tj_actor(i));
    }
}
/* the game's own start at the end of the swings: the nearest one, not always who was hit */
static int protect_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    return (cpu->gpr[31] & 0x1FFFFFFFu) == 0x46FC4u;
}

/* ---- the folding bed --------------------------------------------------------
 * It comes down when someone it was not set by steps on any of 36 squares around, but
 * strikes only whom it touches on its way: not those in front of it, the very place
 * one sets it from. All the other traps strike whoever sprang them; so does this. */
#define FN_BED      0x8004D630u      /* (bed): a step of its fall, +272 of them left */
#define FN_TOUCHED  0x8004428Cu      /* (one, other, 0): what comes of their touching */
static int bed_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t bed = cpu->gpr[4];
    if (rb(bed + 237u) != 78u || rb(bed + 272u) != 2u || !(rw(bed + 232u) & 0x80u)) return 0;
    const int i = by_tag(rb(bed + 246u));
    if (i < 0 || !alive(i) || s_owed[i].held || rw(tj_actor(i) + 216u) != rw(bed + 216u)) return 0;
    const uint32_t args[3] = {tj_actor(i), bed, 0u};
    return !tj_call(cpu, FN_TOUCHED, args, 3);
}

/* ---- pads ------------------------------------------------------------------- */
static void pads(void) {
    const int stop = rw(RUNNING) == 0 || rw(DEAD_STEPS) != 0;
    psx_mod_write_half(NO_PAD + 4u, 0x8080u);
    for (int i = 2; i < tj_players(); ++i) {
        PSXModPad p;
        const uint32_t at = EXTRA_PAD(i), was = rw(at + 8u);
        pad_of(i, &p);
        uint32_t held = tj_four_buttons(i);
        int x = p.analog ? p.lx : 128, y = p.analog ? p.ly : 128;
        if (held & 0x80u) x = 0; else if (held & 0x20u) x = 255;
        if (held & 0x10u) y = 0; else if (held & 0x40u) y = 255;
        if (stop) { held = 0; x = y = 128; }
        psx_mod_write_byte(at + 2u, stop || !p.analog ? 128u : p.rx);
        psx_mod_write_byte(at + 3u, stop || !p.analog ? 128u : p.ry);
        psx_mod_write_byte(at + 4u, (uint8_t)x);
        psx_mod_write_byte(at + 5u, (uint8_t)y);
        ww(at + 8u, held);
        ww(at + 12u, held & ~was);
        ww(at + 16u, held != 0 || abs(x - 128) > 48 || abs(y - 128) > 48);     /* touched: else the character gets bored */
    }
    /* who is out stays where it fell */
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t a = tj_actor(i);
        if (alive(i) || rw(a + 668u) == NO_PAD) continue;
        ww(a + 668u, NO_PAD); ww(a + 672u, NO_PAD + 8u); ww(a + 676u, NO_PAD + 12u); ww(a + 680u, NO_PAD + 16u);
    }
}
static int step_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    if (g_tj_half == 2) return 0;
    if (!combo_step(cpu)) return 1;
    owed_step();
    if (!tj_big_memory()) return 0;
    if (tj_kennel_step(cpu)) return 1;
    set_tag(JERRY);
    set_tag(TOM);
    set_tag(NPC);
    if (!s_m.on) return 0;
    for (int i = 2; i < tj_players(); ++i) set_tag(EXTRA(i));
    for (int i = 0; i < tj_players() && tj_players() > 2; ++i)     /* its PC left the game: out */
        if (tj_online_lost(i) && alive(i) && rw(RUNNING)) psx_mod_write_half(tj_actor(i) + 684u, 0);
    for (int i = 0; i < tj_players() && i < 4; ++i) out_step(i);
    pads();
    if (s_test && rw(TEST_PADS + 12u) >> 24) {     /* tests: {who, item, counter} brings something */
        const uint32_t t = rw(TEST_PADS + 12u), who[1] = {tj_actor((int)(t & 3u))}, k = t >> 24;
        ww(TEST_PADS + 12u, 0);
        psx_mod_write_half(who[0] + 374u, (uint16_t)(t >> 8));
        if (!tj_call(cpu, k == 5u ? 0x80049C38u : k == 10u ? 0x8004A0DCu : 0x80049EACu, who, 1)) return 1;
    }
    return 0;
}

/* An actor's view (+693): where it keeps its hand's matrix, and whose eyes a
 * view is. 0 or 1 for everyone while the game thinks (`all`), and in the
 * drawing only for the two whose views are being drawn. */
static void view_index(int pass) {
    for (int i = 0; i < tj_players(); ++i) psx_mod_write_byte(tj_actor(i) + 693u, (uint8_t)(pass < 0 ? i & 1 : i ^ (pass ? 2 : 0)));
}
static int view_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (tj_players() > 2 && !g_tj_pass && (cpu->gpr[4] & 0xFFFFu) == 0) view_index(0);
    return 0;
}

/* ---- the views of players 3 and 4 --------------------------------------------- */
static const uint32_t k_len[6] = {4, 4, 4, 968, 4, 4};
static uint32_t extra_table(uint32_t t, uint32_t buf, uint32_t view) {
    uint32_t at = EXTRA_OT + 4u * 988u * (2u * buf + view);
    for (uint32_t i = 0; i < t; ++i) at += 4u * k_len[i];
    return at;
}
/* the state of the big texts (0x8004B110), which move on at each view drawn: a
 * copy for these two. Exchanged, but for what is played: once is enough */
static const struct { uint32_t at, words; } k_texts[] = {{0x80067F08u, 2}, {0x80067F14u, 1}, {0x80068008u, 7}, {0x8006D2D8u, 98}};
#define TEXT_LIST   0x8006B6F8u      /* the last table of the second view, now */
#define WORD_WIN    152u             /* then LOSE, DRAW */
#define TEXT_SOUND  0x8006801Cu
static void swap_texts(void) {
    uint32_t to = EXTRA_TEXTS;
    for (unsigned i = 0; i < sizeof k_texts / sizeof *k_texts; ++i)
        for (uint32_t k = 0; k < k_texts[i].words; ++k, to += 4u) {
            const uint32_t v = rw(to);
            ww(to, rw(k_texts[i].at + 4u * k));
            ww(k_texts[i].at + 4u * k, v);
        }
}
static struct { uint32_t tables[38], cams[16], hands[2][16]; uint16_t now; } s_save;
static void swap_in(void) {
    const uint32_t buf = rw(FRAME_BUF) & 1u;
    for (uint32_t i = 0; i < 38u; ++i) s_save.tables[i] = rw(TABLES + 4u * i);
    for (uint32_t i = 0; i < 16u; ++i) s_save.cams[i] = rw(CAMERAS + 4u * i);
    s_save.now = psx_mod_read_half(VIEW_NOW);
    for (uint32_t v = 0; v < 2u; ++v) {
        s_views[v] = rw(VIEWS + 4u * v);
        for (uint32_t i = 0; i < 16u; ++i) s_save.hands[v][i] = rw(s_views[v] + 592u + 4u * i);
    }
    tj_busy(&g_tj_pass, 1, 0);
    swap_texts();
    if (rw(TEXT_SOUND) == 0) ww(TEXT_SOUND, 1u);
    ww(VIEWS, EXTRA(2));
    ww(VIEWS + 4u, tj_players() > 3 ? EXTRA(3) : JERRY);
    copy(CAMERAS, EXTRA_CAM, 64u);
    for (int i = 2; i < tj_players(); ++i) ww(EXTRA(i) + 300u, CAMERAS + 32u * (uint32_t)(i - 2));
    for (uint32_t t = 0; t < 6u; ++t) for (uint32_t v = 0; v < 2u; ++v) ww(TABLES + 24u * t + 8u * buf + 4u * v, extra_table(t, buf, v));
    view_index(1);
}
static void swap_out(void) {
    tj_native_cam_back();
    swap_texts();
    copy(EXTRA_CAM, CAMERAS, 64u);
    for (int i = 2; i < tj_players(); ++i) ww(EXTRA(i) + 300u, EXTRA_CAM + 32u * (uint32_t)(i - 2));
    for (uint32_t i = 0; i < 38u; ++i) ww(TABLES + 4u * i, s_save.tables[i]);
    for (uint32_t i = 0; i < 16u; ++i) ww(CAMERAS + 4u * i, s_save.cams[i]);
    psx_mod_write_half(VIEW_NOW, s_save.now);
    for (uint32_t v = 0; v < 2u; ++v) {
        ww(VIEWS + 4u * v, s_views[v]);
        for (uint32_t i = 0; i < 16u; ++i) ww(s_views[v] + 592u + 4u * i, s_save.hands[v][i]);
    }
    g_tj_pass = 0;
    view_index(-1);
}
static int draw_extra(struct CPUState* cpu) {
    static const uint32_t k_draw[] = {0x80041128u, 0x8003F548u, 0x80043634u, 0x8004A358u, 0x800431C4u};
    for (uint32_t v = 0; (int)v + 2 < tj_players(); ++v) {
        const uint32_t view[1] = {v}, who[1] = {EXTRA(2 + (int)v)};
        if (!tj_call(cpu, 0x8003EC84u, view, 1) || !tj_call(cpu, 0x80040A48u, view, 1) || !tj_call(cpu, 0x80042D54u, who, 1)) return 0;
        for (unsigned i = 0; i < sizeof k_draw / sizeof *k_draw; ++i) if (!tj_call(cpu, k_draw[i], view, 1)) return 0;
        if (!tj_call(cpu, 0x800651E8u, who, 1)) return 0;
    }
    return 1;
}

/* ---- each view's place --------------------------------------------------------- */
/* columns a view is shown in, and how far its picture moves; 0: all the width */
static int tile(int view, int* x0, int* x1, int* dx) {
    const int side = ws_nw_extra() / 2, n = tj_players();
    if (tj_online_view() >= 0) return 0;                         /* one view alone, all the width */
    if (n < 3 || (n == 3 && view == 2)) return 0;
    const int right = view & 1, move = (side + 256) / 2;
    *x0 = right ? 257 : -side;
    *x1 = right ? 511 + side : 254;
    *dx = right ? move : -move;
    return 1;
}
/* (whatever this PC's picture is like: the cameras go by it, the same on every PC) */
float tj_view_share(void) {
    const int n = tj_players(), view = (int)rs(VIEW_NOW) + 2 * g_tj_pass;
    return n < 3 || (n == 3 && view == 2) || tj_online_view() >= 0 ? 1.0f : 0.497f;
}
/* in the coordinates it is drawn in: before place() moves it to its part.
 * Outside a match, or at 4:3, the margin of this display's own shape is still
 * counted (the picture may turn wide between the drawing and the showing). */
void tj_view_columns(float* lo, float* hi) {
    int x0, x1, dx;
    if (tile((int)rs(VIEW_NOW) + 2 * g_tj_pass, &x0, &x1, &dx)) { x0 -= dx; x1 -= dx; }
    else {
        const int own = psx_mod_widescreen_own_x_margin(), now = ws_nw_extra() / 2, m = own > now ? own : now;
        const int w = gpu_ws_display_width();
        x0 = -m; x1 = (w > 512 ? w : 512) + m;
    }
    *lo = (float)x0 - 4.0f;
    *hi = (float)x1 + 4.0f;
}
static uint32_t env_word(uint32_t env, uint32_t op) {
    const uint32_t n = rw(env) >> 24;
    for (uint32_t i = 1; i <= n && i < 16u; ++i) if (rw(env + 4u * i) >> 24 == op) return rw(env + 4u * i);
    return op << 24;
}
static void add_first(uint32_t entry, uint32_t packet, uint32_t words) {
    ww(packet, (rw(entry) & 0xFFFFFFu) | words << 24);
    ww(entry, packet & 0xFFFFFFu);
}
static void place(uint32_t entry, int view) {
    const uint32_t buf = rw(FRAME_BUF) & 1u, at = PLACES + 32u * (4u * buf + (uint32_t)view);
    const uint32_t env = ENVS + 64u * (2u * (buf ^ 1u) + (uint32_t)(view >> 1));
    int x0 = 0, x1 = 0, dx = 0;
    const int part = tile(view, &x0, &x1, &dx);
    const uint32_t e5 = env_word(env, 0xE5u);
    if (tj_online_view() >= 0 && tj_online_view() != view) {     /* nothing of it, nor its area: that would clear the own one */
        ww(at + 4u, 0); ww(at + 8u, 0); ww(at + 12u, e5); ww(at + 16u, 0x1D000001u);
        add_first(entry, at, 4u);
        return;
    }
    ww(at + 4u, env_word(env, 0xE3u));
    ww(at + 8u, env_word(env, 0xE4u));
    ww(at + 12u, (e5 & ~0x7FFu) | ((e5 + (uint32_t)dx) & 0x7FFu));
    ww(at + 16u, 0x1D000000u | (part ? (uint32_t)(x0 + 2048) << 12 | (uint32_t)(x1 + 2048) : 0u));
    add_first(entry, at, 4u);
}
static int link_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t buf = rw(FRAME_BUF) & 1u;
    if (s_in || !tj_big_memory()) return 0;
    if (tj_players() < 3) {
        tj_busy(&s_in, 1, 0);                               /* (against the computer too: always two views) */
        const int done = tj_call(cpu, FN_LINK, NULL, 0);
        s_in = 0;
        if (done) tj_over_lines(rw(TABLES + 24u * 4u + 8u * buf + 4u));
        return 1;
    }
    tj_busy(&s_in, 1, 0);
    swap_in();
    int ok = draw_extra(cpu);
    if (ok) {
        swap_out();
        place(rw(TABLES + 8u * buf) + 12u, 0);
        place(rw(TABLES + 8u * buf + 4u) + 12u, 1);
        ok = tj_call(cpu, FN_LINK, NULL, 0);
    }
    s_in = 0;
    if (!ok) { g_tj_pass = 0; return 1; }
    /* the first two views (each clears its rows), players 3 and 4, and the last
     * table, what goes over everything */
    uint32_t end = rw(TABLES + 24u * 4u + 8u * buf + 4u);
    const uint32_t rest = rw(end);
    for (uint32_t v = 0; (int)v + 2 < tj_players(); ++v) {
        place(extra_table(0, buf, v) + 12u, 2 + (int)v);
        for (uint32_t t = 0; t < 6u; ++t) {
            const uint32_t at = extra_table(t, buf, v);
            ww(end, (rw(end) & 0xFF000000u) | ((at + 4u * k_len[t] - 4u) & 0xFFFFFFu));
            end = at;
        }
    }
    ww(end, rest);
    tj_over_lines(end);
    return 1;
}

/* the camera stops where the room's end reaches the screen's edge: the margins
 * for a view half as wide (0x8004103C(depth) -> {depth, y, z, margin}) */
static int margin_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const float share = tj_view_share();
    if (share >= 1.0f) return 0;
    uint32_t e = 0x8006603Cu, pick = e;
    for (int k = 0; k < 64 && rs(e) != -1; ++k, e += 8u) if ((int)(cpu->gpr[4] & 0xFFFFu) >= rs(e)) pick = e;
    copy(NO_PAD + 24u, pick, 8u);
    psx_mod_write_half(NO_PAD + 30u, (uint16_t)(int)((float)rs(pick + 6u) * share));
    cpu->gpr[2] = NO_PAD + 24u;
    return 1;
}

/* 0x80040DC8(view), the end of the camera's step: in a room less than 13 cells
 * wide the game's camera stands still in the middle, which a narrow view would
 * not see to the sides of: it follows here as in the others */
static int16_t s_small[4];
static int camera_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const float share = tj_view_share();
    if (share >= 1.0f || (cpu->gpr[31] & 0x1FFFFFFFu) != 0x40D94u) return 0;
    const uint32_t v = cpu->gpr[4] & 1u, who = rw(VIEWS + 4u * v), room = rw(who + 216u), cam = CAMERAS + 32u * v;
    const uint32_t grid = room ? rw(room) : 0u;
    int16_t* x = &s_small[v + 2u * (uint32_t)g_tj_pass];
    if (!grid) return 0;
    const int w = psx_mod_read_half(grid), d = psx_mod_read_half(grid + 2u);
    if (w >= 13) { *x = (int16_t)rs(cam + 8u); return 0; }
    uint32_t e = 0x8006603Cu, pick = e;
    for (int k = 0; k < 64 && rs(e) != -1; ++k, e += 8u) if (d >= rs(e)) pick = e;
    int most = ((w * 87) >> 1) - (int)((float)rs(pick + 6u) * share), to = *x + (-rs(who) - *x) / 10;
    if (most < 0) most = 0;
    *x = (int16_t)(to > most ? most : to < -most ? -most : to);
    psx_mod_write_half(cam + 8u, (uint16_t)*x);
    return 0;
}

/* ---- the levels with things to bring (5, 10, 15) ----------------------------------
 * Three things bring the win. Each side has its own place for them, shown to
 * who is of that side; making a player makes it anew, out of the room's list
 * where the first of the side had put it. Five marks in each player's data: the
 * own ones and the best rival's. */
#define FN_GOAL_SHOW 0x80053354u
static int show_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_m.on) return 0;
    const uint32_t o = cpu->gpr[4];
    const int who = (rs(VIEW_NOW) & 1) + 2 * g_tj_pass;
    if (o == PLACE_JERRY || o == PLACE_TOM)
        psx_mod_write_byte(o + 264u, (uint8_t)((tj_four_kind(who) == 190) == (o == PLACE_JERRY) ? rs(VIEW_NOW) : 9));
    return 0;
}
static int score_filter(struct CPUState* cpu, uint32_t address) {
    static int in;
    const uint32_t a = cpu->gpr[4], fn = address | 0x80000000u, marks = fn == 0x80049C38u ? 516u : fn == 0x80049EACu ? 526u : 521u;
    const int me = tj_actor_slot(a), n = tj_players();
    if (in || !s_m.on || me < 0) return 0;
    uint8_t was[5];
    for (uint32_t i = 0; i < 5u; ++i) was[i] = (uint8_t)rb(a + marks + i);
    /* the duck brought to the pond swims there (it enters the room's lists, 0x800547B8):
     * two of Jerry's side can bring theirs one just after the other */
    for (int k = 0; fn == 0x80049C38u && tj_four_kind(me) == 190 && k < (int)ROOM_SLOTS; ++k) {
        static const uint32_t k_out[] = {0x80045C48u, 0x80045BB8u, 0x80045C00u};
        const uint32_t out[2] = {NPC, tj_room_slot(k)};
        if (!out[1] || rb(out[1] + 830u) == 1u) continue;
        for (int j = 0; j < 3; ++j) if (!tj_call(cpu, k_out[j], out, 2)) return 1;
    }
    tj_busy(&in, 1, 0);
    const int ok = tj_call(cpu, fn, &a, 1);
    in = 0;
    if (!ok) return 1;
    int mark = 0, most[4];
    for (uint32_t i = 0; i < 5u; ++i) if (!was[i] && !mark) mark = (int)rb(a + marks + i);
    if ((int16_t)g_tj_ret != -1 && mark) {
        ++s_m.goals[me];
        const int jerry = tj_four_kind(me) == 190 ? mark : 3 - mark;    /* the mark of Jerry's side here */
        for (int i = 0; i < n; ++i) {
            most[i] = 0;
            for (int j = 0; j < n; ++j) if (j == i || mates(i, j)) most[i] += s_m.goals[j];
        }
        for (int i = 0; i < n; ++i) {
            const int own = tj_four_kind(i) == 190 ? jerry : 3 - jerry;
            int rival = 0;
            for (int j = 0; j < n; ++j) if (j != i && !mates(i, j) && most[j] > rival) rival = most[j];
            for (int k = 0; k < 5; ++k)
                psx_mod_write_byte(tj_actor(i) + marks + (uint32_t)k, (uint8_t)(k < most[i] ? own : k < most[i] + rival ? 3 - own : 0));
        }
        if (most[me] >= 3) for (int i = 0; i < n; ++i) if (i != me && !mates(me, i)) {
            psx_mod_write_half(tj_actor(i) + 684u, 0);
            psx_mod_write_half(tj_actor(i) + 686u, 0);
        }
        g_tj_ret = 0;
    }
    cpu->gpr[2] = g_tj_ret;
    return 1;
}

/* ---- health and the end ----------------------------------------------------------- */
/* in teams, a small arrow of the side's colour over each one in the room. The view's matrix is where the game has just left it. */
#define HUD_LIST    0x8006B6E0u
#define MARKS       0x806F7000u      /* 40 bytes, [buffer][view][player] */
static void marks(struct CPUState* cpu, int view) {
    if (!tj_four_teams() || tj_online_playing()) return;         /* online the names have the colours */
    const uint32_t buf = rw(FRAME_BUF) & 1u, me = tj_actor(view);
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t a = tj_actor(i), at = MARKS + 40u * (16u * buf + 4u * (uint32_t)view + (uint32_t)i);
        int x, y;
        if (!alive(i) || rb(a + 692u) != rb(me + 692u) || tj_unseen(a) || !tj_over_head(cpu, a, tj_four_kind(i) == 189 ? 215 : 125, &x, &y)) continue;
        const uint8_t* k = g_tj_colour[g_tj_four.pick[i] > 1];
        const uint32_t w[8] = {0x20101010u, MARK_XY(x - 11, y - 8), MARK_XY(x + 11, y - 8), MARK_XY(x, y + 3),
                               0x20000000u | k[0] | (uint32_t)k[1] << 8 | (uint32_t)k[2] << 16, MARK_XY(x - 7, y - 7), MARK_XY(x + 7, y - 7), MARK_XY(x, y + 1)};
        for (uint32_t j = 0; j < 8u; ++j) ww(at + 4u + 4u * j, w[j]);
        add_first(rw(HUD_LIST) + 4u, at, 8u);
    }
}
static int hud_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    static int in;
    if (in || !s_m.on) return 0;
    const uint32_t v = cpu->gpr[4] & 1u, me = rw(VIEWS + 4u * v), foe = rw(VIEWS + 4u * (v ^ 1u)), arg[1] = {v};
    const int mine = rs(me + 684u), its = rs(foe + 684u);
    int win;
    const int over = match_over(&win);
    if (!over) {                         /* the game would end at the first who falls */
        if (mine <= 0) psx_mod_write_half(me + 684u, 1);
        if (its <= 0) psx_mod_write_half(foe + 684u, 1);
    } else if (mine > 0) psx_mod_write_half(foe + 684u, 0);
    const uint32_t steps = rw(DEAD_STEPS);
    /* the texts go in the list of what covers everything, not in player 4's */
    const uint32_t list = rw(TEXT_LIST);
    if (g_tj_pass) ww(TEXT_LIST, s_save.tables[(TEXT_LIST - TABLES) / 4u]);
    tj_busy(&in, 1, 0);
    tj_busy(&g_tj_hud_slot, (int)v + 2 * g_tj_pass, -1);
    marks(cpu, g_tj_hud_slot);
    const int ok = tj_call(cpu, FN_HUD, arg, 1);
    g_tj_hud_slot = -1;
    in = 0;
    ww(TEXT_LIST, list);
    if (!ok) return 1;
    psx_mod_write_half(me + 684u, (uint16_t)mine);
    psx_mod_write_half(foe + 684u, (uint16_t)its);
    if (!over || g_tj_pass) ww(DEAD_STEPS, over ? steps : 0u);
    return 1;
}
/* (view, state, health of the first, of the second): the texts at the start and
 * at the end; called at each view, it shows both views' at the first. Here one
 * end for all, a loser and a winner, and the word is chosen as it is drawn */
static int result_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    int win;
    if (!s_m.on || !match_over(&win)) return 0;
    cpu->gpr[6] = 0u;
    cpu->gpr[7] = win < 0 ? 0u : 1000u;
    return 0;
}
/* (x, y, word, ..., 28(sp): 1 the result): a word over the whole picture */
static int word_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const int whose = g_tj_word_view >= 0 ? g_tj_word_view : (int32_t)cpu->gpr[5] > 100;
    g_tj_word_view = -1;
    if (!s_m.on) return 0;
    if (rw(cpu->gpr[29] + 28u) != 1u) return g_tj_pass;      /* the start's: once */
    int win, x0 = 0, x1 = 511, dx = 0;
    if (!match_over(&win)) return 0;
    const int view = whose + 2 * g_tj_pass, x = (int16_t)cpu->gpr[4];
    if (view >= tj_players()) return 1;
    const int part = tile(view, &x0, &x1, &dx);
    const int own = tj_online_view();
    if (own >= 0 && tj_players() > 2) cpu->gpr[5] = view == own ? 95u : 400u;       /* the view alone, in the middle */
    else if (part && (x + dx < x0 + 40 || x + dx > x1 - 40)) {   /* it comes from the sides: not over the others */
        if (!tj_online_playing()) return 1;
        cpu->gpr[5] = 400u;                                      /* the game does the same on every PC */
    } else if (tj_players() > 2) cpu->gpr[5] = g_tj_pass ? 150u : 40u;
    cpu->gpr[4] = (uint32_t)(x + dx);
    if (win >= 0) cpu->gpr[6] = won(view, win) ? WORD_WIN : WORD_WIN + 1u;
    return 0;
}
static int end_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    static int in;
    if (in || !s_m.on) return 0;
    int win;
    if (!match_over(&win)) { if (g_tj_half == 1) return 0; cpu->gpr[2] = 0; return 1; }
    const int a = rs(JERRY + 684u), b = rs(TOM + 684u);
    const uint32_t arg[2] = {JERRY, TOM};
    psx_mod_write_half(TOM + 684u, 0);
    tj_busy(&in, 1, 0);
    const int ok = tj_call(cpu, FN_END, arg, 2);
    in = 0;
    if (!ok) return 1;
    psx_mod_write_half(JERRY + 684u, (uint16_t)a);
    psx_mod_write_half(TOM + 684u, (uint16_t)b);
    cpu->gpr[2] = g_tj_ret;
    return 1;
}
/* the circle that closes on the winner; what follows compares the first two's
 * health for the side that won */
static int close_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    int win;
    if (!s_m.on || (cpu->gpr[31] & 0x1FFFFFFFu) < 0x3D810u || (cpu->gpr[31] & 0x1FFFFFFFu) > 0x3D8D0u) return 0;
    (void)match_over(&win);
    const int jerry = win >= 0 && rb(tj_actor(win) + 237u) == 190u;
    psx_mod_write_half(JERRY + 684u, win >= 0 && jerry ? 1000u : 0u);
    psx_mod_write_half(TOM + 684u, win >= 0 && !jerry ? 1000u : 0u);
    for (int i = 0; i < 2; ++i) { psx_mod_write_half(tj_actor(i) + 308u, 256); psx_mod_write_half(tj_actor(i) + 310u, 60); }
    return 0;
}

/* ---- made and unmade ------------------------------------------------------------------ */
static int made_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_PLAYERS_MADE) return 0;
    s_m.on = 0;
    g_tj_pass = 0;
    if (!tj_four_wanted()) { tj_free_places(2); return 0; }
    for (uint32_t a = EXTRA(2); a < EXTRA_OT; a += 4u) ww(a, 0);
    s_m.on = 1;
    memset(s_m.goals, 0, sizeof s_m.goals);
    memset(s_out, 0, sizeof s_out);
    s_m.pack[1] = pack_of(1);
    static const int k_x[2][4] = {{-400, 200}, {-400, -130, 140, 410}};
    for (int i = 2; i < g_tj_four.n; ++i) {
        const uint32_t a = EXTRA(i), room = rb((i & 1 ? TOM : JERRY) + 692u);
        const uint32_t clear[2] = {a, 0}, make[2] = {a, (uint32_t)tj_four_kind(i)}, enter[2] = {room, a}, one[1] = {room}, self[1] = {a};
        psx_mod_write_byte(a + 692u, (uint8_t)room);
        if (!tj_call(cpu, 0x8003FBB0u, clear, 2) || !tj_call(cpu, 0x800418A0u, make, 2) || !tj_call(cpu, FN_ENTER, enter, 2) ||
            !tj_call(cpu, 0x8004FA9Cu, one, 1)) return 1;
        ww(a + 216u, g_tj_ret);
        s_m.pack[i] = pack_of(i);
        if (!tj_call(cpu, 0x80058DA4u, self, 1)) return 1;
        const uint32_t p = EXTRA_PAD(i);
        ww(a + 668u, p); ww(a + 672u, p + 8u); ww(a + 676u, p + 12u); ww(a + 680u, p + 16u);
        psx_mod_write_half(p + 4u, 0x8080u);
        psx_mod_write_byte(a + 713u, 0);
    }
    /* side by side; from a level's own starting places, beside the first two */
    const int x0 = rs(JERRY), x1 = rs(TOM), own = (x0 != -400 && x0 != 200) || (x1 != -400 && x1 != 200);
    /* two of the same size start in the same place */
    const int same = iabs(x0 - x1) < 60 && iabs(rs(JERRY + 4u) - rs(TOM + 4u)) < 60, in = x0 > 0 ? -130 : 130;
    for (int i = 0; i < g_tj_four.n; ++i) {
        const uint32_t from = same ? JERRY : tj_actor(i & 1);
        if (!own) { psx_mod_write_half(tj_actor(i), (uint16_t)(int16_t)k_x[g_tj_four.n > 2][i]); continue; }
        if (i < 2 && !same) continue;
        const int by = same ? in * i : rs(from) > 0 ? -130 : 130, x = rs(from) + by;
        if (i > 1) for (uint32_t k = 2; k < 6u; k += 2u) psx_mod_write_half(tj_actor(i) + k, (uint16_t)rs(from + k));
        if (i) psx_mod_write_half(tj_actor(i), (uint16_t)(int16_t)x);
    }
    tj_free_places(g_tj_four.n);
    /* the packs as the game will give them back: the first two's */
    ww(PACK_TOM, s_m.pack[0]);
    ww(PACK_JERRY, s_m.pack[1]);
    if (g_tj_four.n > 2) {
        /* the texts as the game has just made them ready */
        uint32_t to = EXTRA_TEXTS;
        for (unsigned i = 0; i < sizeof k_texts / sizeof *k_texts; ++i) { copy(to, k_texts[i].at, 4u * k_texts[i].words); to += 4u * k_texts[i].words; }
        swap_in();
        for (uint32_t v = 0; (int)v + 2 < g_tj_four.n; ++v) {
            const uint32_t view[1] = {v};
            if (!tj_call(cpu, 0x8004AB10u, view, 1) || !tj_call(cpu, 0x80040944u, view, 1)) return 1;
        }
        swap_out();
    }
    fprintf(stdout, "TOMJERRY: a match with %d players%s\n", g_tj_four.n, tj_four_teams() ? ", in teams" : "");
    fflush(stdout);
    return 0;
}
static int free_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_m.on) return 0;
    for (int i = 2; i < tj_players(); ++i) {
        const uint32_t a = EXTRA(i), out[2] = {a, rb(a + 692u)};
        static const uint32_t k[] = {360u, 364u, 556u, 312u, 316u};
        const uint32_t o = rw(a + 704u);
        if (o) { const uint32_t arg[2] = {o, rw(o + 216u)}; if (!tj_call(cpu, 0x8005009Cu, arg, 2)) return 1; }
        if (!tj_call(cpu, 0x8004FF28u, out, 2)) return 1;
        for (unsigned j = 0; j <= sizeof k / sizeof *k; ++j) {
            const uint32_t block[1] = {j < sizeof k / sizeof *k ? rw(a + k[j]) : s_m.pack[i]};
            if (block[0] && !tj_call(cpu, 0x800146D0u, block, 1)) return 1;
        }
    }
    s_m.on = 0;
    return 0;
}

/* (): START pauses for the first two. The third's and fourth's is given to the
 * second's pad, which then is theirs until the game goes on (tomjerry_online.c) */
#define FN_PAUSE    0x8003E1C0u
#define EDGES       0x8003272Cu
#define BTN_START   0x0008u
int32_t g_tj_pauser;
static int32_t s_let_go;             /* its START came up: it is still down as the pause opens */
void tj_pauser_pad(PSXModPad* p) {
    if (p->buttons & BTN_START) s_let_go = 1;
    if (!s_let_go) p->buttons |= BTN_START;
}
static int pause_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    if (!s_m.on || g_tj_half == 1) return 0;
    g_tj_pauser = 0;
    tj_cast_paused(1, 1);
    for (int i = 2; i < tj_players() && !((rw(EDGES) | rw(EDGES + 4u)) & BTN_START); ++i) {
        if (!(rw(EXTRA_PAD(i) + 12u) & BTN_START)) continue;
        g_tj_pauser = i;
        s_let_go = 0;
        tj_cast_paused(1, i);
        ww(EDGES + 4u, BTN_START);
    }
    for (int i = 2; i < tj_players(); ++i) ww(EXTRA_PAD(i) + 12u, 0);
    return 0;
}

void tj_four_activate(void) {
    static int done;
    if (done++) return;
    tj_over_activate();
    tj_state_add_more(&g_tj_pauser, sizeof g_tj_pauser);
    tj_state_add_more(&s_let_go, sizeof s_let_go);
    const char* t = getenv("TJ4_TEST");      /* "n:a,b,c,d:teams" */
    if (t && *t) {
        s_test = 1;
        TjFour f = g_tj_four;
        if (sscanf(t, "%d:%d,%d,%d,%d:%d", &f.n, &f.pick[0], &f.pick[1], &f.pick[2], &f.pick[3], &f.teams) >= 1) {
            for (int i = 0; i < 4; ++i) { f.skin[i] = f.pick[i] / 10 % 7; f.pick[i] = f.pick[i] % 10 % 5; }      /* (tens: the costume) */
            g_tj_four = f;
        }
    }
    tj_state_add_more(&g_tj_four, sizeof g_tj_four);
    tj_state_add_more(&s_m, sizeof s_m);
    tj_state_add_more(s_owed, sizeof s_owed);
    tj_state_add_more(s_combo, sizeof s_combo);
    tj_state_add_more(s_out, sizeof s_out);
    tj_state_add_more(&g_tj_making, sizeof g_tj_making);
    tj_state_add_more(s_place_was, sizeof s_place_was);
    tj_state_add_more(&s_place_at, sizeof s_place_at);
    tj_state_add(s_small, sizeof s_small);
}

PSX_MOD_CONSTRUCTOR(tomjerry_four_register) {
    static const struct { uint32_t at; PSXModFunctionFilterCallback fn; } k[] = {
        {FN_PLAYERS_MADE, made_filter}, {FN_WHO, who_filter}, {FN_BY_KIND, kind_filter}, {FN_OTHER, other_filter}, {FN_ENTER, enter_filter},
        {FN_LIST_OUT, list_out_filter}, {FN_HIT, hit_filter}, {FN_HURT, hurt_filter}, {FN_DAMAGE, damage_filter}, {FN_PROTECT, protect_filter}, {FN_LINK, link_filter}, {FN_HUD, hud_filter},
        {FN_RESULT, result_filter}, {FN_END, end_filter}, {FN_FREE_ALL, free_filter}, {FN_CLOSE, close_filter}, {FN_STEP, step_filter},
        {FN_MARGIN, margin_filter}, {0x80049020u, word_filter}, {FN_GOAL_SHOW, show_filter}, {0x80049C38u, score_filter}, {0x80049EACu, score_filter}, {0x8004A0DCu, score_filter}, {0x800418A0u, make_filter}, {0x8003EC84u, view_filter}, {0x80040DC8u, camera_filter}, {FN_PAUSE, pause_filter}, {FN_BED, bed_filter}};
    for (unsigned i = 0; i < sizeof k / sizeof *k; ++i) (void)psx_mod_register_function_filter_plugin(PLUGIN, k[i].at, k[i].fn);
}
