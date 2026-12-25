/*
 * D-pad movement for Tom and Jerry in House Trap.
 *
 * With a DualShock in analog mode the game moves the character with the left
 * stick only; the d-pad moves the menus but not the character. On a real PS1
 * the ANALOG button switched the pad to digital and the game then read the
 * d-pad. This policy does the switch by itself, per player: pressing the d-pad
 * presents the pad as digital, moving the stick presents it as analog again.
 * With neither in use the pad keeps the last mode, so a character does not
 * change control scheme while standing still.
 */
#include "mod_plugins.h"

#define PAD_PLAYERS 4   /* the game's MAX_PLAYERS */

static uint32_t s_mode[PAD_PLAYERS] = {PSX_MOD_CONTROLLER_ANALOG, PSX_MOD_CONTROLLER_ANALOG, PSX_MOD_CONTROLLER_ANALOG, PSX_MOD_CONTROLLER_ANALOG};

static int off(uint32_t axis) { return axis < 56u || axis > 200u; }

static uint32_t pad_policy(const PSXModControllerInput* in) {
    const uint32_t slot = in->sio_slot < PAD_PLAYERS ? in->sio_slot : 0;
    /* a pad the launcher sets as digital stays digital */
    if (in->configured_mode == PSX_MOD_CONTROLLER_DIGITAL) return PSX_MOD_CONTROLLER_DIGITAL;
    if (in->dpad_active) s_mode[slot] = PSX_MOD_CONTROLLER_DIGITAL;
    /* (the right stick and its click, the emotes, exist on an analog pad only) */
    else if (in->stick_active || off(in->rx) || off(in->ry) || !(in->buttons & 0x0004u)) s_mode[slot] = PSX_MOD_CONTROLLER_ANALOG;
    return s_mode[slot];
}

static void pad_activate(void) {
    for (uint32_t p = 0; p < PAD_PLAYERS; ++p)
        (void)psx_mod_set_controller_presentation_policy(p, pad_policy, PSX_MOD_CONTROLLER_ANALOG, 1);
}

PSX_MOD_CONSTRUCTOR(tomjerry_pad_register) {
    (void)psx_mod_register_activation_plugin("tomjerry.pad", pad_activate);
}
