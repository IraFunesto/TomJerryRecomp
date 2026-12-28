/* Tom and Jerry in House Trap: one button instead of two (own idea, not in the
 * original).
 *
 * Square, triangle and circle take what is in their place into the hand, and X then
 * throws it or puts it down. With these options the first button does both: X is
 * pressed for the player as soon as the thing is in the hand. Only the buttons
 * change, never the game's memory, so online each PC has its own choice. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#define PACKAGE    "tomjerry.widescreen"
#define EDGES      0x8003272Cu       /* what was just pressed on pad 1, pad 2 */
#define RUNNING    0x80067F0Cu
#define PAUSED     0x8006A69Cu       /* 1: the pause menu */
#define CROSS      0x4000u
#define CLASS_PUT  8u                /* of a thing's +232: X puts it down */
#define CLASS_THROW 16u
#define TRY_FOR    60                /* frames: who is in the middle of something cannot use anything yet */
#define HURT_FOR   12                /* frames after a blow before being free counts: online the fall is seen a little later */
#define USE_FOR    240               /* .. and once the thing is in the hand, to throw it or put it down */
#define AGAIN      14                /* frames the game may take to answer (online) */
#define EVERY      24                /* X again after so many (online the hand is seen some frames late) */

static uint32_t rw(uint32_t a) { return psx_mod_read_word(a); }
static uint32_t rh(uint32_t a) { return psx_mod_read_half(a); }

static struct { uint32_t was, kept; int want, left, t, got, since, health, hurt; } s_q[4];

static int s_again = AGAIN;

static int chosen(const char* id) {
    char v[16];
    return psx_mod_option_value(PACKAGE, "widescreen", id, v, sizeof v) && !strcmp(v, "one");
}
static uint32_t actor_of(int player) {
    if (player > 1) return tj_actor(player);
    for (int i = 0; i < 2; ++i) if (rw(tj_actor(i) + 676u) == EDGES + 4u * (uint32_t)player) return tj_actor(i);
    return 0;
}
/* (player, its buttons, active high): the buttons to give the game; once a frame */
static uint32_t quick(int player, uint32_t held) {
    static const uint32_t k_place[3] = {0x8000u, 0x1000u, 0x2000u};      /* square, triangle, circle */
    if (player < 0 || player > 3) return held;
    const uint32_t edge = held & ~s_q[player].was;
    s_q[player].was = held;
    s_q[player].kept &= held;                      /* hidden from the game until let go */
    const int throws = chosen("quick_throw"), puts = chosen("quick_trap");
    const uint32_t a = throws || puts ? actor_of(player) : 0u;
    if (a < 0x80000000u || rw(RUNNING) == 0u || rw(PAUSED) == 1u) {
        s_q[player].want = 0;
        s_q[player].hurt = 0;
        s_q[player].health = 0;
        return held & ~s_q[player].kept;
    }
    const uint32_t o = rw(a + 368u);
    const int in_hand = o >= 0x80000000u ? (int)rh(a + 372u) : -1;
    const uint32_t class = in_hand >= 0 ? rw(o + 232u) & 0x1FFu : 0u;
    const int use = (class == CLASS_THROW && throws) || (class == CLASS_PUT && puts);
    const int free_to = psx_mod_read_byte(a + 248u) == 1u;
    ++s_q[player].since;
    /* A blow, and what was wanted is forgotten; so is what is pressed until one is up
     * again. Otherwise the thing flew by itself as one got up, seconds later. */
    const int health = (int16_t)rh(a + 684u);
    if (health < s_q[player].health) s_q[player].hurt = HURT_FOR;
    else if (s_q[player].hurt > 1) --s_q[player].hurt;
    else if (free_to) s_q[player].hurt = 0;
    s_q[player].health = health;
    if (s_q[player].hurt) {
        s_q[player].want = 0;
        return held & ~s_q[player].kept;
    }
    for (int i = 0; i < 3; ++i) {
        if (!(edge & k_place[i]) || !rh(a + 374u + 2u * (uint32_t)i)) continue;
        /* Pressed again and again: the game must hear it once only, the second time puts the
         * thing back into its place. Once more if it did not answer at all. */
        const int again = s_q[player].want == i + 1 && (s_q[player].got || s_q[player].since < s_again);
        if (again || (in_hand == i && use)) s_q[player].kept |= k_place[i];
        else if (in_hand == i) continue;
        else s_q[player].since = 0;
        if (!s_q[player].got || s_q[player].want != i + 1) s_q[player].left = TRY_FOR;
        if (s_q[player].want == i + 1) continue;
        s_q[player].want = i + 1;
        s_q[player].t = s_q[player].got = 0;
    }
    if (s_q[player].want) {
        if (in_hand == s_q[player].want - 1) {
            if (!s_q[player].got) s_q[player].left = USE_FOR;
            s_q[player].got = 1;
            if (!use) s_q[player].want = 0;
            else if (!free_to) { s_q[player].t = 0; held &= ~CROSS; }      /* in the middle of something: as soon as it is over */
            else if (s_q[player].t++ % EVERY < 4) held |= CROSS;
            else held &= ~CROSS;
        } else if (s_q[player].got) s_q[player].want = 0;              /* gone from the hand: done */
        if (--s_q[player].left <= 0) s_q[player].want = 0;
    }
    return held & ~s_q[player].kept;
}

uint32_t tj_quick(int player, uint32_t held) {
    /* tests: the game hears the buttons so many frames late, as online; how long a press is not repeated */
    static int late = -1;
    static uint32_t line[4][32], n[4];
    if (late < 0) {
        const char *l = getenv("TJ_QUICK_LATE"), *a = getenv("TJ_QUICK_AGAIN");
        late = l ? atoi(l) & 31 : 0;
        if (a) s_again = atoi(a);
    }
    const uint32_t out = quick(player, held);
    if (!late || player < 0 || player > 3) return out;
    line[player][n[player] & 31u] = out;
    return line[player][(n[player]++ - (uint32_t)late) & 31u];
}

PSX_MOD_CONSTRUCTOR(tomjerry_quick_register) {
    psx_mod_option_live(PACKAGE, "widescreen", "quick_throw");
    psx_mod_option_live(PACKAGE, "widescreen", "quick_trap");
}
