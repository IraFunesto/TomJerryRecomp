/* Tom and Jerry in House Trap: one's own levels in the level book.
 *
 * The level book (FRONTEND.OVL 0x8004A630) has 15 pages, one a level: a
 * 256x256, 256-colour picture each (BKBIN1P/2P.BIN, loaded whole, sent to
 * VRAM as the page turns) and a name from a text table. This plugin puts the
 * levels of LEVELS/NAME folders after them, as many as there are, each with
 * its own picture and name; L1 turns straight to them, R1 back.
 *
 *   LEVELS/BOOK.txt             page N NAME   1-15: instead of that level;
 *                                             over 15: after the original ones,
 *                                             in this order
 *                               hide NAME     not in the book
 *                               (folders it does not name: at the end)
 *   LEVELS/NAME/PAGE.txt        title ONE|TWO   the name on the page (two lines)
 *                               like N          the original level it takes the
 *                                               rest from (opponent, music)
 *   LEVELS/NAME/PREVIEW.png     its picture (or .jpg, .bmp), any size
 *
 * The book itself goes on counting 0-14: it shows a window of 15 pages of a
 * longer list, moved (by 7) at its ends while no page is turning, and what
 * the pages next to the open one hold is changed in RAM. The level number the
 * rest of the game sees is always one of its own, so saves are not touched. */

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif

#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../psxrecomp/runtime/third_party/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define FN_BOOK_INIT  0x8004C09Cu  /* the pages are loaded, about to be shown: sp+28 = the first picture */
#define INIT_RETURN   0x8004A610u
#define FN_BOOK_PAD   0x8004F938u  /* called once a frame by the book's loop */
#define PAD_RETURN    0x8004A864u
#define FN_BOOK_END   0x8004D0B8u  /* called as the book closes */
#define END_PLAY      0x8004ADD8u  /* ... with a level chosen */
#define END_BACK      0x8004AE04u
#define END_IDLE      0x8004AE78u
#define LEVEL_VAR     0x80032628u
#define HIGHEST       0x8003262Cu
#define DEMO          0x8003263Eu  /* 1: the demo plays */
#define PAD_EDGE      0x80032744u
#define PAD_L1        0x0400u
#define PAD_R1        0x0800u
#define V_FORWARD     0x80051D10u  /* a page turning, to the next / the one before */
#define V_BACK        0x80051D12u
#define V_PAGE        0x80051D14u  /* the page turned to */
#define V_OPEN        0x80051D18u  /* the page open */
#define V_TEXT        0x80051D1Au  /* its text: one a page */
#define V_LAST        0x80051D1Cu  /* V_PAGE a frame ago */
#define V_AUTO        0x8005223Cu  /* the book turns to the newest level by itself */
#define SHEET         0x800736DAu  /* the turning sheet's angle, two copies */
#define SHEET_STEP    3768u
#define PICTURES      0x80077688u  /* 15 pointers to TIMs */
#define NAMES_PTR     0x80077628u
#define RECTS_PTR     0x80052E28u
#define GAME_WIN_AT   0x8003E2D8u  /* GAME.OVL: sw v0,HIGHEST */
#define GAME_WIN      0xAC22262Cu

#define PAGES    15
#define MAX_OWN  400
#define TIM_CLUT 20u
#define TIM_PIX  544u
/* the picture inside the frame */
#define PIC_X0 17
#define PIC_Y0 17
#define PIC_X1 241
#define PIC_Y1 186

const char* tj_data_folder(void);   /* tomjerry_disc_files.c */
int tj_level_missing(const char* name, char* first, size_t cap);

typedef struct { char name[64], title[80]; int like, order; } Own;
static Own s_own[MAX_OWN], s_swap[PAGES];   /* after the 15; instead of one of them */
static int s_nown;
static int s_on, s_active;                  /* the book is open */
static int s_base, s_top;                   /* list index of the window's page 0; highest original page */
static int s_slot[PAGES];                   /* the list's page (index into pages) in each picture's place */
static uint8_t* s_orig;                     /* the 15 pictures as loaded */
static uint32_t s_tim[PAGES];
static int s_text_at = -1, s_text_page = -1;
static uint32_t s_text_ptr, s_text_rect[2];
static char s_play[64], s_back[64];         /* the level being played; the page to open the book on */
static int s_play_like, s_play_top;

