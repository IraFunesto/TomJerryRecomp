/* Tom and Jerry in House Trap: the opening in high definition, and its words in the
 * player's language.
 *
 * The logos are shown in 24 bits, where the high-definition textures do not reach: they
 * are taken from the pack here (hd_textures.c) and laid over the game's. The film of the
 * boar and the words come from <tj_data>/HD/SHOW.BIN: the film's still part, for each of
 * its frames the part that moves, by which colours a frame is known, and LOADING... and
 * PRESENTS... seven times. What is missing there, or not known, stays as the game has it.
 *
 * All is made ready at the window's size by a thread of its own. Nothing of the game's
 * memory is written. */
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "gpu.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"
#include "tomjerry_show.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../psxrecomp/runtime/third_party/stb_image.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define LANGUAGE 0x80032620u         /* EN FR DE ES IT NL DA */
const char* tj_data_folder(void);

/* ---- SHOW.BIN: "TJSHOWS1", how many, the parts (made by hand, personal) ------------------ */
enum { P_STILL, P_FRAME, P_KNOWN, P_WORD };
typedef struct { int32_t kind, index, x, y, w, h, extra, size; } PartHead;
typedef struct { PartHead h; uint8_t* d; } Part;
static Part s_part[96];
static int s_parts = -1;

static void parts_load(void) {
    const char* other = getenv("TJ_SHOW");       /* for tests */
    char path[600], id[8]; int32_t n = 0;
    if (s_parts >= 0 || (!other && !tj_data_folder()[0])) return;
    s_parts = 0;
    if (other) snprintf(path, sizeof path, "%s", other);
    else snprintf(path, sizeof path, "%s/HD/SHOW.BIN", tj_data_folder());
    FILE* f = fopen(path, "rb");
    if (!f) return;
    if (fread(id, 1, 8, f) == 8 && !memcmp(id, "TJSHOWS1", 8) && fread(&n, 4, 1, f) == 1 && n > 0 && n <= 96)
        for (int i = 0; i < n; ++i) {
            Part* p = &s_part[s_parts];
            if (fread(&p->h, sizeof p->h, 1, f) != 1 || p->h.w < 1 || p->h.w > 4096 || p->h.h < 1 || p->h.h > 4096 || p->h.size < 1 || p->h.size > 32 << 20) break;
            if (!(p->d = malloc((size_t)p->h.size)) || fread(p->d, 1, (size_t)p->h.size, f) != (size_t)p->h.size) { free(p->d); p->d = 0; break; }
            ++s_parts;
        }
    fclose(f);
}
static const Part* part_of(int kind, int index) {
    for (int i = 0; i < s_parts; ++i) if (s_part[i].h.kind == kind && s_part[i].h.index == index) return &s_part[i];
    return 0;
}

