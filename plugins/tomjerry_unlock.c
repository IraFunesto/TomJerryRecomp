/* Tom and Jerry in House Trap: every level open in the book, and the game's
 * hidden pause-menu entries.
 *
 * The level book (FRONTEND.OVL, 0x8004A194) opens on the page of the highest
 * level reached (0x8003262C, 0..14) and lets the player pick any level up to
 * it. The game has two pad cheats, checked once as the book opens:
 *
 *   CHEAT CODE 1   L2 + R2 held
 *   CHEAT CODE 2   Left + L1 + R2 + Circle held
 *
 * Either sets a flag (0x80032618) that raises the highest level to 14 (all 15
 * levels) and, in the game (GAME.OVL), adds entries to the pause menu: level
 * number, health of player 1 and of player 2, and a sound-effect test. The
 * check reads the pad right after the book clears it, so it only sees the
 * buttons when a VBlank falls in between -- in the recompilation it never does.
 *
 * "unlock-levels" does what the cheat does to the book, at the same point
 * (after the opening page is chosen, so the book still opens on the player's
 * own progress), without the flag. "pause-menu" sets the flag itself. */

#include <stdint.h>
#include <stdio.h>

#include "cpu_state.h"
#include "mod_plugins.h"

#define CHEAT_FLAG     0x80032618u
#define HIGHEST_LEVEL  0x8003262Cu
#define LAST_LEVEL     14u
#define FN_BOOK_CALL   0x80042750u   /* called by the book just before the cheat check */
#define BOOK_RETURN    0x8004A374u
#define BOOK_JAL_AT    0x8004A36Cu
#define BOOK_JAL       0x0C0109D4u   /* jal 0x80042750: FRONTEND.OVL is loaded */

static int unlock_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (cpu->gpr[31] == BOOK_RETURN && psx_mod_read_word(BOOK_JAL_AT) == BOOK_JAL &&
        psx_mod_read_word(HIGHEST_LEVEL) < LAST_LEVEL)
        psx_mod_write_word(HIGHEST_LEVEL, LAST_LEVEL);
    return 0;
}

static void unlock_activate(void) {
    fprintf(stdout, "TOMJERRY: all levels open in the book\n");
}

static void pause_menu_vblank(void) {
    if (psx_mod_read_word(CHEAT_FLAG) != 1u) psx_mod_write_word(CHEAT_FLAG, 1u);
}

static void pause_menu_activate(void) {
    fprintf(stdout, "TOMJERRY: hidden pause-menu entries on\n");
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_unlock_plugin) {
    (void)psx_mod_register_activation_plugin("tomjerry.unlock", unlock_activate);
    (void)psx_mod_register_function_filter_plugin("tomjerry.unlock", FN_BOOK_CALL, unlock_filter);
    (void)psx_mod_register_activation_plugin("tomjerry.pausemenu", pause_menu_activate);
    (void)psx_mod_register_vblank_plugin("tomjerry.pausemenu", pause_menu_vblank);
}
