/*
 * Emotes for Tom and Jerry in House Trap.
 *
 * The right stick opens a wheel (tomjerry_outside.c draws it): up rejoices, right
 * dances, left waits bored, down is scared; what it points at is done when it is let
 * go. Its click is the character's voice, one after the other.
 *
 * The figures are the game's: its animations are scripts of 16 bit words
 * (command << 10 | value; an actor has its script at +256, the place in it at
 * +260). These are the scripts of the win, the dance, the waiting and the
 * fright without what belongs to those moments (sounds, being out of reach), and
 * they are played as animation 10, the one of who stands still for long: any
 * move ends them, nobody is safer or slower for making one.
 *
 * Everything is in the game's memory and comes from the game's pads, so online
 * all PCs see the same.
 */
#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#include <string.h>

#define PLUGIN      "tomjerry.emotes"
#define FN_STEP     0x80050150u     /* before the actors move */
#define FN_PLAY     0x80046EC8u     /* (actor, script, number) */
#define FN_SOUND    0x8003DE58u     /* (sound of the level) */
#define SOUND_TABLE 0x8006B0F8u     /* -> the level's sounds, by number; 81: it has none */
#define PAD_ONE     0x800332B0u     /* a player's stick as the game wants it, 6 bytes each */
#define RAW_PAD     0x800327D0u     /* what the controllers sent, 40 bytes each: ok, kind, buttons (2), right stick, left stick */
#define SCRIPTS     0x806F7C00u     /* [Jerry's, Tom's][4], 64 bytes each */
#define STILL       10u
#define BTN_R3      0x0004u

enum { E_WAIT, E_FRAME, E_FROM, E_TO, E_MODEL = 7, E_END, E_STOP = 18, E_EYES = 32 };
#define C(c, v) (uint16_t)((c) << 10 | (v))
/* 5, 2: a move or a blow ends it, standing still does not */
#define HEAD(m) C(E_MODEL, m), C(5, 2), C(6, 1), C(E_STOP, 0)
#define RUN(a, b) C(E_FROM, a), C(E_TO, b)
#define TWICE(...) __VA_ARGS__, __VA_ARGS__
static const uint16_t k_script[2][4][32] = {{
    {HEAD(1), C(E_WAIT, 1), RUN(187, 194), C(E_WAIT, 8), C(E_FRAME, 195), C(E_WAIT, 2), RUN(196, 199), C(E_WAIT, 10), C(E_FRAME, 200),
     C(E_WAIT, 1), RUN(201, 204), C(E_WAIT, 10), C(E_FRAME, 205), C(E_WAIT, 2), RUN(206, 207), C(E_END, 0)},
    {HEAD(2), C(E_EYES, 2), C(E_WAIT, 2), RUN(52, 71), C(E_FRAME, 52), RUN(52, 64), RUN(59, 71), C(E_FRAME, 52), RUN(52, 71), C(E_END, 0)},
    {HEAD(1), C(E_WAIT, 2), TWICE(TWICE(TWICE(RUN(171, 174)))), C(E_END, 0)},
    {HEAD(1), C(E_WAIT, 1), C(E_FRAME, 0), RUN(87, 96), C(E_WAIT, 6), C(E_FRAME, 97), C(E_WAIT, 1), RUN(98, 104), C(E_WAIT, 6), C(E_FRAME, 105),
     C(E_WAIT, 1), RUN(106, 109), C(E_END, 0)},
}, {
    {HEAD(2), C(E_EYES, 0), C(E_WAIT, 1), RUN(140, 147), C(E_WAIT, 10), C(E_FRAME, 148), C(E_WAIT, 1), RUN(149, 151), C(E_WAIT, 0), RUN(152, 166),
     C(E_WAIT, 1), RUN(167, 171), C(E_END, 0)},
    {HEAD(2), C(E_EYES, 5), C(E_WAIT, 3), RUN(37, 58), RUN(37, 54), C(E_FRAME, 53), C(E_FRAME, 52), C(E_FRAME, 53), C(E_FRAME, 54), RUN(55, 58), C(E_END, 0)},
    {HEAD(1), C(E_EYES, 3), C(E_WAIT, 2), TWICE(TWICE(TWICE(RUN(195, 197)))), C(E_END, 0)},
    {HEAD(1), C(E_EYES, 0), C(E_WAIT, 1), C(E_FRAME, 0), RUN(87, 90), C(E_WAIT, 10), C(E_FRAME, 91), C(E_WAIT, 2), RUN(92, 99), C(E_WAIT, 10),
     C(E_FRAME, 100), C(E_WAIT, 2), RUN(101, 105), C(E_END, 0)},
}};
/* the sounds the game chooses by who is hit */
static const uint8_t k_voice[2][3] = {{76, 69, 6}, {77, 10, 70}};

#define FN_HUSH     0x80015184u     /* (what FN_SOUND gave) */
static struct { uint8_t held[4], voice[4], open[4]; uint32_t last[4]; } s_emote;     /* the stick's direction + 1, or'ed 8: the click */