/* ---- to another size: each point the mean of what it covers, or between its neighbours ---- */
typedef struct { int from, n; float k[1]; } Tap;
static Tap** taps(int from, float at, float step, int n) {       /* n points, the first begins at `at` */
    const float reach = step > 1.0f ? step : 1.0f;
    const int most = (int)ceilf(2.0f * reach) + 2;
    const size_t one = (sizeof(Tap) + (size_t)most * sizeof(float) + 15u) & ~(size_t)15u;
    Tap** t = malloc((size_t)n * sizeof *t + 16u + (size_t)n * one);
    if (!t) return 0;
    uint8_t* room = (uint8_t*)(((uintptr_t)(t + n) + 15u) & ~(uintptr_t)15u);
    for (int i = 0; i < n; ++i) {
        Tap* q = t[i] = (Tap*)(room + (size_t)i * one);
        const float c = at + ((float)i + 0.5f) * step - 0.5f;
        int a = (int)ceilf(c - reach), b = (int)floorf(c + reach);
        float sum = 0.0f;
        if (b - a + 1 > most) b = a + most - 1;
        if (a < 0) a = 0;
        if (b > from - 1) b = from - 1;
        if (a > b) a = b = a > from - 1 ? from - 1 : a;
        q->from = a; q->n = b - a + 1;
        for (int k = 0; k < q->n; ++k) { const float d = 1.0f - fabsf((float)(a + k) - c) / reach; q->k[k] = d > 0.0f ? d : 0.0f; sum += q->k[k]; }
        if (sum <= 0.0f) { q->k[0] = sum = 1.0f; q->n = 1; }
        for (int k = 0; k < q->n; ++k) q->k[k] /= sum;
    }
    return t;
}
/* of a picture of `ch` bytes a point the part from (x, y), `sx`, `sy` of its points for each new one */
static int sized(const uint8_t* s, int w, int h, int ch, float x, float y, float sx, float sy, uint8_t* to, int tw, int th) {
    Tap **a = taps(w, x, sx, tw), **b = taps(h, y, sy, th);
    float* mid = malloc((size_t)tw * (size_t)ch * sizeof(float) * 2u);
    int rows = (int)ceilf(2.0f * (sy > 1.0f ? sy : 1.0f)) + 3;
    float* kept = malloc((size_t)rows * (size_t)tw * (size_t)ch * sizeof(float));      /* rows made already, by their number */
    int* which = malloc((size_t)rows * sizeof(int));
    const int ok = a && b && mid && kept && which;
    for (int i = 0; ok && i < rows; ++i) which[i] = -1;
    for (int j = 0; ok && j < th; ++j) {
        const int n = tw * ch;
        memset(mid, 0, (size_t)n * sizeof(float));
        for (int k = 0; k < b[j]->n; ++k) {
            const int r = b[j]->from + k; const float g = b[j]->k[k];
            float* row = kept + (size_t)(r % rows) * (size_t)n;
            if (which[r % rows] != r) {
                which[r % rows] = r;
                const uint8_t* q = s + (size_t)r * (size_t)w * (size_t)ch;
                for (int i = 0; i < tw; ++i) {
                    float v[4] = {0, 0, 0, 0};
                    for (int m = 0; m < a[i]->n; ++m) for (int c = 0; c < ch; ++c) v[c] += a[i]->k[m] * (float)q[(a[i]->from + m) * ch + c];
                    for (int c = 0; c < ch; ++c) row[i * ch + c] = v[c];
                }
            }
            for (int i = 0; i < n; ++i) mid[i] += g * row[i];
        }
        uint8_t* d = to + (size_t)j * (size_t)n;
        for (int i = 0; i < n; ++i) d[i] = (uint8_t)(mid[i] + 0.5f);
    }
    free(a); free(b); free(mid); free(kept); free(which);
    return ok;
}

/* ---- what is made ready ------------------------------------------------------------------- */
#define FRAMES 32
enum { FILM_STILL = TJ_LOGOS, FILM_FRAME, MADE = FILM_FRAME + FRAMES };
enum { NOT, WANTED, READY, NONE };
typedef struct { uint32_t* px; int x, y, w, h; uint32_t serial; atomic_int state; } Made;
static Made s_made[MADE];
static atomic_int s_busy;
static int s_rw, s_rh;                     /* what they were made for: the picture in the window */
static uint32_t s_serial = 0x5A000000u;
static const uint64_t k_logo[TJ_LOGOS] = {     /* the middle row of each in the pack */
    0x980C75BABE058F3Eull, 0xB94B6A696BD9E0ABull, 0x4D02460CA9CB98C2ull, 0x1EAC7BD3828C601Aull, 0xD9E6084BB51FA074ull, 0xD0C27C8916CB577Eull};

uint64_t tj_show_id(int logo) { return k_logo[logo]; }

