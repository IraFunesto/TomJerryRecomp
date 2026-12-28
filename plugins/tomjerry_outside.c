/* Tom and Jerry in House Trap: the HUD out of the picture, in the black bands of the
 * window, and the wheel of the emotes.
 *
 * The game goes on drawing its HUD in its own memory (the same on every PC); here
 * each of its sprites is noted as it is asked for, its packets are not shown (HUD tag
 * 2, mod_tomjerry_widescreen.c) and the same sprites, read from video memory, are laid
 * on the window (psx_mod_set_window_pictures) at the window's own resolution.
 *
 * Where: bands above and below (a picture wider than the window), each view's in the
 * band next to it; bands at the sides, each half by its view. With other PCs and only
 * the own view shown, in the middle, the black round it is always there: everybody in
 * a row above it, the wheel under it. Without room the HUD stays in the picture and
 * the wheel goes in a corner of the view. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "gpu.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#define PLUGIN    "tomjerry.outside"
#define PACKAGE   "tomjerry.widescreen"
#define FN_HUD    0x8004A358u
#define STEPS     0x8006B104u
#define LEVEL     0x8006B101u
#define LANGUAGE  0x80032620u        /* EN FR DE ES IT NL DA */
#define PIXEL     0.625f             /* 512 x 240 on 4:3: a pixel's width / height */
#define MARKED    86u                /* the picture round the pocket chosen */

extern int tj_wide_pictures(PSXModWindowPicture* out, int room, int ww, int wh, const int rect[4]);   /* tomjerry_wide.c */
extern const char* tj_data_folder(void);      /* tomjerry_disc_files.c */
static uint32_t rw(uint32_t a) { return psx_mod_read_word(a); }
static uint32_t rh(uint32_t a) { return psx_mod_read_half(a); }
static int rs(uint32_t a) { return (int16_t)psx_mod_read_half(a); }

/* ---- the HUD as the game asks for it ------------------------------------------ */
typedef struct { int16_t x, y; uint16_t pic; uint16_t flags; uint32_t rgb; } Sprite;
typedef struct { int n; Sprite s[32]; } Hud;
static Hud s_open, s_hud[4];         /* the view being built, each view's last */
static int s_view = -1;

static void hud_done(void) {
    if (s_view >= 0 && s_open.n) s_hud[s_view] = s_open;
    s_view = -1;
}
static int hud_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const int view = tj_four_on() ? g_tj_hud_slot : (int)(cpu->gpr[4] & 1u);
    if (view < 0 || view > 3) return 0;
    hud_done();
    s_open.n = 0;
    s_view = view;
    return 0;
}
void tj_out_sprite(int x, int y, uint32_t pic, uint32_t colour, uint32_t flags) {
    if (s_view < 0 || s_open.n >= 32) return;
    Sprite* s = &s_open.s[s_open.n++];
    s->x = (int16_t)x; s->y = (int16_t)y; s->pic = (uint16_t)pic; s->flags = (uint16_t)flags;
    s->rgb = rw(colour) & 0xFFFFFFu;
}

/* ---- drawing at the window's resolution --------------------------------------- */
typedef struct { uint32_t* p; int w, h; } Canvas;
#define TEX_MAX (1 << 20)
static uint32_t s_tex[TEX_MAX];      /* the picture to lay: s_tw x s_th; s_fine: high definition */
static int s_tw, s_th, s_fine;
/* what a picture is read from before the game runs: its files (NULL: its memory) */
static struct { uint8_t *inf, *ovl, *letters; uint16_t* vram; uint32_t pictures; size_t size; } s_file;
#define OVERLAY   0x8003BD40u        /* where GAME.OVL goes */
#define ACCENTS   0x8003D228u        /* the code for the letters from 150 on, as tj_letter_picture has it */
static uint32_t file_word(uint32_t a) {
    uint32_t w = 0;
    if (a >= OVERLAY && a - OVERLAY + 4u <= s_file.size) memcpy(&w, s_file.ovl + (a - OVERLAY), 4);
    return w;
}
static uint32_t letter_picture(uint32_t c) {
    if (!s_file.letters) return tj_letter_picture((int)c);
    if (c == 0xC0u || c == 0xC8u) ++c;
    if (c >= 150u && c < 253u) {
        const uint32_t at = file_word(ACCENTS + 4u * (c - 150u));
        uint32_t op = file_word(at);
        if (op >> 26 == 2u) op = file_word(at + 4u);
        if (op >> 16 == 0x2412u) return op & 0xFFFFu;
    }
    if (c >= 'a' && c <= 'z') c -= 32u;
    return s_file.letters[c & 255u] + 155u;
}
static void half_size(void) {        /* what is seen counts, not what is behind the holes */
    const int w = s_tw / 2, h = s_th / 2;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        uint32_t a = 0, c[3] = {0, 0, 0};
        for (int k = 0; k < 4; ++k) {
            const uint32_t t = s_tex[(2 * y + (k >> 1)) * s_tw + 2 * x + (k & 1)], ta = t >> 24;
            a += ta;
            for (int j = 0; j < 3; ++j) c[j] += (t >> (16 - 8 * j) & 255u) * ta;
        }
        s_tex[y * w + x] = a ? (a + 2u) / 4u << 24 | (c[0] + a / 2u) / a << 16 | (c[1] + a / 2u) / a << 8 | (c[2] + a / 2u) / a : 0u;
    }
    s_tw = w; s_th = h;
}

