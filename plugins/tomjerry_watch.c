/* Tom and Jerry in House Trap: who is out of an online match watches the others.
 *
 * L1 and R1 go through the players still in it; Triangle shows the whole level from above
 * instead (tomjerry_top.h draws it), and back. From above the same two buttons take the
 * camera to a player's room, and along with them, or back to all of it; the stick moves it
 * by hand, L2 and R2 are further and closer. All of it is this PC's alone: nothing of it is
 * in the game's memory, and the buttons it takes never leave. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mod_plugins.h"
#include "tomjerry_state.h"

#define LANGUAGE 0x80032620u        /* EN FR DE ES IT NL DA */
#define L2 0x0100u
#define R2 0x0200u
#define L1 0x0400u
#define R1 0x0800u
#define TRIANGLE 0x1000u
#define CROSS_KEYS 0x00F0u          /* up 10, right 20, down 40, left 80 */

enum { NOBODY = -1, ALL = 4 };
static int s_who = NOBODY, s_aim = ALL, s_top, s_own, s_shown;   /* s_aim: from above, ALL: all of it; s_shown: the line with the buttons is on */

static int watching_allowed(int own) {
    return tj_online_playing() && tj_match_shown() && tj_four_on() && tj_players() > 2 && tj_out(own);
}
static int plays(int i) { return i >= 0 && i < tj_players() && !tj_gone(i) && !tj_online_lost(i); }
static int can_show(int who, int own) { return tj_online_split() ? who == own : plays(who); }
static int can_aim(int who) { return who == ALL || plays(who); }
/* the next one that way */
static int next(int who, int own, int way) {
    for (int k = 0, at = who; k < ALL + 1; ++k) {
        at = (at + way + ALL + 1) % (ALL + 1);
        if (s_top ? can_aim(at) : at != ALL && can_show(at, own)) return at;
    }
    return s_top ? ALL : own;
}

/* test (TJ_WATCH_TEST: frames a step): somebody trying it all out */
static uint32_t test_buttons(PSXModPad* pad, int every) {
    static const uint8_t k[] = {1, 1, 2, 0, 1, 3, 1, 1, 4, 5, 6, 1, 1, 2};
    static int n;
    const int step = n / every % (int)sizeof k, in = n % every;
    ++n;
    switch (k[step]) {
        case 1: return in < 3 ? R1 : 0;
        case 2: return in < 3 ? TRIANGLE : 0;
        case 3: return in < 30 ? R2 : 0;
        case 4: return in < 60 ? L2 : 0;
        case 5: return in < 60 ? 0x20u : 0;
        case 6: if (in < 60) { pad->analog = 1; pad->rx = 255; } return 0;
    }
    return 0;
}

/* once a frame: this PC's pad, before anything else sees it */
void tj_watch_pad(int own, PSXModPad* pad) {
    static uint32_t was;
    static int test = -1;
    s_own = own;
    if (!watching_allowed(own)) { s_who = NOBODY; s_top = 0; s_shown = 0; was = 0xFFFFu; return; }
    if (s_who == NOBODY) s_who = own;
    if (!can_show(s_who, own)) { const int top = s_top; s_top = 0; s_who = next(s_who, own, 1); s_top = top; }
    if (s_top && !can_aim(s_aim)) { s_aim = ALL; tj_top_aim(-1); }
    s_shown = !tj_match_paused();
    if (!s_shown) return;
    uint32_t held = (uint16_t)~pad->buttons;
    if (test < 0) test = getenv("TJ_WATCH_TEST") ? atoi(getenv("TJ_WATCH_TEST")) : 0;
    if (test > 0) held = test_buttons(pad, test);
    const uint32_t now = held & ~was;
    was = held;
    if ((now & TRIANGLE) && tj_top_possible()) {
        s_top ^= 1;
        if (s_top) { s_aim = ALL; tj_top_begin(); }
    }
    if (now & (L1 | R1)) {
        const int way = now & R1 ? 1 : -1;
        if (s_top) { s_aim = next(s_aim, own, way); tj_top_aim(s_aim == ALL ? -1 : s_aim); }
        else s_who = next(s_who, own, way);
    }
    uint32_t taken = L1 | R1 | TRIANGLE;
    if (s_top) {
        float x = (float)(!!(held & 0x20u) - !!(held & 0x80u)), z = (float)(!!(held & 0x10u) - !!(held & 0x40u)), turn = 0, tilt = 0;
        if (pad->analog) {
            const float a[4] = {(float)(pad->lx - 128) / 127.0f, (float)(pad->ly - 128) / 127.0f, (float)(pad->rx - 128) / 127.0f, (float)(pad->ry - 128) / 127.0f};
            if (a[0] > 0.2f || a[0] < -0.2f) x = a[0];
            if (a[1] > 0.2f || a[1] < -0.2f) z = -a[1];
            if (a[2] > 0.25f || a[2] < -0.25f) turn = a[2];
            if (a[3] > 0.25f || a[3] < -0.25f) tilt = a[3];
        }
        tj_top_move(x, z, turn, tilt, (float)(!!(held & L2) - !!(held & R2)));
        taken |= L2 | R2 | CROSS_KEYS;
        pad->lx = pad->ly = pad->rx = pad->ry = 0x80u;
    }
    pad->buttons |= (uint16_t)taken;
}
/* A picture is made over more than one frame of the pad: what is shown changes with the next one,
 * or the views made before the change and those after it would each count on the other */
