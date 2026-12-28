/* Tom and Jerry in House Trap: what is drawn over a match from outside the game:
 * the black lines between the views and, online, the players' names (over the
 * heads or by the health bars, each PC's own choice) and in a view shown alone
 * the others' health.
 *
 * Each list gets a word (GP0 0x1E544Ann, psx_mod_set_list_draw) where these go; what
 * to draw is noted as the game builds the picture and drawn when the list is. The
 * game's memory is the same on every PC, whatever each one shows. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#define PLUGIN      "tomjerry.over"   /* its own: a plugin gets one filter for each address */
#define PACKAGE     "tomjerry.widescreen"
#define FN_HUD      0x8004A358u
#define FRAME_BUF   0x8006B700u
#define ENVS        0x8006B708u      /* 64 bytes, [buffer][view] */
#define HUD_LIST    0x8006B6E0u
#define MATRIX_PTR  0x800653F0u
#define WORDS       0x806F7600u      /* 8 bytes, [buffer][view], then the lines' two */
#define CALL        0x1E544A00u
#define LINES       0x80u
#define VIEW_IS     0x40u            /* + the only view shown on this PC + 1 (tomjerry_four.c, place) */
#define XY(x, y) ((uint32_t)(uint16_t)(int16_t)(y) << 16 | (uint16_t)(int16_t)(x))

void gpu_write_gp0(uint32_t val);

enum { AT_HEAD, AT_BAR, AT_NONE };
static struct {
    int names, players, me, hud_x, hud_y, hud_right;
    float lo, hi;
    struct { int on, x, y, health, out; uint32_t colour; char name[16]; } who[4];
} s_pic[2][4];
static struct { int base, players; } s_line[2];

static uint32_t rw(uint32_t a) { return psx_mod_read_word(a); }
static int rs(uint32_t a) { return (int16_t)psx_mod_read_half(a); }

static int names_where(void) {
    char v[16];
    if (!tj_online_playing()) return AT_NONE;
    if (!psx_mod_option_value(PACKAGE, "online", "player_names", v, sizeof v)) return AT_HEAD;
    return !strcmp(v, "bar") ? AT_BAR : !strcmp(v, "off") ? AT_NONE : AT_HEAD;
}

/* the health in percent, under its bar: each PC's own choice */
int tj_health_text(int health, char out[8]) {
    char v[16];
    const uint32_t level = psx_mod_read_byte(0x8006B101u);
    out[0] = 0;
    if (level == 5u || level == 10u || level == 15u) return 0;       /* (these have none) */
    if (!psx_mod_option_value(PACKAGE, "widescreen", "health_number", v, sizeof v) || strcmp(v, "on")) return 0;
    snprintf(out, 8, "%d%%", health <= 0 ? 0 : health >= 1000 ? 100 : (health + 9) / 10);    /* alive: never 0 */
    return 1;
}

int tj_names_shown(void) { return names_where() != AT_NONE; }

/* where the middle of an actor is on the screen, `up` above its feet */
int tj_over_head(struct CPUState* cpu, uint32_t a, int up, int* x, int* y) {
    const uint32_t m = rw(MATRIX_PTR) + 72u;
    const float h = (float)(uint16_t)cpu->gte_ctrl[26], ox = (float)(int32_t)cpu->gte_ctrl[24] / 65536.0f, oy = (float)(int32_t)cpu->gte_ctrl[25] / 65536.0f;
    const float p[3] = {(float)rs(a), (float)(rs(a + 2u) - up), (float)rs(a + 4u)};
    float c[3];
    for (uint32_t r = 0; r < 3u; ++r) {
        c[r] = (float)(int32_t)rw(m + 20u + 4u * r);
        for (uint32_t k = 0; k < 3u; ++k) c[r] += (float)rs(m + 6u * r + 2u * k) * p[k] / 4096.0f;
    }
    if (c[2] < h / 2.0f) return 0;
    *x = (int)(ox + c[0] * h / c[2]);
    *y = (int)(oy + c[1] * h / c[2]);
    return *x > -400 && *x < 900 && *y > -100 && *y < 400;
}

static void add(uint32_t entry, uint32_t at, uint32_t word) {
    psx_mod_write_word(at + 4u, word);
    psx_mod_write_word(at, (rw(entry) & 0xFFFFFFu) | 1u << 24);
    psx_mod_write_word(entry, at & 0xFFFFFFu);
}