#define SLOT_BYTES (TIM_PIX - TIM_CLUT + 65536u)

static int get16(uint32_t a) { return (int16_t)psx_mod_read_half(a); }
static void set16(uint32_t a, int v) { psx_mod_write_half(a, (uint16_t)v); }

/* ---- the folders ------------------------------------------------------------ */
static FILE* level_file(const char* name, const char* file) {
    char p[1300];
    snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/%s/%s", tj_data_folder(), name, file);
    return fopen(p, "rb");
}

/* The game's letters are Latin-1, all drawn as capitals, and only those its
 * six languages need: the others as the nearest one it has. */
static const char* letter(uint8_t c) {
    static char one[2];
    static const struct { uint8_t c; const char* as; } kNear[] = {
        {0xC0, "\xE0"}, {0xC2, "A"}, {0xC3, "A"}, {0xC7, "C"}, {0xCA, "E"}, {0xCB, "E"}, {0xCE, "I"}, {0xCF, "I"}, {0xD2, "\xD3"},
        {0xD4, "O"}, {0xD5, "O"}, {0xD9, "\xDA"}, {0xDB, "U"}, {0xDD, "Y"}, {0xDF, "SS"}, {0xE2, "A"}, {0xE3, "A"}, {0xE7, "C"},
        {0xEA, "E"}, {0xEB, "E"}, {0xEC, "\xCC"}, {0xEE, "I"}, {0xEF, "I"}, {0xF1, "\xD1"}, {0xF2, "\xD3"}, {0xF4, "O"},
        {0xF5, "O"}, {0xF9, "\xDA"}, {0xFA, "\xDA"}, {0xFB, "U"}, {0xFD, "Y"}, {0xFF, "Y"}};
    for (size_t i = 0; i < sizeof kNear / sizeof kNear[0]; ++i)
        if (kNear[i].c == c) return kNear[i].as;
    one[0] = (char)(c >= 0x7F && c < 0xC0 ? ' ' : c);
    return one;
}

static void own_read(Own* o, const char* name) {
    memset(o, 0, sizeof *o);
    snprintf(o->name, sizeof o->name, "%s", name);
    o->like = 1;
    o->order = 1 << 20;
    FILE* f = level_file(name, "PAGE.txt");
    char line[256];
    while (f && fgets(line, sizeof line, f)) {
        int n;
        char* e = line + strcspn(line, "\r\n");
        *e = 0;
        char* s = line + strspn(line, " \t\xef\xbb\xbf");
        if (sscanf(s, "like %d", &n) == 1 && n >= 1 && n <= PAGES) o->like = n;
        if (!strncmp(s, "title ", 6)) {
            size_t k = 0;
            for (const uint8_t* q = (const uint8_t*)s + 6; *q && k + 1 < sizeof o->title; ++q) {
                uint8_t c = *q;
                if ((c == 0xC2 || c == 0xC3) && (q[1] & 0xC0) == 0x80) { c = (uint8_t)(c == 0xC3 ? q[1] + 0x40 : q[1]); ++q; }
                else if (c >= 0xC4) {           /* a letter beyond Latin-1 */
                    while ((q[1] & 0xC0) == 0x80) ++q;
                    c = ' ';
                }
                for (const char* a = c == '|' ? "\n" : letter(c); *a && k + 1 < sizeof o->title; ++a) o->title[k++] = *a;
            }
            o->title[k] = 0;
        }
    }
    if (f) fclose(f);
    if (!o->title[0]) {
        snprintf(o->title, sizeof o->title, "%s", name);
        for (char* c = o->title; *c; ++c) if (*c == '_') *c = ' ';
    }
}

static int own_cmp(const void* a, const void* b) {
    const Own *x = (const Own*)a, *y = (const Own*)b;
    return x->order != y->order ? (x->order < y->order ? -1 : 1) : strcasecmp(x->name, y->name);
}

