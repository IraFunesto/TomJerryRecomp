/* The pad's buttons in the HUD and the menus, as the player's own pad has them.
 *
 * The option is each PC's own, and the game's memory must stay the same on all of
 * them: the pictures are changed in video memory only, after the game has put its
 * sheet there. What is in their places is looked at first: the game's own picture
 * or one of ours, else another sheet is there and nothing is touched. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "gpu.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"
#include "tomjerry_buttons_build.h"

#define PLUGIN     "tomjerry.buttons"   /* its own: a plugin gets one filter for each address */
#define PACKAGE    "tomjerry.widescreen"
#define FN_HUD     0x8004A358u
#define FN_MENU    0x800432A8u       /* the menu's frame; another overlay has other code there */
#define MENU_CODE  0x8C422E48u

extern const char* tj_data_folder(void);
void gpu_write_gp0(uint32_t val);

typedef struct { uint16_t pal[16], row[BT_H][8]; } Pic;
/* {picture's x, y, its colours' x, y, button} */
static const int16_t k_game[][5] = {{576, 256, 576, 480, BT_CROSS}, {576, 276, 592, 480, BT_CIRCLE}, {576, 296, 608, 480, BT_TRIANGLE}, {576, 316, 624, 480, BT_SQUARE}};
static const int16_t k_menu[][5] = {{816, 447, 832, 485, BT_CROSS}, {824, 447, 848, 485, BT_SQUARE}, {838, 447, 864, 485, BT_CIRCLE},
                                    {868, 444, 880, 485, BT_TRIANGLE}, {876, 343, 896, 485, BT_SQUARE}};
static Pic s_ours[BT_STYLES][BT_BUTTONS], s_own[2][5];
static int s_ready;                  /* 1: made, -1: cannot be */

static int file_own(int menu) {
    char path[1100];
    snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/%s", tj_data_folder(), menu ? "FRONTEND/FEONE.BOT" : "GAME/ONE512.BOT");
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    const int left = menu ? 320 : 512, wide = 1024 - left, n = menu ? 5 : 4;
    uint16_t* d = malloc((size_t)wide * 512u);
    const int ok = d && fread(d, 2, (size_t)wide * 256u, f) == (size_t)wide * 256u;
    fclose(f);
    for (int i = 0; ok && i < n; ++i) {
        const int16_t* at = menu ? k_menu[i] : k_game[i];
        memcpy(s_own[menu][i].pal, d + (at[3] - 256) * wide + at[2] - left, 32);
        for (int j = 0; j < BT_H; ++j) memcpy(s_own[menu][i].row[j], d + (at[1] - 256 + j) * wide + at[0] - left, 16);
    }
    free(d);
    return ok;
}
static int ready(void) {
    if (s_ready) return s_ready > 0;
    s_ready = file_own(0) && file_own(1) ? 1 : -1;
    for (int s = 1; s < BT_STYLES; ++s) for (int b = 0; b < BT_BUTTONS; ++b) {
        static uint8_t px[BT_H][BT_W];
        Pic* p = &s_ours[s][b];
        bt_make(s, b, p->pal, px);
        for (int j = 0; j < BT_H; ++j) for (int i = 0; i < 8; ++i)
            p->row[j][i] = (uint16_t)(px[j][4 * i] | px[j][4 * i + 1] << 4 | px[j][4 * i + 2] << 8 | px[j][4 * i + 3] << 12);
    }
    return s_ready > 0;
}
static int style(void) {
    char v[16];
    if (!psx_mod_option_value(PACKAGE, "widescreen", "button_icons", v, sizeof v)) return BT_PLAYSTATION;
    if (!strcmp(v, "xbox")) return BT_XBOX;
    if (!strcmp(v, "switch")) return BT_SWITCH;
    if (strcmp(v, "auto")) return BT_PLAYSTATION;
    const int pad = psx_mod_pad_brand();
    return pad == 2 ? BT_XBOX : pad == 3 ? BT_SWITCH : BT_PLAYSTATION;
}
/* the letter of the button that the game calls `button` */
char tj_button_letter(int button) { return bt_letter(style(), button); }
const char* tj_shoulder_name(int right) {
    static const char* const k[BT_STYLES][2] = {{"L1", "R1"}, {"LB", "RB"}, {"L1", "R1"}};     /* a Switch pad says L and R: "L" alone was not understood */
    return k[style()][right != 0];
}

static int is_there(const uint16_t* v, const int16_t* at, const Pic* p) {
    if (memcmp(v + 1024 * at[3] + at[2], p->pal, 32)) return 0;
    for (int j = 0; j < BT_H; ++j) if (memcmp(v + 1024 * (at[1] + j) + at[0], p->row[j], 16)) return 0;
    return 1;
}
static void send(int x, int y, int w, int h, const uint16_t* d) {
    gpu_write_gp0(0xA0000000u);
    gpu_write_gp0((uint32_t)y << 16 | (uint32_t)x);
    gpu_write_gp0((uint32_t)h << 16 | (uint32_t)w);
    for (int i = 0; i < w * h; i += 2) gpu_write_gp0(d[i] | (uint32_t)d[i + 1] << 16);
}
static int s_changes;
int tj_button_pictures(void) { return s_changes; }
static void put(int menu) {
    if (!tj_data_folder()[0] || !ready()) return;
    const uint16_t* v = gpu_get_vram();
    const int want = style();
    for (int i = 0; i < (menu ? 5 : 4); ++i) {
        const int16_t* at = menu ? k_menu[i] : k_game[i];
        const Pic* to = want ? &s_ours[want][at[4]] : &s_own[menu][i];
        if (is_there(v, at, to)) continue;
        int known = is_there(v, at, &s_own[menu][i]);
        for (int s = 1; s < BT_STYLES && !known; ++s) known = is_there(v, at, &s_ours[s][at[4]]);
        if (!known) continue;
        ++s_changes;
        send(at[2], at[3], 16, 1, to->pal);
        send(at[0], at[1], 8, BT_H, to->row[0]);
    }
}
static int hud_filter(struct CPUState* cpu, uint32_t address) { (void)cpu; (void)address; put(0); return 0; }
static int menu_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    if (psx_mod_read_word(FN_MENU + 0x3Cu) == MENU_CODE) put(1);
    return 0;
}

PSX_MOD_CONSTRUCTOR(tomjerry_buttons_register) {
    psx_mod_option_live(PACKAGE, "widescreen", "button_icons");
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_HUD, hud_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_MENU, menu_filter);
}