/* (view): its health and icons; the matrix is still the view's */
static int hud_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const int four = tj_four_on(), view = four ? g_tj_hud_slot : (int)(cpu->gpr[4] & 1u);
    char number[8];
    if (view < 0 || (!tj_online_playing() && !tj_health_text(0, number))) return 0;
    const uint32_t buf = rw(FRAME_BUF) & 1u, me = tj_actor(view);
    const int n = tj_players(), swap = !four && tj_cast_swapped();
    s_pic[buf][view].names = names_where();
    s_pic[buf][view].players = n;
    s_pic[buf][view].me = view;
    tj_view_columns(&s_pic[buf][view].lo, &s_pic[buf][view].hi);
    s_pic[buf][view].lo += 4.0f; s_pic[buf][view].hi -= 4.0f;
    s_pic[buf][view].hud_x = rs(me + 416u);
    s_pic[buf][view].hud_y = rs(me + 418u);
    s_pic[buf][view].hud_right = s_pic[buf][view].hud_x >= 256;
    for (int i = 0; i < n; ++i) {
        const uint32_t a = tj_actor(i);
        const int tom = psx_mod_read_byte(a + 237u) != 190u;
        s_pic[buf][view].who[i].health = tj_health(i);
        s_pic[buf][view].who[i].colour = 0x00FFFFFFu;
        if (tj_four_teams()) s_pic[buf][view].who[i].colour = g_tj_colour[tom][0] | (uint32_t)g_tj_colour[tom][1] << 8 | (uint32_t)g_tj_colour[tom][2] << 16;
        s_pic[buf][view].who[i].name[0] = 0;
        if (tj_online_playing()) tj_online_name(i ^ swap, s_pic[buf][view].who[i].name, sizeof s_pic[buf][view].who[i].name);
        /* (the name goes when the body does) */
        s_pic[buf][view].who[i].on = (s_pic[buf][view].who[i].health > 0 || (n > 2 && !tj_gone(i))) && psx_mod_read_byte(a + 692u) == psx_mod_read_byte(me + 692u) && !tj_unseen(a) &&
            tj_over_head(cpu, a, tom ? 215 : 125, &s_pic[buf][view].who[i].x, &s_pic[buf][view].who[i].y);
    }
    add(rw(HUD_LIST) + 4u, WORDS + 8u * (4u * buf + (uint32_t)view), CALL | buf << 2 | (uint32_t)view);
    return 0;
}

/* the lines between the views, in front of what goes over everything: the word
 * goes between the packet `last` and what follows it (tomjerry_four.c) */
void tj_over_lines(uint32_t last) {
    const uint32_t buf = rw(FRAME_BUF) & 1u, at = WORDS + 64u + 8u * buf;
    s_line[buf].base = -1;
    for (uint32_t i = 1; i < 16u; ++i) {
        const uint32_t w = rw(ENVS + 128u * (buf ^ 1u) + 4u * i);
        if (w >> 24 == 0xE3u) { s_line[buf].base = (w >> 10 & 0x3FFu) >= 240u ? 240 : 0; break; }
    }
    s_line[buf].players = tj_players();
    psx_mod_set_area_pitch(240);
    psx_mod_set_hidden_line(119);                  /* the game's own, as wide as a 4:3 picture */
    add(last, at, CALL | LINES | buf);
}

static void tile(int x, int y, int w, int h, uint32_t colour) {
    gpu_write_gp0(0x60000000u | colour);
    gpu_write_gp0(XY(x, y));
    gpu_write_gp0(XY(w, h));
}
static void text(const char* t, int middle, int y, int w, int h, uint32_t colour, int lo, int hi) {
    const int n = (int)strlen(t) * w;
    int x = middle - n / 2;
    if (x + n > hi) x = hi - n;
    if (x < lo) x = lo;
    /* a dark line all round, and without teams the menus' yellow to orange:
     * plain white was lost on the walls */
    for (int k = 0; k < 9; ++k) if (k != 4) tj_letters(t, x + k % 3 - 1, y + k / 3 - 1, w, h, 0, 0);
    tj_letters(t, x, y, w, h, colour == 0xFFFFFFu ? 0x00F0F8u : colour, colour == 0xFFFFFFu ? 0x0070F8u : colour);
}