static int playable(const char* name) {
    char file[80];
    snprintf(file, sizeof file, "%s.txt", name);
    FILE* f = level_file(name, file);
    if (!f) return 0;
    fclose(f);
    char first[64];
    const int missing = tj_level_missing(name, first, sizeof first);
    if (missing)                            /* the game would stop while loading it */
        fprintf(stdout, "TOMJERRY BOOK: %s is left out, %d model(s) missing (%s%s)\n", name, missing, first,
                strncmp(first, "TT_", 3) ? "" : ": the objects of Tiny Toon, imported with tjedit");
    return !missing;
}

static void read_pages(void) {
    static struct { char name[64]; int page; } said[MAX_OWN];
    int nsaid = 0;
    char p[1200], line[256], got[64];
    s_nown = 0;
    memset(s_swap, 0, sizeof s_swap);
    snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/BOOK.txt", tj_data_folder());
    FILE* f = fopen(p, "rb");
    while (f && nsaid < MAX_OWN && fgets(line, sizeof line, f)) {
        int n = -1;
        if (sscanf(line, " page %d %63[A-Za-z0-9_-]", &n, got) != 2) {
            n = -1;
            if (sscanf(line, " hide %63[A-Za-z0-9_-]", got) != 1) continue;
        }
        if (!playable(got)) continue;
        snprintf(said[nsaid].name, sizeof got, "%s", got);
        said[nsaid++].page = n;
        if (n >= 1 && n <= PAGES) own_read(&s_swap[n - 1], got);
        else if (n > PAGES && s_nown < MAX_OWN) { own_read(&s_own[s_nown], got); s_own[s_nown++].order = n; }
    }
    if (f) fclose(f);
    snprintf(p, sizeof p, "%s/RESOURCE/LEVELS", tj_data_folder());
    DIR* d = opendir(p);
    struct dirent* e;
    while (d && (e = readdir(d)) != NULL && s_nown < MAX_OWN) {
        int k, known = 0;
        if (e->d_name[0] == '.' || strlen(e->d_name) > 31) continue;
        if (sscanf(e->d_name, "LEVEL%d", &k) == 1 && k >= 1 && k <= PAGES) continue;
        for (int i = 0; i < nsaid; ++i) known |= !strcasecmp(said[i].name, e->d_name);
        if (!known && playable(e->d_name)) own_read(&s_own[s_nown++], e->d_name);
    }
    if (d) closedir(d);
    qsort(s_own, (size_t)s_nown, sizeof s_own[0], own_cmp);
}

/* ---- a picture -------------------------------------------------------------- */
typedef struct { int lo, hi, count; } Box;
static int s_shift;
static uint16_t s_cols[32768];
static int s_hist[32768];
static int col_cmp(const void* a, const void* b) {
    return ((*(const uint16_t*)a >> s_shift) & 31) - ((*(const uint16_t*)b >> s_shift) & 31);
}

/* the slot's bytes (palette, header, pixels) showing a picture in the frame
 * of the book's own pages */