static void make_logo(Made* m, int i) {
    uint8_t* big = malloc((size_t)2560 * 1920 * 4);
    const int h = s_rh;
    m->px = malloc((size_t)s_rw * (size_t)s_rh * 4u);
    const int ok = big && m->px && psx_mod_hd_picture(k_logo[i], 1, 0, 0, 640, 480, (uint32_t*)big)
        && sized(big, 2560, 1920, 4, 0.0f, 0.0f, 2560.0f / (float)s_rw, 1920.0f / (float)s_rh, (uint8_t*)m->px, s_rw, h);
    free(big);
    if (ok) for (size_t k = 0; k < (size_t)s_rw * (size_t)h; ++k) m->px[k] |= 0xFF000000u;
    m->x = m->y = 0; m->w = s_rw; m->h = h;
    if (!ok) { free(m->px); m->px = 0; }
    atomic_store(&m->state, ok ? READY : NONE);
}
static void make_film(Made* m, const Part* p) {
    int w = 0, h = 0, n = 0, ok = 0;
    uint8_t* s = p ? stbi_load_from_memory(p->d, p->h.size, &w, &h, &n, 3) : 0;
    if (s && w == p->h.w && h == p->h.h) {
        const float sx = 2560.0f / (float)s_rw, sy = 1920.0f / (float)s_rh;
        const int x0 = (int)ceilf((float)p->h.x / sx), y0 = (int)ceilf((float)p->h.y / sy);
        int x1 = (int)floorf((float)(p->h.x + w) / sx), y1 = (int)floorf((float)(p->h.y + h) / sy);
        if (x1 > s_rw) x1 = s_rw;
        if (y1 > s_rh) y1 = s_rh;
        m->x = x0; m->y = y0; m->w = x1 - x0; m->h = y1 - y0;
        const size_t all = m->w > 0 && m->h > 0 ? (size_t)m->w * (size_t)m->h : 0u;
        m->px = all ? malloc(all * 4u) : 0;
        uint8_t* t = all ? malloc(all * 3u) : 0;
        ok = m->px && t && sized(s, w, h, 3, (float)x0 * sx - (float)p->h.x, (float)y0 * sy - (float)p->h.y, sx, sy, t, m->w, m->h);
        for (size_t k = 0; ok && k < all; ++k) m->px[k] = 0xFF000000u | (uint32_t)t[3 * k] << 16 | (uint32_t)t[3 * k + 1] << 8 | t[3 * k + 2];
        free(t);
    }
    if (s) stbi_image_free(s);
    if (!ok) { free(m->px); m->px = 0; }
    atomic_store(&m->state, ok ? READY : NONE);
}
static void work(void) {
    static const int k_order[TJ_LOGOS] = {TJ_COPYRIGHT, TJ_NEWKIDCO, TJ_WB, TJ_TITLE, TJ_HOUSETRAP, TJ_CARTOON};
    const clock_t from = clock();
    for (int i = FILM_STILL; i < MADE; ++i) if (atomic_load(&s_made[i].state) == WANTED)       /* the film comes first */
        make_film(&s_made[i], i == FILM_STILL ? part_of(P_STILL, 0) : part_of(P_FRAME, i - FILM_FRAME));
    for (int i = 0; i < TJ_LOGOS; ++i) if (atomic_load(&s_made[k_order[i]].state) == WANTED) make_logo(&s_made[k_order[i]], k_order[i]);
    if (getenv("TJ_SHOW_LOG")) { FILE* l = fopen("show.log", "a"); if (l) { fprintf(l, "ready after %.2f s of work\n", (double)(clock() - from) / CLOCKS_PER_SEC); fclose(l); } }
    atomic_store(&s_busy, 0);
}
#ifdef _WIN32
static DWORD WINAPI work_thread(LPVOID a) { (void)a; work(); return 0; }
#else
static void* work_thread(void* a) { (void)a; work(); return 0; }
#endif
static void start(void) {
    atomic_store(&s_busy, 1);
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, work_thread, NULL, 0, NULL);
    if (t) { SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(t); return; }
#else
    pthread_t t;
    if (!pthread_create(&t, NULL, work_thread, NULL)) { pthread_detach(t); return; }