static void draw(int n) {
    if ((n & 0xC0) == (int)VIEW_IS) { tj_online_list_view((n & 7) - 1); return; }
    if (n & (int)LINES) {
        const int base = s_line[n & 1].base, players = s_line[n & 1].players;
        int x[4], y[4];
        if (base < 0) return;
        if (tj_top_draw(n & 1, base, tile, x, y)) {              /* the level from above */
            for (int i = 0; i < players && i < 4; ++i) {
                char name[32], number[8];
                if (x[i] < -900) continue;
                tj_online_name(i, name, 16);
                if (tj_health_text(tj_health(i), number)) { strcat(name, " "); strcat(name, number); }
                const int tom = psx_mod_read_byte(tj_actor(i) + 237u) != 190u;
                const uint32_t team = (uint32_t)g_tj_colour[tom][0] | (uint32_t)g_tj_colour[tom][1] << 8 | (uint32_t)g_tj_colour[tom][2] << 16;
                text(name, x[i], y[i] - 11, 8, 9, tj_four_teams() ? team : 0xFFFFFFu, -400, 912);
            }
            tj_watch_draw();
            tj_online_whole_picture(0);
            return;
        }
        if (tj_online_view() >= 0) {
            tj_online_whole_picture(1);
            gpu_write_gp0(0xE3000000u | (uint32_t)base << 10);
            gpu_write_gp0(0xE4000000u | (uint32_t)(base + 239) << 10 | 511u);
            gpu_write_gp0(0xE5000000u | (uint32_t)base << 11);
            tj_watch_draw();
            tj_online_whole_picture(0);
            return;
        }
        gpu_write_gp0(0xE3000000u | (uint32_t)base << 10);
        gpu_write_gp0(0xE4000000u | (uint32_t)(base + 239) << 10 | 511u);
        gpu_write_gp0(0xE5000000u | (uint32_t)base << 11);
        /* the rows over and under the views: the game never clears them, and the
         * menu's blue stayed there after a match begun anew */
        tile(-512, 0, 1023, 10, 0);
        tile(500, 0, 1023, 10, 0);
        tile(-512, 229, 1023, 11, 0);
        tile(500, 229, 1023, 11, 0);
        tile(-512, 118, 1023, 2, 0);
        tile(500, 118, 1023, 2, 0);
        if (players > 2) tile(254, 10, 3, players > 3 ? 219 : 109, 0);
        return;
    }
    const int view = n & 3;
    const int own = tj_online_view();
    if (own >= 0 && own != view) return;
    __typeof__(&s_pic[0][0]) p = &s_pic[n >> 2 & 1][view];
    const int lo = (int)p->lo + 3, hi = (int)p->hi - 3;
    /* the middle of the bar, and right under it (it is 46 wide from +11 of its frame at 32 or 400, down to 58) */
    const int x = tj_hud_x(p->hud_right ? 434 : 66) + (p->hud_right ? (int)p->hi - 511 : (int)p->lo) - 34;
    int y = tj_hud_y(61);
    char number[8];
    if (p->names == AT_HEAD) {
        for (int i = 0; i < p->players; ++i)
            if (p->who[i].on && p->who[i].x > lo - 24 && p->who[i].x < hi + 24) text(p->who[i].name, p->who[i].x, p->who[i].y - 11, 9, 10, p->who[i].colour, lo, hi);
    } else if (p->names == AT_BAR && !tj_out_on()) { text(p->who[view].name, x + 34, y, 9, 10, p->who[view].colour, lo, hi); y += 11; }
    if (!tj_out_on() && tj_health_text(p->who[view].health, number)) { text(number, x + 34, y, 8, 8, 0xFFFFFFu, lo, hi); y += 10; }
    if (own < 0 || p->players < 3 || tj_out_on()) return;
    if (y == tj_hud_y(61)) y += 11;
    for (int i = 0, at = y + 3; i < p->players; ++i) {      /* the others' health */
        if (i == view) continue;
        const int full = 60, left = p->who[i].health > 0 ? p->who[i].health * full / 1000 : 0, bx = x + 34 - full / 2 < lo ? lo : x + 34 + full / 2 > hi ? hi - full : x + 34 - full / 2;
        char line[26];
        snprintf(line, sizeof line, "%s%s%s", p->who[i].name, tj_health_text(p->who[i].health, number) ? " " : "", number);
        text(line, bx + full / 2, at, 7, 7, p->who[i].colour, lo, hi);
        tile(bx - 1, at + 8, full + 2, 5, 0);
        tile(bx, at + 9, full, 3, 0x202060u);
        if (left) tile(bx, at + 9, left, 3, 0x20C820u);
        at += 16;
    }
}