static void compose(const char* name, uint8_t* slot) {
    static uint16_t img[256][256];
    static uint8_t near_[32768];
    const uint8_t* of = s_orig;             /* page 1: its frame and paper */
    uint16_t pal[256];
    memcpy(pal, of, 512);
    const uint8_t* px = of + TIM_PIX - TIM_CLUT;
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) img[y][x] = pal[px[256 * y + x]] & 0x7FFF;
    static const char* const ext[] = {"PREVIEW.png", "PREVIEW.jpg", "PREVIEW.bmp"};
    int w = 0, h = 0, c = 0;
    uint8_t* rgb = NULL;
    for (int i = 0; i < 3 && !rgb; ++i) {
        FILE* f = level_file(name, ext[i]);
        if (!f) continue;
        rgb = stbi_load_from_file(f, &w, &h, &c, 3);
        fclose(f);
        if (!rgb) fprintf(stdout, "TOMJERRY BOOK: %s/%s not understood\n", name, ext[i]);
    }
    const int W = PIC_X1 - PIC_X0, H = PIC_Y1 - PIC_Y0;
    /* the whole frame filled: the longer side of the picture is cut */
    double sx = 1, sy = 1, ox = 0, oy = 0;
    if (rgb) {
        const double k = (double)w / W < (double)h / H ? (double)w / W : (double)h / H;
        sx = sy = k;
        ox = (w - W * k) / 2;
        oy = (h - H * k) / 2;
    }
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            double v[3] = {60.0 + 60.0 * y / H, 90.0 + 70.0 * y / H, 170.0 + 50.0 * y / H};   /* no picture: a sky */
            if (rgb) {                      /* the mean of the pixels under this one */
                int x0 = (int)(ox + x * sx), x1 = (int)(ox + (x + 1) * sx), y0 = (int)(oy + y * sy), y1 = (int)(oy + (y + 1) * sy), n = 0;
                if (x1 <= x0) x1 = x0 + 1;
                if (y1 <= y0) y1 = y0 + 1;
                v[0] = v[1] = v[2] = 0;
                for (int j = y0; j < y1 && j < h; ++j)
                    for (int i = x0; i < x1 && i < w; ++i, ++n)
                        for (int a = 0; a < 3; ++a) v[a] += rgb[3 * (j * w + i) + a];
                for (int a = 0; a < 3 && n; ++a) v[a] /= n;
            }
            static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
            int q[3];
            for (int a = 0; a < 3; ++a) {
                q[a] = (int)(v[a] / 255.0 * 31.0 + (bayer[y & 3][x & 3] + 0.5) / 16.0);
                if (q[a] > 31) q[a] = 31;
            }
            img[y + PIC_Y0][x + PIC_X0] = (uint16_t)(q[0] | q[1] << 5 | q[2] << 10);
        }
    stbi_image_free(rgb);
    /* 255 colours: median cut */
    memset(s_hist, 0, sizeof s_hist);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) ++s_hist[img[y][x]];
    int n = 0, nb = 1;
    for (int i = 0; i < 32768; ++i) if (s_hist[i]) s_cols[n++] = (uint16_t)i;
    Box b[255] = {{0, n, 65536}};
    while (nb < 255) {
        int best = -1, bs = 0;
        double bv = 0;
        for (int i = 0; i < nb; ++i) {
            if (b[i].hi - b[i].lo < 2) continue;
            for (int s = 0; s < 15; s += 5) {
                int lo = 31, hi = 0;
                for (int k = b[i].lo; k < b[i].hi; ++k) {
                    const int v = (s_cols[k] >> s) & 31;
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
                const double v = (double)(hi - lo) * (hi - lo) * (64 + b[i].count);
                if (hi > lo && v > bv) { bv = v; best = i; bs = s; }
            }
        }
        if (best < 0) break;
        s_shift = bs;
        qsort(s_cols + b[best].lo, (size_t)(b[best].hi - b[best].lo), 2, col_cmp);
        int sum = 0, k = b[best].lo;
        while (k < b[best].hi - 1) { sum += s_hist[s_cols[k++]]; if (sum * 2 >= b[best].count) break; }
        b[nb++] = (Box){k, b[best].hi, b[best].count - sum};
        b[best].hi = k;
        b[best].count = sum;
    }
    memcpy(slot, of, SLOT_BYTES);
    uint16_t* out = pal;
    out[0] = 0;
    for (int i = 0; i < 255; ++i) {
        double v[3] = {0, 0, 0}, m = 0;
        for (int k = i < nb ? b[i].lo : 0; i < nb && k < b[i].hi; ++k) {
            const int q = s_cols[k], t = s_hist[q];
            for (int a = 0; a < 3; ++a) v[a] += (double)t * ((q >> (5 * a)) & 31);
            m += t;
            near_[q] = (uint8_t)(i + 1);
        }
        const int q = m > 0 ? (int)(v[0] / m + .5) | (int)(v[1] / m + .5) << 5 | (int)(v[2] / m + .5) << 10 : 0;
        out[i + 1] = (uint16_t)(q ? q : 0x0421);   /* 0 would be see-through */
    }
    memcpy(slot, pal, 512);
    uint8_t* pix = slot + TIM_PIX - TIM_CLUT;
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) pix[256 * y + x] = near_[img[y][x]];
}

