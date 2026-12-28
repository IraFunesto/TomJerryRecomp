/* Tom and Jerry in House Trap: the menus, the opening pictures and the book of the
 * levels across the whole window, whatever its shape.
 *
 * All of them are pictures of 640x480 (the book 512x480) put in video memory whole,
 * one at a time (FN_SHOW). Which one it is, is told by its first words; what goes at
 * its sides is made here at the window's own resolution (tomjerry_wide_art.h) and laid
 * on the black bands with the HUD's pictures (tomjerry_outside.c). Only the picture is
 * read, nothing of the game's is written: it is the same on every PC.
 *
 * The book: the page that turns goes on past the left edge of the picture. Its strips
 * are taken from the game's own packets, and the page that lies there, of which the
 * game draws four strips of sixteen, is worked out the same way.
 *
 * Two faults of the book's pages are put right as well: their picture jumped at every
 * seam of the strips they are made of; and a page used to turn at one speed, stopping
 * dead as it touched the book: here it leaves and arrives gently (eased). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "cpu_state.h"
#include "gpu.h"
#include "gpu_render.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"
#include "tomjerry_show.h"
#include "tomjerry_wide_art.h"

#define PLUGIN     "tomjerry.over"   /* one that is always there, none of its functions are used here */
#define FN_SHOW    0x80042814u   /* (picture, 24 bit?, time, .., 640 wide?) */
#define KEPT       0x8005150Cu   /* -> where it keeps the picture that falls into place */
#define FN_CHOOSE  0x80041A78u   /* the page of the languages, at the start */
#define LANGUAGE   0x80032620u   /* EN FR DE ES IT NL DA */
#define FN_SHEET   0x8004B8A8u   /* the page that turns: placed */
#define FN_SHEET_2 0x8004BC6Cu   /* ... done, now the one that lies */
#define FN_SENT    0x80043324u   /* the book's list was sent */
#define BUFFER     0x80051514u   /* the half of the double buffers being filled */
#define SHEETS     0x800736D8u
#define SHEET_STEP 3768u
#define BENEATH    0x80075CF0u   /* the packets of the page beneath, 16 in each half too */
#define FRONT      0x438u        /* 16 packets of 52 bytes */
#define BACK       0xB78u
#define FILM       11            /* the boar's picture: a film too, 256 x 240 */
#define COPYRIGHT  14
#define BOOK       100
#define FLAT       101           /* one colour at its edges: loading */
#define EDGE       8             /* the left side reaches this far over the book */
#define EDGE_ON    40
#define DOWN       0.7f          /* the card draws the pages so many rows higher than they are worked out */
#define OVER       4             /* the picture's last rows, where the game's pages do not come */

extern int g_psx_movie_blanked;          /* main.cpp */
extern void gl_renderer_sync_cpu(void);

static uint32_t rw(uint32_t a) { return psx_mod_read_word(a); }
static int rs(uint32_t a) { return (int16_t)psx_mod_read_half(a); }

typedef struct { float x[4], y[4], w[4], z; int back; uint8_t u[4], v[4], c[4]; uint16_t clut, page; } Strip;   /* w: 1 / how far */
typedef struct { Strip s[32]; int n; } Sheet;
static Sheet s_made, s_sheet, s_lying;     /* being built; on the screen, or as it came to rest; the pages that lie open */

/* first and third word of each picture -> its scene */
static const struct { uint32_t a, b; int scene; } k_pictures[] = {
    {0x38006B00u, 0xB20A422Du, 0}, {0x38005AA0u, 0x2223312Du, 1}, {0x38006780u, 0x423F2829u, 2}, {0x38006640u, 0x5221E32Eu, 3},
    {0x38007180u, 0x1440FD9Eu, 4}, {0x38007060u, 0x520A0421u, 5}, {0x38006640u, 0x1204DB2Du, 6}, {0x38006360u, 0x0253E721u, 7},
    {0x38006560u, 0xA21C2A2Fu, 8}, {0x38005AE0u, 0x02980020u, 9}, {0x38003D60u, 0x12F9E42Eu, BOOK},
    {0x38006360u, 0x02840020u, 12}, {0x38007140u, 0x4F2DF6A3u, 11}, {0x380072C0u, 0x02780020u, 12}, {0x38007BE0u, 0x7AD464EEu, 13},
};
/* the opening's, as in tomjerry_show.h: which of them it is */
static const struct { uint32_t a, b; int logo; } k_logos[] = {
    {0x38006360u, 0x02840020u, TJ_NEWKIDCO}, {0x38007140u, 0x4F2DF6A3u, TJ_CARTOON}, {0x380072C0u, 0x02780020u, TJ_WB},
    {0x38007680u, 0x529EFC21u, TJ_HOUSETRAP}, {0x38007BE0u, 0x7AD464EEu, TJ_TITLE},
};
static int s_next_logo = -1, s_logo = -1;  /* on its way; shown */
static int s_next = -1, s_dark, s_since;   /* on its way; the screen went dark for it; vblanks */
static int s_flat;                         /* the exact depth is off, for so many vblanks yet */
static int s_falls, s_full;                /* it drops into place, bouncing: FN_SHOW does so when the menus open */
static int s_scene = -1, s_fall = 480;     /* shown; rows of it in sight */
static uint8_t* s_rgb;                     /* 640 x 480 */
static uint32_t s_shown;                   /* counts the pictures */
static uint32_t* s_edge[2];                /* its edges from the high-definition pack */
/* The picture FN_SHOW was last asked for: the game's, so it comes with the host's game and
 * goes back with a rollback. Who joined kept the sides of the picture shown before. */
static int32_t s_told = -1;
static int s_other;                        /* vblanks another one than that has been shown */
static int s_fine, s_open;                 /* they are there; the book's pages are drawn */

/* the pictures pieces are taken from, by their middle rows */
static const uint64_t k_sources[] = {
        0x2508A5F6C397FACCull, 0xD904FA79088DF581ull, 0xD0C27C8916CB577Eull, 0x078C35DBDD314D94ull, 0x16296A96E9766448ull,
        0x8624E44957F2254Full, 0x20AC23F59EB38368ull, 0xFDC400774F95EBC7ull, 0xBB27F46BFFA12A7Aull, 0xB3499915CC186E47ull,
};
static int art_source(int k, int x, int y, int w, int h, uint32_t* out) {
    return (size_t)k < sizeof k_sources / sizeof k_sources[0] && psx_mod_hd_picture(k_sources[k], 1, x, y, w, h, out);
}