static void over(uint32_t* d, float r, float g, float b, float a) {
    if (a <= 0.003f) return;
    const float da = (float)(*d >> 24) / 255.0f, oa = a + da * (1.0f - a);
    const float dr = (float)(*d >> 16 & 255u), dg = (float)(*d >> 8 & 255u), db = (float)(*d & 255u);
    const float k = da * (1.0f - a);
    r = (r * a + dr * k) / oa; g = (g * a + dg * k) / oa; b = (b * a + db * k) / oa;
    *d = (uint32_t)(oa * 255.0f + 0.5f) << 24 | (uint32_t)(r + 0.5f) << 16 | (uint32_t)(g + 0.5f) << 8 | (uint32_t)(b + 0.5f);
}
/* s_tex in the rectangle: the original's texels flat with soft edges, the fine ones blended */
static void blit(Canvas* c, float x, float y, float w, float h, int flip, float alpha) {
    if (w <= 0.0f || h <= 0.0f || s_tw <= 0 || s_th <= 0) return;
    while (s_fine && s_tw > 7 && s_th > 7 && w < 0.7f * (float)s_tw && h < 0.7f * (float)s_th) half_size();
    const int tw = s_tw, th = s_th;
    const float sx = w / (float)tw, sy = h / (float)th;
    const int x0 = (int)floorf(x - sx), x1 = (int)ceilf(x + w + sx), y0 = (int)floorf(y - sy), y1 = (int)ceilf(y + h + sy);
    for (int py = y0 < 0 ? 0 : y0; py < y1 && py < c->h; ++py) {
        const float v = ((float)py + 0.5f - y) / sy - 0.5f;
        const int iv = (int)floorf(v);
        float fv = sy > 1.0f && !s_fine ? (v - (float)iv - 0.5f) * sy + 0.5f : v - (float)iv;
        fv = fv < 0.0f ? 0.0f : fv > 1.0f ? 1.0f : fv;
        for (int px = x0 < 0 ? 0 : x0; px < x1 && px < c->w; ++px) {
            float u = ((float)px + 0.5f - x) / sx - 0.5f;
            if (flip) u = (float)(tw - 1) - u;
            const int iu = (int)floorf(u);
            float fu = sx > 1.0f && !s_fine ? (u - (float)iu - 0.5f) * sx + 0.5f : u - (float)iu;
            fu = fu < 0.0f ? 0.0f : fu > 1.0f ? 1.0f : fu;
            float r = 0, g = 0, b = 0, a = 0;
            for (int k = 0; k < 4; ++k) {
                const int tx = iu + (k & 1), ty = iv + (k >> 1);
                if (tx < 0 || ty < 0 || tx >= tw || ty >= th) continue;
                const uint32_t t = s_tex[ty * tw + tx];
                if (!(t >> 24)) continue;
                const float m = (k & 1 ? fu : 1.0f - fu) * (k >> 1 ? fv : 1.0f - fv) * (float)(t >> 24) / 255.0f;
                r += m * (float)(t >> 16 & 255u); g += m * (float)(t >> 8 & 255u); b += m * (float)(t & 255u); a += m;
            }
            if (a > 0.003f) over(&c->p[py * c->w + px], r / a, g / a, b / a, a * alpha);
        }
    }
}
/* a picture of the game's table into s_tex, dyed (128: as it is); its size there */
static int picture(uint32_t pic, uint32_t rgb, int* tw, int* th) {
    uint16_t in[8];
    if (s_file.inf) {
        if (pic >= s_file.pictures) return 0;
        memcpy(in, s_file.inf + 16u * pic, sizeof in);
    } else {
        const uint32_t e = tj_picture(pic);
        if (e < 0x80010000u || e >= 0x80800000u) return 0;
        for (uint32_t k = 0; k < 8u; ++k) in[k] = (uint16_t)rh(e + 2u * k);
    }
    const uint32_t tx = in[0], ty = in[1], cx = in[2], cy = in[3], bits = in[6] & 3u;
    const uint16_t* v = s_file.inf ? s_file.vram : gpu_get_vram();
    if (bits > 2u) return 0;
    *tw = (int)((uint32_t)in[4] << (2u - bits)); *th = (int)in[5];
    if (*tw <= 0 || *th <= 0 || *tw > 256 || *th > 256) return 0;
    s_fine = 0; s_tw = *tw; s_th = *th;
    if (bits < 2u && *tw * *th * 16 <= TEX_MAX &&
        psx_mod_hd_pixels(v, (int)(tx & 1023u & ~63u), (int)(ty & 256u), (int)bits, (int)cx, (int)cy, (int)((tx & 63u) << (2u - bits)), (int)(ty & 255u), *tw, *th, s_tex)) {
        s_fine = 1; s_tw *= 4; s_th *= 4;
        for (int i = 0; i < s_tw * s_th; ++i) {
            const uint32_t t = s_tex[i];
            uint32_t o = t & 0xFF000000u;
            for (int k = 0; k < 3; ++k) {
                const uint32_t s = (t >> (16 - 8 * k) & 255u) * (rgb >> (8 * k) & 255u) / 128u;
                o |= (s > 255u ? 255u : s) << (16 - 8 * k);
            }
            s_tex[i] = o;
        }
        return 1;
    }
    for (int y = 0; y < *th; ++y) for (int x = 0; x < *tw; ++x) {
        const uint16_t* row = v + ((ty + (uint32_t)y) & 511u) * 1024u;
        uint32_t t = row[(tx + ((uint32_t)x >> (2u - bits))) & 1023u];
        if (bits < 2u) {
            const uint32_t i = bits ? t >> (8 * (x & 1)) & 255u : t >> (4 * (x & 3)) & 15u;
            t = v[(cy & 511u) * 1024u + ((cx + i) & 1023u)];
        }
        if (!t) { s_tex[y * *tw + x] = 0; continue; }
        uint32_t o = 0xFF000000u;
        for (int k = 0; k < 3; ++k) {
            uint32_t s = (t >> (5 * k) & 31u) * 255u / 31u * (rgb >> (8 * k) & 255u) / 128u;
            o |= (s > 255u ? 255u : s) << (16 - 8 * k);
        }
        s_tex[y * *tw + x] = o;
    }
    return 1;
}
static void box(Canvas* c, float x, float y, float w, float h, uint32_t rgb) {
    s_tex[0] = 0xFF000000u | rgb;
    if (w > 0.0f) for (int py = (int)(y + 0.5f); py < (int)(y + h + 0.5f) && py < c->h; ++py)
        for (int px = (int)(x + 0.5f); px < (int)(x + w + 0.5f) && px < c->w; ++px)
            if (px >= 0 && py >= 0) c->p[py * c->w + px] = s_tex[0];
}
/* in the letters of the menus, round `middle`; rgb as the game has it (0xBBGGRR) */
static void words(Canvas* c, const char* t, float middle, float y, float w, float h, uint32_t rgb) {
    float x = middle - (float)strlen(t) * w / 2.0f;
    for (const uint8_t* s = (const uint8_t*)t; *s; ++s, x += w) {
        int tw, th;
        const uint32_t pic = letter_picture(*s);
        if (*s == ' ' || !picture(pic, 0, &tw, &th)) continue;
        for (int k = 0; k < 9; ++k) if (k != 4) blit(c, x + h * 0.09f * (float)(k % 3 - 1), y + h * 0.09f * (float)(k / 3 - 1), w, h, 0, 1.0f);
        picture(pic, rgb, &tw, &th);
        blit(c, x, y, w, h, 0, 1.0f);
    }
}

/* ---- the pictures laid on the window -------------------------------------------- */
enum { FACE, BUTTONS, MESSAGE, POWERS, WHEEL, WAIT, KINDS };
typedef struct { uint32_t* px[2]; size_t cap[2]; int now, on; uint64_t key; PSXModWindowPicture out; } Laid;
static Laid s_laid[4][KINDS];
static int s_ww, s_wh, s_rect[4];
static uint32_t s_serial;