/* ---- the window --------------------------------------------------------------- */
static int page_count(void) { return s_top + 1 + s_nown; }
/* what a page of the list shows: an own level, or NULL an original page as it is */
static const Own* page_own(int page) {
    if (page > s_top) return &s_own[page - s_top - 1];
    return s_swap[page].name[0] ? &s_swap[page] : NULL;
}

static void fill_slot(int k, int page) {
    if (k < 0 || k >= PAGES || page < 0 || page >= page_count() || s_slot[k] == page) return;
    static uint8_t buf[SLOT_BYTES];
    const Own* o = page_own(page);
    const uint8_t* src = buf;
    if (o) compose(o->name, buf);
    else src = s_orig + (size_t)page * SLOT_BYTES;
    /* the palette and the pixels, not the header between: it says where in VRAM */
    for (uint32_t i = 0; i < SLOT_BYTES; i += 4) {
        if (i >= 512u && i < TIM_PIX - TIM_CLUT) continue;
        uint32_t w;
        memcpy(&w, src + i, 4);
        psx_mod_write_word(s_tim[k] + TIM_CLUT + i, w);
    }
    s_slot[k] = page;
}

static void text_restore(void) {
    if (s_text_at < 0) return;
    const uint32_t rects = psx_mod_read_word(RECTS_PTR) + 8u * (uint32_t)s_text_at;
    psx_mod_write_word(psx_mod_read_word(NAMES_PTR) + 4u * (uint32_t)s_text_at, s_text_ptr);
    psx_mod_write_word(rects, s_text_rect[0]);
    psx_mod_write_word(rects + 4u, s_text_rect[1]);
    s_text_at = s_text_page = -1;
}

/* the open page's name; its letters are kept in a picture far from the open page */
static void text_set(int v) {
    const int page = s_base + v;
    if (s_text_at == v && s_text_page == page) return;
    text_restore();
    const Own* o = page_own(page);
    const uint32_t at = psx_mod_read_word(NAMES_PTR) + 4u * (uint32_t)v, rect = psx_mod_read_word(RECTS_PTR) + 8u * (uint32_t)v;
    s_text_at = v;
    s_text_page = page;
    s_text_ptr = psx_mod_read_word(at);
    s_text_rect[0] = psx_mod_read_word(rect);
    s_text_rect[1] = psx_mod_read_word(rect + 4u);
    if (!o) {                               /* an original page, its name from its own place */
        const uint32_t r = psx_mod_read_word(RECTS_PTR) + 8u * (uint32_t)page;
        const uint32_t name = psx_mod_read_word(psx_mod_read_word(NAMES_PTR) + 4u * (uint32_t)page);
        const uint32_t r0 = psx_mod_read_word(r), r1 = psx_mod_read_word(r + 4u);
        psx_mod_write_word(at, name);
        psx_mod_write_word(rect, r0);
        psx_mod_write_word(rect + 4u, r1);
        return;
    }
    const int far_ = (v + 7) % PAGES;
    const uint32_t mem = s_tim[far_] + TIM_PIX;
    s_slot[far_] = -1;
    int longest = 1, lines = 1, run = 0;
    for (size_t i = 0; i <= strlen(o->title); ++i) {
        psx_mod_write_byte(mem + (uint32_t)i, (uint8_t)o->title[i]);
        if (o->title[i] == '\n') { ++lines; run = 0; }
        else if (o->title[i] && ++run > longest) longest = run;
    }
    int w = 270 / longest;
    if (w > 22) w = 22;
    psx_mod_write_word(at, mem);
    set16(rect, 252 - w * longest / 2);
    set16(rect + 2u, lines > 1 ? 390 : 400);
    set16(rect + 4u, w);
    set16(rect + 6u, 25);
}