static int s_picture;
void tj_watch_picture(void) { s_picture = s_top; tj_online_picture(); }
/* A rollback goes on from the middle of a picture: with what was being shown then. (Else its
 * first views were left out for one player and its list shown as another's: black.) */
PSX_MOD_CONSTRUCTOR(tomjerry_watch_register) { tj_state_add_local(&s_picture, sizeof s_picture, NULL, NULL); }
/* the view to show on this PC */
int tj_watch_view(int own) { return s_who >= 0 ? s_who : own; }
int tj_watch_top(void) {
    static int test = -1;                /* test: from above, whatever is played */
    if (test < 0) test = getenv("TJ_TOP_TEST") != NULL;
    return s_picture || test;
}

static void line(const char* t, int y, int w, int h) {
    const int x = 256 - (int)strlen(t) * w / 2;
    for (int k = 0; k < 9; ++k) if (k != 4) tj_letters(t, x + k % 3 - 1, y + k / 3 - 1, w, h, 0, 0);
    tj_letters(t, x, y, w, h, 0x00F0F8u, 0x0070F8u);
}
/* over everything else of the match, in the picture of 240 rows */
void tj_watch_draw(void) {
    if (!s_shown || s_who < 0 || tj_match_paused()) return;
    static const char* const k_say[7][5] = {     /* EN FR DE ES IT NL DA; the last: Triangle on a PlayStation pad */
        {"YOUR PLACE", "WHOLE LEVEL", "FROM ABOVE", "NORMAL VIEW", "TRIANGLE"}, {"TA PLACE", "TOUT LE NIVEAU", "VUE DE HAUT", "VUE NORMALE", "TRIANGLE"},
        {"DEIN PLATZ", "GANZES LEVEL", "VON OBEN", "NORMAL", "DREIECK"}, {"TU SITIO", "TODO EL NIVEL", "DESDE ARRIBA", "VISTA NORMAL", "TRIANGULO"},
        {"IL TUO POSTO", "TUTTA LA CASA", "DALL'ALTO", "VISUALE NORMALE", "TRIANGOLO"}, {"JOUW PLEK", "HEEL HET LEVEL", "VAN BOVEN", "NORMAAL", "DRIEHOEK"},
        {"DIN PLADS", "HELE BANEN", "OPPEFRA", "NORMAL", "TREKANT"}};
    const uint32_t lang = psx_mod_read_word(LANGUAGE);
    const char* const* say = k_say[lang < 7u ? lang : 0u];
    const int at = s_top ? s_aim : s_who;
    char who[24], t[96], button[16];
    if (at == ALL) snprintf(who, sizeof who, "%s", say[1]);
    else if (at == s_own) snprintf(who, sizeof who, "%s", say[0]);
    else tj_online_name(at, who, sizeof who);
    if (tj_button_letter(2)) snprintf(button, sizeof button, "%c", tj_button_letter(2)); else snprintf(button, sizeof button, "%s", say[4]);
    if (!s_top) {                          /* one line, on the board at the view's foot */
        if (tj_online_split()) snprintf(t, sizeof t, "%s: %s", button, say[2]);
        else snprintf(t, sizeof t, "%s  %s  %s    %s: %s", tj_shoulder_name(0), who, tj_shoulder_name(1), button, say[2]);
        line(t, tj_online_split() ? 228 : 163, 8, 9);
        return;
    }
    snprintf(t, sizeof t, "%s  %s  %s", tj_shoulder_name(0), who, tj_shoulder_name(1));
    line(t, 201, 11, 11);
    snprintf(t, sizeof t, "%s: %s   %s: ZOOM", button, say[3], tj_button_letter(2) == 'Y' ? "LT RT" : tj_button_letter(2) == 'X' ? "ZL ZR" : "L2 R2");
    line(t, 216, 7, 9);
}
