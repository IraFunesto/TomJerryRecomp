/* The pictures of the pad's buttons in Xbox's and Nintendo's letters, drawn here:
 * a dark ball as the game's own, 32 x 20 texels of 16 colours (shown square), or
 * four times that for the high-definition pack (tools/res/icon_hd.c). */
#ifndef TOMJERRY_BUTTONS_BUILD_H
#define TOMJERRY_BUTTONS_BUILD_H
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { BT_PLAYSTATION, BT_XBOX, BT_SWITCH, BT_STYLES };
enum { BT_CROSS, BT_CIRCLE, BT_TRIANGLE, BT_SQUARE, BT_BUTTONS };
#define BT_W 32
#define BT_H 20
/* by its place on the pad: below, right, above, left */
static char bt_letter(int style, int button) {
    return style == BT_XBOX ? "ABYX"[button] : style == BT_SWITCH ? "BAXY"[button] : 0;
}
static float bt_line(float x, float y, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay;
    float t = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return hypotf(x - ax - t * dx, y - ay - t * dy);
}
/* how far from the letter's strokes; the ball is the circle of radius 1, y down */
static float bt_strokes(char c, float x, float y) {
    float d;
    if (c == 'A') return fminf(bt_line(x, y, -.40f, .50f, 0, -.52f), fminf(bt_line(x, y, .40f, .50f, 0, -.52f), bt_line(x, y, -.25f, .17f, .25f, .17f)));
    if (c == 'X') return fminf(bt_line(x, y, -.38f, -.50f, .38f, .50f), bt_line(x, y, .38f, -.50f, -.38f, .50f));
    if (c == 'Y') return fminf(bt_line(x, y, -.38f, -.50f, 0, .02f), fminf(bt_line(x, y, .38f, -.50f, 0, .02f), bt_line(x, y, 0, .02f, 0, .50f)));
    d = bt_line(x, y, -.32f, -.50f, -.32f, .50f);                /* B: the back, three bars, two bows */
    d = fminf(d, fminf(bt_line(x, y, -.32f, -.50f, .08f, -.50f), fminf(bt_line(x, y, -.32f, -.02f, .10f, -.02f), bt_line(x, y, -.32f, .50f, .10f, .50f))));
    if (x > .08f) d = fminf(d, fabsf(hypotf(x - .08f, y + .26f) - .24f));
    if (x > .10f) d = fminf(d, fabsf(hypotf(x - .10f, y - .24f) - .26f));
    return d;
}
/* one point: the ball's grey 0 to 1 and how much of the letter; 0: outside */
static int bt_point(char c, float x, float y, float* grey, float* ink) {
    const float r = hypotf(x, y);
    if (r > 1.0f) return 0;
    const float light = .5f - .5f * (x * .35f + y * .94f);       /* from above */
    *grey = r > .86f ? .30f + .45f * light : .05f + .30f * light * light;
    *ink = bt_strokes(c, x, y) < .125f;
    return 1;
}
static uint32_t bt_ink(int style, char c) {      /* 0xRRGGBB */
    if (style == BT_SWITCH) return 0xF0F0F0u;
    return c == 'A' ? 0x5CD04Au : c == 'B' ? 0xF0463Cu : c == 'X' ? 0x3C96FFu : 0xFFC828u;
}
/* w x h points of r, g, b, a */
static void bt_draw(int style, int button, int w, int h, uint8_t* out) {
    enum { N = 6 };
    const char c = bt_letter(style, button);
    const uint32_t ink = bt_ink(style, c);
    for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
        float s[3] = {0, 0, 0};
        int n = 0;
        for (int k = 0; k < N * N; ++k) {
            float g, l;
            if (!bt_point(c, (((float)i + ((float)(k % N) + .5f) / N) / (float)w * 2 - 1) * 1.02f, (((float)j + ((float)(k / N) + .5f) / N) / (float)h * 2 - 1) * 1.02f, &g, &l)) continue;
            ++n;
            for (int q = 0; q < 3; ++q) s[q] += l > 0 ? (float)(ink >> (16 - 8 * q) & 255u) : g * 200.0f;
        }
        uint8_t* o = out + 4 * (j * w + i);
        for (int q = 0; q < 3; ++q) o[q] = n ? (uint8_t)(s[q] / (float)n + .5f) : 0;
        o[3] = (uint8_t)(n * 255 / (N * N));
    }
}
/* as the game has them: colours (0: not drawn, then 6 greys, then the letter's from dark
 * to full) and which one each texel is */
static void bt_make(int style, int button, uint16_t pal[16], uint8_t px[BT_H][BT_W]) {
    static uint8_t p[BT_W * BT_H * 4];
    const uint32_t ink = bt_ink(style, bt_letter(style, button));
    int rgb[16][3];
    pal[0] = 0;
    for (int i = 1; i < 16; ++i) {
        uint32_t c = 0;
        for (int q = 0; q < 3; ++q) {
            const int full = (int)(ink >> (16 - 8 * q) & 255u), v = i < 7 ? 10 + 23 * (i - 1) : 20 + (full - 20) * (i - 6) / 9;
            const uint32_t five = (uint32_t)(v < 0 ? 0 : v) >> 3;
            rgb[i][q] = (int)five << 3;
            c |= five << (5 * q);
        }
        pal[i] = (uint16_t)(c ? c : 0x0421u);
    }
    bt_draw(style, button, BT_W, BT_H, p);
    for (int j = 0; j < BT_H; ++j) for (int i = 0; i < BT_W; ++i) {
        const uint8_t* t = p + 4 * (j * BT_W + i);
        int best = 0, d = 1 << 30;
        for (int k = 1; k < 16 && t[3] >= 128; ++k) {
            const int a = rgb[k][0] - t[0], b = rgb[k][1] - t[1], c = rgb[k][2] - t[2], e = a * a + b * b + c * c;
            if (e < d) { d = e; best = k; }
        }
        px[j][i] = (uint8_t)best;
    }
}
#endif
