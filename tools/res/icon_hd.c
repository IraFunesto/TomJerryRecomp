/* icon_hd GRAPHICS_FOLDER OUT: the drawn faces for the high-definition pack
 * (tools/hd/make_hd.py): each as the game gets it (palette, pixels), then four
 * times the size, r, g, b, a: all of it for Quackers, Spike and Toodles, Uncle Pecos,
 * Peep and Tiny, whose faces are curves; for the costumes only the hat (the rest is upscaled).
 *   gcc -O2 -DTJ_PUBLIC -I plugins -I psxrecomp/runtime/include tools/res/icon_hd.c -o icon_hd -lm */
#include <stdio.h>
#include "tomjerry_outfit_build.h"
#include "tomjerry_more.h"
#include "tomjerry_icon_build.h"
#include "tomjerry_buttons_build.h"
#define K 4
const char* tj_data_folder(void) { return ""; }
int tj_online_session(void) { return 0; }
int tj_online_playing(void) { return 0; }
int tj_online_cast(void) { return 0; }
int psx_mod_native_supported(void) { return 1; }
static uint8_t* load(const char* dir, const char* name) {
    char p[1200]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE* f = fopen(p, "rb"); if (!f) { printf("no %s\n", p); exit(1); }
    fseek(f, 0, SEEK_END); const long n = ftell(f); rewind(f);
    uint8_t* d = calloc(1, (size_t)n + 16); if (fread(d, 1, (size_t)n, f) != (size_t)n) exit(1); fclose(f); return d;
}
static uint32_t s_big[CB_PIC * CB_PIC * CB_SS * CB_SS * K * K];
static float s_sum[CB_PIC * CB_PIC * K * K * 4];
static void big(const IcShape* s, int n, int w, int h, int frame, int large, IcPlace at) {
    at.ox *= K; at.oy *= K; at.sx *= K; at.sy *= K;
    /* the small ones' lines: as strong as they are there */
    static IcShape t[96];
    int m = 0;
    for (int j = 0; j < n; ++j) {
        if (large ? s[j].in & IC_SMALL : s[j].in & IC_LARGE && s[j].fill >= 0) continue;
        t[m] = s[j]; t[m].in &= ~IC_SMALL;
        if (!large && s[j].line >= 0) { const float a = (fabsf(at.sx) + fabsf(at.sy)) / 2, r = s[j].w * a / K / 2 * 1.15f; t[m].w = (s[j].in & IC_LARGE ? r : r > 0.40f ? r : 0.40f) * 2 * K / a; }
        ++m;
    }
    ic_shapes(s_big, w * K, h * K, t, m, frame, 1, at);      /* large: with the fine lines */
}
static void out(FILE* f, int w, int h) {
    ic_sum(s_sum, s_big, w * K, h * K);
    for (int i = 0; i < w * h * K * K; ++i) {
        const float* p = s_sum + 4 * i, a = p[3];
        const uint8_t o[4] = {a > 0 ? (uint8_t)(p[0] / a) : 0, a > 0 ? (uint8_t)(p[1] / a) : 0, a > 0 ? (uint8_t)(p[2] / a) : 0, (uint8_t)(a * 255 / (CB_SS * CB_SS))};
        fwrite(o, 1, 4, f);
    }
}
static void face(FILE* f, int who, int frame, int large) {
    /* ic_face, larger */
    int n;
    const IcShape* all = ic_parts(who, &n);
    const int w = large ? CB_PIC : CB_FACE_W, h = large ? CB_PIC : CB_FACE_H;
    float plaster[2], bump[2];
    const IcPlace at = ic_place(who, frame, large, plaster, bump);
    memset(s_big, 0, sizeof s_big);
    big(all, n, w, h, frame, large, at);
    IcPlace p = at; p.ox += at.sx * plaster[0]; p.oy += at.sy * plaster[1];
    big(who == CAST_TOODLES ? k_ic_plaster_pink : k_ic_plaster, (int)CB_N(k_ic_plaster), w, h, frame, large, p);
    p = at; p.ox += at.sx * bump[0]; p.oy += at.sy * bump[1];
    big(k_ic_bump, (int)CB_N(k_ic_bump), w, h, frame, large, p);
    out(f, w, h);
}
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    uint8_t *menu = load(argv[1], "FRONTEND/FEONE.BOT"), *sheet = load(argv[1], "GAME/ONE512.BOT"), *inf = load(argv[1], "GAME/ONE.INF");
    FILE* f = fopen(argv[2], "wb");
    for (int i = 1; i < CAST_ALL; ++i) for (int e = -1; e < 8; ++e) {
        const int curves = wo_is(i) || cb_base(i) != CAST_OWN;
        const int w = e < 0 ? CB_PIC : CB_FACE_W, h = e < 0 ? CB_PIC : CB_FACE_H;
        static CbPortrait p; static CbFace c;
        const int32_t head[5] = {curves ? 0 : 9, e, w, h, e < 0 ? (int32_t)(sizeof p.pal / 2) : (int32_t)(sizeof c.pal / 2)};
        if (e < 0) ic_portrait(&p, menu, i); else if (!ic_small(&c, sheet, inf, i, e)) return 2;
        fwrite(head, 4, 5, f);
        if (e < 0) { fwrite(p.pal, 1, sizeof p.pal, f); fwrite(p.px, 1, (size_t)(w * h), f); }
        else { fwrite(c.pal, 1, sizeof c.pal, f); fwrite(c.px, 1, (size_t)(w * h), f); }
        if (curves) face(f, i, e < 0 ? 0 : e, e < 0);
    }
    for (int s = 1; s < BT_STYLES; ++s) for (int b = 0; b < BT_BUTTONS; ++b) {      /* the buttons of other pads */
        static uint8_t px[BT_H][BT_W], hd[BT_W * BT_H * K * K * 4];
        uint16_t pal[16];
        const int32_t head[5] = {0, 0, BT_W, BT_H, 16};
        bt_make(s, b, pal, px); bt_draw(s, b, BT_W * K, BT_H * K, hd);
        fwrite(head, 4, 5, f); fwrite(pal, 2, 16, f); fwrite(px, 1, sizeof px, f); fwrite(hd, 1, sizeof hd, f);
    }
    fclose(f);
    return 0;
}