static uint64_t hash(uint64_t k, const void* p, size_t n) {
    for (const uint8_t* b = p; n--; ++b) k = (k ^ *b) * 1099511628211ull;
    return k;
}
/* a canvas if what it shows (key) is new; else only its place */
static int lay(Laid* l, uint64_t key, float x, float y, float w, float h, Canvas* c) {
    const int iw = (int)ceilf(w), ih = (int)ceilf(h);
    int ix = (int)(x + 0.5f), iy = (int)(y + 0.5f);
    if (iw < 4 || ih < 4 || iw > s_ww || ih > s_wh) return 0;
    if (ix + iw > s_ww) ix = s_ww - iw;
    if (iy + ih > s_wh) iy = s_wh - ih;
    l->out.x = ix < 0 ? 0 : ix;
    l->out.y = iy < 0 ? 0 : iy;
    key = hash(hash(key, &iw, sizeof iw), &ih, sizeof ih);
    const int same = l->key == key && l->out.pixels;
    l->on = 1;
    if (same) return 0;
    const int b = l->now ^ 1;
    const size_t need = (size_t)iw * (size_t)ih;
    if (l->cap[b] < need) {
        free(l->px[b]);
        l->px[b] = malloc(need * 4u);
        l->cap[b] = l->px[b] ? need : 0u;
        if (!l->px[b]) { l->on = 0; return 0; }
    }
    memset(l->px[b], 0, need * 4u);
    l->now = b; l->key = key;
    l->out.pixels = l->px[b]; l->out.w = iw; l->out.h = ih; l->out.serial = ++s_serial;
    c->p = l->px[b]; c->w = iw; c->h = ih;
    return 1;
}
static int laid_hook(PSXModWindowPicture* out, int ww, int wh, const int rect[4]) {
    int n = tj_wide_pictures(out, 5, ww, wh, rect);     /* the menus' sides, under the rest */
    s_ww = ww; s_wh = wh;
    memcpy(s_rect, rect, sizeof s_rect);
    for (int k = 0; k < KINDS; ++k)            /* the wheels over the rest */
        for (int i = 0; i < 4; ++i) if (s_laid[i][k].on && n < PSX_MOD_WINDOW_PICTURES - (k != WAIT)) out[n++] = s_laid[i][k].out;
    return n;
}

/* ---- the wheel -------------------------------------------------------------------- */
static const char* const k_emote[7][4] = {   /* up, right, down, left */
    {"CHEER", "DANCE", "SCARED", "BORED"}, {"VICTOIRE", "DANSE", "PEUR", "ENNUI"}, {"JUBEL", "TANZ", "ANGST", "LANGWEILE"},
    {"ALEGRIA", "BAILE", "MIEDO", "ABURRIDO"}, {"ESULTA", "BALLA", "PAURA", "NOIA"}, {"JUICHEN", "DANS", "ANGST", "VERVELING"},
    {"JUBEL", "DANS", "ANGST", "KEDSOMHED"}};
static const char* const k_icon[5][13] = {
    {"......#......", "......#......", ".....###.....", ".....###.....", "#############", ".###########.", "..#########..",
     "...#######...", "...#######...", "..#########..", "..####.####..", ".###.....###.", ".#.........#."},
    {".....########", ".....########", ".....#......#", ".....#......#", ".....#......#", ".....#......#", ".....#......#",
     ".....#......#", "..####...####", ".#####..#####", ".#####..#####", ".#####..#####", "..###....###."},
    {".....###.....", "....#####....", "....#####....", "....#####....", "....#####....", ".....###.....", ".....###.....",
     ".....###.....", "......#......", ".............", ".....###.....", ".....###.....", ".....###....."},
    {"########.....", "########.....", ".....###.....", "....###......", "...###.......", "..###........", ".###.........",
     "########.....", "########.....", ".......######", ".........##..", "........##...", ".......######"},
    {".............", "......##.....", ".....###...#.", "....####.#..#", "########..#.#", "########..#.#", "########..#.#",
     "########..#.#", "########..#.#", "....####.#..#", ".....###...#.", "......##.....", "............."}};