static void window_set(int base, int v) {
    s_base = base;
    set16(V_PAGE, v);
    set16(V_OPEN, v);
    set16(V_LAST, v);
    set16(V_TEXT, v);
}

static void window_fill(int v) {
    for (int k = v - 1; k <= v + 1; ++k) fill_slot(k, s_base + k);
    const int last = page_count() - 1 - s_base;
    psx_mod_write_word(HIGHEST, (uint32_t)(last > PAGES - 1 ? PAGES - 1 : last));
}

static int book_init(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (cpu->gpr[31] != INIT_RETURN || !tj_data_folder()[0]) return 0;
    s_active = 0;
    s_text_at = s_text_page = -1;
    if (!s_orig) s_orig = (uint8_t*)malloc((size_t)PAGES * SLOT_BYTES);
    if (!s_orig) return 0;
    for (int k = 0; k < PAGES; ++k) {
        s_tim[k] = psx_mod_read_word(PICTURES + 4u * (uint32_t)k);
        if (psx_mod_read_word(s_tim[k]) != 0x10u || psx_mod_read_word(s_tim[k] + 4u) != 9u) return 0;
        for (uint32_t i = 0; i < SLOT_BYTES; i += 4) {
            const uint32_t w = psx_mod_read_word(s_tim[k] + TIM_CLUT + i);
            memcpy(s_orig + (size_t)k * SLOT_BYTES + i, &w, 4);
        }
        s_slot[k] = k;
    }
    read_pages();
    s_top = (int)psx_mod_read_word(HIGHEST);
    if (s_top < 0 || s_top >= PAGES) s_top = s_top < 0 ? 0 : PAGES - 1;
    for (int k = 0; k <= s_top; ++k) if (s_swap[k].name[0]) s_slot[k] = -1;
    s_active = 1;
    s_base = 0;
    /* back from one's own level: the book opens on its page */
    for (int i = 0; s_back[0] && i < s_nown; ++i)
        if (!strcmp(s_own[i].name, s_back)) {
            const int page = s_top + 1 + i, v = page < PAGES - 1 ? page : 7;
            window_set(page - v, v);
            psx_mod_write_word(V_AUTO, 0);
            psx_mod_write_word(cpu->gpr[29] + 28u, s_tim[v]);
        }
    s_back[0] = s_play[0] = 0;
    window_fill(get16(V_PAGE));
    text_set(get16(V_PAGE));                /* before the first picture: it stays on the paper */
    fprintf(stdout, "TOMJERRY BOOK: %d original pages, %d own level(s)\n", s_top + 1, s_nown);
    fflush(stdout);
    return 0;
}

/* turn from the open page straight to another */
static void jump(int page) {
    const int from = s_base + get16(V_PAGE), fwd = page > from;
    const int v = page < 7 ? page : 7, old = fwd ? v - 1 : v + 1;
    text_restore();
    fill_slot(old, from);                  /* what the turning sheet shows */
    window_set(page - v, old);
    fill_slot(v, page);
    set16(V_PAGE, v);
    set16(fwd ? V_FORWARD : V_BACK, 1);
    for (uint32_t i = 0; i < 2; ++i) set16(SHEET + SHEET_STEP * i, fwd ? 0 : 2048);
    set16(0x80051D20u, fwd ? 11 : 0);      /* as the game does when it turns a page */
    set16(0x80051D22u, 0);
    psx_mod_write_word(0x80051D08u, 0);
    psx_mod_write_word(0x80051D0Cu, 50);
    psx_mod_write_word(V_AUTO, 0);
}

static int book_pad(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_active || cpu->gpr[31] != PAD_RETURN || get16(V_FORWARD) || get16(V_BACK)) return 0;
    int v = get16(V_PAGE);
    if (v < 0 || v >= PAGES || v != get16(V_LAST) || v != get16(V_OPEN)) return 0;
    const uint32_t pad = psx_mod_read_word(PAD_EDGE);
    if (s_nown && pad == PAD_L1 && s_base + v <= s_top) { jump(s_top + 1); return 0; }
    if (s_nown && pad == PAD_R1 && s_base + v > s_top) { jump(s_top); return 0; }
    if (v == PAGES - 1 && s_base + v < page_count() - 1) { text_restore(); v -= 7; window_set(s_base + 7, v); }
    else if (v == 0 && s_base > 0) {
        const int k = s_base < 7 ? s_base : 7;
        text_restore();
        v = k;
        window_set(s_base - k, v);
    }
    window_fill(v);
    text_set(v);
    return 0;
}