void tj_over_activate(void) { psx_mod_set_list_draw(draw); }

/* ---- made invisible ------------------------------------------------------------
 * The power-up sets +700 of who picks it for 600 steps. Only the views of the others
 * do not draw it (its own shows it half transparent), but the game still drew its
 * shadow there. */
#define FN_VIEW_CAMERA 0x80040DC8u   /* (view) */
#define FN_SHADOW      0x80052874u   /* (shadow), its owner at +240 */
#define FN_TOUCH       0x8004428Cu   /* (a, b, room) */
static int s_seen_by;
int tj_unseen(uint32_t actor) { return psx_mod_read_byte(actor + 700u) == 1u; }
int tj_shadow_hidden(uint32_t shadow) {
    const uint32_t o = rw(shadow + 240u);
    if (o && tj_gone(tj_actor_slot(o))) return 1;
    return o && tj_actor_slot(o) >= 0 && tj_unseen(o) && o != rw(0x8006CA20u + 4u * (uint32_t)s_seen_by);
}
static int seen_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (cpu->gpr[4] < 2u) s_seen_by = (int)cpu->gpr[4];
    return 0;
}
static int shadow_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    return tj_shadow_hidden(cpu->gpr[4]);
}
/* While it lasts every step also writes 1 in +236, and what is swung, fired or blown up
 * passes through who has that 1: it is hit like anybody else. */
static int touch_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    for (uint32_t k = 4; k < 6u; ++k)
        if (tj_actor_slot(cpu->gpr[k]) >= 0 && tj_unseen(cpu->gpr[k]) && psx_mod_read_byte(cpu->gpr[k] + 236u) == 1u) psx_mod_write_byte(cpu->gpr[k] + 236u, 0);
    return 0;
}

/* ---- the menu's pages stay -----------------------------------------------------
 * Every picture of the menu takes one from a counter of 1800, and the page shown goes
 * back when it is over. Only the first list keeps it, for the demo, and only when
 * the option asks for the demo. */
#define FN_MENU_FRAME 0x800432A8u
#define MENU_PAGE     0x80052E44u
#define FN_VSYNC      0x8001E63Cu   /* (0): until the next VBlank */
#define DEMO_IN       0x80052E48u
static int demo_wanted(void) {
    char v[16];
    return psx_mod_option_value("tomjerry.widescreen", "widescreen", "menu_demo", v, sizeof v) && !strcmp(v, "on");
}
static int menu_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (rw(FN_MENU_FRAME + 0x3Cu) != 0x8C422E48u) return 0;    /* another overlay */
    if (tj_start_still()) {
        /* The menu goes on when all the PCs are there. The call is made again after the next
         * VBlank, what was drawn last stays: left out, the menu went round many times a picture,
         * each time clearing its panel and writing on it, and the words trembled. */
        static const uint32_t zero[1] = {0};
        const uint32_t back = cpu->gpr[31];
        if (tj_call(cpu, FN_VSYNC, zero, 1)) cpu->gpr[31] = back - 8u;
        return 1;
    }
    g_tj_pauser = 0;                                           /* the match was left from its pause */
    if (rw(MENU_PAGE) != 0 || tj_online_page() || tj_settings_page() || tj_online_playing() || !demo_wanted()) psx_mod_write_word(DEMO_IN, 1800u);
    return 0;
}

PSX_MOD_CONSTRUCTOR(tomjerry_over_register) {
    psx_mod_option_live("tomjerry.widescreen", "widescreen", "menu_demo");
    psx_mod_option_hide("tomjerry.widescreen", "widescreen", "menu_demo", 1);     /* nothing to do with a match */
    psx_mod_option_live("tomjerry.widescreen", "widescreen", "health_number");
    psx_mod_option_live("tomjerry.widescreen", "widescreen", "hud_place");
    psx_mod_option_live("tomjerry.widescreen", "online", "player_names");
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_VIEW_CAMERA, seen_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_SHADOW, shadow_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_TOUCH, touch_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_MENU_FRAME, menu_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_HUD, hud_filter);
}