static void icon(Canvas* c, int which, float x, float y, float size, uint32_t rgb) {
    for (int k = 0; k < 169; ++k) s_tex[k] = k_icon[which][k / 13][k % 13] == '#' ? 0xFF000000u | rgb : 0u;
    s_tw = s_th = 13; s_fine = 0;
    blit(c, x - size / 2.0f, y - size / 2.0f, size, size, 0, 1.0f);
}
static float soft(float d) { return d < -0.5f ? 0.0f : d > 0.5f ? 1.0f : d + 0.5f; }   /* a pixel d inside an edge */
/* chosen: 1 up, 2 right, 3 down, 4 left; +8 the click */
static void wheel(Canvas* c, float d, int chosen) {
    const float R = d / 2.0f - 1.0f, hub = R * 0.36f, rim = R * 0.06f, mx = (float)c->w / 2.0f, my = d / 2.0f;
    const uint32_t l = rw(LANGUAGE);
    for (int y = 0; y < (int)d && y < c->h; ++y) for (int x = 0; x < c->w; ++x) {
        const float dx = (float)x + 0.5f - mx, dy = (float)y + 0.5f - my, r = sqrtf(dx * dx + dy * dy);
        if (r > R + 1.0f) continue;
        const float ax = fabsf(dx), ay = fabsf(dy), split = fabsf(ax - ay) * 0.7071f;
        const int part = ax > ay ? (dx > 0.0f ? 2 : 4) : dy < 0.0f ? 1 : 3, on = part == (chosen & 7);
        const float up = 1.0f - (dy + R) / (2.0f * R) * 0.35f;
        uint32_t* p = &c->p[y * c->w + x];
        over(p, 12.0f, 16.0f, 34.0f, soft(R - r));
        if (r < hub + rim) {
            const int hit = chosen >> 3 & 1;
            over(p, hit ? 250.0f : 0.0f, hit ? 180.0f * up : 92.0f * up, hit ? 40.0f : 140.0f * up, soft(hub - r));
        } else {
            const float in = soft(R - rim - r) * soft(r - hub - rim) * soft(split - rim * 0.55f);
            if (on) over(p, 255.0f, 200.0f * up, 40.0f * up, in);
            else over(p, 0.0f, 128.0f * up, 178.0f * up, in);
        }
    }
    static const float k_at[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    const float far = R * 0.685f;
    for (int i = 0; i < 4; ++i) {
        const float x = mx + k_at[i][0] * far, y = my + k_at[i][1] * far, o = R * 0.025f;
        const int on = i + 1 == (chosen & 7);
        if (!on) icon(c, i, x + o, y + o, R * 0.40f, 0x081430u);
        icon(c, i, x, y, on ? R * 0.46f : R * 0.40f, on ? 0x141C40u : 0xFFFFFFu);
    }
    icon(c, 4, mx, my, hub * 1.15f, chosen >> 3 & 1 ? 0x141C40u : 0xFFFFFFu);
    if (chosen & 7) words(c, k_emote[l < 7u ? l : 0u][(chosen & 7) - 1], mx, d * 1.02f, d * 0.105f, d * 0.14f, 0x30C8FFu);
}

/* ---- the power-ups' time -------------------------------------------------------------- */
/* What the game counts down for who picked one up: invisible +696 (while +700), quick
 * +698 (+701), strong +708 (+710), 600 steps each; the dog's 900 are the dog's own
 * (+270), and who rang for it is noted by tomjerry_kennel.c. The steak has no time. */
static const char* const k_power[4][13] = {
    {".............", ".............", "....#####....", "..##.....##..", ".#...###...#.", "#...#####...#", "#...#####...#",
     "#...#####...#", ".#...###...#.", "..##.....##..", "....#####....", ".............", "............."},
    {".......####..", "......####...", ".....####....", "....####.....", "...####......", "..#########..", ".....####....",
     "....####.....", "....###......", "...###.......", "...##........", "..##.........", "..#.........."},
    {"...####......", "..######.....", "..######.....", "...#####.....", "....###......", "...###...##..", "...###.#####.",
     "..###.#######", "..###########", "..###########", "..##########.", "...########..", "............."},
    {"......#......", ".....###.....", "....#####....", "...#######...", "...#######...", "...#######...", "...#######...",
     "..#########..", "..#########..", ".###########.", "#############", ".....###.....", "......#......"}};
static const uint8_t k_power_rgb[4][3] = {{150, 90, 230}, {255, 170, 0}, {225, 50, 40}, {60, 150, 60}};
#define POWER_D 20.0f                /* rows, a disc */
#define POWER_W 45.0f                /* ... with its seconds */
static int power_left(int i, int kind, int* all) {
    const uint32_t a = tj_actor(i);
    *all = kind == 3 ? 900 : 600;
    if (kind == 3) return tj_dog_rung_by() == i ? rs(0x8006DF80u + 270u) : 0;
    static const uint32_t k_on[3] = {700, 701, 710}, k_steps[3] = {696, 698, 708};
    return psx_mod_read_byte(a + k_on[kind]) ? rs(a + k_steps[kind]) : 0;
}
static int powered(int i) {
    int all, n = 0;
    for (int k = 0; k < 4 && rs(tj_actor(i) + 684u) > 0; ++k) n += power_left(i, k, &all) > 0;
    return n;
}
/* one under the other from (x, y): a disc whose ring runs out, and the seconds; with
 * `right` x is their right end, the discs there */
static void place_powers(int i, float x, float y, float k, int right) {
    int n = 0, what[4], secs[4], part[4];
    for (int j = 0; j < 4 && powered(i); ++j) {
        int all;
        const int left = power_left(i, j, &all);
        if (left <= 0) continue;
        what[n] = j; secs[n] = (left + 29) / 30; part[n] = left * 60 / all; ++n;
    }
    if (!n) return;
    Canvas c;
    uint64_t key = hash(14695981039346656037ull, what, (size_t)n * sizeof *what);
    key = hash(hash(hash(key, secs, (size_t)n * sizeof *secs), part, (size_t)n * sizeof *part), &right, sizeof right);
    const float d = POWER_D * k, w = POWER_W * k, step = d * 1.12f;
    if (!lay(&s_laid[i][POWERS], key, right ? x - w : x, y, w, step * (float)n, &c)) return;
    for (int j = 0; j < n; ++j) {
        const float mx = right ? w - d / 2.0f : d / 2.0f, my = step * (float)j + d / 2.0f, R = d / 2.0f - 0.5f, rim = R * 0.24f;
        const uint8_t* rgb = k_power_rgb[what[j]];
        for (int py = (int)(my - R - 1.0f); py < (int)(my + R + 2.0f) && py < c.h; ++py)
            for (int px = (int)(mx - R - 1.0f); px < (int)(mx + R + 2.0f) && px < c.w; ++px) {
                if (px < 0 || py < 0) continue;
                const float dx = (float)px + 0.5f - mx, dy = (float)py + 0.5f - my, r = sqrtf(dx * dx + dy * dy);
                if (r > R + 1.0f) continue;
                float turn = atan2f(dx, -dy) / 6.2831853f;
                if (turn < 0.0f) turn += 1.0f;
                uint32_t* p = &c.p[py * c.w + px];
                over(p, 12.0f, 16.0f, 34.0f, soft(R - r));
                if (turn < (float)part[j] / 60.0f) over(p, 255.0f, 230.0f, 90.0f, soft(R - R * 0.05f - r) * soft(r - R + rim));
                over(p, rgb[0], rgb[1], rgb[2], soft(R - rim * 1.2f - r));
            }
        for (int q = 0; q < 169; ++q) s_tex[q] = k_power[what[j]][q / 13][q % 13] == '#' ? 0xFFFFFFFFu : 0u;
        s_tw = s_th = 13; s_fine = 0;
        const float size = R * 1.05f;
        blit(&c, mx - size / 2.0f, my - size / 2.0f, size, size, 0, 1.0f);
        char t[8];
        snprintf(t, sizeof t, "%d", secs[j]);
        const float lw = d * 0.56f, wide = lw * (float)strlen(t), gap = d * 0.12f;
        words(&c, t, right ? w - d - gap - wide / 2.0f : d + gap + wide / 2.0f, my - d * 0.36f, lw, d * 0.72f, secs[j] > 5 ? 0xFFFFFFu : 0x3040FFu);
    }
}

/* ---- where everything goes ----------------------------------------------------------- */
static float s_number;               /* rows for the health's number under its bar, 0: not shown */
#define NUMBER_H 9.0f
#define ROWS   (52.0f + s_number)    /* of the picture's 240, that a face or the buttons take */
#define FACE_W 47.5f                 /* their widths, in rows */
#define KEYS_W 54.0f
#define NAME_H 11.0f
static int s_on;                     /* the HUD is outside, now */
int tj_out_on(void) { return s_on; }

/* what a picture looks like in video memory, now: all the HUD drawn again every so
 * often, to be sure, took a picture's time at 4K (one lost every half second) */
static uint64_t texels(uint64_t key, uint32_t pic) {
    const uint32_t e = tj_picture(pic);
    if (e < 0x80010000u || e >= 0x80800000u) return key;
    const uint32_t x = rh(e), y = rh(e + 2u), cx = rh(e + 4u), cy = rh(e + 6u), w = rh(e + 8u), h = rh(e + 10u), bits = rh(e + 12u) & 3u;
    const uint16_t* v = gpu_get_vram();
    if (w > 256u || h > 256u) return key;
    for (uint32_t j = 0; j < h; ++j) for (uint32_t i = 0; i < w; ++i)
        key = (key ^ v[((y + j) & 511u) * 1024u + ((x + i) & 1023u)]) * 1099511628211ull;
    for (uint32_t i = 0; bits < 2u && i < (bits ? 256u : 16u); ++i) key = (key ^ v[(cy & 511u) * 1024u + ((cx + i) & 1023u)]) * 1099511628211ull;
    return key;
}

/* one half of a view's HUD: the side of its picture it has in the game */
static void half(int i, int buttons, int left, float x, float y, float k, int turn, const char* name, uint32_t colour) {
    const Hud* h = &s_hud[i];
    const uint32_t a = tj_actor(i), level = psx_mod_read_byte(LEVEL);
    const int bar = !buttons && level != 5u && level != 10u && level != 15u, health = rs(a + 684u), was = rs(a + 686u);
    const float x0 = buttons ? (left ? 16.0f : 404.0f) : left ? 28.0f : 396.0f, top = 21.0f, down = name ? NAME_H : 0.0f;
    int first = 512, frame = left ? 32 : 400;
    Sprite s[32];
    int n = 0;
    for (int j = 0; j < h->n; ++j) if ((h->s[j].x < 256) == left) {
        s[n] = h->s[j];
        if (turn) s[n].flags ^= 2u;
        if (s[n].x < first) first = s[n].x;
        ++n;
    }
    if (!n) return;
    char number[8] = "";
    if (bar && s_number > 0.0f) (void)tj_health_text(health, number);
    uint64_t key = 14695981039346656037ull;
    const int v[9] = {buttons ? 2 + tj_button_pictures() : 0, left, turn, bar ? health : 0, bar ? was : 0, (int)colour, (int)(k * 1024.0f), rw(STEPS) >= 120u + 12u * (uint32_t)i + 6u * (uint32_t)buttons, buttons};
    key = hash(hash(key, v, sizeof v), s, (size_t)n * sizeof *s);
    for (int j = 0; j < n; ++j) key = texels(key, s[j].pic);   /* a level's pictures can still be coming in */
    if (name) key = hash(key, name, strlen(name));
    key = hash(key, number, strlen(number));
    const float wide = (buttons ? KEYS_W : FACE_W) * k;
    Canvas c;
    if (!lay(&s_laid[i][buttons ? BUTTONS : FACE], key, x, y, wide, (ROWS + down) * k, &c)) return;
    if (bar) {                       /* from its left: what is gone, what is going, what there is */
        const int full = health * 46 / 1000, going = was > health ? (was - health) * 46 / 1000 : 0, gone = 46 - full - going;
        const float u = PIXEL * k, by = (50.0f - top + down) * k, bh = 8.0f * k;
        float bx = ((float)(frame + 11) - x0) * u;
        if (turn) bx = wide - bx - 46.0f * u;
        box(&c, bx, by, (float)gone * u, bh, 0xD00000u);
        box(&c, bx + (float)gone * u, by, (float)going * u, bh, 0x800000u);
        box(&c, bx + (float)(gone + going) * u, by, (float)full * u, bh, 0x00D000u);
    }
    float q = k, qx = x0, qy = top - down;
    if (!buttons && !bar) {          /* levels 5, 10, 15: what was brought, round a circle larger than a face */
        float a0 = 512.0f, a1 = 0.0f, b0 = 240.0f, b1 = 0.0f;
        for (int j = 0; j < n; ++j) if (s[j].flags & 8u) {
            a0 = fminf(a0, (float)s[j].x); a1 = fmaxf(a1, (float)s[j].x);
            b0 = fminf(b0, (float)s[j].y); b1 = fmaxf(b1, (float)s[j].y);
        }
        if (a1 >= a0) {
            const float w = a1 - a0 + 44.0f, h2 = b1 - b0 + 30.0f;
            q = fminf(k, fminf(wide / (w * PIXEL), ROWS * k / h2));
            qx = (a0 + a1) / 2.0f - wide / (2.0f * PIXEL * q);
            qy = (b0 + b1) / 2.0f - (down + ROWS / 2.0f) * k / q;
        }
    }
    for (int j = n - 1; j >= 0; --j) {                         /* the last asked for is behind */
        int tw, th;
        if (!picture(s[j].pic, s[j].rgb, &tw, &th)) continue;
        float sx = (float)s[j].x, sy = (float)s[j].y;
        if (s[j].flags & 8u) { sx -= (float)(tw / 2); sy -= (float)(th / 2); }
        sx = (sx - qx) * PIXEL * q;
        if (turn) sx = wide - sx - (float)tw * PIXEL * q;
        blit(&c, sx, (sy - qy) * q, (float)tw * PIXEL * q, (float)th * q, s[j].flags >> 1 & 1, s[j].flags & 1u ? 0.5f : 1.0f);
    }
    if (number[0]) {                 /* right under the bar */
        float mid = ((float)(frame + 11) - x0) * PIXEL * k;
        if (turn) mid = wide - mid - 46.0f * PIXEL * k;
        words(&c, number, mid + 23.0f * PIXEL * k, (60.5f - top + down) * k, 5.8f * k, 9.0f * k, 0x30D8FFu);
    }
    if (name && *name) {
        float w = 5.6f;
        const float letters = (float)strlen(name);
        if (letters * w > FACE_W - 1.0f) w = (FACE_W - 1.0f) / letters;
        words(&c, name, wide / 2.0f, 0.5f * k, w * k, 9.0f * k, colour);
    }
}
static void place_wheel(int i, float mx, float y, float d) {
    const int w = tj_wheel(i);
    if (!w) return;
    Canvas c;
    const uint32_t v[2] = {(uint32_t)w, rw(LANGUAGE)};
    if (lay(&s_laid[i][WHEEL], hash(14695981039346656037ull, v, sizeof v), mx - d * 0.6f, y, d * 1.2f, d * 1.18f, &c)) wheel(&c, d, w);
}
static float least(float a, float b) { return a < b ? a : b; }
/* the message about a power-up, standing still: in the rectangle, words broken into
 * lines as large as fit, no larger than `most`. 0: it would be too small */
static int message(int slot, const char* t, int room, float x, float y, float w, float h, float most) {
    char line[8][96];
    int lines = 0;
    float size = most;
    for (; size >= most * 0.3f; size *= 0.92f) {
        const int fit = (int)(w / (size * 0.66f));
        int len = 0, ok = 1;
        lines = 0;
        for (int i = 0; t[i] && ok;) {
            int k = 0;
            while (t[i + k] && t[i + k] != ' ') ++k;
            if (len && (len + 1 + k > fit || (room && i == room))) { line[lines++][len] = 0; len = 0; }
            if (k > fit || lines >= 8 || k > 90) { ok = 0; break; }
            if (len) line[lines][len++] = ' ';
            memcpy(line[lines] + len, t + i, (size_t)k);
            len += k; i += k;
            while (t[i] == ' ') ++i;
        }
        if (ok && len) line[lines++][len] = 0;
        if (ok && lines && (float)lines * size * 1.25f <= h) break;
        lines = 0;
    }
    if (!lines) return 0;
    const float tall = (float)lines * size * 1.25f;
    const uint32_t rgb = rw(0x8006A924u) & 0xFFFFFFu;
    Canvas c;
    uint64_t key = hash(14695981039346656037ull, t, strlen(t));
    key = hash(hash(key, &size, sizeof size), &rgb, sizeof rgb);
    if (lay(&s_laid[slot][MESSAGE], key, x, y + (h - tall) / 2.0f, w, tall, &c))
        for (int i = 0; i < lines; ++i) words(&c, line[i], w / 2.0f, ((float)i + 0.12f) * size * 1.25f, size * 0.66f, size, rgb);
    return 1;
}

/* under the upper view's pieces, in the bands at the sides */
static float vy_free(float py, float row, float k, float names) { return py + 13.0f * row + (ROWS + names) * k; }

/* the HUD is in the picture: beside its face */
static void powers_inside(int i, float x0, float x1, float vy, float row, float size) {
    const float in = (float)tj_hud_x(100) * PIXEL * row;
    const int right = rs(tj_actor(i) + 384u) < 256;
    place_powers(i, right ? x1 - in : x0 + in, vy + ((float)tj_hud_y(22) - 8.0f) * row, 1.1f * size * row, right);
}

static uint8_t* file_part(const char* name, size_t from, size_t least_size, size_t* size) {
    char path[1200];
    snprintf(path, sizeof path, "%s/RESOURCE/%s", tj_data_folder(), name);
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long all = ftell(f);
    uint8_t* d = NULL;
    if (all > 0 && (size_t)all >= from + least_size) {
        *size = (size_t)all - from;
        d = malloc(*size);
        if (d && (fseek(f, (long)from, SEEK_SET) || fread(d, 1, *size, f) != *size)) { free(d); d = NULL; }
    }
    fclose(f);
    return d;
}
/* the letters from the files, for what is written before a match's code is in the memory */
static void file_letters(int on) {
    if (!on) {
        free(s_file.inf); free(s_file.ovl); free(s_file.vram);
        memset(&s_file, 0, sizeof s_file);
    } else if (!s_file.vram && tj_data_folder()[0]) {
        size_t n, sheet_size, size;
        uint8_t *inf = file_part("GRAPHICS/GAME/ONE.INF", 0, 16u * 256u, &n), *sheet = file_part("GRAPHICS/GAME/ONE512.BOT", 0, 1024u * 256u, &sheet_size);
        uint8_t* ovl = file_part("GAME.OVL", 0, 0x8006A698u - OVERLAY + 256u, &size);
        uint16_t* v = calloc(1024u * 512u, 2);
        if (inf && sheet && ovl && v) {
            for (int y = 0; y < 256; ++y) memcpy(v + (256 + y) * 1024 + 512, sheet + 1024 * y, 1024);
            s_file.inf = inf; s_file.ovl = ovl; s_file.size = size; s_file.letters = ovl + (0x8006A698u - OVERLAY);
            s_file.vram = v; s_file.pictures = (uint32_t)(n / 16u);
        } else { free(inf); free(ovl); free(v); }
        free(sheet);
    }
}

/* the menu's window: blue, with a dark edge */
static void panel(Canvas* c, float u) {
    box(c, 0, 0, (float)c->w, (float)c->h, 0x000000u);
    box(c, 1.5f * u, 1.5f * u, (float)c->w - 3.0f * u, (float)c->h - 3.0f * u, 0x0078A5u);
}
/* a page of options of this PC's alone, over the menu (tomjerry_settings.c) */
static int page_box(void) {
    static TjLocalPage p;
    if (!tj_local_page(&p)) return 0;
    file_letters(1);
    const float ph = s_rect[3] > 0 ? (float)s_rect[3] : (float)s_wh, u = ph / 240.0f, w = least(306.0f * u, (float)s_ww * 0.98f), h = 192.0f * u;
    Canvas c;
    if (!lay(&s_laid[0][WAIT], hash(14695981039346656037ull, &p, sizeof p), ((float)s_ww - w) / 2.0f, (float)s_rect[1] + 24.0f * u, w, h, &c)) return 1;
    panel(&c, u);
    words(&c, p.title, w / 2.0f, 7.0f * u, least(10.0f * u, (w - 16.0f * u) / (float)(strlen(p.title) + 1u)), 14.0f * u, 0x30D8FFu);
    for (int i = 0; i < p.rows; ++i) {
        const float a = (float)strlen(p.label[i]), b = (float)strlen(p.value[i]), y = (27.0f + 16.2f * (float)i) * u;
        const float cw = least(8.0f * u, (w - 24.0f * u) / (a + b + 2.0f));
        const uint32_t rgb = i == p.sel ? 0xB0A0FFu : 0x30D8FFu;
        words(&c, p.label[i], 12.0f * u + cw * a / 2.0f, y, cw, 11.5f * u, rgb);
        words(&c, p.value[i], w - 12.0f * u - cw * b / 2.0f, y, cw, 11.5f * u, rgb);
    }
    return 1;
}

/* ---- the wait before a match (tomjerry_ready.c), and before a session starts -------------------------------------- */
static void wait_box(void) {
    static const char* const k_say[7][3] = {       /* EN FR DE ES IT NL DA */
        {"LOADING", "PRESS %c TO START", "WAITING FOR"}, {"CHARGEMENT", "APPUIE SUR %c", "EN ATTENTE DE"},
        {"LADEN", "%c ZUM STARTEN", "WARTEN AUF"}, {"CARGANDO", "PULSA %c PARA EMPEZAR", "ESPERANDO A"},
        {"CARICAMENTO", "PREMI %c PER INIZIARE", "IN ATTESA DI"}, {"LADEN", "DRUK OP %c OM TE STARTEN", "WACHTEN OP"},
        {"INDLAESER", "TRYK %c FOR AT STARTE", "VENTER PAA"}};
    TjReady r;
    const int start = tj_start_shown(&r);      /* the session's, in the menu */
    if (!start) {
        const int page = page_box();
        if (!page && s_file.vram) file_letters(0);
        if (page || !tj_ready_shown(&r)) return;
    } else file_letters(1);
    const uint32_t lang = rw(LANGUAGE);
    const char* const* say = k_say[lang < 7u ? lang : 0u];
    const int online = start || tj_online_playing(), own = tj_online_slot(), n = start ? tj_online_players() : tj_ready_players();
    char line[96] = "", who[4][16];
    memset(who, 0, sizeof who);
    if (!r.all) { if (!online) snprintf(line, sizeof line, "%s %d%%", say[0], r.percent[0]); else if (start) snprintf(line, sizeof line, "%s", say[0]); }
    else if (!online || !own) snprintf(line, sizeof line, say[1], tj_button_letter(0) ? tj_button_letter(0) : 'X');
    else {                                       /* online the host's X is for all */
        char name[16];
        tj_online_name(0, name, sizeof name);
        snprintf(line, sizeof line, "%s %s", say[2], name);
    }
    for (int i = 0; online && i < n; ++i) if (!tj_online_lost(i)) tj_online_name(i, who[i], sizeof who[i]);
    const float ph = s_rect[3] > 0 ? (float)s_rect[3] : (float)s_wh, u = ph / 240.0f, top = (float)s_rect[1];
    const int pics = tj_button_pictures();
    const uint64_t from = hash(14695981039346656037ull, &pics, sizeof pics);
    Canvas c;
    if (start) {                     /* all in one window in the middle of the menu */
        const float w = least(270.0f * u, (float)s_ww * 0.96f), row = 19.0f * u, h = row * (float)n + 42.0f * u;
        const uint64_t key = hash(hash(hash(from, who, sizeof who), r.percent, sizeof r.percent), line, sizeof line);
        if (!lay(&s_laid[0][WAIT], key, ((float)s_ww - w) / 2.0f, top + 116.0f * u - h / 2.0f, w, h, &c)) return;
        panel(&c, u);
        for (int i = 0; i < n; ++i) {
            char p[8] = "";
            const float len = (float)strlen(who[i]), y = 10.0f * u + row * (float)i;
            if (!who[i][0]) continue;
            if (r.percent[i] >= 0) snprintf(p, sizeof p, "%d%%", r.percent[i]);
            words(&c, who[i], 14.0f * u + 10.0f * u * len / 2.0f, y, 10.0f * u, 13.0f * u, 0xF0F0F0u);
            words(&c, p, w - 14.0f * u - 10.0f * u * (float)strlen(p) / 2.0f, y, 10.0f * u, 13.0f * u, r.percent[i] >= 100 ? 0x50E860u : 0x30D8FFu);
        }
        const float cw = least(10.0f * u, (w - 16.0f * u) / (float)(strlen(line) + 1u));
        words(&c, line, w / 2.0f, h - 25.0f * u, cw, cw * 1.4f, 0x30D8FFu);
        return;
    }
    /* the players one under the other, at the left of the disc (the picture is 4:3); green: all there */
    if (online) {
        const float row = 28.0f * u, w = 90.0f * u, h = row * (float)n;
        const float x = (float)s_ww / 2.0f - 153.0f * u;
        uint64_t key = hash(hash(from, who, sizeof who), r.percent, sizeof r.percent);
        if (lay(&s_laid[1][WAIT], key, x < 0.0f ? 0.0f : x, top + 142.0f * u - h / 2.0f, w, h, &c))
            for (int i = 0; i < n; ++i) {
                char p[8];
                const float len = (float)strlen(who[i]), cw = least(9.0f * u, (w - 6.0f * u) / (len > 1.0f ? len : 1.0f)), y = row * (float)i + 1.5f * u;
                if (!who[i][0]) continue;
                snprintf(p, sizeof p, "%d%%", r.percent[i]);
                words(&c, who[i], 3.0f * u + cw * len / 2.0f, y, cw, 11.0f * u, 0xF0F0F0u);
                words(&c, p, 3.0f * u + 7.5f * u * (float)strlen(p) / 2.0f, y + 12.5f * u, 7.5f * u, 10.0f * u, r.percent[i] >= 100 ? 0x50E860u : 0x30D8FFu);
            }
    }
    /* what to do, under the disc */
    const float w = least(280.0f * u, (float)s_ww * 0.96f), h = 34.0f * u;
    const uint64_t key = hash(hash(from, line, sizeof line), &r.all, sizeof r.all);
    if (!line[0] || !lay(&s_laid[0][WAIT], key, ((float)s_ww - w) / 2.0f, top + 205.0f * u, w, h, &c)) return;
    const float cw = least(11.0f * u, (w - 8.0f * u) / (float)strlen(line));
    words(&c, line, w / 2.0f, (r.all ? 10.0f : 2.0f) * u, cw, cw * 1.45f, 0x30D8FFu);
    if (!r.all) {
        const float bw = 176.0f * u, x = (w - bw) / 2.0f;
        box(&c, x, 22.0f * u, bw, 9.0f * u, 0x101010u);
        box(&c, x + 1.5f * u, 23.5f * u, bw - 3.0f * u, 6.0f * u, 0x104A60u);
        box(&c, x + 1.5f * u, 23.5f * u, (bw - 3.0f * u) * (float)r.percent[0] / 100.0f, 6.0f * u, 0xFFC020u);
    }
}

static void outside_vblank(void) {
    static uint32_t seen;
    extern int psx_modrb_resimulating(void);
    if (psx_modrb_resimulating()) return;
    for (int i = 0; i < 4; ++i) for (int k = 0; k < KINDS; ++k) s_laid[i][k].on = 0;
    if (s_wh >= 64) wait_box();
    if (!tj_match_shown() || s_wh < 64) {
        /* as the match closes, the picture made before is still to be shown: the game's own
         * HUD in it stays hidden (it was seen for one picture) */
        if (!tj_match_loaded()) s_on = 0;
        s_view = -1;
        memset(s_hud, 0, sizeof s_hud);
        return;
    }
    if (rw(STEPS) < seen) memset(s_hud, 0, sizeof s_hud);      /* another match */
    seen = rw(STEPS);
    char option[16];
    const int want = !psx_mod_option_value(PACKAGE, "widescreen", "hud_place", option, sizeof option) || strcmp(option, "picture");
    if (tj_watch_top() && tj_top_shown()) {            /* the level from above fills the picture: the names have the health with them */
        s_on = 0;
        tj_ticker_outside(0);
        return;
    }
    const int n = tj_players(), own = tj_online_view(), online = tj_online_playing(), paused = tj_match_paused();
    const float px = (float)s_rect[0], py = (float)s_rect[1], pw = (float)s_rect[2], ph = (float)s_rect[3], row = ph / 240.0f;
    const float size = (float)tj_hud_y(240) / 240.0f;          /* the HUD's size, as chosen */
    char name[4][16];
    uint32_t colour[4];
    for (int i = 0; i < n; ++i) {
        const int tom = psx_mod_read_byte(tj_actor(i) + 237u) != 190u;
        const uint8_t* t = g_tj_colour[tom];
        name[i][0] = 0;
        colour[i] = tj_four_teams() ? (uint32_t)t[0] | (uint32_t)t[1] << 8 | (uint32_t)t[2] << 16 : 0x30D8FFu;
        if (online && tj_names_shown()) tj_online_name(i ^ (!tj_four_on() && tj_cast_swapped()), name[i], sizeof name[i]);
    }

    char number[8];
    s_number = tj_health_text(0, number) ? NUMBER_H : 0.0f;
    int second = 0;
    const char* say = paused ? NULL : tj_ticker(&second);
    /* where the next message goes is said before there is one: a room's change holds the game
     * for some pictures, and the letters would come back in the view for one of them */

    if (own >= 0 && own < n) {       /* the own view alone in the middle: rows 65 to 173 */
        const float above = py + 65.0f * row, below = (float)s_wh - (py + 174.0f * row);
        const float others = (float)(n - 1) * (FACE_W + 12.0f) - 12.0f, wide = (float)s_ww * 0.96f;
        const float k = least(least(least(above, below) / (ROWS + NAME_H + 6.0f), 1.25f * size * row), wide / fmaxf(FACE_W + 8.0f + 2.0f * KEYS_W, others));
        s_on = want && k >= 0.6f * size * row;
        if (paused) return;          /* the pause's page may be anywhere */
        const float mid = (float)s_ww / 2.0f, foot = (float)s_wh - below;
        const int power = powered(own) > 0;
        if (!s_on) powers_inside(own, px, px + pw, py + 65.0f * row, row, size);
        if (s_on) {                  /* over the view the own face in the middle, its buttons at its right; under it the others */
            const float tall = (ROWS + NAME_H) * k, y = (above - tall) / 2.0f;
            const int mine = rs(tj_actor(own) + 384u) < 256;
            half(own, 0, !mine, mid - FACE_W * k / 2.0f, y, k, mine, name[own], colour[own]);
            place_powers(own, mid - (FACE_W / 2.0f + 5.0f) * k, y + NAME_H * k, k, 1);
            half(own, 1, mine, mid + (FACE_W / 2.0f + 4.0f) * k, y + NAME_H * k, k, 0, NULL, 0);
            float x = mid - others * k / 2.0f;
            for (int i = 0; i < n; ++i) if (i != own) {        /* each looks to the middle */
                const int keys = rs(tj_actor(i) + 384u) < 256;
                half(i, 0, !keys, x, foot + (below - tall) / 2.0f, k, keys != (x + FACE_W * k / 2.0f > mid + 1.0f), name[i], colour[i]);
                x += (FACE_W + 12.0f) * k;
            }
        }
        /* the wheel at the right edge, the message at the left of the own face */
        const float room = s_on ? (wide - others * k) / 2.0f : wide / 2.0f;
        const float d = least(least(below * 0.8f, 62.0f * size * row), room / 1.2f);
        place_wheel(own, (float)s_ww * 0.98f - d * 0.6f, foot + (below - d * 1.18f) / 2.0f, d);
        const float free = s_on ? mid - (FACE_W / 2.0f + 6.0f + (power ? POWER_W + 6.0f : 0.0f)) * k : (float)s_ww * 0.98f;
        if (say) tj_ticker_outside(message(0, say, second, (float)s_ww * 0.02f, 2.0f * row, free - (float)s_ww * 0.02f, above - 4.0f * row, 20.0f * size * row));
        else tj_ticker_outside(above > 12.0f * row);
        return;
    }

    /* the bands: over and under (with the picture's own black rows), or at the sides */
    const float under = least(py + 10.0f * row, (float)s_wh - (py + 229.0f * row)), side = px;
    const float names = online && tj_names_shown() ? NAME_H : 0.0f;
    const float k_rows = least(under / (ROWS + names + 3.0f), 1.25f * size * row);
    const float k_side = least(least(side / (KEYS_W + 4.0f), 1.25f * size * row), n > 2 ? 108.0f * row / (2.0f * ROWS + names) : 9999.0f);
    const int rows = k_rows >= k_side;
    const float k = rows ? k_rows : k_side;
    const int room = k >= 0.6f * size * row;
    s_on = want && room;
    if (!paused && !say) tj_ticker_outside(room && n < 3);
    else if (say && !(room && n < 3)) tj_ticker_outside(0);
    if (say && room && rows && n < 3) {      /* between the health and the buttons, under the picture */
        const float edge = s_on ? ((FACE_W > KEYS_W ? FACE_W : KEYS_W) + (powered(n - 1) ? POWER_W : 0.0f)) * k + 12.0f * k : 12.0f * k;
        tj_ticker_outside(message(0, say, second, px + edge, (float)s_wh - under, pw - 2.0f * edge, under, 20.0f * size * row));
    } else if (say && room && !rows && n < 3) {      /* at both sides, half way down */
        const float top = s_on ? vy_free(py, row, k, names) : py + 30.0f * row, h = (s_on ? 116.0f : 210.0f) * row - (top - py);
        tj_ticker_outside(0);
        if (message(0, say, second, side * 0.04f, top, side * 0.92f, h, 20.0f * size * row))
            tj_ticker_outside(message(1, say, second, px + pw + side * 0.04f, top, side * 0.92f, h, 20.0f * size * row));
    }
    for (int i = 0; i < n; ++i) {
        const int part = n > 2 && !(n == 3 && i == 2), right = part && (i & 1), low = n > 2 ? i >= 2 : i;
        const int keys = rs(tj_actor(i) + 384u) < 256;         /* its buttons are at the left */
        const float x0 = right ? px + pw / 2.0f : px, x1 = part && !right ? px + pw / 2.0f : px + pw;
        const float vy = py + (low ? 120.0f : 10.0f) * row;
        const char* nm = names > 0.0f ? name[i] : NULL;
        float wx, wy, d;
        if (!s_on && !paused) powers_inside(i, x0, x1, vy, row, size);
        if (!room) {                 /* in the view, at the foot, on the buttons' side */
            d = 46.0f * size * row;
            wx = keys ? x0 + d * 0.72f : x1 - d * 0.72f;
            wy = vy + 108.0f * row - d * 1.2f;
        } else if (rows) {
            const float band = under, y0 = low ? (float)s_wh - band : 0.0f, m = 6.0f * k;
            const float y = y0 + (band - (ROWS + names) * k) / 2.0f;
            if (s_on) {
                half(i, 0, !keys, keys ? x1 - m - FACE_W * k : x0 + m, y, k, 0, nm, colour[i]);
                half(i, 1, keys, keys ? x0 + m : x1 - m - KEYS_W * k, y + names * k, k, 0, NULL, 0);
                if (!paused) place_powers(i, keys ? x1 - m - (FACE_W + 4.0f) * k : x0 + m + (FACE_W + 4.0f) * k, y + names * k, k, keys);
            }
            d = least(band * 0.96f / 1.18f, 62.0f * size * row);
            wx = (x0 + x1) / 2.0f;
            wy = y0 + (band - d * 1.18f) / 2.0f;
        } else {
            const int face_right = part ? right : keys, keys_right = part ? right : !keys;
            const float y = vy + 1.0f * row, fy = part ? y + (ROWS + names) * k : y;
            const float fx = face_right ? px + pw + (side - FACE_W * k) / 2.0f : (side - FACE_W * k) / 2.0f;
            const float bx = keys_right ? px + pw + (side - KEYS_W * k) / 2.0f : (side - KEYS_W * k) / 2.0f;
            if (s_on) {
                half(i, 0, !keys, fx, y, k, 0, nm, colour[i]);
                half(i, 1, keys, bx, fy, k, 0, NULL, 0);
                if (!paused) place_powers(i, face_right ? px + pw - 4.0f * row : px + 4.0f * row, vy + 4.0f * row, 1.25f * size * row, face_right);
            }
            const float left_rows = 109.0f * row - (ROWS + names) * k;
            d = least(side * 0.8f, 109.0f * row / 1.25f);
            wx = face_right ? px + pw + side / 2.0f : side / 2.0f;
            wy = vy + (109.0f * row - d * 1.18f) / 2.0f;
            if (s_on && left_rows > 45.0f * row) { d = least(side * 0.8f, left_rows / 1.2f); wy = vy + 109.0f * row - d * 1.18f; }
            else if (s_on && part) { d = least(d, ROWS * k / 1.18f); wy = fy; }
        }
        if (d > 62.0f * size * row) { wy += (d - 62.0f * size * row) * 0.59f; d = 62.0f * size * row; }
        place_wheel(i, wx, wy, d);
        if (s_laid[i][WHEEL].on && s_on && !rows && part) s_laid[i][BUTTONS].on = 0;       /* in their place */
    }
}

/* ---- the percentage while the textures are put on the card, before the game ---------- */
static int s_percent = -1;
static int startup_pictures(PSXModWindowPicture* out, int ww, int wh, const int rect[4]) {
    s_ww = ww; s_wh = wh;
    (void)rect;
    if (s_percent < 0 || !s_file.vram) return 0;
    char t[24];
    snprintf(t, sizeof t, "LOADING %d%%", s_percent);
    Laid* l = &s_laid[0][MESSAGE];
    Canvas c;
    const float u = (float)wh / 240.0f, w = 170.0f * u, h = 40.0f * u;
    if (lay(l, hash(14695981039346656037ull, t, strlen(t)), ((float)ww - w) / 2.0f, ((float)wh - h) / 2.0f, w, h, &c)) {
        words(&c, t, w / 2.0f, 3.0f * u, 11.0f * u, 17.0f * u, 0x30D8FFu);
        box(&c, 9.0f * u, 27.0f * u, 152.0f * u, 8.0f * u, 0x501800u);
        box(&c, 10.0f * u, 28.0f * u, 150.0f * u, 6.0f * u, 0x101830u);
        box(&c, 10.0f * u, 28.0f * u, 1.5f * (float)s_percent * u, 6.0f * u, 0xFFC020u);
    }
    if (!l->on) return 0;
    out[0] = l->out;
    return 1;
}
static void startup_show(int percent) {
    if (percent >= 0) file_letters(1);
    s_percent = percent;
    if (percent < 0) {
        file_letters(0);
        memset(&s_laid[0][MESSAGE].key, 0, sizeof s_laid[0][MESSAGE].key);
        s_laid[0][MESSAGE].on = 0;
    }
    psx_mod_set_window_pictures(percent < 0 ? laid_hook : startup_pictures);
}
static void outside_activate(void) {
    psx_mod_set_window_pictures(laid_hook);
    psx_mod_set_startup_show(startup_show);
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_outside_plugin) {
    (void)psx_mod_register_activation_plugin(PLUGIN, outside_activate);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_HUD, hud_filter);
    (void)psx_mod_register_vblank_plugin(PLUGIN, outside_vblank);
}