#endif
    atomic_store(&s_busy, 0);
}
static void forget(void) {                 /* only while nobody works */
    for (int i = 0; i < MADE; ++i) { free(s_made[i].px); s_made[i].px = 0; atomic_store(&s_made[i].state, NOT); }
}
static int s_film_over;                    /* it is shown once */
/* what is to come: all at the start, later the one that was asked for */
void tj_show_ready(int logo, int menus, const int rect[4]) {
    static uint32_t one[16]; static int before_menus = 1;
    if (atomic_load(&s_busy) || rect[2] < 320 || rect[3] < 240) return;
    if (menus) {
        if (before_menus || s_made[0].px || s_made[1].px || s_made[2].px || s_made[3].px || s_made[4].px) forget();
        before_menus = 0; s_film_over = 1;
        return;
    }
    if (!before_menus && logo < 0) return;
    if (!psx_mod_hd_picture(k_logo[0], 0, 0, 0, 1, 1, one)) return;       /* no pack, or it is off */
    if (getenv("TJ_SHOW_LOG") && (rect[2] != s_rw || rect[3] != s_rh)) { FILE* l = fopen("show.log", "a"); if (l) { fprintf(l, "size %d x %d at %d %d, logo %d\n", rect[2], rect[3], rect[0], rect[1], logo); fclose(l); } }
    parts_load();
    if (rect[2] != s_rw || rect[3] != s_rh) { forget(); s_rw = rect[2]; s_rh = rect[3]; }
    int any = 0;
    for (int i = 0; i < MADE; ++i) {
        if (i < TJ_LOGOS ? !before_menus && i != logo : !before_menus || s_film_over) continue;
        if (atomic_load(&s_made[i].state) == NOT) { atomic_store(&s_made[i].state, WANTED); s_made[i].serial = ++s_serial; any = 1; }
    }
    if (any) start();
}
static int lay_down(PSXModWindowPicture* o, const Made* m, const int rect[4]) {
    if (atomic_load(&m->state) != READY || rect[2] != s_rw || rect[3] != s_rh) return 0;
    o->pixels = m->px; o->w = m->w; o->h = m->h; o->serial = m->serial; o->x = rect[0] + m->x; o->y = rect[1] + m->y;
    return 1;
}
int tj_show_logo(PSXModWindowPicture* out, int logo, const int rect[4], int off) {
    if (logo < 0 || logo >= TJ_LOGOS || !lay_down(out, &s_made[logo], rect)) return 0;
    const int above = off * rect[3] / 480;     /* what is under its last row is made with the sides */
    out->pixels += (size_t)above * (size_t)out->w; out->h -= above;
    return 1;
}

/* ---- the film: which of its frames is on the screen ----------------------------------------- */
int tj_show_film(PSXModWindowPicture* out, int room, const GpuDisplayInfo* di, const int rect[4]) {
    static int whole = -1, last = -1; static uint32_t seen; static int dim;
    const Part* k = part_of(P_KNOWN, 0);
    if (s_film_over || room < 2 || !k) return 0;
    if (whole != 1) {                          /* all of it or none: never half of each */
        for (int i = FILM_STILL; i < MADE; ++i) if (atomic_load(&s_made[i].state) != READY) { whole = 0; s_film_over = 1; return 0; }
        whole = 1;
    }
    const int e = k->h.extra, nx = k->h.w / e, ny = k->h.h / e;
    if (k->h.size != FRAMES * nx * ny * 12 || nx * ny > 1024 || di->display_y + 240u > 512u || di->display_x + 384u > 1024u) return 0;
    const uint8_t* v = (const uint8_t*)(gpu_get_vram() + di->display_y * 1024u + di->display_x);
    float m[1024 * 3]; float best = 1e9f; int which = -1;
    for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
        uint32_t s[3] = {0, 0, 0};
        for (int y = 0; y < e; ++y) {
            const uint8_t* q = v + (size_t)(k->h.y + j * e + y) * 2048u + (size_t)(k->h.x + i * e) * 3u;
            for (int x = 0; x < e; ++x, q += 3) { s[0] += q[0]; s[1] += q[1]; s[2] += q[2]; }
        }
        for (int c = 0; c < 3; ++c) m[(j * nx + i) * 3 + c] = (float)s[c] / (float)(e * e);
    }
    const float* f = (const float*)k->d;
    for (int i = 0; i < FRAMES; ++i) {
        float d = 0.0f;
        for (int q = 0; q < nx * ny * 3; ++q) d += fabsf(m[q] - f[(size_t)i * (size_t)(nx * ny * 3) + (size_t)q]);
        d /= (float)(nx * ny * 3);
        if (d < best) { best = d; which = i; }
    }
    if (getenv("TJ_SHOW_LOG") && (which != last || best > 3.0f) && ++seen < 400u) { FILE* l = fopen("show.log", "a"); if (l) { fprintf(l, "frame %d off by %.2f\n", which, (double)best); fclose(l); } }
    if (best > 6.0f) {                         /* none of them: between two, one is half drawn */
        if (last < 0 || ++dim > 3) return 0;
        which = last;
    } else dim = 0;
    last = which;
    return lay_down(&out[0], &s_made[FILM_STILL], rect) && lay_down(&out[1], &s_made[FILM_FRAME + which], rect) ? 2 : 0;
}