static uint32_t rw(uint32_t a) { return psx_mod_read_word(a); }
static uint32_t rb(uint32_t a) { return psx_mod_read_byte(a); }
int tj_wheel(int player) { return s_emote.open[player & 3] & 7 ? s_emote.open[player & 3] : 0; }

/* 0: middle, 1 up, 2 right, 3 down, 4 left; 8: the click, which the game leaves out of its own word */
static int right_stick(uint32_t pad, uint32_t held) {
    int click = held & BTN_R3 ? 8 : 0;
    uint32_t at = pad + 2u;                 /* players 3 and 4: tomjerry_four.c puts it there */
    if (pad == PAD_ONE || pad == PAD_ONE + 6u) {
        const uint32_t raw = RAW_PAD + (pad == PAD_ONE ? 0u : 40u);
        if (rb(raw) || rb(raw + 1u) >> 4 != 7u) return 0;       /* not there, or digital */
        at = raw + 4u;
        click = rb(raw + 2u) & BTN_R3 ? 0 : 8;
    }
    const int x = (int)rb(at) - 128, y = (int)rb(at + 1u) - 128, ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax < 72 && ay < 72) return click;
    return click | (ax > ay ? (x > 0 ? 2 : 4) : y < 0 ? 1 : 3);
}

/* Tom squashed to a concertina and bouncing twice: the only script that leaves how
 * long each picture stays (+250, and what is left of it: +251) to the one before
 * it. After a blow that is 2, after standing still it is 120 steps: flat on the
 * floor and nothing else. From its twelfth word on it has its own. */
#define SCRIPT_SPRING 0x8006774Cu
static void spring_step(void) {
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t a = tj_actor(i);
        if ((rw(a + 256u) | 0x80000000u) != SCRIPT_SPRING || (rw(a + 260u) & 0xFFFFu) >= 12u || rb(a + 250u) == 2u) continue;
        psx_mod_write_byte(a + 250u, 2u);
        psx_mod_write_byte(a + 251u, 2u);
    }
}

static int step_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!tj_big_memory() || g_tj_half == 2) return 0;
    spring_step();
    const int one = !tj_two_players();
    memset(s_emote.open, 0, sizeof s_emote.open);
    for (int i = 0; i < tj_players(); ++i) {
        const uint32_t a = tj_actor(i), pad = rw(a + 668u), kind = rb(a + 237u);
        if ((kind != 189u && kind != 190u) || pad < 0x80000000u || (one && pad != PAD_ONE)) continue;
        const int tom = kind == 189u, stick = right_stick(pad, rw(rw(a + 672u))), d = stick & 7, click = stick >> 3;
        const uint8_t was = s_emote.held[i];
        s_emote.held[i] = (uint8_t)stick;
        if ((int16_t)psx_mod_read_half(a + 684u) <= 0) continue;
        s_emote.open[i] = (uint8_t)stick;
        const int go = d ? 0 : was & 7;              /* let go: what it pointed at */
        const uint32_t doing = rb(a + 247u);
        /* a button: whatever it does may take the emote's place now */
        if (doing == STILL && (rw(rw(a + 676u)) & 0xF0F0u) && rw(a + 256u) - SCRIPTS < 512u) psx_mod_write_byte(a + 248u, 1);
        if (go && (doing == 0u || doing == 4u || doing == STILL) && rb(a + 236u) <= 1u) {
            const uint32_t at = SCRIPTS + 64u * (uint32_t)(4 * tom + go - 1), args[3] = {a, at, STILL};
            for (uint32_t w = 0; w < 32u; w += 2u)
                psx_mod_write_word(at + 2u * w, k_script[tom][go - 1][w] | (uint32_t)k_script[tom][go - 1][w + 1u] << 16);
            const uint8_t seen = (uint8_t)rb(a + 236u);
            if (!tj_call(cpu, FN_PLAY, args, 3)) return 1;
            psx_mod_write_byte(a + 236u, seen);          /* (who is invisible stays so) */
        }
        if (click && !(was & 8)) {
            const uint32_t table = rw(SOUND_TABLE);
            for (int n = 0; n < 3 && table >= 0x80000000u; ++n) {
                const uint32_t sound[1] = {k_voice[tom][s_emote.voice[i]++ % 3]}, k = rb(table + sound[0]);
                s_emote.voice[i] %= 3;
                if (!k || k >= 81u) continue;            /* not in this level */
                /* again and again: the one before stops, or the game soon has no voice left to give */
                if (s_emote.last[i] && !tj_call(cpu, FN_HUSH, &s_emote.last[i], 1)) return 1;
                if (!tj_call(cpu, FN_SOUND, sound, 1)) return 1;
                s_emote.last[i] = g_tj_ret;
                break;
            }
        }
    }
    return 0;
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_emote_plugin) {
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_STEP, step_filter);
    tj_state_add_more(&s_emote, sizeof s_emote);
}