/* the picture shown, as it is in video memory, to 640 x 480 */
static int take(const GpuDisplayInfo* di, int scene) {
    const uint16_t* v = gpu_get_vram();
    const uint32_t kept = s_falls ? rw(KEPT) : 0u;     /* already gone from the screen: the game's copy of it */
    const int small = di->width < 480u, w = small ? (int)di->width : 640, h = small ? 240 : 480;
    s_next = -1;
    if (!s_rgb && !(s_rgb = malloc(640u * 480u * 3u))) return 0;
    for (int y = 0; y < 480; ++y) {
        uint8_t* d = s_rgb + y * 640 * 3;
        const uint16_t* r = v + ((small ? (int)di->display_y : 0) + y * h / 480) * 1024 + (small ? (int)di->display_x : 0);
        for (int x = 0; x < 640; ++x, d += 3) {
            const int at = x * w / 640;
            if (di->depth24) { memcpy(d, (const uint8_t*)r + 3 * at, 3); continue; }
            const uint32_t p = kept ? psx_mod_read_half(kept + 2u * (uint32_t)(y * 640 + x)) : r[at], a = p & 31u, b = p >> 5 & 31u, c = p >> 10 & 31u;
            d[0] = (uint8_t)(a << 3 | a >> 2); d[1] = (uint8_t)(b << 3 | b >> 2); d[2] = (uint8_t)(c << 3 | c >> 2);
        }
    }
    s_logo = scene == COPYRIGHT ? TJ_COPYRIGHT : scene > 9 && scene < BOOK && !small ? s_next_logo : -1;
    s_fine = 0;
    if (!small && scene != BOOK) {
        uint16_t row[640];
        for (int x = 0; x < 640; ++x) row[x] = kept ? psx_mod_read_half(kept + 2u * (uint32_t)(240 * 640 + x)) : v[240 * 1024 + x];
        static const uint8_t k_own[8] = {3, 255, 6, 255, 1, 255, 4, 8};     /* of k_sources: words may be written on that row */
        const uint64_t id = scene >= 0 && scene < 8 && k_own[scene] < 10u ? k_sources[k_own[scene]] : s_logo >= 0 ? tj_show_id(s_logo) : psx_mod_hd_row(row, 640);
        for (int i = 0; i < 2; ++i) if (!s_edge[i]) s_edge[i] = malloc((size_t)ART_EDGE * 4u * 1920u * 4u);
        s_fine = s_edge[0] && s_edge[1] && psx_mod_hd_picture(id, 0, 0, 0, ART_EDGE, 480, s_edge[0]) && psx_mod_hd_picture(id, 0, 640 - ART_EDGE, 0, ART_EDGE, 480, s_edge[1]);
    }
    s_open = 0;
    s_scene = scene; ++s_shown;
    s_sheet.n = 0;
    s_full = 0;
    return 1;
}
/* What is shown without FN_SHOW: the film, the copyright notice, the loading picture. */
static int same_edges(const GpuDisplayInfo* di) {
    const uint16_t* v = gpu_get_vram() + (di->display_y & 511u) * 1024u;
    const uint16_t c = v[2] & 0x7FFFu;
    if (!c || di->display_y + 240u > 512u) return 0;
    for (int y = 0; y < 240; y += 6) if ((v[y * 1024 + 2] & 0x7FFFu) != c || (v[y * 1024 + 317] & 0x7FFFu) != c) return 0;
    return 1;
}
static void others(const GpuDisplayInfo* di) {
    if (di->disabled) return;
    const uint16_t* v = gpu_get_vram();
    if (di->depth24 && di->width == 256u) {
        if (s_scene == FILM) return;
        const uint16_t* q = v + (di->display_y & 511u) * 1024u + (di->display_x & 1023u);
        if (di->display_y + 240u > 512u || di->display_x + 384u > 1024u) return;
        for (int y = 4; y < 240; y += 8) if (!q[y * 1024 + 3] || !q[y * 1024 + 380]) return;     /* not all there, on the half shown */
        (void)take(di, FILM);
    } else if (di->width == 320u && !di->depth24) {
        const int same = same_edges(di);
        if (same && s_scene != FLAT) (void)take(di, FLAT);
        else if (!same) s_scene = -1;
    } else if (di->width == 640u && di->height >= 400u) {
        if (s_scene >= 0 && s_scene != FILM && s_scene != FLAT) return;
        s_scene = -1;
        /* its board, its floor and its post */
        if ((v[60 * 1024 + 320] & 0x7FFFu) != 0x51E0u && ((v[60 * 1024 + 320] >> 10 & 31u) < 18u || (v[60 * 1024 + 320] & 31u) > 2u)) return;
        if ((v[470 * 1024 + 320] & 0x7FFFu) != (v[470 * 1024 + 2] & 0x7FFFu) || (v[470 * 1024 + 2] & 31u) < 12u || (v[470 * 1024 + 2] >> 10 & 31u) > 8u) return;
        (void)take(di, COPYRIGHT);
    } else if (di->height < 400u) s_scene = -1;
}
static int show_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t at = cpu->gpr[4], a = rw(at), b = rw(at + 8u);
    s_next = 10;
    s_falls = !(cpu->gpr[5] & 255u) && rw(0x80050E2Cu) == 1u && rw(0x80052E54u) != 1u;
    s_dark = s_since = 0;
    for (size_t i = 0; i < sizeof k_pictures / sizeof k_pictures[0]; ++i)
        if (k_pictures[i].a == a && k_pictures[i].b == b) s_next = k_pictures[i].scene;
    s_next_logo = -1;
    for (size_t i = 0; i < sizeof k_logos / sizeof k_logos[0]; ++i)
        if (k_logos[i].a == a && k_logos[i].b == b) s_next_logo = k_logos[i].logo;
    s_told = s_next;
    return 0;
}
static int s_was, s_waits;
static void follow(void) {
    GpuDisplayInfo di;
    gpu_get_display_info(&di);
    if (s_next >= 0) {
        if (di.disabled) s_dark = 1;
        else if (s_dark || s_since > 60) {
            (void)take(&di, s_next);
            if (s_falls) { s_fall = s_was = s_waits = 0; return; }
        }
    } else {
        others(&di);
        /* the host's game came: another picture without FN_SHOW */
        if (s_scene == s_told || s_told < 0 || s_told > 9 || (s_scene > 9 && s_scene != FLAT && s_scene != FILM) || di.disabled || di.depth24 || di.width != 640u || di.height < 400u) s_other = 0;
        else if (++s_other > 6) { s_other = 0; s_falls = 0; (void)take(&di, s_told); }
    }
    s_was = s_fall; s_fall = 480;
    if (s_falls && s_next < 0) {         /* how far down it is: under it all is black */
        const uint16_t* v = gpu_get_vram();
        int y = 480;
        for (; y > 0; --y) {
            const uint16_t* r = v + (y - 1) * 1024;
            int x = 100;
            while (x < 540 && !(r[x] & 0x7FFFu)) x += 20;
            if (x < 540) break;
        }
        /* OpenGL: at first the memory has the picture before it yet, whole */
        s_fall = y == 480 && s_was < 160 && ++s_waits < 8 ? s_was : y;
    }
}
/* OpenGL has the loading picture, and one that drops into place, on the card only: fetched while
 * they are there, and for the first pictures after the screen was dark, when it may have come. Never during a match. */