/* ---- the words ----------------------------------------------------------------------------- */
typedef struct { uint32_t* px; size_t cap; int key[6]; uint32_t serial; int x, y, w, h; } Word;
static Word s_word[2];
/* The box x0..x1, y0..y1 (points of a picture u across the window's `one` wide) in `ground`, on it the word: its capitals
 * from row `top`, `cap` high, around `mid`; darker: its shadow lies that far to the left and down */
static int word(PSXModWindowPicture* o, Word* w, int index, const int rect[4], float wide, float high, float x0, float y0, float x1, float y1,
                float mid, float top, float cap, float most, uint32_t ground, uint32_t ink, float dx, float dy) {
    parts_load();
    const Part* p = part_of(P_WORD, index);
    if (!p) return 0;
    const int key[6] = {index, rect[2], rect[3], (int)ground, (int)(mid * 8.0f), (int)(top * 8.0f)};
    if (memcmp(key, w->key, sizeof key)) {
        const float kx = (float)rect[2] / wide, ky = (float)rect[3] / high;
        const int X0 = (int)(x0 * kx), Y0 = (int)(y0 * ky), W = (int)(x1 * kx) - X0, H = (int)(y1 * ky) - Y0;
        const size_t n = (size_t)W * (size_t)H;
        uLongf size = (uLongf)p->h.w * (uLongf)p->h.h;
        uint8_t *a = malloc(size), *s = 0;
        if (W < 8 || H < 8 || !a || uncompress(a, &size, p->d, (uLong)p->h.size) != Z_OK) { free(a); return 0; }
        if (w->cap < n) { free(w->px); w->px = malloc(n * 4u); w->cap = w->px ? n : 0u; if (!w->px) { free(a); memset(w->key, 0, sizeof w->key); return 0; } }
        float g = cap / (float)p->h.extra;                 /* points of the picture for one of the word's */
        if ((float)p->h.w * g > most) { const float q = most / ((float)p->h.w * g); top += cap * (1.0f - q) * 0.5f; g *= q; }
        const float left = mid - (float)p->h.w * g / 2.0f, above = top - (float)p->h.y * g;
        for (size_t i = 0; i < n; ++i) w->px[i] = 0xFF000000u | ground;
        const int tw = (int)ceilf((float)p->h.w * g * kx) + 2, th = (int)ceilf((float)p->h.h * g * ky) + 2;
        /* one point more on each side, clear */
        const int pw = p->h.w + 16, ph = p->h.h + 16;
        uint8_t* b = calloc((size_t)pw * (size_t)ph, 1);
        s = malloc((size_t)tw * (size_t)th);
        for (int turn = dx != 0.0f || dy != 0.0f ? 0 : 1; b && s && turn < 2; ++turn) {
            const float fx = (left + (turn ? 0.0f : dx)) * kx - (float)X0, fy = (above + (turn ? 0.0f : dy)) * ky - (float)Y0;
            const int ix = (int)floorf(fx) - 1, iy = (int)floorf(fy) - 1;
            const uint32_t c = turn ? ink : 0u;
            if (turn == (dx != 0.0f || dy != 0.0f ? 0 : 1)) for (int y = 0; y < p->h.h; ++y) memcpy(b + (size_t)(y + 8) * (size_t)pw + 8, a + (size_t)y * (size_t)p->h.w, (size_t)p->h.w);
            if (!sized(b, pw, ph, 1, 8.0f + ((float)ix - fx) / (g * kx), 8.0f + ((float)iy - fy) / (g * ky), 1.0f / (g * kx), 1.0f / (g * ky), s, tw, th)) break;
            for (int y = 0; y < th; ++y) for (int x = 0; x < tw; ++x) {
                const int px = ix + x, py = iy + y; const uint32_t q = s[(size_t)y * (size_t)tw + (size_t)x];
                if (!q || px < 0 || py < 0 || px >= W || py >= H) continue;
                uint32_t* d = &w->px[(size_t)py * (size_t)W + (size_t)px], r = 0xFF000000u;
                for (int k = 0; k < 24; k += 8) r |= (((*d >> k & 255u) * (255u - q) + (c >> k & 255u) * q + 127u) / 255u) << k;
                *d = r;
            }
        }
        free(a); free(b); free(s);
        memcpy(w->key, key, sizeof key);
        w->x = X0; w->y = Y0; w->w = W; w->h = H; w->serial = ++s_serial;
    }
    o->pixels = w->px; o->w = w->w; o->h = w->h; o->serial = w->serial; o->x = rect[0] + w->x; o->y = rect[1] + w->y;
    return 1;
}
static int lang(void) { const uint32_t l = psx_mod_read_word(LANGUAGE); return l < 7u ? (int)l : 0; }
/* over the picture of 320 x 240 with the CD */
int tj_show_loading(PSXModWindowPicture* out, const GpuDisplayInfo* di, const int rect[4]) {
    const uint16_t* v = gpu_get_vram();
    int yellow = 0, left = 320, top = 240;
    if (di->display_y + 240u > 512u || di->display_x + 320u > 1024u) return 0;
    for (int y = 8; y < 88; ++y) for (int x = 24; x < 312; ++x) {      /* before a level it stands lower than at the start */
        const uint16_t c = v[(di->display_y + (unsigned)y) * 1024u + di->display_x + (unsigned)x];
        if ((c & 31u) < 28u || (c >> 5 & 31u) < 23u || (c >> 10 & 31u) > 5u) continue;
        ++yellow;
        if (x < left) left = x;
        if (y < top) top = y;
    }
    if (yellow < 1500 || left > 110 || top > 50) return 0;             /* not there, or not whole */
    const float dx = (float)(left - 63), dy = (float)(top - 27);
    const uint16_t g = v[(di->display_y + 4u) * 1024u + di->display_x + 4u];
    const uint32_t a = g & 31u, b = g >> 5 & 31u, c = g >> 10 & 31u;
    return word(out, &s_word[0], lang(), rect, 320.0f, 240.0f, 20.0f, 20.0f + dy, 320.0f, 68.0f + dy, 174.0f + dx, 28.7f + dy, 29.0f, 282.0f,
                (a << 3 | a >> 2) << 16 | (b << 3 | b >> 2) << 8 | (c << 3 | c >> 2), 0xFED600u, -5.0f, 5.6f);
}
/* over NewKidCo's */
int tj_show_presents(PSXModWindowPicture* out, const int rect[4], int off, uint32_t ground) {
    const int l = lang(), high = l == 1 || l == 2;            /* an accent */
    const float up = (float)off;
    if (!l) return 0;
    return word(out, &s_word[1], 7 + l, rect, 640.0f, 480.0f, 60.0f, 371.0f - up, 600.0f, 462.0f - up, 324.0f, (high ? 404.0f : 394.0f) - up, high ? 39.0f : 42.5f, 500.0f,
                ground, 0xFFC100u, 0.0f, 0.0f);
}
