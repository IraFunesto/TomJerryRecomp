/* Tom and Jerry in House Trap: the match waits for everybody (own idea, not in the
 * original).
 *
 * The first time a room, its furniture or its textures are seen they have to be made
 * ready for the graphics card. That used to happen in the first moments of a match,
 * and online everybody stood still for the slowest PC. Now all of the level is made
 * ready while LOADING is shown, with a percentage, and the match starts when X is
 * pressed there; online by the host.
 *
 * The wait is part of the game that every PC plays alike. It is at the last call of the
 * players' set-up: the level is in the memory, the picture still LOADING's. The call is
 * left out and returns to where it was made, so the game makes it again, once a frame:
 * no hook stays open meanwhile, and a rollback finds its way. It ends by the buttons,
 * which are the same everywhere. Online each PC says in them how far it is
 * (tj_ready_pad: nothing else reads the buttons while LOADING is shown), so all see the
 * same percentages at the same instant, and X counts once everybody has everything. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#define PLUGIN     "tomjerry.over"   /* one that is always there, none of its functions are used here */
#define FN_MATCH   0x8004DD30u       /* the players are made */
#define RA_MATCH   0x80041638u
#define JAL_MATCH  0x80041630u       /* ... where it is called */
#define FN_VSYNC   0x8001E63Cu       /* (0): until the next VBlank */
#define FN_PADS    0x8003D9B4u       /* the match loop starts here */
#define DEMO       0x8003263Eu
#define LOOP_END   0x800653B4u
#define CROSS      0x4000u
/* online, this PC's buttons while it waits: both sticks pressed (so that what was held
 * before is not taken for it), the percentage, whether all is there */
#define MARK       0x0006u
#define PERCENT(b) ((b) >> 4 & 127u)
#define ALL_THERE  0x0800u
#define EVERY      8                 /* frames: every change is one the others had guessed wrong */

enum { NONE, HOLD, DONE };
static struct { int32_t phase; uint32_t up, pressed, ready; uint8_t percent[4]; } s_h;     /* the game's: the same on every PC */
static int s_ready, s_free, s_percent, s_late;                  /* this PC's; late: frames more, for tests (TJ_READY_LATE) */

extern int psx_modrb_resimulating(void);
extern uint16_t sio_get_pad_buttons_slot(int slot);

int tj_ready_holding(void) { return s_h.phase == HOLD; }
/* the match's players: tomjerry_four.c does not count them yet */
int tj_ready_players(void) { return tj_four_wanted() ? g_tj_four.n : 2; }
static int all_ready(void) {
    if (!tj_online_playing()) return s_ready;
    for (int i = 0; i < tj_ready_players(); ++i) if (!(s_h.ready >> i & 1u) && !tj_online_lost(i)) return 0;
    return 1;
}
int tj_ready_shown(TjReady* o) {
    const int online = tj_online_playing();
    o->all = all_ready();
    o->pressed = s_h.pressed;
    for (int i = 0; i < 4; ++i) o->percent[i] = !online ? (s_ready ? 100 : s_percent) : s_h.ready >> i & 1u ? 100 : s_h.percent[i];
    return s_h.phase == HOLD;
}
uint32_t tj_ready_pad(uint32_t held) {
    static int said, wait;
    if (s_h.phase != HOLD) { said = wait = 0; return held; }
    if (!all_ready()) s_free = 0; else if (!(held & CROSS)) s_free = 1;
    if (wait > 0) --wait; else if (said != s_percent) { said = s_percent; wait = EVERY; }
    return MARK | (uint32_t)said << 4 | (s_ready ? ALL_THERE : 0u) | (s_free ? held & CROSS : 0u);
}

static void prepare(void) {
    int done = 0, all = 1;
    if (s_ready || psx_modrb_resimulating()) return;
    if (tj_rooms_prepare(0, &done, &all) && --s_late < 0) s_ready = 1;
    s_percent = all > 0 ? done * 99 / all : 99;
}
static uint32_t buttons(int i) {
    return i < 2 ? (uint16_t)~sio_get_pad_buttons_slot(i) : tj_four_buttons(i);
}
static int all_pressed(void) {
    /* online the first player's X, the host's, is enough */
    return tj_online_playing() ? (s_h.pressed & 1u) || tj_online_lost(0) : s_h.pressed != 0;
}

/* for every filter of FN_MATCH, before anything else; 1: not yet */
int tj_ready_wait(struct CPUState* cpu) {
    static int off = -1;
    static const uint32_t zero[1] = {0};
    if ((cpu->gpr[31] | 0x80000000u) != RA_MATCH || s_h.phase == DONE) return 0;
    if (s_h.phase == NONE) {
        if (off < 0) { const char* v = getenv("TJ_READY"); off = v && *v == '0'; }     /* test: as before */
        s_h.phase = off || !tj_big_memory() || psx_mod_read_half(DEMO) == 1u ? DONE : HOLD;
        s_h.up = s_h.pressed = s_h.ready = 0;
        memset(s_h.percent, 0, sizeof s_h.percent);
        s_ready = s_free = s_percent = 0;
        s_late = getenv("TJ_READY_LATE") ? atoi(getenv("TJ_READY_LATE")) : 0;
        (void)tj_rooms_prepare(1, NULL, NULL);
        if (s_h.phase == DONE) return 0;
    }
    prepare();
    const int online = tj_online_playing(), all = all_ready();
    for (int i = 0; i < 4; ++i) {
        const uint32_t bit = 1u << i, b = buttons(i);
        if (online && (b & MARK) != MARK) continue;
        if (online) {
            s_h.percent[i] = (uint8_t)(PERCENT(b) > 99u ? 99u : PERCENT(b));
            if (b & ALL_THERE) s_h.ready |= bit;
        }
        if (!all) continue;
        if (!(b & CROSS)) s_h.up |= bit; else if (s_h.up & bit) s_h.pressed |= bit;
    }
    if (all_pressed()) { s_h.phase = DONE; return 0; }
    if (tj_call(cpu, FN_VSYNC, zero, 1)) cpu->gpr[31] = JAL_MATCH;
    return 1;
}

static int match_filter(struct CPUState* cpu, uint32_t address) { (void)address; return tj_ready_wait(cpu); }
static int pads_filter(struct CPUState* cpu, uint32_t address) { (void)cpu; (void)address; s_h.phase = NONE; return 0; }

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_ready_plugin) {
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_MATCH, match_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_PADS, pads_filter);
    tj_state_add_more(&s_h, sizeof s_h);
}