/* the page's name is being written: also how to get to the other levels, between
 * the page's own SELECT and BACK; after a won level the game has its SAVE there,
 * so the line goes under the name */
#define V_AFTER_LEVEL 0x80032636u
#define FN_TEXT       0x8004776Cu
#define NAME_RETURN   0x8004A96Cu
static int book_text(struct CPUState* cpu, uint32_t address) {
    (void)address;
    static int s_hint;               /* our own line comes through here too */
    if (s_hint || !s_active || !s_nown || cpu->gpr[31] != NAME_RETURN) return 0;
    tj_busy(&s_hint, 1, 0);
    const int after = get16(V_AFTER_LEVEL) != 0;
    const int ok = tj_book_hint(cpu, s_base + get16(V_PAGE) > s_top, after ? 248 : 280, after ? 450 : 41);
    s_hint = 0;
    return !ok;
}

static int book_end(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t ra = cpu->gpr[31];
    if (!s_active || (ra != END_PLAY && ra != END_BACK && ra != END_IDLE)) return 0;
    const int page = s_base + get16(V_PAGE);
    text_restore();
    s_active = 0;
    psx_mod_write_word(HIGHEST, (uint32_t)s_top);
    s_play[0] = s_back[0] = 0;
    int level = page <= s_top ? page : 0;
    if (ra == END_PLAY && page > s_top && page < page_count()) {
        const Own* o = page_own(page);
        snprintf(s_play, sizeof s_play, "%s", o->name);
        snprintf(s_back, sizeof s_back, "%s", o->name);
        s_play_like = o->like;
        s_play_top = s_top;
        level = o->like - 1;
        fprintf(stdout, "TOMJERRY BOOK: %s chosen (as level %d)\n", s_play, o->like);
        fflush(stdout);
    }
    set16(V_PAGE, level);                   /* the level number the game goes on with */
    set16(V_LAST, level);
    return 0;
}

/* the own level (folder) the book chose for this level number; NULL: none */
const char* tj_book_level(uint32_t level) {
    if (!s_on || !s_play[0] || level != (uint32_t)s_play_like || get16(DEMO) == 1) return NULL;
    return s_play;
}

/* winning one's own level opens no original one */
static void book_vblank(void) {
    if (s_play[0] && psx_mod_read_word(GAME_WIN_AT) == GAME_WIN && psx_mod_read_word(HIGHEST) != (uint32_t)s_play_top)
        psx_mod_write_word(HIGHEST, (uint32_t)s_play_top);
}

static void book_activate(void) {
    if (!s_on) {
#define ADD(x) tj_state_add_more(&(x), sizeof(x))
        ADD(s_active); ADD(s_base); ADD(s_top); ADD(s_slot); ADD(s_tim); ADD(s_text_at); ADD(s_text_page);
        ADD(s_text_ptr); ADD(s_text_rect); ADD(s_play); ADD(s_back); ADD(s_play_like); ADD(s_play_top); ADD(s_shift);
#undef ADD
    }
    s_on = 1;
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_book_plugin) {
    (void)psx_mod_register_activation_plugin("tomjerry.book", book_activate);
    (void)psx_mod_register_vblank_plugin("tomjerry.book", book_vblank);
    (void)psx_mod_register_function_filter_plugin("tomjerry.book", FN_BOOK_INIT, book_init);
    (void)psx_mod_register_function_filter_plugin("tomjerry.book", FN_BOOK_PAD, book_pad);
    (void)psx_mod_register_function_filter_plugin("tomjerry.book", FN_BOOK_END, book_end);
    (void)psx_mod_register_function_filter_plugin("tomjerry.book", FN_TEXT, book_text);
}