static void fetch(void) {
    static int since = 100;
    GpuDisplayInfo di;
    if (gr_backend() != GR_BACKEND_OPENGL) return;
    gpu_get_display_info(&di);
    if (di.disabled) { since = 0; return; }
    if (s_falls && s_next < 0 && !di.depth24) { gl_renderer_sync_cpu(); return; }      /* how far down is it? */
    if (di.width != 320u || di.depth24) return;
    if (since < 100) ++since;
    if (s_scene == FLAT || since == 1 || since == 2 || since == 4 || since == 8) gl_renderer_sync_cpu();
}
/* The language chosen in the launcher: its page is left out. Until there it is written at every
 * picture, the first LOADING is in it too. */
static int s_chosen = -2;                  /* -2: not read yet, -1: asked for in the game */
static int chosen_language(void) {
    static const char k_name[7][3] = {"en", "fr", "de", "es", "it", "nl", "da"};
    char v[16] = "";
    if (s_chosen != -2) return s_chosen;
    s_chosen = -1;
    if (psx_mod_option_value("tomjerry.widescreen", "widescreen", "language", v, sizeof v))
        for (int i = 0; i < 7; ++i) if (!strcmp(v, k_name[i])) s_chosen = i;
    return s_chosen;
}
static int s_asked;                        /* the page's turn has come */
static int choose_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    s_asked = 1;
    if (chosen_language() < 0) return 0;
    psx_mod_write_word(LANGUAGE, (uint32_t)s_chosen);
    return 1;
}
static void wide_vblank(void) {
    if (!s_asked && chosen_language() >= 0 && rw(LANGUAGE) != (uint32_t)s_chosen) psx_mod_write_word(LANGUAGE, (uint32_t)s_chosen);
    fetch();
    /* the exact places are known from the start: turning them on later forgets those there are */
    static int exact;
    if (!exact) { exact = 1; psx_mod_set_native_pgxp_depth(1); }
    if (s_flat && !--s_flat) psx_mod_set_native_pgxp_depth(1);
    if (s_next >= 0) ++s_since;
    if (s_falls && s_next < 0) { s_full = s_fall == 480 ? s_full + 1 : 0; if (s_full > 90) s_falls = 0; }
    follow();
}

/* ---- the page that turns ------------------------------------------------------------ */
static uint32_t s_angle_at; static uint16_t s_angle;
static uint32_t s_turned;                  /* counts the changes */

/* corner k at this place of the sheet: turned by m, moved, seen from 1024 away */
static void place(Strip* s, int k, const float m[9], const float t[3], const float at[3]) {
    float c[3];
    for (int i = 0; i < 3; ++i) c[i] = m[3 * i] * at[0] + m[3 * i + 1] * at[1] + m[3 * i + 2] * at[2] + t[i];
    if (c[2] < 512.0f) c[2] = 512.0f;
    s->x[k] = 320.0f + 1024.0f * c[0] / c[2]; s->y[k] = 240.0f + 1024.0f * c[1] / c[2]; s->w[k] = 1024.0f / c[2];
    s->z += c[2];
}
/* A page is 16 strips of 16 columns of its picture, but the game shows 15 of each: the
 * drawing jumped at every seam. Here a strip ends where the next one begins. */
static void whole_strips(uint32_t packets) {
    for (uint32_t i = 0; i < 15u; ++i) for (uint32_t k = 1; k < 4u; k += 2u) {
        const uint32_t at = packets + 52u * i + 12u + 12u * k;
        if (psx_mod_read_byte(at) == 16u * i + 15u) psx_mod_write_byte(at, (uint8_t)(16u * i + 16u));
    }
}
/* Near the pages that lie there the strips one over the other, as the game sorts them: by their
 * exact depth those came through the one landing on them, in slivers. Halfway round the exact
 * depth: it is bent, and hides a part of itself. */
static void flat_book(int on) {
    if (on != (s_flat != 0)) psx_mod_set_native_pgxp_depth(!on);
    s_flat = on ? 8 : 0;                   /* vblanks it lasts yet: a match needs the depth */
}
/* The pages that lie open: the sheet turned over, as the game makes it at the end of a
 * turn, and the one beneath it at the right. */
static void lying_pages(void) {
    static const float k_top[4] = {128, 90, 64, 59}, t[3] = {-451, -417, 2000};
    static const uint8_t k_shade[4] = {0x48, 0x5A, 0x6C, 0x7E};
    s_lying.n = 0;
    for (int right = 0; right < 2; ++right) for (int i = 15; i >= 0; --i) {
        const float m[9] = {right ? 1.0f : -1.0f, 0, 0, 0, 0.9155f, 0, 0, -0.4023f, right ? 0.9155f : -0.9155f};
        Strip* s = &s_lying.s[s_lying.n++];
        s->z = 0.0f;
        for (int k = 0; k < 4; ++k) {
            const int j = i + ((k & 1) ^ !right), low = k >> 1, e = j < 3 ? j : 3;
            const float at[3] = {39.0f * (float)j, k_top[e] + (low ? 824.0f : 0.0f), 0.0f};
            place(s, k, m, t, at);
            s->u[k] = (uint8_t)(right ? (j < 16 ? 16 * j : 255) : j < 16 ? 255 - 16 * j : 0); s->v[k] = low ? 254 : 0;
            s->c[k] = k_shade[e];
        }
        s->clut = right ? 0x7FB0u : 0x7C30u; s->page = right ? 0x008Cu : 0x000Eu;
    }
}
/* The page at the left when the book opens: the game works it out without the coprocessor,
 * so nobody knew how deep it lies, and its words came out crooked beside the side's. */
#define LEFT_PAGE  0x80075580u   /* 10 strips from the middle outwards, for both buffers */
#define LEFT_STEP  0x238u
static void left_page(void) {
    if (!s_lying.n) lying_pages();
    for (uint32_t b = 0; b < 2u; ++b) for (uint32_t i = 0; i < 10u; ++i) for (uint32_t k = 0; k < 4u; ++k) {
        const uint32_t at = LEFT_PAGE + b * LEFT_STEP + 52u * i + 8u + 12u * k, w = rw(at);
        const Strip* s = &s_lying.s[15u - i];
        const int x = (int16_t)w, y = (int16_t)(w >> 16);
        if (abs(x - (int)floorf(s->x[k])) > 1 || abs(y - (int)floorf(s->y[k])) > 1) continue;      /* not it */
        psx_mod_exact_vertex(at, w, (float)x, (float)y, 1024.0f / s->w[k]);
    }
}
static int sheet_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    left_page();
    for (uint32_t i = 0; i < 2u; ++i) { whole_strips(SHEETS + i * SHEET_STEP + FRONT); whole_strips(BENEATH + i * SHEET_STEP); }
    const uint32_t sheet = SHEETS + (rw(BUFFER) & 1u) * SHEET_STEP;
    s_angle_at = sheet + 2u;
    s_angle = psx_mod_read_half(s_angle_at);
    const int a = (int16_t)s_angle;
    if (a > 0 && a < 2048) {
        int e = (int)(1024.5 - 1024.0 * cos((double)a * 3.14159265358979 / 2048.0));
        psx_mod_write_half(s_angle_at, (uint16_t)e);
        flat_book(e < 300 || e > 1750);
        /* its bend grows and goes with the angle: left as it was, the page's end sank beneath the one that lies there */
        const float was = (float)(a < 1024 ? a : 2048 - a), k = (float)(e < 1024 ? e : 2048 - e) / was;
        for (uint32_t i = 0; i < 64u; ++i) {      /* 16 strips, four corners each */
            const uint32_t at = sheet + 0x58u + 64u * (i >> 2) + 8u * (i & 3u) + 4u;
            psx_mod_write_half(at, (uint16_t)(int16_t)lrintf((float)rs(at) * k));
        }
    } else { s_angle_at = 0u; flat_book(1); }
    return 0;
}
static int sheet_done_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    if (s_angle_at) psx_mod_write_half(s_angle_at, s_angle);
    s_angle_at = 0u;
    const uint32_t sheet = SHEETS + (rw(BUFFER) & 1u) * SHEET_STEP;
    float m[9], t[3];
    for (uint32_t i = 0; i < 9u; ++i) m[i] = (float)rs(sheet + 0x18u + 2u * i) / 4096.0f;
    for (uint32_t i = 0; i < 3u; ++i) t[i] = (float)(int32_t)rw(sheet + 8u + 4u * i);
    s_made.n = 0;
    for (uint32_t side = 0; side < 2u; ++side) for (uint32_t i = 0; i < 16u; ++i) {
        Strip* s = &s_made.s[s_made.n];
        const uint32_t p = sheet + (side ? BACK : FRONT) + 52u * i;
        s->z = 0.0f; s->back = (int)side;
        for (uint32_t k = 0; k < 4u; ++k) {
            const uint32_t from = sheet + 0x58u + 64u * i + 8u * (k ^ side), uv = rw(p + 12u + 12u * k);   /* the back: the same corners, left for right */
            const float at[3] = {(float)rs(from), (float)rs(from + 2u), (float)rs(from + 4u)};
            place(s, (int)k, m, t, at);
            s->c[k] = (uint8_t)rw(p + 4u + 12u * k); s->u[k] = (uint8_t)uv; s->v[k] = (uint8_t)(uv >> 8);
            if (side && i == 15u && !(k & 1u)) s->u[k] = 0;      /* (the game's -1: it never showed) */
            if (!k) s->clut = (uint16_t)(uv >> 16);
            if (k == 1u) s->page = (uint16_t)(uv >> 16);
        }
        if ((s->x[1] - s->x[0]) * (s->y[2] - s->y[0]) - (s->x[2] - s->x[0]) * (s->y[1] - s->y[0]) <= 0.0f) continue;   /* seen from behind */
        int at = s_made.n++;                           /* the farthest first */
        for (; at > 0 && s_made.s[at - 1].z < s_made.s[at].z; --at) { const Strip o = s_made.s[at]; s_made.s[at] = s_made.s[at - 1]; s_made.s[at - 1] = o; }
    }
    return 0;
}
static int sent_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    static uint64_t under;               /* the page beneath has another picture */
    const uint16_t* v = gpu_get_vram();
    uint64_t h = 0;
    if (!s_open && s_scene == BOOK && s_next < 0) { s_open = 1; ++s_turned; }
    for (int x = 768; x < 896; x += 4) { uint64_t q; memcpy(&q, v + 250 * 1024 + x, 8); h = (h ^ q) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    for (int x = 768; x < 784; x += 4) { uint64_t q; memcpy(&q, v + 496 * 1024 + x, 8); h = (h ^ q) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    for (int x = 896; x < 960; x += 4) { uint64_t q; memcpy(&q, v + 100 * 1024 + x, 8); h = (h ^ q) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    /* (once at rest the game gets the next one ready there) */
    if (h != under && (s_made.n || !s_sheet.n)) { under = h; ++s_turned; }
    if (s_made.n && (s_sheet.n != s_made.n || memcmp(s_sheet.s, s_made.s, (size_t)s_made.n * sizeof(Strip)))) { s_sheet = s_made; ++s_turned; }
    s_made.n = 0;
    return 0;
}
/* A page of texels, 1, 2 and 4 times as fine (from the high-definition pack, if it has
 * it); kept as long as what it is made from stays the same. */
typedef struct { uint64_t from; int fine; uint32_t age; uint32_t* rgb[3]; } Texels;
static Texels s_texels[4]; static uint32_t s_age;
static void half_of(uint32_t* to, const uint32_t* from, int n) {
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        const uint32_t *a = from + (size_t)(4 * y) * (size_t)n + 2 * x, *b = a + 2 * n;
        const uint32_t rb = (a[0] & 0xFF00FFu) + (a[1] & 0xFF00FFu) + (b[0] & 0xFF00FFu) + (b[1] & 0xFF00FFu) + 0x20002u;
        const uint32_t ag = (a[0] >> 8 & 0xFF00FFu) + (a[1] >> 8 & 0xFF00FFu) + (b[0] >> 8 & 0xFF00FFu) + (b[1] >> 8 & 0xFF00FFu) + 0x20002u;
        to[y * n + x] = (rb >> 2 & 0xFF00FFu) | (ag << 6 & 0xFF00FF00u);
    }
}
static const Texels* texels(uint16_t clut, uint16_t page) {
    const uint16_t* v = gpu_get_vram();
    const uint32_t px = (page & 15u) * 64u, py = (page >> 4 & 1u) * 256u, cx = (clut & 63u) * 16u, cy = clut >> 6 & 511u, wide = page >> 7 & 3u;
    const uint16_t* pal = v + (size_t)cy * 1024u;
    uint64_t h = 0xCBF29CE484222325ull ^ (uint64_t)clut << 16 ^ page, q;
    const uint32_t row = (wide > 1u ? 256u : 64u << wide), across = px + row > 1024u ? 1024u - px : row, colours = cx + (wide ? 256u : 16u) > 1024u ? 1024u - cx : wide ? 256u : 16u;
    for (uint32_t y = 0; y < 256u; ++y) for (uint32_t x = 0; x + 4u <= across; x += 4u) { memcpy(&q, v + (size_t)(py + y) * 1024u + px + x, 8); h = (h ^ q) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    for (uint32_t x = 0; x + 4u <= colours; x += 4u) { memcpy(&q, pal + cx + x, 8); h = (h ^ q) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; }
    Texels* t = &s_texels[0];
    for (int i = 0; i < 4; ++i) {
        if (s_texels[i].rgb[0] && s_texels[i].from == h) { s_texels[i].age = ++s_age; return &s_texels[i]; }
        if (s_texels[i].age < t->age) t = &s_texels[i];
    }
    int empty = 1;
    for (uint32_t x = 0; x < colours; ++x) if (pal[cx + x] & 0x7FFFu) empty = 0;
    for (int i = 0; i < 3; ++i) if (!t->rgb[i] && !(t->rgb[i] = malloc((size_t)(256u << i) * (256u << i) * 4u))) return 0;
    t->from = h; t->age = ++s_age;
    if (empty) {                         /* not loaded yet: a blank page */
        for (int i = 0; i < 65536; ++i) t->rgb[0][i] = 0xFFD4D4D4u;
        t->fine = 0;
        return t;
    }
    t->fine = wide < 2u && psx_mod_hd_pixels(v, (int)px, (int)py, (int)wide, (int)cx, (int)cy, 0, 0, 256, 256, t->rgb[2]);
    if (t->fine) { half_of(t->rgb[1], t->rgb[2], 512); half_of(t->rgb[0], t->rgb[1], 256); return t; }
    for (uint32_t y = 0; y < 256u; ++y) for (uint32_t x = 0; x < 256u; ++x) {
        const uint16_t* r = v + (size_t)(py + y) * 1024u;
        uint32_t p;
        if (!wide) p = pal[(cx + (r[(px + (x >> 2)) & 1023u] >> ((x & 3u) * 4u) & 15u)) & 1023u];
        else if (wide == 1u) p = pal[(cx + (r[(px + (x >> 1)) & 1023u] >> ((x & 1u) * 8u) & 255u)) & 1023u];
        else p = r[(px + x) & 1023u];
        const uint32_t R = p & 31u, G = p >> 5 & 31u, B = p >> 10 & 31u;
        t->rgb[0][y * 256u + x] = 0xFF000000u | (R << 3 | R >> 2) << 16 | (G << 3 | G >> 2) << 8 | (B << 3 | B >> 2);
    }
    return t;
}
/* While the book drops into place the game has not drawn its pages: blank, as its picture is. */
static const Texels* blank(void) {
    static Texels page;
    if (!page.rgb[0] && (page.rgb[0] = malloc(256u * 256u * 4u))) for (int i = 0; i < 65536; ++i) page.rgb[0][i] = 0xFFD6D6D6u;
    return page.rgb[0] ? &page : 0;
}
/* s: window pixels a column of 512, a row; x0, y0: of pixel 0; near: how near what is there is, 0: not asked */
typedef struct { uint32_t* p; int w, h; float sx, sy, x0, y0; float* near; } Glass;
static void strip_draw(const Glass* g, const Strip* s) {
    const Texels* pages = s_open ? texels(s->clut, s->page) : blank();
    if (!pages) return;
    const float across = fabsf(s->x[1] - s->x[0]) * g->sx / 16.0f, down = fabsf(s->y[2] - s->y[0]) * g->sy / 254.0f, big = across > down ? across : down;
    const int level = !pages->fine ? 0 : big > 3.0f ? 2 : big > 1.5f ? 1 : 0, size = 256 << level, last = (size - 1) * 256 - 1;
    const uint32_t* tex = pages->rgb[level];
    const float fine = (float)(256 << level);
    for (int t = 0; t < 2; ++t) {
        float px[3], py[3], at[4], dx[4], dy[4], val[4][3];
        for (int e = 0; e < 3; ++e) {
            const int i = t + e;
            px[e] = (s->x[i] - g->x0) * g->sx; py[e] = (s->y[i] - g->y0) * g->sy;
            val[0][e] = (float)s->u[i] * s->w[i]; val[1][e] = (float)s->v[i] * s->w[i]; val[2][e] = s_open ? (float)s->c[i] : 128.0f; val[3][e] = s->w[i];
        }
        const float ax = px[0], ay = py[0], bx = px[1] - ax, by = py[1] - ay, cx = px[2] - ax, cy = py[2] - ay, det = bx * cy - cx * by;
        if (fabsf(det) < 1e-3f) continue;
        for (int k = 0; k < 4; ++k) {
            const float d1 = val[k][1] - val[k][0], d2 = val[k][2] - val[k][0];
            dx[k] = (d1 * cy - d2 * by) / det; dy[k] = (d2 * bx - d1 * cx) / det;
            at[k] = val[k][0] - dx[k] * ax - dy[k] * ay;
        }
        float top = fminf(ay, fminf(py[1], py[2])), low = fmaxf(ay, fmaxf(py[1], py[2]));
        if (top < 0.0f) top = 0.0f;
        for (int y = (int)ceilf(top - 0.5f); y < g->h && (float)y + 0.5f < low; ++y) {
            const float Y = (float)y + 0.5f;
            float l = 1e9f, r = -1e9f;
            for (int e = 0; e < 3; ++e) {
                const int f = (e + 1) % 3;
                if ((py[e] <= Y) == (py[f] <= Y)) continue;
                const float x = px[e] + (px[f] - px[e]) * (Y - py[e]) / (py[f] - py[e]);
                if (x < l) l = x;
                if (x > r) r = x;
            }
            if (l < 0.0f) l = 0.0f;
            uint32_t* d = g->p + (size_t)y * (size_t)g->w;
            float* near = g->near ? g->near + (size_t)y * (size_t)g->w : 0;
            int x = (int)ceilf(l - 0.5f);
            float now[4];
            for (int k = 0; k < 4; ++k) now[k] = at[k] + dy[k] * Y + dx[k] * ((float)x + 0.5f);
            for (; x < g->w && (float)x + 0.5f < r; ++x) {
                if (near) {
                    if (near[x] > now[3]) { for (int k = 0; k < 4; ++k) now[k] += dx[k]; continue; }
                    near[x] = now[3];
                }
                const float w = fine / now[3];
                int U = (int)(now[0] * w), V = (int)(now[1] * w);
                U = U < 0 ? 0 : U > last ? last : U; V = V < 0 ? 0 : V > last ? last : V;
                const uint32_t* q = tex + (V >> 8) * size + (U >> 8);
                const uint32_t fu = (uint32_t)U & 255u, fv = (uint32_t)V & 255u, w3 = fu * fv >> 8, w1 = fu - w3, w2 = fv - w3, w0 = 256u - fu - fv + w3;
                const uint32_t rb = ((q[0] & 0xFF00FFu) * w0 + (q[1] & 0xFF00FFu) * w1 + (q[size] & 0xFF00FFu) * w2 + (q[size + 1] & 0xFF00FFu) * w3) >> 8 & 0xFF00FFu;
                const uint32_t gg = (q[0] >> 8 & 255u) * w0 + (q[1] >> 8 & 255u) * w1 + (q[size] >> 8 & 255u) * w2 + (q[size + 1] >> 8 & 255u) * w3;
                const uint32_t m = now[2] < 0.0f ? 0u : (uint32_t)now[2];
                uint32_t R = (rb >> 16) * m >> 7, G = (gg >> 8) * m >> 7, B = (rb & 255u) * m >> 7;
                if (R > 255u) R = 255u;
                if (G > 255u) G = 255u;
                if (B > 255u) B = 255u;
                d[x] = 0xFF000000u | R << 16 | G << 8 | B;
                for (int k = 0; k < 4; ++k) now[k] += dx[k];
            }
        }
    }
}
/* the table, the cover and the edges of the pages under the left one, in columns of 640 */
static const char* const k_book[2] = {
    "r 519742 -700 0 12 500\n"
    "p B97949 0 -352,106! -306,106! -486,492! -516,492!\np F09051 0 -348,106! -309,106! -489,492! -511,492!\n"
    "p C6C6C6 0 -290,52! -301,58! -307,84! -314,108! -492,492! 12,492! 12,470!\n"
    "l A6A6A6 1.6 -299,60 -446,492\nl DCDCDC 1.8 -301,66 -452,492\nl A6A6A6 1.6 -303,72 -458,492\nl D8D8D8 1.8 -305,80 -464,492\nl A6A6A6 1.6 -308,88 -470,492\nl DCDCDC 1.6 -310,96 -477,492\nl A6A6A6 1.8 -313,106 -485,492\n",
    "r 519742 630 0 1300 500\n"};

/* ---- what goes on past the edges of a picture, drawn apart ------------------------------ */
/* <tj_data>/HD/SIDES.BIN: "TJSIDES1", how many; for each: scene, side, x, y, w, h in points
 * of the picture and the length of its 4 w x 4 h pixels (0xAARRGGBB, packed). Without it
 * the ones of tomjerry_wide_art.h are drawn. */
const char* tj_data_folder(void);
typedef struct { int32_t scene, side, x, y, w, h; uint32_t size; } LayerHead;
typedef struct { LayerHead h; uint8_t* packed; } Layer;
static Layer s_layers[24];
static int s_layer_count = -1;

static void layers_load(void) {
    char path[600], id[8]; uint32_t n = 0;
    const char* other = getenv("TJ_SIDES");      /* for tests */
    if (s_layer_count >= 0 || (!other && !tj_data_folder()[0])) return;
    s_layer_count = 0;
    if (other) snprintf(path, sizeof path, "%s", other);
    else snprintf(path, sizeof path, "%s/HD/SIDES.BIN", tj_data_folder());
    FILE* f = fopen(path, "rb");
    if (!f) return;
    if (fread(id, 1, 8, f) == 8 && !memcmp(id, "TJSIDES1", 8) && fread(&n, 4, 1, f) == 1 && n <= 24u)
        for (uint32_t i = 0; i < n; ++i) {
            Layer* l = &s_layers[s_layer_count];
            if (fread(&l->h, sizeof l->h, 1, f) != 1 || l->h.w < 1 || l->h.w > 1400 || (uint32_t)l->h.side > 1u || l->h.h < 1 || l->h.h > 480 || l->h.size > 40u << 20) break;
            if (!(l->packed = malloc(l->h.size)) || fread(l->packed, 1, l->h.size, f) != l->h.size) { free(l->packed); l->packed = 0; break; }
            ++s_layer_count;
        }
    fclose(f);
}
static const Layer* layer_of(int scene, int side) {
    layers_load();
    for (int i = 0; i < s_layer_count; ++i) if (s_layers[i].h.scene == scene && s_layers[i].h.side == side) return &s_layers[i];
    return 0;
}
/* columns of the picture it lies over */
static int layer_in(int scene, int side) {
    const Layer* l = layer_of(scene, side);
    const int in = !l ? 0 : side ? 640 - l->h.x : l->h.x + l->h.w;
    return in < 0 ? 0 : in > 160 ? 160 : in;
}
static void layer_draw(Art* t, const Layer* l) {
    const int w = 4 * l->h.w, h = 4 * l->h.h;
    uLongf got = (uLongf)w * (uLongf)h * 4u;
    uint32_t* p = malloc(got);
    const int ok = p && uncompress((uint8_t*)p, &got, l->packed, l->h.size) == Z_OK && got == (uLongf)w * (uLongf)h * 4u;
    for (int y = 0; y < t->h; ++y) {
        uint32_t* d = t->p + (size_t)y * (size_t)t->w;
        const float py = ((float)y + 0.5f) / t->s, v = (py - (float)l->h.y) * 4.0f - 0.5f;
        for (int x = 0; x < t->w; ++x) {
            const float px = t->x0 + ((float)x + 0.5f) / t->s;
            const int join = (px <= 0.0f && px > -1.0f) || (px >= 640.0f && px < 641.0f);
            float u = (px - (float)l->h.x) * 4.0f - 0.5f;
            if (join) u = px <= 0.0f ? floorf(u) : ceilf(u);     /* not mixed with the emptiness beside it */
            if (!ok || u < 0.0f || v < 0.0f || u >= (float)(w - 1) || v >= (float)(h - 1)) continue;
            const uint32_t* q = p + (size_t)v * (size_t)w + (size_t)u;
            const float fu = u - floorf(u), fv = v - floorf(v);
            float a = ((float)(q[0] >> 24) * (1.0f - fu) + (float)(q[1] >> 24) * fu) * (1.0f - fv) + ((float)(q[w] >> 24) * (1.0f - fu) + (float)(q[w + 1] >> 24) * fu) * fv;
            if (join && a > 90.0f) a = 255.0f;     /* no wall shines through at the join */
            if (a > 0.5f) art_mix(d + x, art_between(p, w, h, u + 0.5f, v + 0.5f), a / 255.0f);
        }
    }
    free(p);
}

/* From where the two meet: the picture itself. Between there and its edge what I drew, but where
 * the two are not the same as they meet: there stands somebody, as the picture has it. */
#define JOIN 3.5f
#define JOIN_IN 4
static void join_draw(Art* t, const ArtPicture* pic) {
    const int right = t->join > 320.0f, e = (int)((t->join - t->x0) * t->s);
    const int edge = (int)floorf(((right ? 640.0f : 0.0f) - t->x0) * t->s + (right ? 2.5f : -2.5f));      /* a column past the picture, clear of the one they share */
    uint8_t* other = calloc((size_t)t->h, 1);
    if (!other || e < 0 || e >= t->w) { free(other); return; }
    const int whole = s_scene == 7 || (s_scene == 2 && right);      /* what stands at this edge goes on in the part drawn apart: the fence, Tom's tail */
    for (int y = 0; y < t->h && !whole; ++y)
        if (art_far(art_at(pic, t->join, ((float)y + 0.5f) / t->s), t->p[(size_t)y * (size_t)t->w + (size_t)e]) > (s_scene == 9 ? 12 : 36))      /* the board: some of its black tiles are brown */
            for (int i = y > 4 ? y - 4 : 0; i <= y + 4 && i < t->h; ++i) ++other[i];
    for (int x = 0; x < t->w; ++x) {
        const float px = t->x0 + ((float)x + 0.5f) / t->s;
        if (px <= 0.0f || px >= 640.0f) continue;
        const int all = right ? px <= t->join : px >= t->join;
        for (int y = 0; y < t->h; ++y) {
            uint32_t* d = t->p + (size_t)y * (size_t)t->w + (size_t)x;
            const uint32_t q = art_at(pic, px, ((float)y + 0.5f) / t->s);
            if (all || other[y] > 3u) *d = q;
            else {                                          /* the last points: from one into the other */
                const float in = (right ? 640.0f - px : px) / JOIN, w = in * in * (3.0f - 2.0f * in);
                if (edge >= 0 && edge < t->w) {              /* walls, clouds, shades: from what is at the edge */
                    const uint32_t from = t->p[(size_t)y * (size_t)t->w + (size_t)edge];
                    const int far = art_far(q, from);
                    if (s_scene == 2 && !right && far >= 50) {      /* a stain in the picture's first column, once at the screen's edge */
                        const uint32_t in_it = art_at(pic, t->join, ((float)y + 0.5f) / t->s);
                        if (art_far(in_it, from) < 50) { *d = from; art_mix(d, in_it, w); continue; }
                    }
                    if (far < (t->soft ? 100 : 50)) { *d = from; art_mix(d, q, w); continue; }
                }
                art_mix(d, q, w);
            }
        }
    }
    free(other);
}

/* ---- the pictures for the window ------------------------------------------------------ */
enum { LEFT, RIGHT, UNDER, PIECES };
typedef struct { uint32_t *still, *now; size_t cap; int w, h; uint32_t serial, shown, turned; int cuts[4]; } Piece;
static Piece s_piece[PIECES];
static uint32_t s_serial = 0x57000000u;

static int room(Piece* p, int w, int h) {
    const size_t n = (size_t)w * (size_t)h;
    if (p->cap < n) {
        free(p->still); free(p->now);
        p->still = malloc(n * 4u); p->now = malloc(n * 4u);
        p->cap = p->still && p->now ? n : 0u;
        p->shown = 0u;
    }
    p->w = w; p->h = h;
    return p->cap != 0u;
}
/* off: rows of the picture above the window's first one */
static void make_still(Piece* p, int which, int in, const int rect[4], int off) {
    Art t;
    const Layer* layer = s_scene < BOOK ? layer_of(s_scene, which) : 0;
    t.bare = layer != 0; t.soft = 0;
    t.join = s_scene > 9 ? 0.0f : which == RIGHT ? 640.0f - JOIN : JOIN;
    t.p = p->still; t.w = p->w; t.h = p->h; t.s = (float)rect[3] / 480.0f;
    t.x0 = which == RIGHT ? 640.0f - (float)in : (float)in - (float)p->w / t.s;
    t.a = calloc((size_t)(p->w + 2) * (size_t)p->h, sizeof *t.a);
    memset(p->still, 0, (size_t)p->w * (size_t)p->h * 4u);
    if (!t.a) return;
    const ArtPicture pic = {s_rgb, 640, {s_fine ? s_edge[0] : 0, s_fine ? s_edge[1] : 0}};
    if (s_scene == FLAT) {
        for (size_t i = 0; i < (size_t)p->w * (size_t)p->h; ++i) p->still[i] = 0xFF000000u | (uint32_t)s_rgb[6] << 16 | (uint32_t)s_rgb[7] << 8 | s_rgb[8];
    } else if (s_scene == BOOK) {
        const char* c = k_book[which == RIGHT];
        while (*c) {
            char line[256]; int n = 0;
            while (*c && *c != '\n') { if (n < 255) line[n++] = *c; ++c; }
            if (*c) ++c;
            line[n] = 0;
            art_line(&t, &pic, which == RIGHT, line);
        }
    } else {
        art_scene(&t, &pic, which == RIGHT, k_art[s_scene][which == RIGHT]);
        if (t.join > 0.0f) join_draw(&t, &pic);
        if (layer) layer_draw(&t, layer);
    }
    free(t.a);
    if (off > 0) {                       /* the last rows again below */
        const int k = (int)((float)off * t.s + 0.5f);
        for (int y = 0; y < p->h; ++y) if (s_scene != BOOK || which == RIGHT)
            memmove(p->still + (size_t)y * (size_t)p->w, p->still + (size_t)(y + k < p->h ? y + k : p->h - 1) * (size_t)p->w, (size_t)p->w * 4u);
    }
}
/* the screen is on, but the picture on it was wiped away, or is not there yet */
static int all_dark(const GpuDisplayInfo* di) {
    const uint16_t* v = gpu_get_vram();
    const unsigned words = di->depth24 ? di->width * 3u / 2u : di->width;
    for (unsigned y = 4; y < di->height; y += 12) {
        const uint16_t* r = v + ((di->display_y + y) & 511u) * 1024u;
        for (unsigned x = 5; x < words; x += 29) if (r[(di->display_x + x) & 1023u] & 0x7FFFu) return 0;
    }
    return 1;
}
static Glass glass(const Piece* p, int which, uint32_t* to, const int rect[4], int off) {
    Glass g = {to, p->w, p->h, (float)rect[2] / 512.0f, (float)rect[3] / 480.0f, 0.0f, (float)off + DOWN, 0};
    if (which == LEFT) g.x0 = (float)((int)((float)(EDGE * rect[3]) / 480.0f + 0.5f) - p->w) / g.sx;
    if (which == UNDER) g.y0 = 480.0f - OVER + DOWN;
    return g;
}
/* The turning page's end over the picture's first columns: a strip that lies across the
 * picture's left edge the game leaves out whole, and the page looked cut there. */
static int page_end(PSXModWindowPicture* o, const int rect[4], int off) {
    static Piece p; static uint32_t turned; static int cuts[4], any;
    const int now[4] = {rect[2], rect[3], off, 1};
    if (turned != s_turned || memcmp(now, cuts, sizeof now)) {
        const float sx = (float)rect[2] / 512.0f;
        turned = s_turned; memcpy(cuts, now, sizeof now);
        any = 0;
        for (int i = 0; i < s_sheet.n; ++i) {
            const float* x = s_sheet.s[i].x;
            const float l = fminf(fminf(x[0], x[1]), fminf(x[2], x[3])), h = fmaxf(fmaxf(x[0], x[1]), fmaxf(x[2], x[3]));
            s_sheet.s[i].z = !s_sheet.s[i].back && l < (float)EDGE && h > (float)EDGE ? -1.0f : 1.0f;
            any |= s_sheet.s[i].z < 0.0f;
        }
        if (any && room(&p, (int)((float)EDGE_ON * sx), rect[3])) {
            const size_t n = (size_t)p.w * (size_t)p.h;
            Glass g = {p.now, p.w, p.h, sx, (float)rect[3] / 480.0f, (float)(int)((float)(EDGE * rect[3]) / 480.0f + 0.5f) / sx, (float)off + DOWN, 0};
            if (!(g.near = calloc(n, sizeof(float)))) { any = 0; return 0; }
            for (int i = 0; i < s_sheet.n; ++i) if (s_sheet.s[i].z > 0.0f) strip_draw(&g, &s_sheet.s[i]);
            memset(p.now, 0, n * 4u);
            for (int i = 0; i < s_sheet.n; ++i) if (s_sheet.s[i].z < 0.0f) strip_draw(&g, &s_sheet.s[i]);
            free(g.near);
            p.serial = ++s_serial;
        } else any = 0;
    }
    if (!any) return 0;
    o->pixels = p.now; o->w = p.w; o->h = p.h; o->serial = p.serial; o->y = rect[1];
    o->x = rect[0] + (int)((float)(EDGE * rect[3]) / 480.0f + 0.5f);
    return 1;
}
int tj_wide_pictures(PSXModWindowPicture* out, int room_for, int ww, int wh, const int rect[4]) {
    GpuDisplayInfo di;
    follow();
    gpu_get_display_info(&di);
    (void)wh;
    tj_show_ready(s_next >= 0 ? s_next_logo : s_logo, s_scene >= 0 && s_scene < 10 && s_next < 0, rect);
    if (s_scene < 0 || !s_rgb || di.disabled || rect[3] < 100) return 0;
    if (s_scene == FILM && (di.width != 256u || !di.depth24)) return 0;      /* it is over */
    if (di.depth24 ? g_psx_movie_blanked || all_dark(&di) : s_scene != BOOK && s_scene != FLAT && all_dark(&di)) return 0;   /* the middle is dark: so are the sides */
    const int small = s_scene == FLAT || (s_scene == FILM && di.width == 256u);
    if (!small && (di.width < 480u || di.height < 400u || di.display_x || di.display_y > 40u)) return 0;
    const int off = small ? 0 : (int)di.display_y;
    const int over = s_scene == BOOK ? EDGE : 0;   /* over the picture's first columns */
    const int side[2] = {rect[0], ww - rect[0] - rect[2]};
    int n = 0;
    /* the middle: the opening's pictures in high definition, and the words in the player's language */
    if (s_fall == 480) {
        if (s_scene == FILM && di.depth24 && di.width == 256u) n = tj_show_film(out, room_for, &di, rect);
        else if (s_scene == FLAT) n = tj_show_loading(out, &di, rect);
        else if (s_logo >= 0) {
            n = tj_show_logo(out, s_logo, rect, off);
            const uint8_t* g = s_rgb + (420 * 640 + 90) * 3;
            if (s_logo == TJ_NEWKIDCO) n += tj_show_presents(out + n, rect, off, n ? out->pixels[(size_t)(out->h * 7 / 8) * (size_t)out->w + (size_t)(out->w / 8)] & 0xFFFFFFu
                                                                           : (uint32_t)g[0] << 16 | (uint32_t)g[1] << 8 | g[2]);
        }
    }
    for (int which = 0; which < PIECES && n < room_for; ++which) {
        Piece* p = &s_piece[which];
        const int lies = s_scene < BOOK && layer_of(s_scene, which) ? layer_in(s_scene, which) : 0;
        const int in = which == UNDER || side[which] < 1 ? 0 : s_scene < 10 ? (lies > JOIN_IN ? lies : JOIN_IN) : which == LEFT ? over : 0;
        const int cover = (int)((float)(in * rect[3]) / 480.0f + 0.5f);
        const int w = which == UNDER ? rect[2] : side[which] + cover;
        const int h = which == UNDER ? (off + (s_scene == BOOK ? OVER : 0)) * rect[3] / 480 : rect[3];
        if (w < 1 || h < 1 || (which != UNDER && side[which] < 1)) continue;
        const int cuts[4] = {w, h, rect[2], off};
        const int fresh = p->shown != s_shown || memcmp(cuts, p->cuts, sizeof cuts);
        if (fresh) {
            if (!room(p, w, h)) continue;
            memcpy(p->cuts, cuts, sizeof cuts);
            if (which == UNDER) {        /* the picture's last row, on */
                const ArtPicture pic = {s_rgb, 640, {0, 0}};
                const float k = (s_scene == BOOK ? 512.0f : 640.0f) / (float)w;
                const float first = s_scene == BOOK ? 480.0f - OVER : 479.0f;
                for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
                    p->still[y * w + x] = s_scene == BOOK && ((float)x + 0.5f) * k < 428.0f ? 0xFF000000u | art_shown(0xC6C6C6u) :   /* the pages' thickness */
                        art_at(&pic, ((float)x + 0.5f) * k, fminf(479.0f, first + (float)y * 480.0f / (float)rect[3]));
            } else make_still(p, which, in, rect, off);
            p->shown = s_shown; p->turned = s_turned - 1u;
        }
        const int turns = s_scene == BOOK && which != RIGHT;
        if (fresh || (turns && p->turned != s_turned)) {
            if (turns) {
                memcpy(p->now, p->still, (size_t)w * (size_t)h * 4u);
                Glass g = glass(p, which, p->now, rect, off);
                lying_pages();
                for (int i = 0; i < s_lying.n - (which == LEFT ? 16 : 0); ++i) strip_draw(&g, &s_lying.s[i]);
                g.near = s_sheet.n ? calloc((size_t)w * (size_t)h, sizeof(float)) : 0;
                for (int i = 0; i < s_sheet.n; ++i) strip_draw(&g, &s_sheet.s[i]);
                free(g.near);
            }
            p->turned = s_turned; p->serial = ++s_serial;
        }
        PSXModWindowPicture* o = &out[n];
        o->pixels = turns ? p->now : p->still; o->w = w; o->h = h; o->serial = p->serial;
        o->x = which == RIGHT ? rect[0] + rect[2] - cover : which == LEFT ? 0 : rect[0];
        o->y = which == UNDER ? rect[1] + rect[3] - h : rect[1];
        if (s_fall < 480) {              /* it drops into place: its last rows come first */
            if (which == UNDER) continue;
            const int seen = s_fall * rect[3] / 480;
            if (seen < 1) continue;
            o->pixels += (size_t)(h - seen) * (size_t)w; o->h = seen;
            o->serial = ++s_serial;
        }
        ++n;
    }
    if (s_scene == BOOK && s_open && s_fall == 480 && n < room_for && side[LEFT] > 0) n += page_end(&out[n], rect, off);
    return n;
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_wide_plugin) {
    tj_state_add_more(&s_told, sizeof s_told);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_SHOW, show_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_CHOOSE, choose_filter);
    (void)psx_mod_register_vblank_plugin(PLUGIN, wide_vblank);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_SHEET, sheet_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_SHEET_2, sheet_done_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_SENT, sent_filter);
}
