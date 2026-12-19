/* tjedit - level editor for Tom and Jerry in House Trap (the recompiled game's
 * level text files).
 *
 * It edits the files the game builds its levels from at every start
 * (plugins/tomjerry_disc_files.c):
 *   tj_data/RESOURCE/LEVELS/LEVELn/LEVELn.txt   rooms, furniture, floor grid
 *   tj_data/RESOURCE/LEVELS/LEVELn/ITEMS.txt    weapons and items of the rooms
 * and draws the rooms with the game's own models (GRAPHICS/GAME/NAME.S3D).
 * Both files are written by the game at its first start; run it once first.
 *
 * Random generator: compatible room variants from the other levels (same
 * doors), furniture moved around (with the floor grid updated and every door
 * and item spot left reachable), random items.
 *
 * Build: gcc -O2 -o tjedit.exe tjedit.c -mwindows -lopengl32 -lglu32 -lgdi32 -lcomctl32 -lcomdlg32
 * Usage: tjedit.exe [path to tj_data]
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <GL/gl.h>
#include <GL/glu.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- languages: the game's own (English, Italiano, Français, Deutsch, Español, Nederlands, Dansk) */
#include "tjedit_lang.h"
static const char* const kLangName[7] = {"English", "Italiano", "Fran\xe7" "ais", "Deutsch", "Espa\xf1" "ol", "Nederlands", "Dansk"};
static int g_lang;
/* the text in the chosen language (the English text when it has none) */
static const char* T(const char* en) {
    if (!g_lang || !en) return en;
    for (size_t i = 0; i < sizeof kLang / sizeof kLang[0]; ++i)
        if (!strcmp(kLang[i][0], en)) return kLang[i][g_lang];
    return en;
}

#define TILE 87
#define MAX_ROOMS 20
#define MAX_OBJS 255
#define MAX_CELLS 4096
#define MAX_DATA 4096
#define MAX_ITEMS 400
#define MAX_TAIL 8192
/* model bytes a level can hold: the game copies each object's model into its
 * heap. With the game option "No PS1 memory limit" (default on) the heap is
 * 6 MB instead of about 1.5 MB; the old tested limit was 204000 bytes. */
#define MODEL_BUDGET (4 * 1024 * 1024)
#define MAX_LEVEL_OBJS 4096 /* per-object model slots: 4096 with the game option "No PS1 memory limit", 239 without */

static const char* kRoomNames[15] = {"hall",   "kitchen",  "living room", "dining room", "laundry",
                                     "games room", "study", "garden",     "alley",       "basement",
                                     "landing", "bedroom",  "nursery",     "bathroom",    "attic"};

typedef struct { char name[32]; int x, y, z, a, b; } Obj;
typedef struct {
    int kind, w, d, nobj, ndata;
    Obj obj[MAX_OBJS];
    uint16_t cell[MAX_CELLS][4];
    uint8_t data[MAX_DATA];
} Room;
typedef struct { int room, type, most; } Item;
/* A free piece (PIECES.txt next to the level), in the room's game
 * coordinates (y down, 0 the floor). A wall stands on a smooth curve through
 * its points (two points: straight), h high, thick wide, and blocks the
 * floor cells under it. Floors, ramps and stairs are four corners (0-1 the
 * top edge, 2-3 the bottom one) and are cut along the walls of their room
 * that cross them. A floor is thin (raised, one walks under it); ramps,
 * stairs and blocks (a raised floor) are solid down to the floor, with sides.
 * The editor bakes them all into textured triangles, which
 * the game draws (plugins/tomjerry_native.c). */
#define MAX_PIECES 2048
#define MAX_CP 16
enum { PIECE_WALL, PIECE_FLOOR, PIECE_RAMP, PIECE_STAIRS, PIECE_BLOCK, PIECE_WATER, NSHAPES };
typedef struct {
    int kind, room;   /* room: the room's kind (0-14) */
    float c[4][3];    /* floor, ramp, stairs */
    int np;
    float p[MAX_CP][2]; /* wall: its points (x, z) */
    float h, base, thick, tile;
    uint16_t tpage, clut;
    uint8_t u0, v0, u1, v1;
} Piece;
/* floor colours of one's own ("tiles" in PIECES.txt) */
typedef struct { int room, c0, r0, c1, r1; unsigned rgb[2]; } Tiles;
#define MAX_TILES 1024
/* where Jerry (0) and Tom (1) may start ("start" in PIECES.txt): the game
 * takes one of each at every match; none: the living room, as it always did */
typedef struct { int who, room, x, z; } Start;
#define MAX_STARTS 64
typedef struct {
    int nstarts;
    Start start[MAX_STARTS];
    int nrooms, nitems, ntail, npieces, ntiles;
    Tiles tiles[MAX_TILES];
    Room room[MAX_ROOMS];
    Item item[MAX_ITEMS];
    char tail[MAX_TAIL];
    Piece piece[MAX_PIECES];
    uint8_t pblk[MAX_ROOMS][MAX_CELLS]; /* cells the walls blocked */
} Level;

/* ---- models and textures ---------------------------------------------------
 * S3D: '.S3D', 7 u32 chunk offsets; chunk = tag[4], u16 count, u16, data.
 *   VERT {s16 x, y, z, pad}
 *   FT3  16 bytes: u16 a,b,c (vertex byte offsets), uv2, uv0, clut, uv1, tpage
 *   FT4  20 bytes: u16 a,b,c,d, uv0, clut, uv1, tpage, uv2, uv3
 * Every model texture is 4-bit, in texture pages 8-14 of VRAM, its palettes
 * in page 15: the game copies GRAPHICS/GAME/TPAGE008-015.RAW (64x256
 * halfwords each) to VRAM x 512-1023, y 0-255 as they are. */
typedef struct { int v[4]; float uv[4][2]; uint32_t key; uint16_t tpage, clut; } Face; /* v[3] = -1: triangle */
typedef struct {
    char name[32];
    int ok, nv, nf, size;
    float (*v)[3];
    Face* f;
    float min[3], max[3];
    int own;          /* of the level's own folder: forgotten when another level is loaded */
} Model;

static char g_data[MAX_PATH];
static Model** g_models; /* each model allocated once: pointers stay valid */
static int g_nmodels, g_capmodels;
static char (*g_modelnames)[32];
static int g_nmodelnames;
static uint16_t g_vram[256][512]; /* x 512-1023 */
static uint16_t g_vram2[512][512]; /* the second memory: Tiny Toon (palette bit 15), y 0-511 */
static int g_have_vram;

/* the levels: LEVEL1-15, then one's own (folders NAME with a NAME.txt in
 * LEVELS; BOOK.txt gives them a page of the game's level book) */
static char g_lvname[100][32];
static int g_nlevels = 15;
static const char* lvl_name(int n) {
    if (n >= 1 && n <= 15) snprintf(g_lvname[n], 32, "LEVEL%d", n);
    return n >= 1 && n <= g_nlevels ? g_lvname[n] : "";
}
static void scan_levels(void) {
    char p[MAX_PATH + 100];
    WIN32_FIND_DATAA fd;
    g_nlevels = 15;
    snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/*", g_data);
    HANDLE h = FindFirstFileA(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        int k;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.' || strlen(fd.cFileName) > 31) continue;
        if (sscanf(fd.cFileName, "LEVEL%d", &k) == 1 && k >= 1 && k <= 15) continue;
        snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/%s/%s.txt", g_data, fd.cFileName, fd.cFileName);
        if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES || g_nlevels >= 98) continue;
        snprintf(g_lvname[++g_nlevels], 32, "%s", fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}
/* where the level is in the game's book: 0 after the 15 originals (every level
 * of one's own is, by itself), 1-15 instead of that one, -1 not there */
static int book_page(const char* name) {
    char p[MAX_PATH], line[256], got[64];
    int n, page = 0;
    snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/BOOK.txt", g_data);
    FILE* f = fopen(p, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " page %d %63[A-Za-z0-9_-]", &n, got) == 2 && !_stricmp(got, name)) page = n <= 15 ? n : 0;
        if (sscanf(line, " hide %63[A-Za-z0-9_-]", got) == 1 && !_stricmp(got, name)) page = -1;
    }
    fclose(f);
    return page;
}
static void book_set(const char* name, int page) {
    static char keep[16384];
    char p[MAX_PATH], line[256], got[64];
    int n, at = 0;
    keep[0] = 0;
    snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/BOOK.txt", g_data);
    FILE* f = fopen(p, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, " page %d %63[A-Za-z0-9_-]", &n, got) == 2 && ((page > 0 && n == page) || !_stricmp(got, name))) continue;
            if (sscanf(line, " hide %63[A-Za-z0-9_-]", got) == 1 && !_stricmp(got, name)) continue;
            at += snprintf(keep + at, sizeof keep - (size_t)at, "%s", line);
            if (at >= (int)sizeof keep - 300) break;
        }
        fclose(f);
    } else {
        snprintf(keep, sizeof keep,
                 "# Tom and Jerry in House Trap - the level book\n#\n"
                 "# Every level of one's own (a folder LEVELS/NAME with NAME.txt) follows the\n"
                 "# 15 originals by itself. Lines here change that:\n"
                 "# page N NAME   N 1-15: instead of that original; N over 15: its place among the own\n"
                 "# hide NAME     not in the book\n\n");
    }
    f = fopen(p, "w");
    if (!f) return;
    fputs(keep, f);
    if (page > 0) fprintf(f, "page %d %s\n", page, name);
    if (page < 0) fprintf(f, "hide %s\n", name);
    fclose(f);
}

static uint8_t* read_all(const char* path, long* size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* b = (uint8_t*)malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) b[n] = 0;
    if (size) *size = n;
    return b;
}

static void load_vram(void) {
    {
        char path[MAX_PATH];
        snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/TINYTOON.RAW", g_data);
        long n;
        uint8_t* d = read_all(path, &n);
        if (d && n == (long)sizeof g_vram2) memcpy(g_vram2, d, sizeof g_vram2);
        free(d);
    }
    g_have_vram = 1;
    for (int p = 8; p < 16; ++p) {
        char path[MAX_PATH];
        snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/TPAGE%03d.RAW", g_data, p);
        long n;
        uint8_t* d = read_all(path, &n);
        if (!d || n != 32768) { g_have_vram = 0; free(d); continue; }
        for (int y = 0; y < 256; ++y) memcpy(&g_vram[y][(p - 8) * 64], d + y * 128, 128);
        free(d);
    }
}

#include "tjedit_tiny.h"

/* one GL texture a (page, palette) pair, made when first drawn */
typedef struct { uint32_t key; GLuint tex; } TexEntry;
static TexEntry* g_tex;
static int g_ntex, g_captex;

static GLuint tex_get(uint32_t key) {
    for (int i = 0; i < g_ntex; ++i)
        if (g_tex[i].key == key) return g_tex[i].tex;
    const int page = (int)(key >> 16) & 15, low = (int)(key >> 20 & 1) << 8, two = (key & 0x8000u) != 0, clut = (int)(key & 0xFFFF);
    const int px = page * 64 - 512, cx = (clut & 63) * 16 - 512, cy = (clut >> 6) & 511;
    static uint8_t rgba[256 * 256 * 4];
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) {
            uint8_t* o = rgba + 4 * (y * 256 + x);
            uint16_t c = 0;
            if (px >= 0 && px + 64 <= 512 && cx >= 0 && cx + 16 <= 512 && (two || cy < 256)) {
                const int ix = ((two ? g_vram2[y + low] : g_vram[y])[px + x / 4] >> (4 * (x & 3))) & 15;
                c = (two ? g_vram2[cy] : g_vram[cy])[cx + ix];
            }
            const int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
            o[0] = (uint8_t)(r << 3 | r >> 2);
            o[1] = (uint8_t)(g << 3 | g >> 2);
            o[2] = (uint8_t)(b << 3 | b >> 2);
            o[3] = c ? 255 : 0; /* colour 0 is see-through on the PlayStation */
        }
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (g_ntex == g_captex) {
        g_captex = g_captex ? g_captex * 2 : 64;
        g_tex = (TexEntry*)realloc(g_tex, sizeof *g_tex * (size_t)g_captex);
    }
    g_tex[g_ntex++] = (TexEntry){key, t};
    return t;
}

static int cmp_face(const void* a, const void* b) {
    const uint32_t ka = ((const Face*)a)->key, kb = ((const Face*)b)->key;
    return ka < kb ? -1 : ka > kb;
}

static void model_parse(Model* m, const uint8_t* d, long n) {
    m->size = (int)n;
    if (n < 32 || memcmp(d, ".S3D", 4)) return;
    int vo = -1, vn = 0, t3o = -1, t3n = 0, t4o = -1, t4n = 0;
    for (int k = 0; k < 7; ++k) {
        uint32_t o;
        memcpy(&o, d + 4 + 4 * k, 4);
        if (o + 8 > (uint32_t)n) continue;
        char tag[5] = {0};
        memcpy(tag, d + o, 4);
        uint16_t cnt;
        memcpy(&cnt, d + o + 4, 2);
        if (!memcmp(tag, "VERT", 4)) { vo = (int)o + 8; vn = cnt; }
        if (!memcmp(tag, "FT3 ", 4)) { t3o = (int)o + 8; t3n = cnt; }
        if (!memcmp(tag, "FT4 ", 4)) { t4o = (int)o + 8; t4n = cnt; }
    }
    if (vo < 0 || vo + 8 * vn > n) return;
    m->v = (float (*)[3])calloc((size_t)vn + 1, sizeof *m->v);
    m->f = (Face*)calloc((size_t)(t3n + t4n) + 1, sizeof *m->f);
    for (int i = 0; i < vn; ++i) {
        int16_t c[3];
        memcpy(c, d + vo + 8 * i, 6);
        m->v[i][0] = c[0];
        m->v[i][1] = -c[1]; /* the game's y points down */
        m->v[i][2] = c[2];
        for (int k = 0; k < 3; ++k) {
            if (!i || m->v[i][k] < m->min[k]) m->min[k] = m->v[i][k];
            if (!i || m->v[i][k] > m->max[k]) m->max[k] = m->v[i][k];
        }
    }
    m->nv = vn;
#define UV(p, k) do { f->uv[k][0] = ((p)[0] + 0.5f) / 256.0f; f->uv[k][1] = ((p)[1] + 0.5f) / 256.0f; } while (0)
    for (int i = 0; t3o >= 0 && i < t3n && t3o + 16 * (i + 1) <= n; ++i) {
        const uint8_t* p = d + t3o + 16 * i;
        uint16_t ix[3], clut, tpage;
        memcpy(ix, p, 6); memcpy(&clut, p + 10, 2); memcpy(&tpage, p + 14, 2);
        if (ix[0] / 8 >= vn || ix[1] / 8 >= vn || ix[2] / 8 >= vn) continue;
        Face* f = &m->f[m->nf++];
        f->v[0] = ix[0] / 8; f->v[1] = ix[1] / 8; f->v[2] = ix[2] / 8; f->v[3] = -1;
        /* the third corner's uv comes first, before the other two */
        UV(p + 8, 0); UV(p + 12, 1); UV(p + 6, 2);
        f->key = (uint32_t)(tpage & 31) << 16 | clut;
        f->tpage = tpage; f->clut = clut;
    }
    for (int i = 0; t4o >= 0 && i < t4n && t4o + 20 * (i + 1) <= n; ++i) {
        const uint8_t* p = d + t4o + 20 * i;
        uint16_t ix[4], clut, tpage;
        memcpy(ix, p, 8); memcpy(&clut, p + 10, 2); memcpy(&tpage, p + 14, 2);
        if (ix[0] / 8 >= vn || ix[1] / 8 >= vn || ix[2] / 8 >= vn || ix[3] / 8 >= vn) continue;
        Face* f = &m->f[m->nf++];
        /* PlayStation quads are a,b,c,d in a Z: drawn as a,b,d,c */
        f->v[0] = ix[0] / 8; f->v[1] = ix[1] / 8; f->v[2] = ix[3] / 8; f->v[3] = ix[2] / 8;
        UV(p + 8, 0); UV(p + 12, 1); UV(p + 18, 2); UV(p + 16, 3);
        f->key = (uint32_t)(tpage & 31) << 16 | clut;
        f->tpage = tpage; f->clut = clut;
    }
#undef UV
    qsort(m->f, (size_t)m->nf, sizeof *m->f, cmp_face);
    m->ok = 1;
}

static void base_name(const char* label, char* out) {
    snprintf(out, 32, "%s", label);
    char* c = strchr(out, ':');
    if (c) *c = 0;
    for (char* p = out; *p; ++p) *p = (char)tolower((unsigned char)*p);
}

static Model* model_new(const char* name) {
    if (g_nmodels == g_capmodels) {
        g_capmodels = g_capmodels ? g_capmodels * 2 : 64;
        g_models = (Model**)realloc(g_models, sizeof(Model*) * (size_t)g_capmodels);
    }
    Model* m = (Model*)calloc(1, sizeof *m);
    g_models[g_nmodels++] = m;
    snprintf(m->name, sizeof m->name, "%s", name);
    return m;
}

static void model_reset(Model* m) {
    free(m->v);
    free(m->f);
    char name[32];
    memcpy(name, m->name, sizeof name);
    memset(m, 0, sizeof *m);
    memcpy(m->name, name, sizeof name);
}
static char g_lvl_dir[32];   /* the folder of the level on screen: its models come first */

static Model* model_find(const char* name) {
    for (int i = 0; i < g_nmodels; ++i)
        if (!strcmp(g_models[i]->name, name)) return g_models[i];
    return NULL;
}

static Model* model_get(const char* label) {
    char name[32];
    base_name(label, name);
    Model* m = model_find(name);
    if (m) return m;
    m = model_new(name);
    char path[MAX_PATH + 80];
    long n;
    uint8_t* d = NULL;
    if (g_lvl_dir[0]) {
        snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.S3D", g_data, g_lvl_dir, name);
        d = read_all(path, &n);
        m->own = d != NULL;
    }
    if (!d) {
        snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/%s.S3D", g_data, name);
        d = read_all(path, &n);
    }
    if (d) model_parse(m, d, n);
    else m->own = 1;         /* not found: looked for again in the next level */
    free(d);
    return m;
}

/* The weapons and items: their models are only inside the level pack
 * (GRAPHICS/GAME/CONGAME.BIN), listed in GAME.OVL at 0x800653FC as
 * {s16 type, s16, u32 offset, u32 size}. */
#define ITEM_TYPES 128
static Model* g_item_model[ITEM_TYPES];

/* The floor is a checkerboard of flat colours, not a model: GAME.OVL at
 * 0x800660D0 has 12-byte entries {s8 room kind, 3 bytes, u32 pointer, s16}
 * (until a negative kind); the pointer is a byte a cell, WIDTH x (DEPTH + 1):
 * the first row is the front edge, then the grid rows. Each byte indexes the
 * colours at 0x8006619C {u8 r, g, b, pad}. */
static uint8_t* g_floor[15];
static int g_floor_size[15];
static uint8_t g_floor_rgb[256][3];

static void load_floors(void) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/RESOURCE/GAME.OVL", g_data);
    long on;
    uint8_t* o = read_all(path, &on);
    const uint32_t B = 0x8003BD40u;
    if (!o) return;
    for (long i = 0; i < 256 && (long)(0x8006619Cu - B) + 4 * i + 3 <= on; ++i)
        memcpy(g_floor_rgb[i], o + (0x8006619Cu - B) + 4 * i, 3);
    for (long t = (long)(0x800660D0u - B); t + 12 <= on && (int8_t)o[t] >= 0; t += 12) {
        const int kind = o[t];
        uint32_t p;
        memcpy(&p, o + t + 4, 4);
        if (kind >= 15 || g_floor[kind] || p < B || (long)(p - B) >= on) continue;
        g_floor_size[kind] = (int)(on - (long)(p - B));
        g_floor[kind] = (uint8_t*)malloc((size_t)g_floor_size[kind]);
        memcpy(g_floor[kind], o + (p - B), (size_t)g_floor_size[kind]);
    }
    free(o);
}

static void load_item_models(void) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/RESOURCE/GAME.OVL", g_data);
    long on, pn;
    uint8_t* o = read_all(path, &on);
    snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/CONGAME.BIN", g_data);
    uint8_t* pk = read_all(path, &pn);
    if (o && pk)
        for (long t = 0x800653FC - 0x8003BD40; t + 12 <= on; t += 12) {
            int16_t type;
            uint32_t off, size;
            memcpy(&type, o + t, 2);
            memcpy(&off, o + t + 4, 4);
            memcpy(&size, o + t + 8, 4);
            if (type < 0 || type >= ITEM_TYPES) break;
            if ((long)off + (long)size > pn) continue;
            char name[32];
            snprintf(name, sizeof name, "#item%d", type);
            Model* m = model_new(name);
            model_parse(m, pk + off, (long)size);
            g_item_model[type] = m;
        }
    free(o);
    free(pk);
}

static int cmp_name(const void* a, const void* b) { return strcmp((const char*)a, (const char*)b); }

static void list_models(void) {
    char pat[MAX_PATH];
    snprintf(pat, sizeof pat, "%s/RESOURCE/GRAPHICS/GAME/*.S3D", g_data);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        g_modelnames = (char (*)[32])realloc(g_modelnames, 32 * (size_t)(g_nmodelnames + 1));
        char* n = g_modelnames[g_nmodelnames++];
        snprintf(n, 32, "%s", fd.cFileName);
        char* dot = strrchr(n, '.');
        if (dot) *dot = 0;
        for (char* p = n; *p; ++p) *p = (char)tolower((unsigned char)*p);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    qsort(g_modelnames, (size_t)g_nmodelnames, 32, cmp_name);
}

/* ---- level files -------------------------------------------------------------- */
static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* ---- the pieces' geometry ----------------------------------------------------
 * Every piece is baked into textured triangles (x y z u v, game coordinates):
 * the editor draws them and saves them for the game, so both show the same.
 * Floors, ramps and stairs are cut along each wall of their room that crosses
 * them (its curve, continued straight past its ends, set back by half its
 * thickness); the side of the wall that holds most of the piece is kept. */
#define MAX_WS 1024
typedef struct { int piece; uint16_t tpage, clut; float v[3][5]; } Tri;
static Tri* g_tri;
static int g_ntri, g_captri;
typedef struct { int n; float v[24][5]; } Poly;
typedef struct { const float (*q)[2]; int m; float side, ht; } Cut;

static void lerp4(const float c[4][3], float s, float t, float* o) {
    for (int a = 0; a < 3; ++a) {
        const float top = c[0][a] + (c[1][a] - c[0][a]) * s, bot = c[2][a] + (c[3][a] - c[2][a]) * s;
        o[a] = top + (bot - top) * t;
    }
}
static float dist3(const float* a, const float* b) {
    return sqrtf((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]) + (b[2] - a[2]) * (b[2] - a[2]));
}

/* the foot of a wall as a polyline: straight between two points, else a
 * Catmull-Rom curve through them; returns the number of points */
static int wall_line(const Piece* pc, float (*q)[2], int cap) {
    if (pc->np < 2 || cap < 2) return 0;
    if (pc->np == 2) {
        memcpy(q[0], pc->p[0], sizeof q[0]);
        memcpy(q[1], pc->p[1], sizeof q[1]);
        return 2;
    }
    int m = 0;
    for (int i = 0; i + 1 < pc->np; ++i) {
        const float* p0 = pc->p[i ? i - 1 : 0];
        const float* p1 = pc->p[i];
        const float* p2 = pc->p[i + 1];
        const float* p3 = pc->p[i + 2 < pc->np ? i + 2 : i + 1];
        int k = (int)(hypotf(p2[0] - p1[0], p2[1] - p1[1]) / 16.0f);
        if (k < 4) k = 4;
        if (k > 64) k = 64;
        for (int j = i ? 1 : 0; j <= k && m < cap; ++j) {
            const float t = (float)j / (float)k, t2 = t * t, t3 = t2 * t;
            for (int a = 0; a < 2; ++a)
                q[m][a] = 0.5f * (2 * p1[a] + (p2[a] - p0[a]) * t + (2 * p0[a] - 5 * p1[a] + 4 * p2[a] - p3[a]) * t2 +
                                  (3 * p1[a] - p0[a] - 3 * p2[a] + p3[a]) * t3);
            ++m;
        }
    }
    return m;
}

/* distance from (x, z) to segment j of the polyline (the first and the last
 * go on past the ends); *sd: which side, cross(direction, point - start) */
static float seg_dist(float x, float z, const float (*q)[2], int m, int j, float* sd) {
    const float* a = q[j];
    const float* b = q[j + 1];
    float dx = b[0] - a[0], dz = b[1] - a[1];
    const float len = hypotf(dx, dz);
    if (len < 1e-4f) { *sd = 0; return 1e30f; }
    dx /= len; dz /= len;
    float t = (x - a[0]) * dx + (z - a[1]) * dz;
    if (t < 0 && j > 0) t = 0;
    if (t > len && j < m - 2) t = len;
    *sd = dx * (z - a[1]) - dz * (x - a[0]);
    return hypotf(x - (a[0] + dx * t), z - (a[1] + dz * t));
}
static float line_side(float x, float z, const float (*q)[2], int m) {
    float best = 1e30f, sd = 0;
    for (int j = 0; j + 1 < m; ++j) {
        float s;
        const float d = seg_dist(x, z, q, m, j, &s);
        if (d < best) { best = d; sd = s; }
    }
    return sd;
}

/* keep the part of the polygon where nx*x + nz*z + d >= 0 */
static void clip_plane(const Poly* in, Poly* out, float nx, float nz, float d) {
    out->n = 0;
    for (int i = 0; i < in->n; ++i) {
        const float* a = in->v[i];
        const float* b = in->v[(i + 1) % in->n];
        const float fa = nx * a[0] + nz * a[2] + d, fb = nx * b[0] + nz * b[2] + d;
        if (fa >= 0 && out->n < 24) memcpy(out->v[out->n++], a, sizeof out->v[0]);
        if ((fa >= 0) != (fb >= 0) && out->n < 24) {
            const float t = fa / (fa - fb);
            for (int k = 0; k < 5; ++k) out->v[out->n][k] = a[k] + (b[k] - a[k]) * t;
            ++out->n;
        }
    }
}

static void tri_add(int piece, const Piece* pc, const float* a, const float* b, const float* c) {
    if (g_ntri == g_captri) {
        g_captri = g_captri ? g_captri * 2 : 4096;
        g_tri = (Tri*)realloc(g_tri, sizeof *g_tri * (size_t)g_captri);
    }
    Tri* t = &g_tri[g_ntri++];
    t->piece = piece;
    t->tpage = pc->tpage;
    t->clut = pc->clut;
    memcpy(t->v[0], a, sizeof t->v[0]);
    memcpy(t->v[1], b, sizeof t->v[1]);
    memcpy(t->v[2], c, sizeof t->v[2]);
}

/* cut the polygon by the walls, split it where a curve bends inside it */
static void clip_emit(int piece, const Piece* pc, Poly* P, const Cut* cuts, int nc, int depth) {
    for (int i = 0; i < nc; ++i) {
        if (P->n < 3) return;
        const Cut* k = &cuts[i];
        float cx = 0, cz = 0, r = 0;
        for (int v = 0; v < P->n; ++v) { cx += P->v[v][0]; cz += P->v[v][2]; }
        cx /= (float)P->n; cz /= (float)P->n;
        for (int v = 0; v < P->n; ++v) r = fmaxf(r, hypotf(P->v[v][0] - cx, P->v[v][2] - cz));
        int jn = -1, nnear = 0;
        float dmin = 1e30f, sdn = 0;
        for (int j = 0; j + 1 < k->m; ++j) {
            float sd;
            const float d = seg_dist(cx, cz, k->q, k->m, j, &sd);
            if (d < dmin) { dmin = d; jn = j; sdn = sd; }
            if (d <= r + k->ht + 1) ++nnear;
        }
        if (jn < 0) continue;
        if (dmin > r + k->ht + 1) {            /* wholly on one side */
            if (k->side * sdn < 0) return;
            continue;
        }
        if (nnear > 1 && r > 2 && depth < 14) { /* the curve bends in here: halve it */
            float x0 = 1e30f, x1 = -1e30f, z0 = 1e30f, z1 = -1e30f;
            for (int v = 0; v < P->n; ++v) {
                x0 = fminf(x0, P->v[v][0]); x1 = fmaxf(x1, P->v[v][0]);
                z0 = fminf(z0, P->v[v][2]); z1 = fmaxf(z1, P->v[v][2]);
            }
            const float nx = x1 - x0 >= z1 - z0 ? 1.0f : 0.0f, nz = 1.0f - nx, d = -(nx * cx + nz * cz);
            Poly A, B;
            clip_plane(P, &A, nx, nz, d);
            clip_plane(P, &B, -nx, -nz, -d);
            clip_emit(piece, pc, &A, cuts + i, nc - i, depth + 1);
            clip_emit(piece, pc, &B, cuts + i, nc - i, depth + 1);
            return;
        }
        const float* a = k->q[jn];
        const float* b = k->q[jn + 1];
        float dx = b[0] - a[0], dz = b[1] - a[1];
        const float len = hypotf(dx, dz);
        dx /= len; dz /= len;
        Poly O;
        clip_plane(P, &O, -k->side * dz, k->side * dx, k->side * (dz * a[0] - dx * a[1]) - k->ht);
        *P = O;
    }
    for (int v = 1; v + 1 < P->n; ++v) tri_add(piece, pc, P->v[0], P->v[v], P->v[v + 1]);
}

/* a quad (corners 0-1 top, 2-3 bottom) with the piece's texture repeated
 * every tile units, uo: where along the texture its top edge starts */
static void emit_surface(int piece, const Piece* pc, const float C[4][3], float uo, const Cut* cuts, int nc) {
    const float lu = dist3(C[0], C[1]), lv = dist3(C[0], C[2]);
    if (lu < 0.01f || lv < 0.01f) return;
    const float tile = pc->tile;
    if (tile > 0 && (lu / tile + 1) * (lv / tile + 1) > 20000) return;
    const float du = (float)pc->u1 - pc->u0, dv = (float)pc->v1 - pc->v0;
    for (float ua = uo; ua < uo + lu - 0.01f;) {
        const float tu = tile > 0 ? floorf(ua / tile + 1e-4f) * tile : uo;
        const float ub = tile > 0 ? fminf(uo + lu, tu + tile) : uo + lu;
        for (float va = 0; va < lv - 0.01f;) {
            const float tv = tile > 0 ? floorf(va / tile + 1e-4f) * tile : 0;
            const float vb = tile > 0 ? fminf(lv, tv + tile) : lv;
            const float S[4] = {ua, ub, ub, ua}, T[4] = {va, va, vb, vb};
            Poly P;
            P.n = 4;
            for (int k = 0; k < 4; ++k) {
                lerp4(C, (S[k] - uo) / lu, T[k] / lv, P.v[k]);
                P.v[k][3] = pc->u0 + du * (S[k] - tu) / (tile > 0 ? tile : lu);
                P.v[k][4] = pc->v0 + dv * (T[k] - tv) / (tile > 0 ? tile : lv);
            }
            clip_emit(piece, pc, &P, cuts, nc, 0);
            va = vb;
        }
        ua = ub;
    }
}

static void bake_wall(int idx, const Piece* pc) {
    static float q[MAX_WS][2], n[MAX_WS][2];
    const int m = wall_line(pc, q, MAX_WS);
    if (m < 2) return;
    for (int i = 0; i < m; ++i) {
        const float* a = q[i ? i - 1 : 0];
        const float* b = q[i + 1 < m ? i + 1 : m - 1];
        float dx = b[0] - a[0], dz = b[1] - a[1];
        const float len = hypotf(dx, dz);
        if (len > 1e-4f) { dx /= len; dz /= len; }
        n[i][0] = -dz; n[i][1] = dx;
    }
    const float top = pc->base - pc->h, bot = pc->base, ht = pc->thick / 2;
#define SIDE(i, s) q[i][0] + n[i][0] * ht * (s), q[i][1] + n[i][1] * ht * (s)
    for (int side = ht > 0 ? -1 : 0; side <= (ht > 0 ? 1 : 0); side += 2) {
        float uo = 0;
        for (int i = 0; i + 1 < m; ++i) {
            const float a[2] = {SIDE(i, side)}, b[2] = {SIDE(i + 1, side)};
            const float C[4][3] = {{a[0], top, a[1]}, {b[0], top, b[1]}, {a[0], bot, a[1]}, {b[0], bot, b[1]}};
            emit_surface(idx, pc, C, uo, NULL, 0);
            uo += hypotf(b[0] - a[0], b[1] - a[1]);
        }
        if (!side) break;
    }
    if (ht > 0) {
        float uo = 0;
        for (int i = 0; i + 1 < m; ++i) {   /* the top */
            const float a[2] = {SIDE(i, -1)}, b[2] = {SIDE(i + 1, -1)}, c[2] = {SIDE(i, 1)}, d[2] = {SIDE(i + 1, 1)};
            const float C[4][3] = {{a[0], top, a[1]}, {b[0], top, b[1]}, {c[0], top, c[1]}, {d[0], top, d[1]}};
            emit_surface(idx, pc, C, uo, NULL, 0);
            uo += hypotf(q[i + 1][0] - q[i][0], q[i + 1][1] - q[i][1]);
        }
        for (int e = 0; e < 2; ++e) {       /* the two ends */
            const int i = e ? m - 1 : 0;
            const float a[2] = {SIDE(i, -1)}, b[2] = {SIDE(i, 1)};
            const float C[4][3] = {{a[0], top, a[1]}, {b[0], top, b[1]}, {a[0], bot, a[1]}, {b[0], bot, b[1]}};
            emit_surface(idx, pc, C, 0, NULL, 0);
        }
    }
#undef SIDE
}

/* the side under the edge a-b (its heights a[1], b[1]; y down) of something
 * solid, down to the floor: the texture upright, its rows level */
static void emit_side(int piece, const Piece* pc, const float* a, const float* b, const Cut* cuts, int nc) {
    const float len = hypotf(b[0] - a[0], b[2] - a[2]), ha = -a[1], hb = -b[1], top = fmaxf(ha, hb);
    if (len < 0.01f || top < 1.5f) return;
    const float tile = pc->tile > 0 ? pc->tile : fmaxf(len, top);
    if ((len / tile + 1) * (top / tile + 1) > 20000) return;
    const float du = (float)pc->u1 - pc->u0, dv = (float)pc->v1 - pc->v0;
    for (int i = 0; i * tile < len - 0.01f; ++i)
        for (int j = 0; j * tile < top - 0.01f; ++j) {
            const float u0 = i * tile, u1 = fminf(len, u0 + tile), y0 = j * tile, y1 = fminf(top, y0 + tile);
            const float q[4][2] = {{u0, y1}, {u1, y1}, {u1, y0}, {u0, y0}};
            Poly P;
            P.n = 0;
            for (int k = 0; k < 4; ++k) {      /* the part under the edge */
                const float* s = q[k];
                const float* e = q[(k + 1) & 3];
                const float fs = ha + (hb - ha) * s[0] / len - s[1], fe = ha + (hb - ha) * e[0] / len - e[1];
                float pt[2][2];
                int n = 0;
                if (fs >= 0) { pt[n][0] = s[0]; pt[n++][1] = s[1]; }
                if ((fs >= 0) != (fe >= 0)) {
                    const float t = fs / (fs - fe);
                    pt[n][0] = s[0] + (e[0] - s[0]) * t;
                    pt[n++][1] = s[1] + (e[1] - s[1]) * t;
                }
                for (int m = 0; m < n; ++m) {
                    float* o = P.v[P.n++];
                    o[0] = a[0] + (b[0] - a[0]) * pt[m][0] / len;
                    o[1] = -pt[m][1];
                    o[2] = a[2] + (b[2] - a[2]) * pt[m][0] / len;
                    o[3] = pc->u0 + du * (pt[m][0] - u0) / tile;
                    o[4] = pc->v1 - dv * (pt[m][1] - y0) / tile;
                }
            }
            if (P.n >= 3) clip_emit(piece, pc, &P, cuts, nc, 0);
        }
}

static int seg_cross(const float* a, const float* b, const float* c, const float* d) {
    const float d1 = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    const float d2 = (b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]);
    const float d3 = (d[0] - c[0]) * (a[1] - c[1]) - (d[1] - c[1]) * (a[0] - c[0]);
    const float d4 = (d[0] - c[0]) * (b[1] - c[1]) - (d[1] - c[1]) * (b[0] - c[0]);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}

/* floors, ramps, stairs: cut by the walls of their room that cross them */
static void bake_area(const Level* L, int idx, const Piece* pc) {
    static float qs[32][MAX_WS][2];
    Cut cuts[32];
    int nc = 0;
    const float F[4][2] = {{pc->c[0][0], pc->c[0][2]}, {pc->c[1][0], pc->c[1][2]}, {pc->c[3][0], pc->c[3][2]}, {pc->c[2][0], pc->c[2][2]}};
    for (int w = 0; w < L->npieces && nc < 32; ++w) {
        const Piece* wl = &L->piece[w];
        if (wl->kind != PIECE_WALL || wl->room != pc->room) continue;
        const int m = wall_line(wl, qs[nc], MAX_WS);
        int hit = 0;
        for (int j = 0; j + 1 < m && !hit; ++j)
            for (int e = 0; e < 4 && !hit; ++e) hit = seg_cross(qs[nc][j], qs[nc][j + 1], F[e], F[(e + 1) & 3]);
        if (!hit) continue;
        int votes = 0;
        for (int a = 0; a < 9; ++a)
            for (int b = 0; b < 9; ++b) {
                float p[3];
                lerp4(pc->c, (a + 0.5f) / 9, (b + 0.5f) / 9, p);
                votes += line_side(p[0], p[2], qs[nc], m) >= 0 ? 1 : -1;
            }
        cuts[nc] = (Cut){(const float (*)[2])qs[nc], m, votes >= 0 ? 1.0f : -1.0f, wl->thick / 2};
        ++nc;
    }
    static const int ring[5] = {0, 1, 3, 2, 0};
    if (pc->kind != PIECE_STAIRS) {
        emit_surface(idx, pc, pc->c, 0, cuts, nc);
        if (pc->kind != PIECE_FLOOR && pc->kind != PIECE_WATER)
            for (int e = 0; e < 4; ++e) emit_side(idx, pc, pc->c[ring[e]], pc->c[ring[e + 1]], cuts, nc);
        return;
    }
    /* stairs: rising towards the high edge, steps about 40 high */
    float base = -1e30f, topy = 1e30f;
    for (int k = 0; k < 4; ++k) { base = fmaxf(base, pc->c[k][1]); topy = fminf(topy, pc->c[k][1]); }
    const float H = base - topy;
    const float ys = (pc->c[1][1] + pc->c[3][1]) - (pc->c[0][1] + pc->c[2][1]);
    const float yt = (pc->c[2][1] + pc->c[3][1]) - (pc->c[0][1] + pc->c[1][1]);
    const int along_s = fabsf(ys) >= fabsf(yt), up = along_s ? ys < 0 : yt < 0;
    int n = (int)roundf(H / 40.0f);
    if (n < 2) n = 2;
    for (int k = 0; k < n; ++k) {
        float f0 = (float)k / n, f1 = (float)(k + 1) / n;
        if (!up) { const float t = 1 - f1; f1 = 1 - f0; f0 = t; }
        const float y = base - H * (k + 1) / n, yp = base - H * k / n;
        const float edge = up ? f0 : f1;   /* the riser at the low side of the step */
        float C[4][3], R[4][3];
        for (int c = 0; c < 4; ++c) {
            const float s = along_s ? ((c & 1) ? f1 : f0) : (float)(c & 1);
            const float t = along_s ? (float)(c >> 1) : ((c >> 1) ? f1 : f0);
            lerp4(pc->c, s, t, C[c]);
            C[c][1] = y;
            const float rs = along_s ? edge : (float)(c & 1), rt = along_s ? (float)(c & 1) : edge;
            lerp4(pc->c, rs, rt, R[c]);
            R[c][1] = (c >> 1) ? yp : y;
        }
        emit_surface(idx, pc, C, 0, cuts, nc);
        emit_surface(idx, pc, R, 0, cuts, nc);
        if (along_s) {      /* its two sides */
            emit_side(idx, pc, C[0], C[1], cuts, nc);
            emit_side(idx, pc, C[2], C[3], cuts, nc);
        } else {
            emit_side(idx, pc, C[0], C[2], cuts, nc);
            emit_side(idx, pc, C[1], C[3], cuts, nc);
        }
        if (k == n - 1) {   /* the back, under the high edge */
            const int hi = along_s ? (up ? 1 : 0) : (up ? 2 : 0);
            emit_side(idx, pc, C[hi], C[hi + (along_s ? 2 : 1)], cuts, nc);
        }
        if (k == 0 && base < -1.5f) {   /* raised stairs: under the first riser */
            emit_side(idx, pc, R[2], R[3], cuts, nc);
        }
    }
}

/* bake the pieces of room kind `room` (-1: all) of L, and extra (a piece
 * being drawn) after them; g_tri holds the result */
static void bake(const Level* L, int room, const Piece* extra) {
    g_ntri = 0;
    for (int i = 0; i < L->npieces; ++i) {
        const Piece* pc = &L->piece[i];
        if (room >= 0 && pc->room != room) continue;
        if (pc->kind == PIECE_WALL) bake_wall(i, pc);
        else bake_area(L, i, pc);
    }
    if (extra) {
        if (extra->kind == PIECE_WALL) bake_wall(-2, extra);
        else bake_area(L, -2, extra);
    }
}

static int level_load(Level* L, int n, char* err, size_t errcap) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.txt", g_data, lvl_name(n), lvl_name(n));
    char* text = (char*)read_all(path, NULL);
    if (!text) {
        snprintf(err, errcap, "%s not found: start the game once (option \"Levels from text files\")", path);
        return 0;
    }
    memset(L, 0, sizeof *L);
    Room* rm = NULL;
    int line = 0, rowsseen = 0;
    char* save = NULL;
    for (char* ln = strtok_r(text, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
        ++line;
        char* h = strchr(ln, '#');
        if (h) *h = 0;
        char* tok[64];
        int nt = 0;
        char* s2 = NULL;
        for (char* t = strtok_r(ln, " \t\r", &s2); t && nt < 64; t = strtok_r(NULL, " \t\r", &s2)) tok[nt++] = t;
        if (!nt || !strcmp(tok[0], "model")) continue;
        if (!strcmp(tok[0], "room") && nt == 2) {
            if (L->nrooms == MAX_ROOMS) goto bad;
            rm = &L->room[L->nrooms++];
            rm->kind = atoi(tok[1]);
            rowsseen = 0;
        } else if (!strcmp(tok[0], "size") && nt == 3 && rm) {
            rm->w = atoi(tok[1]);
            rm->d = atoi(tok[2]);
            if (rm->w < 1 || rm->d < 1 || rm->w * rm->d > MAX_CELLS) goto bad;
        } else if (!strcmp(tok[0], "object") && nt == 7 && rm) {
            if (rm->nobj == MAX_OBJS) goto bad;
            Obj* o = &rm->obj[rm->nobj++];
            base_name(tok[1], o->name);
            o->x = atoi(tok[2]); o->y = atoi(tok[3]); o->z = atoi(tok[4]);
            o->a = atoi(tok[5]); o->b = atoi(tok[6]);
        } else if (!strcmp(tok[0], "row") && rm) {
            for (int i = 1; i < nt; ++i) {
                int idx = rowsseen * rm->w + (i - 1);
                if (i - 1 >= rm->w || idx >= MAX_CELLS) goto bad;
                if (!strcmp(tok[i], ".")) continue;
                unsigned v[4];
                if (sscanf(tok[i], "%4x:%4x:%4x:%4x", &v[0], &v[1], &v[2], &v[3]) != 4) goto bad;
                for (int k = 0; k < 4; ++k) rm->cell[idx][k] = (uint16_t)v[k];
            }
            ++rowsseen;
        } else if (!strcmp(tok[0], "data") && rm) {
            for (int i = 1; i < nt; ++i)
                for (const char* p = tok[i]; p[0] && p[1]; p += 2) {
                    if (rm->ndata == MAX_DATA || hexval(p[0]) < 0 || hexval(p[1]) < 0) goto bad;
                    rm->data[rm->ndata++] = (uint8_t)(hexval(p[0]) * 16 + hexval(p[1]));
                }
        } else if (!strcmp(tok[0], "tail")) {
            for (int i = 1; i < nt; ++i) {
                int k = snprintf(L->tail + L->ntail, (size_t)(MAX_TAIL - L->ntail), "%s ", tok[i]);
                if (k < 0 || L->ntail + k >= MAX_TAIL) goto bad;
                L->ntail += k;
            }
        } else {
            goto bad;
        }
    }
    free(text);
    /* items */
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/ITEMS.txt", g_data, lvl_name(n));
    text = (char*)read_all(path, NULL);
    if (text) {
        for (char* ln = strtok_r(text, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
            int r, t, m = 1;
            if (sscanf(ln, " item %d %d %d", &r, &t, &m) >= 2 && L->nitems < MAX_ITEMS)
                L->item[L->nitems++] = (Item){r, t, m};
        }
        free(text);
    } else if (n <= 15) {
        /* not written by the game yet: the level's table in GAME.OVL */
        snprintf(path, sizeof path, "%s/RESOURCE/GAME.OVL", g_data);
        long size;
        uint8_t* o = read_all(path, &size);
        const uint32_t base = 0x8003BD40u, ptrs = 0x80068958u, area = 0x8006851Cu;
        uint32_t p = 0;
        if (o && (long)(ptrs - base + 4u * 15u) <= size) memcpy(&p, o + ptrs - base + 4u * (uint32_t)(n - 1), 4);
        if (o && p >= area && p < ptrs)
            for (uint32_t t = p - base; t + 3 <= ptrs - base && o[t] != 0xFF && L->nitems < MAX_ITEMS; t += 3)
                L->item[L->nitems++] = (Item){(int8_t)o[t], (int8_t)o[t + 1], o[t + 2]};
        free(o);
    }
    /* free pieces */
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/PIECES.txt", g_data, lvl_name(n));
    text = (char*)read_all(path, NULL);
    if (text) {
        static const char* kw[] = {"wall", "floor", "ramp", "stairs", "block", "water", "quad"};
        for (char* ln = strtok_r(text, "\n", &save); ln; ln = strtok_r(NULL, "\n", &save)) {
            char w[16];
            int used = 0;
            if (sscanf(ln, " %15s %n", w, &used) != 1) continue;
            const char* q = ln + used;
            if (!strcmp(w, "tiles")) {
                Tiles t = {0, -9, -9, 9999, 9999, {0, 0}};
                const int k = sscanf(q, "%d %x %x %d %d %d %d", &t.room, &t.rgb[0], &t.rgb[1], &t.c0, &t.r0, &t.c1, &t.r1);
                if ((k == 3 || k == 7) && L->ntiles < MAX_TILES) L->tiles[L->ntiles++] = t;
                continue;
            }
            if (!strcmp(w, "start")) {
                char who[8];
                Start t;
                if (sscanf(q, "%7s %d %d %d", who, &t.room, &t.x, &t.z) == 4 && L->nstarts < MAX_STARTS) {
                    t.who = !strcmp(who, "tom");
                    L->start[L->nstarts++] = t;
                }
                continue;
            }
            if (!strcmp(w, "blocked")) {
                int kind, k, idx;
                if (sscanf(q, "%d %n", &kind, &k) != 1) continue;
                q += k;
                for (int r = 0; r < L->nrooms; ++r)
                    if (L->room[r].kind == kind)
                        for (const char* t = q; sscanf(t, "%d %n", &idx, &k) == 1; t += k)
                            if (idx >= 0 && idx < L->room[r].w * L->room[r].d) L->pblk[r][idx] = 1;
                continue;
            }
            int kind = -1;
            for (int k = 0; k < NSHAPES + 1; ++k)
                if (!strcmp(w, kw[k])) kind = k == NSHAPES ? PIECE_FLOOR : k;   /* quad: an old floor line */
            if (kind < 0 || L->npieces == MAX_PIECES) continue;
            Piece* pc = &L->piece[L->npieces];
            memset(pc, 0, sizeof *pc);
            pc->kind = kind;
            int tp, cl, u0, v0, u1, v1, k = 0;
            if (kind == PIECE_WALL) {
                if (sscanf(q, "%d %f %f %f %f %i %i %i %i %i %i %d %n", &pc->room, &pc->h, &pc->base, &pc->thick,
                           &pc->tile, &tp, &cl, &u0, &v0, &u1, &v1, &pc->np, &k) != 12 || pc->np < 2 || pc->np > MAX_CP)
                    continue;
                q += k;
                int ok = 1;
                for (int i = 0; i < pc->np && ok; ++i) {
                    ok = sscanf(q, "%f %f %n", &pc->p[i][0], &pc->p[i][1], &k) == 2;
                    q += k;
                }
                if (!ok) continue;
            } else {
                float c[13];
                if (sscanf(q, "%d %f %f %f %f %f %f %f %f %f %f %f %f %f %i %i %i %i %i %i", &pc->room, &c[0], &c[1],
                           &c[2], &c[3], &c[4], &c[5], &c[6], &c[7], &c[8], &c[9], &c[10], &c[11], &c[12], &tp, &cl,
                           &u0, &v0, &u1, &v1) != 20)
                    continue;
                memcpy(pc->c, c, sizeof pc->c);
                pc->tile = c[12];
            }
            pc->tpage = (uint16_t)tp; pc->clut = (uint16_t)cl;
            pc->u0 = (uint8_t)u0; pc->v0 = (uint8_t)v0; pc->u1 = (uint8_t)u1; pc->v1 = (uint8_t)v1;
            ++L->npieces;
        }
        free(text);
    }
    return 1;
bad:
    free(text);
    snprintf(err, errcap, "%s.txt line %d not understood", lvl_name(n), line);
    return 0;
}

static void shells_write(const Level* L, const char* dir);
static int level_save(const Level* L, int n, char* err, size_t errcap) {
    char path[MAX_PATH], bak[MAX_PATH];
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.txt", g_data, lvl_name(n), lvl_name(n));
    snprintf(bak, sizeof bak, "%s.bak", path);
    FILE* t = fopen(bak, "rb");
    if (t) fclose(t);
    else CopyFileA(path, bak, TRUE); /* the first save keeps the file it found */
    FILE* f = fopen(path, "wb");
    if (!f) { snprintf(err, errcap, "cannot write %s", path); return 0; }
    shells_write(L, lvl_name(n));
    fprintf(f,
            "# Tom and Jerry in House Trap - level %s (folder LEVELS\\%s)\n"
            "# Saved by tjedit (tools/editor). The game builds this level from this file\n"
            "# at every start (one of your own: on its page of LEVELS\\BOOK.txt). Delete\n"
            "# a LEVELn.txt to get the original level back.\n"
            "#\n"
            "# model NAME                  a model the rooms use (GRAPHICS\\GAME\\NAME.S3D;\n"
            "#                             a name listed twice is NAME:2)\n"
            "# room KIND                   a room of the house (0-14), then:\n"
            "#   size WIDTH DEPTH          its floor grid, in tiles\n"
            "#   object MODEL X Y Z A B    a model placed in the room; the first is the room\n"
            "#   row CELL CELL ...         one line per row of the floor grid\n"
            "#   data HEX ...              the records door cells point to\n\n",
            lvl_name(n), lvl_name(n));
    /* one model entry per object: the game gives every object its own copy */
    static char label[MAX_ROOMS][MAX_OBJS][40];
    for (int r = 0; r < L->nrooms; ++r)
        for (int i = 0; i < L->room[r].nobj; ++i) {
            int seen = 0;
            for (int r2 = 0; r2 <= r; ++r2)
                for (int j = 0; j < (r2 == r ? i : L->room[r2].nobj); ++j)
                    seen += !strcmp(L->room[r2].obj[j].name, L->room[r].obj[i].name);
            if (seen) snprintf(label[r][i], 40, "%s:%d", L->room[r].obj[i].name, seen + 1);
            else snprintf(label[r][i], 40, "%s", L->room[r].obj[i].name);
            fprintf(f, "model %s\n", label[r][i]);
        }
    for (int r = 0; r < L->nrooms; ++r) {
        const Room* rm = &L->room[r];
        fprintf(f, "\nroom %d\nsize %d %d\n", rm->kind, rm->w, rm->d);
        for (int i = 0; i < rm->nobj; ++i) {
            const Obj* o = &rm->obj[i];
            fprintf(f, "object %s %d %d %d %d %d\n", label[r][i], o->x, o->y, o->z, o->a, o->b);
        }
        for (int y = 0; y < rm->d; ++y) {
            fputs("row", f);
            for (int x = 0; x < rm->w; ++x) {
                const uint16_t* c = rm->cell[y * rm->w + x];
                if (!c[0] && !c[1] && !c[2] && !c[3]) fputs(" .", f);
                else fprintf(f, " %04x:%04x:%04x:%04x", c[0], c[1], c[2], c[3]);
            }
            fputc('\n', f);
        }
        for (int i = 0; i < rm->ndata; i += 32) {
            fputs("data ", f);
            for (int k = i; k < i + 32 && k < rm->ndata; ++k) fprintf(f, "%02x", rm->data[k]);
            fputc('\n', f);
        }
    }
    if (L->ntail) fprintf(f, "\ntail %s\n", L->tail);
    fclose(f);
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/ITEMS.txt", g_data, lvl_name(n));
    f = fopen(path, "wb");
    if (!f) { snprintf(err, errcap, "cannot write %s", path); return 0; }
    fprintf(f,
            "# Tom and Jerry in House Trap - what lies about in the rooms of %s\n"
            "# Saved by tjedit. Delete the file to get the original.\n"
            "# item ROOM TYPE [MOST]   (see the comments the game writes for the types)\n\n",
            lvl_name(n));
    for (int i = 0; i < L->nitems; ++i)
        fprintf(f, "item %d %d %d\n", L->item[i].room, L->item[i].type, L->item[i].most);
    fclose(f);
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/PIECES.txt", g_data, lvl_name(n));
    if (L->npieces || L->ntiles || L->nstarts || GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
        static const char* kw[] = {"wall", "floor", "ramp", "stairs", "block", "water"};
        f = fopen(path, "wb");
        if (!f) { snprintf(err, errcap, "cannot write %s", path); return 0; }
        fprintf(f,
                "# Tom and Jerry in House Trap - free pieces of %s (walls, floors, ramps)\n"
                "# Saved by tjedit. Drawn by the game's native renderer (Vulkan/OpenGL),\n"
                "# option \"Native 3D renderer\". Delete the file to remove them.\n"
                "# ROOM is the room's kind (room KIND in %s.txt); positions in the room,\n"
                "# y down (0 the floor); textures: rectangle U0 V0 - U1 V1 of texture page\n"
                "# TPAGE with palette CLUT, repeated every TILE units.\n"
                "# wall ROOM H BASE THICK TILE TPAGE CLUT U0 V0 U1 V1 N X Z ...\n"
                "#   a wall on a smooth curve through N points\n"
                "# floor|ramp|stairs|block ROOM X0 Y0 Z0 .. X3 Y3 Z3 TILE TPAGE CLUT U0 V0 U1 V1\n"
                "#   four corners (0-1 top edge, 2-3 bottom edge), cut along the walls;\n"
                "#   Tom and Jerry stand on them; one can walk under a floor, not a block\n"
                "# water ROOM (as floor)  drawn as a floor; no one walks into it\n"
                "# blocked ROOM CELL ...  floor cells the walls block (%s.txt has them)\n"
                "# seg ROOM HALF X0 Z0 X1 Z1  a wall's foot, half as thick: the game stops\n"
                "#   Tom and Jerry there\n"
                "# tiles ROOM RRGGBB RRGGBB [COL0 ROW0 COL1 ROW1]  the floor's two colours,\n"
                "#   in the whole room or a carpet of cells\n"
                "# start jerry|tom ROOM X Z  a place where one may start: every match takes\n"
                "#   one for each; none: the living room, as in the original levels\n"
                "# tri ROOM TPAGE CLUT (X Y Z U V) x 3  what the game draws: the editor\n"
                "#   rebuilds these from the lines above at every save\n\n",
                lvl_name(n), lvl_name(n), lvl_name(n));
        for (int i = 0; i < L->nstarts; ++i)
            fprintf(f, "start %s %d %d %d\n", L->start[i].who ? "tom" : "jerry", L->start[i].room, L->start[i].x, L->start[i].z);
        for (int i = 0; i < L->ntiles; ++i) {
            const Tiles* t = &L->tiles[i];
            fprintf(f, "tiles %d %06x %06x", t->room, t->rgb[0], t->rgb[1]);
            if (t->c1 < 9999) fprintf(f, "  %d %d %d %d", t->c0, t->r0, t->c1, t->r1);
            fputc('\n', f);
        }
        for (int i = 0; i < L->npieces; ++i) {
            const Piece* pc = &L->piece[i];
            fprintf(f, "%s %d", kw[pc->kind], pc->room);
            if (pc->kind == PIECE_WALL) {
                fprintf(f, "  %g %g %g %g 0x%04x 0x%04x %d %d %d %d  %d", pc->h, pc->base, pc->thick, pc->tile, pc->tpage,
                        pc->clut, pc->u0, pc->v0, pc->u1, pc->v1, pc->np);
                for (int k = 0; k < pc->np; ++k) fprintf(f, "  %g %g", pc->p[k][0], pc->p[k][1]);
                fputc('\n', f);
                continue;
            }
            for (int k = 0; k < 4; ++k) fprintf(f, "  %g %g %g", pc->c[k][0], pc->c[k][1], pc->c[k][2]);
            fprintf(f, "  %g 0x%04x 0x%04x %d %d %d %d\n", pc->tile, pc->tpage, pc->clut, pc->u0, pc->v0, pc->u1, pc->v1);
        }
        /* what the game draws: every piece as textured triangles, cut */
        bake(L, -1, NULL);
        fputc('\n', f);
        for (int i = 0; i < g_ntri; ++i) {
            const Tri* t = &g_tri[i];
            fprintf(f, "tri %d 0x%04x 0x%04x", L->piece[t->piece].room, t->tpage, t->clut);
            for (int k = 0; k < 3; ++k)
                fprintf(f, "  %.2f %.2f %.2f %.3f %.3f", t->v[k][0], t->v[k][1], t->v[k][2], t->v[k][3], t->v[k][4]);
            fputc('\n', f);
        }
        for (int r = 0; r < L->nrooms; ++r) {
            int k = 0;
            for (int i = 0; i < L->room[r].w * L->room[r].d; ++i)
                if (L->pblk[r][i]) {
                    if (!(k++ % 24)) fprintf(f, "%sblocked %d", k > 1 ? "\n" : "", L->room[r].kind);
                    fprintf(f, " %d", i);
                }
            if (k) fputc('\n', f);
        }
        /* the walls' feet, for the game's collision (characters walk under a
         * wall only if it starts above their heads) */
        static float q[MAX_WS][2];
        for (int i = 0; i < L->npieces; ++i) {
            const Piece* pc = &L->piece[i];
            if (pc->kind != PIECE_WALL || pc->base < -60.0f) continue;
            const int m = wall_line(pc, q, MAX_WS);
            for (int k = 0; k + 1 < m; ++k)
                fprintf(f, "seg %d %.1f  %.1f %.1f  %.1f %.1f\n", pc->room, pc->thick * 0.5f, q[k][0], q[k][1], q[k + 1][0],
                        q[k + 1][1]);
        }
        fclose(f);
    }
    return 1;
}

/* ---- floor grid and footprints ------------------------------------------- */
/* The game's own grid (GAME.OVL 0x800483A0): cell = (pos + (n * 87 >> 1)) / 87,
 * so a room with an odd number of cells has its edge at -(n * 87 >> 1), not
 * at a whole cell. */
static int grid_org(int n) { return (n * TILE) >> 1; }
static int cell_x(const Room* rm, int c) { return c * TILE - grid_org(rm->w) + TILE / 2; }
static int cell_z(const Room* rm, int r) { return r * TILE - grid_org(rm->d) + TILE / 2; }
static int cell_of(int n, float p) { return (int)floorf((p + (float)grid_org(n)) / TILE); }
static int cell_empty(const uint16_t* c) { return !c[0] && !c[1] && !c[2] && !c[3]; }
static int cell_plain_block(const uint16_t* c) { return c[0] == 0x0080 && !c[1] && !c[2] && !c[3]; }

/* the model's box turned by the object's angle, in world x/z */
static void obj_box(const Obj* o, float* x0, float* z0, float* x1, float* z1) {
    Model* m = model_get(o->name);
    float mnx = m->ok ? m->min[0] : -20, mxx = m->ok ? m->max[0] : 20;
    float mnz = m->ok ? m->min[2] : -20, mxz = m->ok ? m->max[2] : 20;
    const float a = (float)o->a * 3.14159265f / 180.0f, c = cosf(a), s = sinf(a);
    *x0 = *z0 = 1e9f;
    *x1 = *z1 = -1e9f;
    for (int k = 0; k < 4; ++k) {
        const float px = (k & 1) ? mxx : mnx, pz = (k & 2) ? mxz : mnz;
        const float wx = o->x + px * c + pz * s, wz = o->z - px * s + pz * c;
        if (wx < *x0) *x0 = wx;
        if (wx > *x1) *x1 = wx;
        if (wz < *z0) *z0 = wz;
        if (wz > *z1) *z1 = wz;
    }
}

/* cells whose centre the object covers, or the cell under an object smaller
 * than a cell; returns the count */
static int footprint(const Room* rm, const Obj* o, int* cells, int cap) {
    float x0, z0, x1, z1;
    obj_box(o, &x0, &z0, &x1, &z1);
    int n = 0;
    for (int r = 0; r < rm->d; ++r)
        for (int c = 0; c < rm->w; ++c) {
            const int x = cell_x(rm, c), z = cell_z(rm, r);
            if (x >= x0 && x <= x1 && z >= z0 && z <= z1) {
                if (n < cap) cells[n] = r * rm->w + c;
                ++n;
            }
        }
    if (!n) {
        const int c = cell_of(rm->w, (float)o->x), r = cell_of(rm->d, (float)o->z);
        if (c >= 0 && r >= 0 && c < rm->w && r < rm->d && cap > 0) { cells[0] = r * rm->w + c; n = 1; }
    }
    return n;
}

/* every door cell and item spot reachable from the first door */
static int room_connected(const Room* rm) {
    static int queue[MAX_CELLS];
    static uint8_t seen[MAX_CELLS];
    const int n = rm->w * rm->d;
    memset(seen, 0, (size_t)n);
    int start = -1;
    for (int i = 0; i < n && start < 0; ++i)
        if (rm->cell[i][0] & 1) start = i;
    if (start < 0) return 1;
    int qh = 0, qt = 0;
    queue[qt++] = start;
    seen[start] = 1;
    while (qh < qt) {
        const int i = queue[qh++], x = i % rm->w, y = i / rm->w;
        const int nb[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
        for (int k = 0; k < 4; ++k) {
            const int nx = nb[k][0], ny = nb[k][1];
            if (nx < 0 || ny < 0 || nx >= rm->w || ny >= rm->d) continue;
            const int j = ny * rm->w + nx;
            if (seen[j] || (rm->cell[j][0] & 0x80)) continue;
            seen[j] = 1;
            queue[qt++] = j;
        }
    }
    for (int i = 0; i < n; ++i)
        if ((rm->cell[i][0] & 0x0005) && !(rm->cell[i][0] & 0x80) && !seen[i]) return 0;
    return 1;
}

/* An object can be moved with its floor cells when it stands on the floor,
 * is not the room itself, and covers only empty or plainly blocked cells. */
static int room_own(const Room* rm);
static int obj_movable(const Room* rm, int i, int* blocks) {
    const Obj* o = &rm->obj[i];
    if (!i || o->y < -20 || o->y > 20) return 0;
    int cells[512];
    const int n = footprint(rm, o, cells, 512);
    if (!n || n > 512) return 0;
    int b = 0;
    for (int k = 0; k < n; ++k) {
        const uint16_t* c = rm->cell[cells[k]];
        const int x = cells[k] % rm->w, y = cells[k] / rm->w;
        if (!room_own(rm) && (x == 0 || y == 0 || x == rm->w - 1 || y == rm->d - 1)) return 0; /* against a wall */
        if (cell_plain_block(c)) b = 1;
        else if (!cell_empty(c)) return 0;
    }
    if (blocks) *blocks = b;
    return 1;
}

/* Move object i to (x, z, a) with its blocked cells; 0 (nothing changed) if
 * it does not fit or would cut a door or item spot off. */
static void spots_clear(Room* rm, const Obj* o);
/* what else makes way for furniture in a room of one's own: the cell that names
 * the route, and some of the cells that set a live thing off (not over half) */
typedef struct { int16_t pt[48][2]; int n; uint16_t live[MAX_OBJS]; } Yield;
static Yield g_yield;
static void floor_yield(Room* rm, const Obj* o);
static int floor_yielded(Room* rm);
static int obj_place(Room* rm, int i, int x, int z, int a) {
    int blocks;
    if (!obj_movable(rm, i, &blocks)) return 0;
    static Room save;
    save = *rm;
    Obj* o = &rm->obj[i];
    int cells[512];
    int n = footprint(rm, o, cells, 512);
    if (blocks)
        for (int k = 0; k < n; ++k) rm->cell[cells[k]][0] = 0; /* plain 0080 only (movable) */
    o->x = x; o->z = z; o->a = a;
    spots_clear(rm, o);
    floor_yield(rm, o);
    n = footprint(rm, o, cells, 512);
    int ok = n > 0 && n <= 512;
    for (int k = 0; k < n && ok; ++k) {
        const int cx = cells[k] % rm->w, cy = cells[k] / rm->w;
        ok = (room_own(rm) || (cx > 0 && cy > 0 && cx < rm->w - 1 && cy < rm->d - 1)) && cell_empty(rm->cell[cells[k]]);
        /* keep a free cell next to doors and their approach cells */
        for (int dy = -1; dy <= 1 && ok; ++dy)
            for (int dx = -1; dx <= 1 && ok; ++dx) {
                const int nx = cx + dx, ny = cy + dy;
                if (nx < 0 || ny < 0 || nx >= rm->w || ny >= rm->d) continue;
                ok = !(rm->cell[ny * rm->w + nx][0] & (room_own(rm) ? 0x0005 : 0x001D));
            }
    }
    /* not over another object standing on the floor */
    float ax0, az0, ax1, az1;
    obj_box(o, &ax0, &az0, &ax1, &az1);
    for (int j = 1; j < rm->nobj && ok; ++j) {
        if (j == i || rm->obj[j].y < -20 || rm->obj[j].y > 20) continue;
        float bx0, bz0, bx1, bz1;
        obj_box(&rm->obj[j], &bx0, &bz0, &bx1, &bz1);
        ok = ax1 <= bx0 || bx1 <= ax0 || az1 <= bz0 || bz1 <= az0;
    }
    if (ok && blocks)
        for (int k = 0; k < n; ++k) rm->cell[cells[k]][0] = 0x0080;
    if (ok) ok = room_connected(rm) && floor_yielded(rm);
    if (!ok) *rm = save;
    return ok;
}

/* A new object (added from the palette or copied) takes its floor cells as
 * the level's own furniture does, so characters walk around it: every cell
 * under it must be free floor away from the walls, doors and item spots, and
 * every door and spot must stay reachable. 0 (nothing changed) otherwise;
 * the object then stays as decoration, walked through. */
static int obj_claim(Room* rm, int i) {
    const Obj* o = &rm->obj[i];
    if (!i || o->y < -20 || o->y > 20) return 0;
    static Room save;
    save = *rm;
    spots_clear(rm, o);
    floor_yield(rm, o);
    int cells[512];
    const int n = footprint(rm, o, cells, 512);
    int ok = n > 0 && n <= 512;
    for (int k = 0; k < n && ok; ++k) {
        const int cx = cells[k] % rm->w, cy = cells[k] / rm->w;
        ok = (room_own(rm) || (cx > 0 && cy > 0 && cx < rm->w - 1 && cy < rm->d - 1)) && cell_empty(rm->cell[cells[k]]);
        for (int dy = -1; dy <= 1 && ok; ++dy)
            for (int dx = -1; dx <= 1 && ok; ++dx) {
                const int nx = cx + dx, ny = cy + dy;
                if (nx < 0 || ny < 0 || nx >= rm->w || ny >= rm->d) continue;
                ok = !(rm->cell[ny * rm->w + nx][0] & (room_own(rm) ? 0x0005 : 0x001D));
            }
    }
    float ax0, az0, ax1, az1;
    obj_box(o, &ax0, &az0, &ax1, &az1);
    for (int j = 1; j < rm->nobj && ok; ++j) {
        if (j == i || rm->obj[j].y < -20 || rm->obj[j].y > 20) continue;
        float bx0, bz0, bx1, bz1;
        obj_box(&rm->obj[j], &bx0, &bz0, &bx1, &bz1);
        ok = ax1 <= bx0 || bx1 <= ax0 || az1 <= bz0 || bz1 <= az0;
    }
    for (int k = 0; k < n && ok; ++k) rm->cell[cells[k]][0] = 0x0080;
    if (ok) ok = room_connected(rm) && floor_yielded(rm);
    if (!ok) *rm = save;
    return ok;
}

/* The floor cells under the walls are blocked (0080) like under furniture.
 * The cells blocked before are freed, then each wall's foot (and its
 * thickness) is walked; where it goes from a cell to a diagonal one the cell
 * between is blocked too, so no one slips through at a corner. A weapon spot
 * under a wall moves to the nearest free cell clear of it; a door cell stays
 * (g_wall_gaps counts them: the wall is open there). */
static int g_wall_gaps;
static void wall_mark(const Room* rm, uint8_t* m, float x, float z, int* prev) {
    const int c = cell_of(rm->w, x), r = cell_of(rm->d, z);
    if (c < 0 || r < 0 || c >= rm->w || r >= rm->d) { *prev = -1; return; }
    const int i = r * rm->w + c;
    if (*prev >= 0 && *prev != i) {
        const int pr = *prev / rm->w, pc = *prev % rm->w;
        if (pr != r && pc != c) m[pr * rm->w + c] = 1;   /* the corner between */
    }
    m[i] = 1;
    *prev = i;
}
static void pieces_block(Level* L) {
    g_wall_gaps = 0;
    static uint8_t mark[MAX_CELLS];
    for (int r = 0; r < L->nrooms; ++r) {
        Room* rm = &L->room[r];
        const int n = rm->w * rm->d;
        for (int i = 0; i < n; ++i)
            if (L->pblk[r][i]) {
                if (cell_plain_block(rm->cell[i])) rm->cell[i][0] = 0;
                L->pblk[r][i] = 0;
            }
        memset(mark, 0, (size_t)n);
        int any = 0;
        for (int k = 0; k < L->npieces; ++k) {
            const Piece* p = &L->piece[k];
            if (p->kind != PIECE_WALL || p->room != rm->kind) continue;
            any = 1;
            static float q[MAX_WS][2];
            const int m = wall_line(p, q, MAX_WS);
            const float ht = p->thick / 2;
            const int across = (int)(ht / (TILE / 4.0f));
            for (int a = -across; a <= across; ++a) {   /* lines along the wall, across its thickness */
                const float o = across ? ht * (float)a / (float)across : 0;
                int prev = -1;
                for (int j = 0; j + 1 < m; ++j) {
                    float dx = q[j + 1][0] - q[j][0], dz = q[j + 1][1] - q[j][1];
                    const float len = hypotf(dx, dz);
                    if (len < 1e-4f) continue;
                    dx /= len; dz /= len;
                    const int steps = (int)(len / (TILE / 16.0f)) + 1;
                    for (int st = 0; st <= steps; ++st) {
                        const float t = len * (float)st / (float)steps;
                        wall_mark(rm, mark, q[j][0] + dx * t - dz * o, q[j][1] + dz * t + dx * o, &prev);
                    }
                }
            }
        }
        if (!any) continue;
        for (int i = 0; i < n; ++i) {
            if (!mark[i]) continue;
            uint16_t* c = rm->cell[i];
            if ((c[0] & 0x8004) == 0x0004 && !(c[0] & 0x001D & ~0x0004)) {
                /* a weapon spot: to the nearest free cell off the wall */
                const int r0 = i / rm->w, c0 = i % rm->w;
                int best = -1, bd = 1 << 30;
                for (int j = 0; j < n; ++j) {
                    if (mark[j] || !cell_empty(rm->cell[j])) continue;
                    const int rr = j / rm->w, cc = j % rm->w;
                    if (!rr || !cc || rr == rm->d - 1 || cc == rm->w - 1) continue;
                    const int d = (rr - r0) * (rr - r0) + (cc - c0) * (cc - c0);
                    if (d < bd) { bd = d; best = j; }
                }
                if (best < 0) { ++g_wall_gaps; continue; }
                for (int k = 0; k < 4; ++k) rm->cell[best][k] = c[k];
                for (int k = 1; k < 4; ++k)
                    if (rm->cell[best][k]) rm->cell[best][k] = (uint16_t)(rm->cell[best][k] - 8 * (best - i));
                memset(c, 0, sizeof rm->cell[0]);
            }
            if (cell_empty(c)) { c[0] = 0x0080; L->pblk[r][i] = 1; }
            else if (!(c[0] & 0x0080)) ++g_wall_gaps;   /* a door: the wall is open there */
        }
    }
}

#include "tjedit_rooms.h"

/* ---- random generator ----------------------------------------------------- */
static uint32_t g_rng = 1;
static uint32_t rnd(void) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}

static void random_furniture(Room* rm) {
    for (int i = 1; i < rm->nobj; ++i) {
        if (obj_live(rm, i) || !obj_movable(rm, i, NULL)) continue;
        for (int tries = 0; tries < 200; ++tries) {
            const int c = 1 + (int)(rnd() % (uint32_t)(rm->w - 2)), r = 1 + (int)(rnd() % (uint32_t)(rm->d - 2));
            const int a = (int)(rnd() % 4u) * 90;
            if (obj_place(rm, i, cell_x(rm, c) - TILE / 2 + (int)(rnd() % TILE), cell_z(rm, r), a)) break;
        }
    }
}

/* door cells: position and the room (as an index into its level) the record names */
typedef struct { int idx, off; } Door;
static int room_doors(const Room* rm, Door* d, int cap) {
    int n = 0;
    for (int i = 0; i < rm->w * rm->d; ++i)
        if (rm->cell[i][0] & 1) {
            const int off = 8 * i + rm->cell[i][2] - 8 * rm->w * rm->d;
            if (n < cap) d[n] = (Door){i, off};
            ++n;
        }
    return n;
}

/* A room of the same kind from another level with the same doors (and door
 * records but the room numbers, which are remapped) can take this one's place. */
static int room_swap(Level* L, int r, const Level* other, int orr) {
    const Room* a = &L->room[r];
    const Room* b = &other->room[orr];
    if (a->kind != b->kind || a->w != b->w || a->d != b->d) return 0;
    Door da[64], db[64];
    const int na = room_doors(a, da, 64), nb = room_doors(b, db, 64);
    if (na != nb || na > 64) return 0;
    for (int k = 0; k < na; ++k) {
        if (da[k].idx != db[k].idx || da[k].off < 0 || db[k].off < 0 || da[k].off + 8 > a->ndata ||
            db[k].off + 8 > b->ndata)
            return 0;
        uint16_t ia, ib;
        memcpy(&ia, a->data + da[k].off, 2);
        memcpy(&ib, b->data + db[k].off, 2);
        if (ia >= L->nrooms || ib >= other->nrooms || L->room[ia].kind != other->room[ib].kind) return 0;
        if (memcmp(a->data + da[k].off + 2, b->data + db[k].off + 2, 6)) return 0;
    }
    static Room keep;
    keep = *a;
    L->room[r] = *b;
    for (int k = 0; k < na; ++k) memcpy(L->room[r].data + db[k].off, keep.data + da[k].off, 2);
    return 1;
}

static int level_objects(const Level* L) {
    int n = 0;
    for (int r = 0; r < L->nrooms; ++r) n += L->room[r].nobj;
    return n;
}
static int level_model_bytes(const Level* L) {
    int n = 0;
    for (int r = 0; r < L->nrooms; ++r)
        for (int i = 0; i < L->room[r].nobj; ++i) n += model_get(L->room[r].obj[i].name)->size;
    return n;
}

static int g_item_types[128], g_nitem_types;

static void random_items(Level* L) {
    if (!g_nitem_types) return;
    for (int i = 0; i < L->nitems; ++i)
        if (L->item[i].type != 70) L->item[i].type = g_item_types[rnd() % (uint32_t)g_nitem_types];
}

/* ---- the window ------------------------------------------------------------ */
enum {
    ID_LEVEL = 100, ID_ROOMS, ID_OBJS, ID_MODEL, ID_ADD, ID_CHANGE, ID_DEL, ID_DUP, ID_WIDER, ID_DEEPER,
    ID_EX, ID_EY, ID_EZ, ID_EA, ID_APPLY, ID_ITEMS, ID_ITYPE, ID_IADD, ID_IDEL, ID_ISET,
    ID_RFURN, ID_RLEVEL, ID_RITEMS, ID_WALLS, ID_GRID, ID_TOP, ID_SAVE, ID_RELOAD, ID_UNDO, ID_STATUS, ID_LANG,
    ID_DOORS, ID_DFROM, ID_DHERE, ID_DDEL, ID_DONEWAY, ID_DGO,
    ID_NEWNAME, ID_NEWLEVEL, ID_PAGE, ID_ZERO, ID_COVER, ID_RADD, ID_RDEL, ID_ROUTE, ID_RAUTO, ID_RBACK, ID_RCLEAR, ID_TINY,
    ID_SJERRY, ID_STOM
};

static HWND g_main, g_gl, g_ctl[200];
static HDC g_dc;
static Level* L;
static Level* g_undo[32];
static int g_nundo, g_level = 1, g_room, g_sel = -1, g_dirty;
static int g_walls = 1, g_grid = 0, g_top;
static int g_route, g_rpt = -1;   /* route mode, the point held */
static int g_start;                       /* placing starts: 1 Jerry's, 2 Tom's */
static int g_doors, g_dsel_room = -1, g_dfrom_room = -1;
static uint8_t g_dsel[MAX_CELLS], g_dfrom[MAX_CELLS];
static float g_yaw = 0, g_pitch = 25, g_dist = 2200, g_panx, g_panz;
static int g_drag, g_mx, g_my;
static GLuint g_font;

static void status(const char* fmt, ...);

static int g_hits_room = -1, g_hits;     /* how much the route ran into furniture before the change */
static void undo_push(void) {
    if (g_nundo == 32) { free(g_undo[0]); memmove(g_undo, g_undo + 1, sizeof g_undo[0] * 31); --g_nundo; }
    g_undo[g_nundo] = (Level*)malloc(sizeof *L);
    memcpy(g_undo[g_nundo++], L, sizeof *L);
    g_dirty = 1;
    g_hits_room = g_room;
    g_hits = route_hits(&L->room[g_room]);
}

static void fill_lists(void);
static const char* item_label(int t);

static void select_obj(int i) {
    g_sel = i;
    SendMessageA(g_ctl[ID_OBJS], LB_SETCURSEL, (WPARAM)i, 0);
    char b[32];
    if (i < 0 || i >= L->room[g_room].nobj)
        for (int id = ID_EX; id <= ID_EA; ++id) SetWindowTextA(g_ctl[id], "");
    if (i >= 0 && i < L->room[g_room].nobj) {
        const Obj* o = &L->room[g_room].obj[i];
        snprintf(b, sizeof b, "%d", o->x); SetWindowTextA(g_ctl[ID_EX], b);
        snprintf(b, sizeof b, "%d", o->y); SetWindowTextA(g_ctl[ID_EY], b);
        snprintf(b, sizeof b, "%d", o->z); SetWindowTextA(g_ctl[ID_EZ], b);
        snprintf(b, sizeof b, "%d", o->a); SetWindowTextA(g_ctl[ID_EA], b);
        int k = (int)SendMessageA(g_ctl[ID_MODEL], CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)o->name);
        if (k >= 0) SendMessageA(g_ctl[ID_MODEL], CB_SETCURSEL, (WPARAM)k, 0);
    }
    InvalidateRect(g_gl, NULL, FALSE);
}

/* The room list is rebuilt only when its text changes: rebuilding it while it
 * handles the click that picked a room (LBN_SELCHANGE) left the list tracking
 * the mouse over vanished items, so clicking a room did nothing. */
static void fill_rooms(void) {
    char b[128], cur[128];
    if (g_room >= L->nrooms) g_room = 0;
    int same = (int)SendMessageA(g_ctl[ID_ROOMS], LB_GETCOUNT, 0, 0) == L->nrooms;
    for (int r = 0; r < L->nrooms && same; ++r) {
        const Room* rm = &L->room[r];
        snprintf(b, sizeof b, "%d  %s (%s, %dx%d)", r, rm->kind < 15 ? T(kRoomNames[rm->kind]) : "?",
                 rm->nobj ? rm->obj[0].name : "", rm->w, rm->d);
        if (SendMessageA(g_ctl[ID_ROOMS], LB_GETTEXTLEN, (WPARAM)r, 0) >= (LRESULT)sizeof cur) { same = 0; break; }
        SendMessageA(g_ctl[ID_ROOMS], LB_GETTEXT, (WPARAM)r, (LPARAM)cur);
        same = !strcmp(b, cur);
    }
    if (!same) {
        SendMessageA(g_ctl[ID_ROOMS], LB_RESETCONTENT, 0, 0);
        for (int r = 0; r < L->nrooms; ++r) {
            const Room* rm = &L->room[r];
            snprintf(b, sizeof b, "%d  %s (%s, %dx%d)", r, rm->kind < 15 ? T(kRoomNames[rm->kind]) : "?",
                     rm->nobj ? rm->obj[0].name : "", rm->w, rm->d);
            SendMessageA(g_ctl[ID_ROOMS], LB_ADDSTRING, 0, (LPARAM)b);
        }
    }
    if ((int)SendMessageA(g_ctl[ID_ROOMS], LB_GETCURSEL, 0, 0) != g_room)
        SendMessageA(g_ctl[ID_ROOMS], LB_SETCURSEL, (WPARAM)g_room, 0);
}

static void fill_lists(void) {
    char b[128];
    /* furniture put in the way of the vacuum cleaner or the mower: round it */
    if (g_hits_room == g_room && route_hits(&L->room[g_room]) > g_hits) {
        route_auto(&L->room[g_room]);
        g_hits = route_hits(&L->room[g_room]);
        InvalidateRect(g_gl, NULL, FALSE);
    }
    fill_rooms();
    SendMessageA(g_ctl[ID_OBJS], LB_RESETCONTENT, 0, 0);
    const Room* rm = &L->room[g_room];
    for (int i = 0; i < rm->nobj; ++i) {
        const Obj* o = &rm->obj[i];
        snprintf(b, sizeof b, "%s%s  %d %d %d  %d", o->name, i ? "" : T(" (room)"), o->x, o->y, o->z, o->a);
        SendMessageA(g_ctl[ID_OBJS], LB_ADDSTRING, 0, (LPARAM)b);
    }
    SendMessageA(g_ctl[ID_ITEMS], LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < L->nitems; ++i)
        if (L->item[i].room == rm->kind) {
            snprintf(b, sizeof b, T("%d %s  (most %d)"), L->item[i].type, item_label(L->item[i].type), L->item[i].most);
            const int k = (int)SendMessageA(g_ctl[ID_ITEMS], LB_ADDSTRING, 0, (LPARAM)b);
            SendMessageA(g_ctl[ID_ITEMS], LB_SETITEMDATA, (WPARAM)k, (LPARAM)i);
        }
    if (g_sel >= rm->nobj) g_sel = -1;
    select_obj(g_sel);
    const int objs = level_objects(L), bytes = level_model_bytes(L);
    status("%s%s  room %d/%d  objects %d/%d  models %d KB (up to %d KB)%s", lvl_name(g_level),
           g_dirty ? " *" : "", g_room, L->nrooms, objs, MAX_LEVEL_OBJS, bytes / 1024, MODEL_BUDGET / 1024,
           objs > MAX_LEVEL_OBJS || bytes > MODEL_BUDGET ? T("  - TOO MUCH: over 239 objects or out of memory") : "");
}

static void status(const char* fmt, ...) {
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, T(fmt), ap);
    va_end(ap);
    SetWindowTextA(g_ctl[ID_STATUS], b);
}

/* the pieces tab: three shapes, then the textures of the house's models */
typedef struct { uint32_t key; uint16_t tpage, clut; uint8_t u0, v0, u1, v1; } PTex;
#define MAX_PTEX 8192
static PTex g_ptex[MAX_PTEX];
static int g_ptex_model[MAX_PTEX];   /* the model each texture came from */
static int g_nptex, g_ptex_built, g_ptex_sel, g_pshape, g_psel = -1, g_piece_h = 400, g_slope_h = 120;
static float g_pa[2];   /* where a piece drag started, on the floor */
static const char* g_shape_name[] = {"Wall", "Floor", "Ramp", "Stairs", "Block", "Water"};
static int g_thick = 0, g_handle = -1;

static int load_level(int n) {
    static Level tmp;
    char err[512];
    if (!level_load(&tmp, n, err, sizeof err)) {
        MessageBoxA(g_main, err, "tjedit", MB_ICONWARNING);
        return 0;
    }
    *L = tmp;
    for (int i = 0; i < g_nmodels; ++i)
        if (g_models[i]->own) { model_reset(g_models[i]); g_models[i]->name[0] = 0; }
    shells_forget();
    snprintf(g_lvl_dir, sizeof g_lvl_dir, "%s", lvl_name(n));
    pieces_block(L);   /* the walls' blocked cells, also after a hand edit of PIECES.txt */
    g_level = n;
    g_room = 0;
    g_sel = -1;
    g_psel = -1;
    g_dirty = 0;
    while (g_nundo) free(g_undo[--g_nundo]);
    SendMessageA(g_ctl[ID_LEVEL], CB_SETCURSEL, (WPARAM)(n - 1), 0);
    EnableWindow(g_ctl[ID_PAGE], n > 15);
    EnableWindow(g_ctl[ID_COVER], n > 15);
    const int pg = n > 15 ? book_page(lvl_name(n)) : n;
    SendMessageA(g_ctl[ID_PAGE], CB_SETCURSEL, (WPARAM)(pg < 0 ? 16 : pg), 0);
    g_panx = g_panz = 0;
    fill_lists();
    return 1;
}

/* item types: every type the 15 levels use */
static void collect_item_types(void) {
    static Level tmp;
    char err[256];
    for (int n = 1; n <= 15; ++n) {
        if (!level_load(&tmp, n, err, sizeof err)) continue;
        for (int i = 0; i < tmp.nitems; ++i) {
            int t = tmp.item[i].type, seen = t == 70;
            for (int k = 0; k < g_nitem_types && !seen; ++k) seen = g_item_types[k] == t;
            if (!seen && g_nitem_types < 128) g_item_types[g_nitem_types++] = t;
        }
    }
    for (int i = 0; i < g_nitem_types; ++i)
        for (int j = i + 1; j < g_nitem_types; ++j)
            if (g_item_types[j] < g_item_types[i]) { int t = g_item_types[i]; g_item_types[i] = g_item_types[j]; g_item_types[j] = t; }
    char b[16];
    for (int i = 0; i < g_nitem_types; ++i) {
        snprintf(b, sizeof b, "%d", g_item_types[i]);
        SendMessageA(g_ctl[ID_ITYPE], CB_ADDSTRING, 0, (LPARAM)b);
    }
    SendMessageA(g_ctl[ID_ITYPE], CB_ADDSTRING, 0, (LPARAM) "70");
}

static void random_level(void) {
    undo_push();
    static Level other;
    char err[256];
    int swapped = 0;
    for (int r = 0; r < L->nrooms; ++r) {
        /* a random level first, then the others, for a compatible variant */
        const int start = 1 + (int)(rnd() % 15u);
        for (int k = 0; k < 15; ++k) {
            const int n = 1 + (start - 1 + k) % 15;
            if (n == g_level || !level_load(&other, n, err, sizeof err)) continue;
            int done = 0;
            for (int orr = 0; orr < other.nrooms && !done; ++orr) {
                if (other.room[orr].kind != L->room[r].kind) continue;
                static Room before;
                before = L->room[r];
                if (room_swap(L, r, &other, orr)) {
                    if (level_objects(L) > MAX_LEVEL_OBJS || level_model_bytes(L) > MODEL_BUDGET) L->room[r] = before;
                    else { done = 1; ++swapped; }
                }
            }
            if (done) break;
        }
        random_furniture(&L->room[r]);
    }
    random_items(L);
    fill_lists();
    status("Random level: %d rooms from other levels, furniture moved, random items. Save to play it.", swapped);
}

/* ---- drawing ------------------------------------------------------------- */
/* the colour "tiles" lines give a floor cell */
static int own_tile(int kind, int c, int r, uint8_t* rgb) {
    for (int i = L->ntiles - 1; i >= 0; --i) {
        const Tiles* t = &L->tiles[i];
        if (t->room != kind || c < t->c0 || c > t->c1 || r < t->r0 || r > t->r1) continue;
        const unsigned v = t->rgb[(c + r) & 1];
        rgb[0] = (uint8_t)(v >> 16); rgb[1] = (uint8_t)(v >> 8); rgb[2] = (uint8_t)v;
        return 1;
    }
    return 0;
}

#define PALW 262   /* the palette at the right of the 3D view */
#define THUMB 128
#define TAB_H 30
#define PAL_HEAD 54   /* the tabs, then the category row */
#define TRASH_H 64

static int g_pal_tab, g_pal_scroll;   /* 0 furniture, 1 weapons, 2 pieces */

static char g_drag_name[32];          /* furniture dragged from the palette */
static int g_drag_type, g_drag_spot;  /* weapon dragged (palette or a spot) */
static int g_hover_x = -1, g_hover_y;

static const char* item_label_en(int t);
static const char* item_label(int t) { return T(item_label_en(t)); }
static const char* item_label_en(int t) {
    /* names from the models (the game has none): look in the Weapons tab */
    switch (t) {
    case 1: return "banana"; case 2: return "cake"; case 3: return "ball"; case 4: return "jelly";
    case 5: return "blocks"; case 7: return "tacks"; case 9: return "broom"; case 10: return "spatula";
    case 11: return "umbrella"; case 12: return "baseball bat"; case 13: return "ice lolly"; case 14: return "fish";
    case 15: return "vase"; case 16: return "mallet"; case 17: return "iron"; case 18: return "rolling pin";
    case 19: return "stick"; case 20: return "shovel"; case 21: return "anvil"; case 22: return "mousetrap";
    case 24: return "papers"; case 26: return "pencil"; case 27: return "book"; case 28: return "bomb";
    case 30: return "present"; case 31: return "hammer"; case 32: return "sledgehammer"; case 33: return "sword";
    case 34: return "spring"; case 35: return "screwdriver"; case 36: return "alarm clock"; case 37: return "racket";
    case 38: return "plunger"; case 39: return "apple"; case 40: return "baby rattle"; case 41: return "golf club";
    case 42: return "roller skate"; case 43: return "butter"; case 44: return "brush"; case 45: return "fly swatter";
    case 47: return "branch"; case 48: return "oil slick"; case 50: return "toy hammer"; case 51: return "beach ball";
    case 68: return "cheese"; case 69: return "ladle"; case 70: return "level special"; case 71: return "toy block";
    case 72: return "firecrackers"; case 73: return "milk bottle";
    }
    return "";
}

static void draw_model(const Model* m, int sel, float alpha) {
    if (!m || !m->ok) return;
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    if (g_have_vram) glEnable(GL_TEXTURE_2D);
    if (alpha < 1) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
    if (sel) glColor4f(1.0f, 0.95f, 0.45f, alpha);
    else glColor4f(1, 1, 1, alpha);
    uint32_t cur = 0xFFFFFFFFu;
    int open = 0;
    for (int i = 0; i < m->nf; ++i) {
        const Face* f = &m->f[i];
        if (f->key != cur && g_have_vram) {
            if (open) glEnd();
            cur = f->key;
            glBindTexture(GL_TEXTURE_2D, tex_get(cur));
            glBegin(GL_TRIANGLES);
            open = 1;
        } else if (!open) {
            glBegin(GL_TRIANGLES);
            open = 1;
        }
        const int tri[2][3] = {{0, 1, 2}, {0, 2, 3}};
        for (int t = 0; t < (f->v[3] >= 0 ? 2 : 1); ++t)
            for (int k = 0; k < 3; ++k) {
                const int c = tri[t][k];
                glTexCoord2fv(f->uv[c]);
                glVertex3fv(m->v[f->v[c]]);
            }
    }
    if (open) glEnd();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_BLEND);
}

/* ---- free pieces ----------------------------------------------------------- */
static int cmp_ptex(const void* a, const void* b) {
    const PTex* x = (const PTex*)a;
    const PTex* y = (const PTex*)b;
    const int ax = (x->u1 - x->u0) * (x->v1 - x->v0), ay = (y->u1 - y->u0) * (y->v1 - y->v0);
    return ay - ax;
}

static const PTex* s_sort_ptex;
static int cmp_ptex_at(const void* a, const void* b) {
    const int ia = *(const int*)a, ib = *(const int*)b;
    const int c = cmp_ptex(&s_sort_ptex[ia], &s_sort_ptex[ib]);
    return c ? c : ia - ib;
}

/* every texture rectangle the house's models put on a quad, largest first */
static void ptex_build(void) {
    if (g_ptex_built) return;
    g_ptex_built = 1;
    static PTex all[8192];
    static int from[8192];
    int n = 0;
    for (int i = 0; i < g_nmodelnames; ++i) {
        const Model* m = model_get(g_modelnames[i]);
        if (!m || !m->ok) continue;
        for (int k = 0; k < m->nf && n < 8192; ++k) {
            const Face* f = &m->f[k];
            if (f->v[3] < 0) continue;
            int u0 = 255, v0 = 255, u1 = 0, v1 = 0;
            for (int j = 0; j < 4; ++j) {
                const int u = (int)lroundf(f->uv[j][0] * 256 - 0.5f), v = (int)lroundf(f->uv[j][1] * 256 - 0.5f);
                if (u < u0) u0 = u;
                if (u > u1) u1 = u;
                if (v < v0) v0 = v;
                if (v > v1) v1 = v;
            }
            if (u1 - u0 < 8 || v1 - v0 < 8) continue;
            PTex t = {f->key, f->tpage, f->clut, (uint8_t)u0, (uint8_t)v0, (uint8_t)u1, (uint8_t)v1};
            int dup = 0;
            for (int j = 0; j < n && !dup; ++j) dup = !memcmp(&all[j], &t, sizeof t);
            if (!dup) { from[n] = i; all[n++] = t; }
        }
    }
    /* largest first; the model each came from goes along */
    static int order[8192];
    for (int i = 0; i < n; ++i) order[i] = i;
    s_sort_ptex = all;
    qsort(order, (size_t)n, sizeof *order, cmp_ptex_at);
    g_nptex = n < MAX_PTEX ? n : MAX_PTEX;
    for (int i = 0; i < g_nptex; ++i) { g_ptex[i] = all[order[i]]; g_ptex_model[i] = from[order[i]]; }
}

/* the baked triangles from index `from`, as the game draws them; the
 * selected piece tinted */
static void draw_tris(int from, float alpha) {
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    if (alpha < 1) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
    if (g_have_vram) glEnable(GL_TEXTURE_2D);
    uint32_t cur = 0xFFFFFFFFu;
    int open = 0;
    for (int i = from; i < g_ntri; ++i) {
        const Tri* t = &g_tri[i];
        const uint32_t key = (uint32_t)(t->tpage & 31) << 16 | t->clut;
        if (key != cur || !open) {
            if (open) glEnd();
            cur = key;
            if (g_have_vram) glBindTexture(GL_TEXTURE_2D, tex_get(key));
            glBegin(GL_TRIANGLES);
            open = 1;
        }
        if (t->piece == g_psel || t->piece == -2) glColor4f(1.0f, 0.95f, 0.45f, alpha);
        else glColor4f(1, 1, 1, alpha);
        for (int k = 0; k < 3; ++k) {
            glTexCoord2f((t->v[k][3] + 0.5f) / 256.0f, (t->v[k][4] + 0.5f) / 256.0f);
            glVertex3f(t->v[k][0], -t->v[k][1], t->v[k][2]);
        }
    }
    if (open) glEnd();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_BLEND);
}

static float snapf(float v, int snap) { return snap ? roundf(v / (TILE / 2.0f)) * (TILE / 2.0f) : roundf(v); }

/* a piece of the current shape and texture from floor point a to b */
static void make_piece(Piece* pc, int room, float ax, float az, float bx, float bz, int snap) {
    memset(pc, 0, sizeof *pc);
    ax = snapf(ax, snap); az = snapf(az, snap); bx = snapf(bx, snap); bz = snapf(bz, snap);
    pc->kind = g_pshape;
    pc->room = room;
    const PTex* t = g_nptex ? &g_ptex[g_ptex_sel < g_nptex ? g_ptex_sel : 0] : NULL;
    if (t) { pc->tpage = t->tpage; pc->clut = t->clut; pc->u0 = t->u0; pc->v0 = t->v0; pc->u1 = t->u1; pc->v1 = t->v1; }
    const float h = (float)(g_pshape == PIECE_WALL ? g_piece_h : g_slope_h);
    if (g_pshape == PIECE_WALL) {
        pc->np = 2;
        pc->p[0][0] = ax; pc->p[0][1] = az;
        pc->p[1][0] = bx; pc->p[1][1] = bz;
        pc->h = h;
        pc->thick = (float)g_thick;
        pc->tile = 128;
        return;
    }
    float x0 = fminf(ax, bx), x1 = fmaxf(ax, bx), z0 = fminf(az, bz), z1 = fmaxf(az, bz);
    if (x1 - x0 < 8) { x0 -= TILE / 2.0f; x1 += TILE / 2.0f; }
    if (z1 - z0 < 8) { z0 -= TILE / 2.0f; z1 += TILE / 2.0f; }
    /* corners: 0 (x0,z1) 1 (x1,z1) 2 (x0,z0) 3 (x1,z0); ramps and stairs rise
     * to h towards where the drag ended, along its longer direction */
    const float cx[4] = {x0, x1, x0, x1}, cz[4] = {z1, z1, z0, z0};
    const int along_x = fabsf(bx - ax) >= fabsf(bz - az);
    for (int k = 0; k < 4; ++k) {
        float y = g_pshape == PIECE_BLOCK ? -h : -1;
        if (g_pshape == PIECE_RAMP || g_pshape == PIECE_STAIRS) {
            const int high = along_x ? (bx >= ax ? cx[k] == x1 : cx[k] == x0) : (bz >= az ? cz[k] == z1 : cz[k] == z0);
            if (high) y = -h;
        }
        pc->c[k][0] = cx[k]; pc->c[k][1] = y; pc->c[k][2] = cz[k];
    }
    pc->tile = TILE;
}

static int view_w(void) {
    RECT rc;
    GetClientRect(g_gl, &rc);
    return rc.right - PALW > 50 ? rc.right - PALW : 50;
}

static void setup_view(int w, int h) {
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    const double asp = (double)w / (h ? h : 1);
    if (g_top) glOrtho(-g_dist * 0.6 * asp, g_dist * 0.6 * asp, -g_dist * 0.6, g_dist * 0.6, -20000, 20000);
    else gluPerspective(45, asp, 20, 40000);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    if (g_top) {
        glRotatef(90, 1, 0, 0);
        glTranslatef(-g_panx, 0, -g_panz);
    } else {
        glTranslatef(0, 0, -g_dist);
        glRotatef(g_pitch, 1, 0, 0);
        glRotatef(g_yaw, 0, 1, 0);
        glTranslatef(-g_panx, 0, -g_panz);
    }
    glScalef(1, 1, -1); /* game z points away from the camera: GL looks down -z */
}

static void text2(int x, int y, const char* s) {
    s = T(s);
    glRasterPos2i(x, y);
    glListBase(g_font);
    glCallLists((GLsizei)strlen(s), GL_UNSIGNED_BYTE, s);
}

/* item spots of the room, in grid order: the game fills them in this order */
static int room_spots(const Room* rm, int* out, int cap) {
    int n = 0;
    for (int i = 0; i < rm->w * rm->d; ++i)
        if ((rm->cell[i][0] & 0x8004) == 0x0004 && n < cap) out[n++] = i; /* 0x8000 spots: skipped by the game */
    return n;
}
/* the k-th item of the room in the level's list, -1 if none */
static int room_item(const Room* rm, int k) {
    for (int i = 0; i < L->nitems; ++i)
        if (L->item[i].room == rm->kind && !k--) return i;
    return -1;
}

/* mouse ray -> point on the horizontal plane at height hy (GL space) */
static int ray_ground(int mx, int my, float hy, float* ox, float* oz) {
    RECT rc;
    GetClientRect(g_gl, &rc);
    setup_view(view_w(), rc.bottom);
    GLdouble mv[16], pr[16];
    GLint vp[4];
    glGetDoublev(GL_MODELVIEW_MATRIX, mv);
    glGetDoublev(GL_PROJECTION_MATRIX, pr);
    glGetIntegerv(GL_VIEWPORT, vp);
    GLdouble ax, ay, az, bx, by, bz;
    gluUnProject(mx, vp[3] - my, 0, mv, pr, vp, &ax, &ay, &az);
    gluUnProject(mx, vp[3] - my, 1, mv, pr, vp, &bx, &by, &bz);
    if (fabs(by - ay) < 1e-9) return 0;
    const double t = (hy - ay) / (by - ay);
    *ox = (float)(ax + (bx - ax) * t);
    *oz = (float)(az + (bz - az) * t);
    return 1;
}

/* the item spot under the mouse (index in room_spots), -1 if none */
static int pick_spot(int mx, int my, float reach) {
    const Room* rm = &L->room[g_room];
    float x, z;
    if (!ray_ground(mx, my, 0, &x, &z)) return -1;
    int spots[256];
    const int n = room_spots(rm, spots, 256);
    int best = -1;
    float bd = reach * reach;
    for (int k = 0; k < n; ++k) {
        const float dx = x - (float)cell_x(rm, spots[k] % rm->w), dz = z - (float)cell_z(rm, spots[k] / rm->w);
        if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = k; }
    }
    return best;
}

/* ---- palette categories: furniture by the room it stands in, weapons by
 * use, pieces' textures by the room of the model they come from (the shapes
 * always first). The row under the tabs: click left/right to change. */
#define NCAT 19   /* All, 15 rooms, Room shells / Other, Not in any level, Tiny Toon */
#define CAT_TINY 18
static int g_cat[3];
static uint32_t* g_model_rooms;   /* per model name: bit k = room kind k, bit 15 = a room shell */

static int model_index(const char* name) {
    char n[32];
    snprintf(n, sizeof n, "%s", name);
    char* c = strchr(n, ':');
    if (c) *c = 0;
    for (char* q = n; *q; ++q) *q = (char)tolower((unsigned char)*q);
    int lo = 0, hi = g_nmodelnames - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2, k = strcmp(g_modelnames[mid], n);
        if (!k) return mid;
        if (k < 0) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

/* which rooms each model stands in, from every level's text */
static void scan_model_rooms(void) {
    if (g_model_rooms) return;
    g_model_rooms = (uint32_t*)calloc((size_t)g_nmodelnames + 1, sizeof *g_model_rooms);
    for (int lv = 0; lv <= g_nlevels; ++lv) {
        char p[MAX_PATH];
        if (lv) snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/%s/%s.txt", g_data, lvl_name(lv), lvl_name(lv));
        else snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/ALLROOMS.txt", g_data);
        FILE* f = fopen(p, "r");
        if (!f) continue;
        char line[512], name[64];
        int kind = -1, first = 0;
        while (fgets(line, sizeof line, f)) {
            int k;
            if (sscanf(line, "room %d", &k) == 1) { kind = k; first = 1; continue; }
            if (kind < 0 || kind > 14 || sscanf(line, "object %63s", name) != 1) continue;
            const int i = model_index(name);
            if (i >= 0) g_model_rooms[i] |= first ? 1u << 15 : 1u << kind;
            first = 0;
        }
        fclose(f);
    }
}

/* weapons by use */
static int item_group(int t) {
    switch (t) {
    case 2: case 3: case 4: case 13: case 14: case 15: case 24: case 27: case 39: case 51: case 68: case 71: case 73: return 0;
    case 9: case 10: case 11: case 12: case 16: case 17: case 18: case 19: case 20: case 26: case 31: case 32: case 33:
    case 35: case 37: case 38: case 40: case 41: case 44: case 45: case 47: case 50: case 69: return 1;
    case 1: case 5: case 7: case 21: case 22: case 34: case 42: case 43: case 48: return 2;
    case 28: case 30: case 36: case 72: return 3;
    default: return 4;
    }
}
static const char* const kItemGroups[5] = {"Throw", "Hit", "Traps", "Explosives", "Other"};

static int cat_count(int tab) { return tab == 1 ? 6 : NCAT; }
static const char* cat_name(int tab, int c) {
    if (c == 0) return "All";
    if (tab == 1) return kItemGroups[c - 1];
    if (c <= 15) return kRoomNames[c - 1];
    if (c == 16) return tab == 0 ? "Room shells" : "Room surfaces";
    return c == CAT_TINY ? "Tiny Toon" : "Not in any level";
}
/* is the model (index) in category c? */
static int model_in_cat(int i, int c) {
    if (c == 0) return 1;
    const uint32_t r = i >= 0 && g_model_rooms ? g_model_rooms[i] : 0;
    const int tiny = i >= 0 && !strncmp(g_modelnames[i], "tt_", 3);
    if (c == CAT_TINY) return tiny;
    if (c <= 15) return (r >> (c - 1)) & 1;
    if (c == 16) return (r >> 15) & 1;
    return r == 0 && !tiny;
}
static int entry_in_cat(int raw) {
    const int c = g_cat[g_pal_tab];
    if (c == 0) return 1;
    if (g_pal_tab == 0) return model_in_cat(raw, c);
    if (g_pal_tab == 1) return item_group(raw) == c - 1;
    if (raw < NSHAPES) return 1;   /* the shapes: always */
    return model_in_cat(g_ptex_model[raw - NSHAPES], c);
}
static int cat_has(int tab, int c) {   /* skip empty categories */
    const int keep = g_pal_tab;
    const int keepc = g_cat[tab];
    g_pal_tab = tab;
    g_cat[tab] = c;
    int n = 0;
    const int total = tab == 0 ? g_nmodelnames : tab == 1 ? ITEM_TYPES : NSHAPES + g_nptex;
    for (int r = tab == 2 ? 4 : 0; r < total && !n; ++r)
        if ((tab != 1 || g_item_model[r]) && entry_in_cat(r)) n = 1;
    g_pal_tab = keep;
    g_cat[tab] = keepc;
    return n;
}
static void cat_step(int d) {
    const int n = cat_count(g_pal_tab);
    int c = g_cat[g_pal_tab];
    for (int k = 0; k < n; ++k) {
        c = (c + d + n) % n;
        if (c == 0 || cat_has(g_pal_tab, c)) break;
    }
    g_cat[g_pal_tab] = c;
    g_pal_scroll = 0;
}

/* the raw entry (model index, item type, 0-3 shape / 4+ texture) of palette slot i, or -1 */
static int palette_raw(int i) {
    scan_model_rooms();
    if (g_pal_tab == 2) ptex_build();
    const int total = g_pal_tab == 0 ? g_nmodelnames : g_pal_tab == 1 ? ITEM_TYPES : NSHAPES + g_nptex;
    for (int r = 0, k = 0; r < total; ++r) {
        if (g_pal_tab == 1 && !g_item_model[r]) continue;
        if (!entry_in_cat(r)) continue;
        if (k++ == i) return r;
    }
    return -1;
}

static void palette_entry(int i, char* label, size_t cap, Model** m, int* type) {
    *m = NULL;
    *type = -1;
    label[0] = 0;
    const int r = palette_raw(i);
    if (r < 0) return;
    if (g_pal_tab == 0) {
        snprintf(label, cap, "%s", g_modelnames[r]);
        *m = model_get(g_modelnames[r]);
        return;
    }
    if (g_pal_tab == 2) {
        if (r < NSHAPES) snprintf(label, cap, "%s", T(g_shape_name[r]));
        else snprintf(label, cap, "%d x %d", g_ptex[r - NSHAPES].u1 - g_ptex[r - NSHAPES].u0, g_ptex[r - NSHAPES].v1 - g_ptex[r - NSHAPES].v0);
        return;
    }
    snprintf(label, cap, "%d %s", r, item_label(r));
    *m = g_item_model[r];
    *type = r;
}
static int palette_count(void) {
    scan_model_rooms();
    if (g_pal_tab == 2) ptex_build();
    const int total = g_pal_tab == 0 ? g_nmodelnames : g_pal_tab == 1 ? ITEM_TYPES : NSHAPES + g_nptex;
    int n = 0;
    for (int r = 0; r < total; ++r)
        if ((g_pal_tab != 1 || g_item_model[r]) && entry_in_cat(r)) ++n;
    return n;
}

/* palette hit test: -2 tab furniture, -3 tab weapons, -5 tab pieces, -4 trash,
 * -6 previous category, -7 next category, entry index, -1 nothing */
static int palette_hit(int x, int y) {
    RECT rc;
    GetClientRect(g_gl, &rc);
    const int px = rc.right - PALW;
    if (x < px) return -1;
    if (y < TAB_H) return x < px + PALW / 3 ? -2 : x < px + 2 * PALW / 3 ? -3 : -5;
    if (y < PAL_HEAD) return x < px + PALW / 2 ? -6 : -7;
    if (y >= rc.bottom - TRASH_H) return -4;
    const int col = (x - px - 2) / (THUMB + 2), row = (y - PAL_HEAD + g_pal_scroll) / (THUMB + 2);
    if (col < 0 || col > 1) return -1;
    const int i = row * 2 + col;
    return i < palette_count() ? i : -1;
}

static void thumb(const Model* m, int x, int y, int w, int h, int winh) {
    glViewport(x, winh - y - h, w, h);
    glScissor(x, winh - y - h, w, h);
    glEnable(GL_SCISSOR_TEST);
    glClearColor(0.22f, 0.23f, 0.27f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    if (!m || !m->ok) return;
    float r = 1;
    for (int k = 0; k < 3; ++k) {
        const float e = (m->max[k] - m->min[k]) * 0.5f;
        if (e > r) r = e;
    }
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-r * 1.25, r * 1.25, -r * 1.25, r * 1.25, -r * 10, r * 10);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glRotatef(22, 1, 0, 0);
    glRotatef(-30, 0, 1, 0);
    glScalef(1, 1, -1);
    glTranslatef(-(m->min[0] + m->max[0]) / 2, -(m->min[1] + m->max[1]) / 2, -(m->min[2] + m->max[2]) / 2);
    glEnable(GL_DEPTH_TEST);
    draw_model(m, 0, 1);
    glDisable(GL_DEPTH_TEST);
}

static void ortho2d(int w, int h) {
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, w, h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void rect2(int x0, int y0, int x1, int y1) {
    glBegin(GL_QUADS);
    glVertex2i(x0, y0); glVertex2i(x1, y0); glVertex2i(x1, y1); glVertex2i(x0, y1);
    glEnd();
}

#include "tjedit_ttroom.h"
#include "tjedit_cover.h"

static void paint(void) {
    RECT rc;
    GetClientRect(g_gl, &rc);
    const int W = rc.right, H = rc.bottom, VW = view_w();
    if (g_shot) glClearColor(0.66f, 0.69f, 0.94f, 1);
    else glClearColor(0.12f, 0.13f, 0.16f, 1);
    shell_sync(&L->room[g_room]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    setup_view(VW, H);
    const Room* rm = &L->room[g_room];
    uint8_t own[1][3];
    if (rm->kind >= 0 && rm->kind < 15 && g_floor[rm->kind] && g_floor_size[rm->kind] >= rm->w * (rm->d + 1)) {
        const uint8_t* fl = g_floor[rm->kind];
        const float h = TILE / 2.0f;
        glBegin(GL_QUADS);
        for (int r = 0; r < rm->d; ++r)
            for (int c = 0; c < rm->w; ++c) {
                const uint8_t* rgb = own_tile(rm->kind, c, r, own[0]) ? own[0] : g_floor_rgb[fl[(r + 1) * rm->w + c]];
                glColor3ub(rgb[0], rgb[1], rgb[2]);
                const float x = (float)cell_x(rm, c), z = (float)cell_z(rm, r);
                glVertex3f(x - h, 0, z - h); glVertex3f(x + h, 0, z - h);
                glVertex3f(x + h, 0, z + h); glVertex3f(x - h, 0, z + h);
            }
        for (int c = 0; c < rm->w; ++c) { /* the front edge */
            const uint8_t* rgb = g_floor_rgb[fl[c]];
            glColor3ub(rgb[0], rgb[1], rgb[2]);
            const float x = (float)cell_x(rm, c), z = (float)cell_z(rm, 0) - h;
            glVertex3f(x - h, 0, z); glVertex3f(x + h, 0, z);
            glVertex3f(x + h, -40, z); glVertex3f(x - h, -40, z);
        }
        glEnd();
    } else {
        /* a grid the game's floor colours do not fit (the room was resized) */
        const float h = TILE / 2.0f;
        glBegin(GL_QUADS);
        for (int r = 0; r < rm->d; ++r)
            for (int c = 0; c < rm->w; ++c) {
                const float g = ((r + c) & 1) ? 0.42f : 0.38f;
                if (own_tile(rm->kind, c, r, own[0])) glColor3ub(own[0][0], own[0][1], own[0][2]);
                else glColor3f(g, g, g + 0.08f);
                const float x = (float)cell_x(rm, c), z = (float)cell_z(rm, r);
                glVertex3f(x - h, 0, z - h); glVertex3f(x + h, 0, z - h);
                glVertex3f(x + h, 0, z + h); glVertex3f(x - h, 0, z + h);
            }
        glEnd();
    }
    {
        static Piece prev;
        const Piece* extra = NULL;
        float bx, bz;
        if (g_drag == 7 && g_hover_x >= 0 && g_hover_x < VW && ray_ground(g_hover_x, g_hover_y, 0, &bx, &bz)) {
            make_piece(&prev, rm->kind, g_pa[0], g_pa[1], bx, bz, GetKeyState(VK_SHIFT) >= 0);
            extra = &prev;
        }
        setup_view(VW, H);
        bake(L, rm->kind, extra);
        draw_tris(0, 1);
        if (g_psel >= 0 && g_psel < L->npieces && L->piece[g_psel].kind == PIECE_WALL) {   /* its handles */
            const Piece* pc = &L->piece[g_psel];
            glDisable(GL_DEPTH_TEST);
            glPointSize(11);
            glBegin(GL_POINTS);
            for (int k = 0; k < pc->np; ++k) {
                if (k == g_handle) glColor3f(1, 1, 0);
                else glColor3f(0.1f, 0.9f, 1.0f);
                glVertex3f(pc->p[k][0], 2, pc->p[k][1]);
            }
            glEnd();
            glEnable(GL_DEPTH_TEST);
        }
    }
    for (int i = 0; i < rm->nobj; ++i) {
        if (!i && !g_walls) continue;
        const Obj* o = &rm->obj[i];
        glPushMatrix();
        glTranslatef((float)o->x, (float)-o->y, (float)o->z);
        glRotatef((float)o->a, 0, 1, 0);
        draw_model(model_get(o->name), i == g_sel, 1);
        glPopMatrix();
    }
    /* the weapons on their spots */
    int spots[256];
    const int nsp = room_spots(rm, spots, 256);
    for (int k = 0; k < nsp; ++k) {
        const int it = room_item(rm, k);
        if (it < 0 || (g_drag == 6 && k == g_drag_spot)) continue;
        const int t = L->item[it].type;
        if (t < 0 || t >= ITEM_TYPES || !g_item_model[t]) continue;
        const Model* m = g_item_model[t];
        glPushMatrix();
        glTranslatef((float)cell_x(rm, spots[k] % rm->w), -m->min[1], (float)cell_z(rm, spots[k] / rm->w));
        draw_model(m, 0, 1);
        glPopMatrix();
    }
    if (g_shot) { shot_read(VW, H); return; }
    /* what is being dragged in, where it would land */
    if ((g_drag == 4 || g_drag == 5 || g_drag == 6) && g_hover_x >= 0 && g_hover_x < VW) {
        float x, z;
        const Model* m = g_drag == 4 ? model_get(g_drag_name) : g_drag_type >= 0 ? g_item_model[g_drag_type] : NULL;
        int ok = ray_ground(g_hover_x, g_hover_y, 0, &x, &z);
        setup_view(VW, H);
        if (ok && m) {
            float y = 0;
            if (g_drag != 4) {
                const int k = pick_spot(g_hover_x, g_hover_y, TILE * 1.5f);
                setup_view(VW, H);
                if (k >= 0) { x = (float)cell_x(rm, spots[k] % rm->w); z = (float)cell_z(rm, spots[k] / rm->w); }
                y = -m->min[1];
            }
            glPushMatrix();
            glTranslatef(x, y, z);
            draw_model(m, 1, 0.6f);
            glPopMatrix();
        }
    }
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBegin(GL_QUADS);
    for (int r = 0; r < rm->d; ++r)
        for (int c = 0; c < rm->w; ++c) {
            const uint16_t f = rm->cell[r * rm->w + c][0];
            const int ci = r * rm->w + c;
            if (g_doors && g_dsel_room == g_room && g_dsel[ci]) glColor4f(1.0f, 0.9f, 0.1f, 0.7f);
            else if (g_doors && g_dfrom_room == g_room && g_dfrom[ci]) glColor4f(1.0f, 0.5f, 0.1f, 0.6f);
            else if (!f) continue;
            else if ((f & 0x8004) == 0x0004) glColor4f(0.2f, 1.0f, 0.3f, 0.35f); /* weapon spots: always shown */
            else if (!g_grid && !(g_doors && (f & 0x0001))) continue;
            else if (f & 0x0001) glColor4f(0.2f, 0.5f, 1.0f, 0.55f);
            else if (f & 0x0080) glColor4f(1.0f, 0.25f, 0.2f, 0.35f);
            else glColor4f(0.8f, 0.8f, 0.8f, 0.25f);
            const float x = (float)cell_x(rm, c), z = (float)cell_z(rm, r), h = TILE * 0.45f;
            glVertex3f(x - h, 1, z - h); glVertex3f(x + h, 1, z - h);
            glVertex3f(x + h, 1, z + h); glVertex3f(x - h, 1, z + h);
        }
    glEnd();
    glDisable(GL_BLEND);
    if (g_route || route_machine(rm) >= 0) {    /* the route: yellow, its points blue when it can be drawn */
        int16_t pt[MAX_ROUTE][2];
        const int n = route_get(rm, pt);
        glLineWidth(3);
        glColor3f(1, 0.85f, 0.1f);
        glBegin(GL_LINE_LOOP);
        for (int k = 0; k < n; ++k) glVertex3f(pt[k][0], 3, pt[k][1]);
        glEnd();
        glLineWidth(1);
        if (g_route) {
            glPointSize(12);
            glBegin(GL_POINTS);
            for (int k = 0; k < n; ++k) {
                if (k == g_rpt) glColor3f(1, 1, 1);
                else if (!k) glColor3f(0.2f, 1, 0.3f);
                else glColor3f(0.1f, 0.7f, 1);
                glVertex3f(pt[k][0], 4, pt[k][1]);
            }
            glEnd();
        }
    }
    /* where the two may start: a post each, Jerry's brown, Tom's grey-blue */
    for (int i = 0; i < L->nstarts; ++i) {
        const Start* t = &L->start[i];
        if (t->room != rm->kind) continue;
        const float w = t->who ? 34.0f : 22.0f, h = t->who ? 300.0f : 170.0f;
        glBegin(GL_TRIANGLE_FAN);
        glColor4f(t->who ? 0.35f : 0.85f, t->who ? 0.5f : 0.45f, t->who ? 0.8f : 0.1f, 1);
        glVertex3f((float)t->x, 3, (float)t->z);
        for (int k = 0; k <= 20; ++k) glVertex3f((float)t->x + 1.7f * w * cosf(k * 0.31416f), 3, (float)t->z + 1.7f * w * sinf(k * 0.31416f));
        glEnd();
        glLineWidth(5);
        glBegin(GL_LINES);
        glVertex3f((float)t->x, 3, (float)t->z); glVertex3f((float)t->x, h, (float)t->z);
        glEnd();
        glLineWidth(1);
        glColor3f(1, 1, 1);
        glRasterPos3f((float)t->x + 8, h, (float)t->z);
        const char* nm = t->who ? "Tom" : "Jerry";
        glListBase(g_font);
        glCallLists((GLsizei)strlen(nm), GL_UNSIGNED_BYTE, nm);
    }
    if (g_sel > 0 && g_sel < rm->nobj) {
        float x0, z0, x1, z1;
        obj_box(&rm->obj[g_sel], &x0, &z0, &x1, &z1);
        glColor3f(1, 1, 0);
        glBegin(GL_LINE_LOOP);
        glVertex3f(x0, 2, z0); glVertex3f(x1, 2, z0); glVertex3f(x1, 2, z1); glVertex3f(x0, 2, z1);
        glEnd();
    }
    /* the palette */
    const int count = palette_count();
    const int rows = (count + 1) / 2, maxscroll = rows * (THUMB + 2) - (H - PAL_HEAD - TRASH_H);
    if (g_pal_scroll > maxscroll) g_pal_scroll = maxscroll;
    if (g_pal_scroll < 0) g_pal_scroll = 0;
    for (int i = 0; i < count; ++i) {
        const int col = i & 1, row = i / 2;
        const int x = VW + 2 + col * (THUMB + 2), y = PAL_HEAD + row * (THUMB + 2) - g_pal_scroll;
        if (y + THUMB < PAL_HEAD || y > H - TRASH_H) continue;
        char label[48];
        Model* m;
        int type;
        palette_entry(i, label, sizeof label, &m, &type);
        if (g_pal_tab == 2) {
            ortho2d(W, H);
            const int r = palette_raw(i);
            const int on = r < NSHAPES ? r == g_pshape : r - NSHAPES == g_ptex_sel;
            glColor3f(on ? 1.0f : 0.22f, on ? 0.85f : 0.23f, on ? 0.2f : 0.27f);
            rect2(x, y, x + THUMB, y + THUMB);
            if (r >= NSHAPES) {
                const PTex* t = &g_ptex[r - NSHAPES];
                if (g_have_vram) {
                    glEnable(GL_TEXTURE_2D);
                    glBindTexture(GL_TEXTURE_2D, tex_get(t->key));
                }
                glColor3f(1, 1, 1);
                glBegin(GL_QUADS);
                glTexCoord2f((t->u0 + 0.5f) / 256, (t->v0 + 0.5f) / 256); glVertex2i(x + 4, y + 4);
                glTexCoord2f((t->u1 + 0.5f) / 256, (t->v0 + 0.5f) / 256); glVertex2i(x + THUMB - 4, y + 4);
                glTexCoord2f((t->u1 + 0.5f) / 256, (t->v1 + 0.5f) / 256); glVertex2i(x + THUMB - 4, y + THUMB - 4);
                glTexCoord2f((t->u0 + 0.5f) / 256, (t->v1 + 0.5f) / 256); glVertex2i(x + 4, y + THUMB - 4);
                glEnd();
                glDisable(GL_TEXTURE_2D);
            } else {
                glColor3f(on ? 0.1f : 0.35f, on ? 0.1f : 0.37f, on ? 0.1f : 0.42f);
                rect2(x + 4, y + 4, x + THUMB - 4, y + THUMB - 4);
            }
            glColor3f(1, 1, 1);
            text2(x + 8, r < NSHAPES ? y + THUMB / 2 + 4 : y + THUMB - 10, label);
            continue;
        }
        thumb(m, x, y, THUMB, THUMB, H);
        ortho2d(W, H);
        glColor3f(1, 1, 1);
        text2(x + 4, y + THUMB - 6, label);
    }
    ortho2d(W, H);
    glColor3f(0.16f, 0.17f, 0.2f);
    rect2(VW, 0, W, PAL_HEAD);
    static const char* tabs[3] = {"Furniture", "Weapons", "Pieces"};
    for (int t = 0; t < 3; ++t) {
        const int on = g_pal_tab == t;
        glColor3f(on ? 0.35f : 0.22f, on ? 0.45f : 0.24f, on ? 0.7f : 0.28f);
        rect2(VW + 2 + t * PALW / 3, 2, VW + (t + 1) * PALW / 3 - 1, TAB_H - 2);
        glColor3f(1, 1, 1);
        text2(VW + 12 + t * PALW / 3, 20, tabs[t]);
    }
    {   /* the category row: < name (count) > */
        glColor3f(0.26f, 0.3f, 0.36f);
        rect2(VW + 2, TAB_H, W - 2, PAL_HEAD - 2);
        char b[96];
        snprintf(b, sizeof b, "%s  (%d)", T(cat_name(g_pal_tab, g_cat[g_pal_tab])), count);
        glColor3f(1, 0.9f, 0.5f);
        text2(VW + 10, TAB_H + 16, "<");
        text2(W - 18, TAB_H + 16, ">");
        glColor3f(1, 1, 1);
        text2(VW + 26, TAB_H + 16, b);
    }
    const int over_trash = (g_drag == 1 || g_drag == 6) && g_hover_x >= VW;
    glColor3f(over_trash ? 0.75f : 0.45f, 0.12f, 0.12f);
    rect2(VW, H - TRASH_H, W, H);
    glColor3f(1, 1, 1);
    if (g_pal_tab == 2) {
        char b[64];
        snprintf(b, sizeof b, T("+ - height %d, T thickness %d"), (g_psel >= 0 && g_psel < L->npieces ? L->piece[g_psel].kind : g_pshape) == PIECE_WALL ? g_piece_h : g_slope_h, g_thick);
        text2(VW + 8, H - TRASH_H + 14, "Shape + texture, drag on the floor.");
        text2(VW + 8, H - TRASH_H + 28, "Click: select, Del, arrows move.");
        text2(VW + 8, H - TRASH_H + 42, "Wall: B bend, drag the handles.");
        text2(VW + 8, H - TRASH_H + 56, b);
    } else {
        text2(VW + 20, H - TRASH_H + 28, "Drag here to delete");
        text2(VW + 20, H - TRASH_H + 46, "Drag from above into the room to add");
    }
    glColor3f(0.35f, 0.36f, 0.4f);
    glBegin(GL_LINES);
    glVertex2i(VW, 0); glVertex2i(VW, H);
    glEnd();
    SwapBuffers(g_dc);
}

/* the mouse ray in room space (y up) */
static int mouse_ray(int mx, int my, double* p, double* d) {
    RECT rc;
    GetClientRect(g_gl, &rc);
    setup_view(view_w(), rc.bottom);
    GLdouble mv[16], pr[16], q[3];
    GLint vp[4];
    glGetDoublev(GL_MODELVIEW_MATRIX, mv);
    glGetDoublev(GL_PROJECTION_MATRIX, pr);
    glGetIntegerv(GL_VIEWPORT, vp);
    gluUnProject(mx, vp[3] - my, 0, mv, pr, vp, &p[0], &p[1], &p[2]);
    gluUnProject(mx, vp[3] - my, 1, mv, pr, vp, &q[0], &q[1], &q[2]);
    for (int k = 0; k < 3; ++k) d[k] = q[k] - p[k];
    return 1;
}

/* the handle (point) of the selected wall under the mouse, -1 if none */
static int handle_at(int mx, int my) {
    if (g_psel < 0 || g_psel >= L->npieces || L->piece[g_psel].kind != PIECE_WALL) return -1;
    RECT rc;
    GetClientRect(g_gl, &rc);
    setup_view(view_w(), rc.bottom);
    GLdouble mv[16], pr[16], sx, sy, sz;
    GLint vp[4];
    glGetDoublev(GL_MODELVIEW_MATRIX, mv);
    glGetDoublev(GL_PROJECTION_MATRIX, pr);
    glGetIntegerv(GL_VIEWPORT, vp);
    const Piece* pc = &L->piece[g_psel];
    for (int k = 0; k < pc->np; ++k) {
        gluProject(pc->p[k][0], 2, pc->p[k][1], mv, pr, vp, &sx, &sy, &sz);
        if (fabs(sx - mx) < 10 && fabs((vp[3] - sy) - my) < 10) return k;
    }
    return -1;
}

/* the piece of this room under the mouse (nearest), -1 if none */
static int pick_piece(int mx, int my) {
    const Room* rm = &L->room[g_room];
    double p[3], d[3];
    mouse_ray(mx, my, p, d);
    int best = -1;
    double bt = 1e30;
    bake(L, rm->kind, NULL);
    for (int i = 0; i < g_ntri; ++i) {
        const int k = g_tri[i].piece;
        {
            double v[3][3];
            for (int j = 0; j < 3; ++j) {
                v[j][0] = g_tri[i].v[j][0];
                v[j][1] = -g_tri[i].v[j][1];
                v[j][2] = g_tri[i].v[j][2];
            }
            /* Moller-Trumbore */
            double e1[3], e2[3], h[3], q[3], sv[3];
            for (int a = 0; a < 3; ++a) { e1[a] = v[1][a] - v[0][a]; e2[a] = v[2][a] - v[0][a]; sv[a] = p[a] - v[0][a]; }
            h[0] = d[1] * e2[2] - d[2] * e2[1]; h[1] = d[2] * e2[0] - d[0] * e2[2]; h[2] = d[0] * e2[1] - d[1] * e2[0];
            const double det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
            if (fabs(det) < 1e-12) continue;
            const double u = (sv[0] * h[0] + sv[1] * h[1] + sv[2] * h[2]) / det;
            if (u < 0 || u > 1) continue;
            q[0] = sv[1] * e1[2] - sv[2] * e1[1]; q[1] = sv[2] * e1[0] - sv[0] * e1[2]; q[2] = sv[0] * e1[1] - sv[1] * e1[0];
            const double w = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
            if (w < 0 || u + w > 1) continue;
            const double tt = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
            if (tt > 0 && tt < bt) { bt = tt; best = k; }
        }
    }
    return best;
}

static void move_piece(float dx, float dy, float dz) {
    if (g_psel < 0 || g_psel >= L->npieces) return;
    undo_push();
    Piece* pc = &L->piece[g_psel];
    for (int k = 0; k < 4; ++k) {
        pc->c[k][0] += dx;
        pc->c[k][1] += dy;
        pc->c[k][2] += dz;
    }
    for (int k = 0; k < pc->np; ++k) { pc->p[k][0] += dx; pc->p[k][1] += dz; }
    pc->base += dy;
    pieces_block(L);
}

/* the object under the mouse: the nearest one whose model box the ray hits */
static int pick(int mx, int my) {
    const Room* rm = &L->room[g_room];
    double p[3], d[3];
    mouse_ray(mx, my, p, d);
    int best = -1;
    double bt = 1e30;
    for (int i = 1; i < rm->nobj; ++i) {
        const Obj* o = &rm->obj[i];
        const Model* m = model_get(o->name);
        if (!m->ok) continue;
        /* into the model's space: minus its position, turned back by its angle */
        const double a = -o->a * 3.14159265358979 / 180.0, c = cos(a), s = sin(a);
        const double px = p[0] - o->x, py = p[1] + o->y, pz = p[2] - o->z;
        const double lp[3] = {px * c + pz * s, py, -px * s + pz * c};
        const double ld[3] = {d[0] * c + d[2] * s, d[1], -d[0] * s + d[2] * c};
        double t0 = 0, t1 = 1e30;
        int hit = 1;
        for (int k = 0; k < 3 && hit; ++k) {
            if (fabs(ld[k]) < 1e-12) { hit = lp[k] >= m->min[k] && lp[k] <= m->max[k]; continue; }
            double ta = (m->min[k] - lp[k]) / ld[k], tb = (m->max[k] - lp[k]) / ld[k];
            if (ta > tb) { const double t = ta; ta = tb; tb = t; }
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            hit = t0 <= t1;
        }
        if (hit && t0 < bt) { bt = t0; best = i; }
    }
    /* the weapons on the spots: returned as -2 - spot */
    int spots[256];
    const int nsp = room_spots(rm, spots, 256);
    for (int k = 0; k < nsp; ++k) {
        const int it = room_item(rm, k);
        const int t = it >= 0 ? L->item[it].type : -1;
        if (t < 0 || t >= ITEM_TYPES || !g_item_model[t] || !g_item_model[t]->ok) continue;
        const Model* m = g_item_model[t];
        const double lp[3] = {p[0] - cell_x(rm, spots[k] % rm->w), p[1] + m->min[1], p[2] - cell_z(rm, spots[k] / rm->w)};
        double t0 = 0, t1 = 1e30;
        int hit = 1;
        for (int c = 0; c < 3 && hit; ++c) {
            const double lo = m->min[c] - (c == 1 ? 0 : 20), hi = m->max[c] + 20; /* a little larger: small things */
            if (fabs(d[c]) < 1e-12) { hit = lp[c] >= lo && lp[c] <= hi; continue; }
            double ta = (lo - lp[c]) / d[c], tb = (hi - lp[c]) / d[c];
            if (ta > tb) { const double x = ta; ta = tb; tb = x; }
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            hit = t0 <= t1;
        }
        if (hit && t0 < bt) { bt = t0; best = -2 - k; }
    }
    return best;
}

static void move_sel(int dx, int dy, int dz, int da) {
    Room* rm = &L->room[g_room];
    if (g_sel < 0 || g_sel >= rm->nobj) return;
    undo_push();
    Obj* o = &rm->obj[g_sel];
    int blocks;
    if (obj_live(rm, g_sel)) {
        if (!live_move(rm, g_sel, o->x + dx, o->y + dy, o->z + dz, (o->a + da + 360) % 360))
            status("It does not fit there (walls, doors, item spots or other furniture)");
    } else if (!dy && obj_movable(rm, g_sel, &blocks) && blocks) {
        if (!obj_place(rm, g_sel, o->x + dx, o->z + dz, (o->a + da + 360) % 360))
            status("It does not fit there (walls, doors, item spots or other furniture)");
    } else {
        o->x += dx; o->y += dy; o->z += dz; o->a = (o->a + da + 360) % 360;
    }
    fill_lists();
}

static void delete_obj(Room* rm, int i) {
    int blocks;
    const int live = obj_live(rm, i);
    trigs_drop(rm, i);
    if (!live && obj_movable(rm, i, &blocks) && blocks) {
        int cells[512];
        const int n = footprint(rm, &rm->obj[i], cells, 512);
        for (int k = 0; k < n && k < 512; ++k) rm->cell[cells[k]][0] = 0;
    }
    memmove(&rm->obj[i], &rm->obj[i + 1], sizeof(Obj) * (size_t)(rm->nobj - i - 1));
    --rm->nobj;
}

/* put weapon type t on spot k of the room (a new entry if the spot has none) */
static int cell_only_spot(const uint16_t* c) { return c[0] == 0x0004 && !c[1] && !c[2] && !c[3]; }
static void set_spot_item(Room* rm, int k, int t) {
    const int it = room_item(rm, k);
    if (it >= 0) { L->item[it].type = t; return; }
    if (L->nitems < MAX_ITEMS) L->item[L->nitems++] = (Item){rm->kind, t, t == 70 ? 5 : 1};
}

/* ---- doors ------------------------------------------------------------------
 * A door is a set of floor cells (flag 0x0001) that share one 8-byte record
 * in the room's data: {u16 room (index in the level), u16 arrival cell,
 * s16 x, s16 z: where the character walks to as it leaves}. On a room's
 * edge it is a door as the game's own; inside a room it is a teleport
 * (the game plugin makes the game take it). Doors mode: click cells to
 * pick them (a door picks all its cells), "Link from here", go to the
 * other room, pick the cells there, "Link here": both sides become doors
 * to each other (or, with "One way", only the first, and the second is
 * just where it arrives). */

static int door_off(const Room* rm, int i) {
    if (!(rm->cell[i][0] & 1)) return -1;
    const int off = 8 * i + rm->cell[i][2] - 8 * rm->w * rm->d;
    return off >= 0 && off + 8 <= rm->ndata ? off : -1;
}

static int cell_at(const Room* rm, int mx, int my) {
    float x, z;
    if (!ray_ground(mx, my, 0, &x, &z)) return -1;
    const int c = (int)floorf((x + (float)grid_org(rm->w)) / TILE), r = (int)floorf((z + (float)grid_org(rm->d)) / TILE);
    if (c < 0 || r < 0 || c >= rm->w || r >= rm->d) return -1;
    return r * rm->w + c;
}

static int sel_count(const uint8_t* sel, const Room* rm) {
    int n = 0;
    for (int i = 0; i < rm->w * rm->d; ++i) n += sel[i] != 0;
    return n;
}

/* the picked cell nearest the middle of the picked ones */
static int sel_middle(const uint8_t* sel, const Room* rm) {
    float cx = 0, cz = 0;
    int n = 0, best = -1;
    for (int i = 0; i < rm->w * rm->d; ++i)
        if (sel[i]) { cx += (float)(i % rm->w); cz += (float)(i / rm->w); ++n; }
    if (!n) return -1;
    cx /= (float)n; cz /= (float)n;
    float bd = 1e30f;
    for (int i = 0; i < rm->w * rm->d; ++i)
        if (sel[i]) {
            const float dx = (float)(i % rm->w) - cx, dz = (float)(i / rm->w) - cz;
            if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; best = i; }
        }
    return best;
}

/* where a door arrives: the free floor cell (not a door, not blocked, not
 * picked) nearest the middle of the picked cells, so the character lands
 * beside them and does not walk straight back */
static int arrive_cell(const uint8_t* sel, const Room* rm) {
    const int mid = sel_middle(sel, rm);
    if (mid < 0) return -1;
    const int mc = mid % rm->w, mr = mid / rm->w;
    int best = mid, bd = 1 << 30;
    for (int i = 0; i < rm->w * rm->d; ++i) {
        const uint16_t f = rm->cell[i][0];
        if (sel[i] || (f & 0x0081)) continue;
        const int dc = i % rm->w - mc, dr = i / rm->w - mr, d = dc * dc + dr * dr;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static void door_status(void) {
    const Room* rm = &L->room[g_room];
    for (int i = 0; i < rm->w * rm->d; ++i) {
        if (g_dsel_room != g_room || !g_dsel[i]) continue;
        const int off = door_off(rm, i);
        if (off < 0) break;
        uint16_t to, cell;
        memcpy(&to, rm->data + off, 2);
        memcpy(&cell, rm->data + off + 2, 2);
        if (to < L->nrooms) {
            const Room* d = &L->room[to];
            status("Door to room %d (%s), arriving at cell %d,%d", to, d->kind < 15 ? T(kRoomNames[d->kind]) : "?",
                   cell % (d->w ? d->w : 1), cell / (d->w ? d->w : 1));
        } else status("Door to a room that is not in the level (%d)", to);
        return;
    }
    const int n = g_dsel_room == g_room ? sel_count(g_dsel, rm) : 0;
    if (g_dfrom_room >= 0)
        status("%d cell(s) picked. Linking from room %d: pick the cells it leads to, then Link here", n, g_dfrom_room);
    else status("%d cell(s) picked: Link from here starts a door from them", n);
}

static void door_click(int mx, int my) {
    const Room* rm = &L->room[g_room];
    int i = cell_at(rm, mx, my);
    for (float up = 10; i < 0 && up < 800 && room_own(rm); up += 10) {      /* on a wall: the floor at its foot */
        float x, z;
        if (!ray_ground(mx, my, up, &x, &z)) break;
        const int c = cell_of(rm->w, x), r = cell_of(rm->d, z);
        if (c >= 0 && r >= 0 && c < rm->w && r < rm->d) i = r * rm->w + c;
    }
    if (i < 0) return;
    if (g_dsel_room != g_room) { memset(g_dsel, 0, sizeof g_dsel); g_dsel_room = g_room; }
    const int off = door_off(rm, i);
    if (off >= 0) {             /* a door: all its cells */
        memset(g_dsel, 0, sizeof g_dsel);
        for (int k = 0; k < rm->w * rm->d; ++k) {
            const int o = door_off(rm, k);
            if (o >= 0 && !memcmp(rm->data + o, rm->data + off, 8)) g_dsel[k] = 1;
        }
    } else {
        int any_door = 0;
        for (int k = 0; k < rm->w * rm->d; ++k) any_door |= g_dsel[k] && door_off(rm, k) >= 0;
        if (any_door) memset(g_dsel, 0, sizeof g_dsel);
        if (rm->cell[i][0] & 0x0084) {  /* furniture or a weapon spot stays as it is */
            status("Furniture or a weapon spot is there: pick a free floor cell");
            return;
        }
        if (!g_dsel[i] && !sel_count(g_dsel, rm) && tiny_way(rm, i, g_dsel)) { door_status(); return; }
        const int c = i % rm->w, r = i / rm->w;
        const int side = c == 0 || c == rm->w - 1, end = r == 0 || r == rm->d - 1;
        if (room_own(rm) && !sel_count(g_dsel, rm) && side != end) {    /* on an edge: a whole doorway */
            const int st = side ? rm->w : 1, p = side ? r : c, m = side ? rm->d : rm->w;
            const int q = p < 2 ? 2 : p > m - 3 ? m - 3 : p, mid = i + (q - p) * st;
            for (int k = -1; k <= 1; ++k)
                if (cell_empty(rm->cell[mid + k * st]) || cell_plain_block(rm->cell[mid + k * st])) g_dsel[mid + k * st] = 1;
        } else g_dsel[i] = !g_dsel[i];
    }
    door_status();
}

/* make the picked cells of room r a door to room to, arriving at cell at
 * there (a cell of the door on the other side: the game puts the character
 * at that door's own x,z). This door's x,z is where characters arriving
 * through it appear: on the room's edge for an edge door, as the game's own,
 * else the free cell beside it. */
static int door_make(int r, const uint8_t* sel, int to, int at) {
    Room* rm = &L->room[r];
    if (rm->ndata + 8 > MAX_DATA) return 0;
    const int mid = sel_middle(sel, rm), out = arrive_cell(sel, rm);
    if (mid < 0 || out < 0) return 0;
    const int c = mid % rm->w, row = mid / rm->w, hw = grid_org(rm->w), hd = grid_org(rm->d);
    int x = cell_x(rm, out % rm->w), z = cell_z(rm, out / rm->w);
    if (c == 0) { x = -hw + 1; z = cell_z(rm, row); }
    else if (c == rm->w - 1) { x = hw - 1; z = cell_z(rm, row); }
    else if (row == 0) { z = -hd + 1; x = cell_x(rm, c); }
    else if (row == rm->d - 1) { z = hd - 1; x = cell_x(rm, c); }
    const int off = rm->ndata;
    const uint16_t rec[4] = {(uint16_t)to, (uint16_t)at, (uint16_t)(int16_t)x, (uint16_t)(int16_t)z};
    for (int i = 0; i < rm->w * rm->d; ++i) {
        if (!sel[i]) continue;
        const int c2 = off - 8 * i + 8 * rm->w * rm->d;
        if (c2 < 0 || c2 > 0xFFFF) return 0;
    }
    memcpy(rm->data + off, rec, 8);
    rm->ndata += 8;
    for (int i = 0; i < rm->w * rm->d; ++i)
        if (sel[i]) {
            rm->cell[i][0] = 0x0001;
            rm->cell[i][1] = 0;
            rm->cell[i][2] = (uint16_t)(off - 8 * i + 8 * rm->w * rm->d);
            rm->cell[i][3] = 0;
        }
    return 1;
}

/* the wall the picked cells are on: 0 front, 1 back, 2 left, 3 right, -1 none */
static int sel_wall(const uint8_t* sel, const Room* rm) {
    const int mid = sel_middle(sel, rm);
    if (mid < 0) return -1;
    const int c = mid % rm->w, r = mid / rm->w;
    return c == 0 ? 2 : c == rm->w - 1 ? 3 : r == 0 ? 0 : r == rm->d - 1 ? 1 : -1;
}
/* Both ends of a door on the same wall: whoever keeps the stick pushed walks
 * in and straight out again. The game's own go in at the back and come out at
 * the front, in on the left and out on the right: this end goes to the facing
 * wall, as near as there is free floor. 0: no place there */
static int sel_face(uint8_t* sel, const Room* rm) {
    const int wall = sel_wall(sel, rm), side = wall >= 2, len = side ? rm->d : rm->w;
    for (int k = 0; k < 2 * len; ++k) {
        const int by = k & 1 ? -(k + 1) / 2 : k / 2;
        uint8_t to[MAX_CELLS] = {0};
        int ok = 1;
        for (int i = 0; i < rm->w * rm->d && ok; ++i) {
            if (!sel[i]) continue;
            const int c = i % rm->w, r = i / rm->w;
            const int c2 = side ? rm->w - 1 - c : c + by, r2 = side ? r + by : rm->d - 1 - r;
            ok = c2 >= !side && r2 >= side && c2 < rm->w - !side && r2 < rm->d - side && cell_empty(rm->cell[r2 * rm->w + c2]);
            if (ok) to[r2 * rm->w + c2] = 1;
        }
        if (ok) { memcpy(sel, to, sizeof to); return 1; }
    }
    return 0;
}

static void door_command(int id) {
    Room* rm = &L->room[g_room];
    const int n = g_dsel_room == g_room ? sel_count(g_dsel, rm) : 0;
    if (id == ID_DFROM) {
        if (!n) { status("Pick the door's cells first (Doors on, click the floor)"); return; }
        memcpy(g_dfrom, g_dsel, sizeof g_dfrom);
        g_dfrom_room = g_room;
        memset(g_dsel, 0, sizeof g_dsel);
        status("Now go to the room it leads to, pick the cells there, then Link here");
    } else if (id == ID_DHERE) {
        if (g_dfrom_room < 0) { status("Start with Link from here"); return; }
        if (!n) { status("Pick the cells it leads to first"); return; }
        if (g_dfrom_room == g_room) {
            for (int i = 0; i < rm->w * rm->d; ++i)
                if (g_dsel[i] && g_dfrom[i]) { status("The two ends share a cell: pick other cells"); return; }
        }
        undo_push();
        Room* from = &L->room[g_dfrom_room];
        const int faced = g_dfrom_room != g_room && room_own(rm) && sel_wall(g_dsel, rm) >= 0 &&
                          sel_wall(g_dsel, rm) == sel_wall(g_dfrom, from) && sel_face(g_dsel, rm);
        const int mid_here = sel_middle(g_dsel, rm), mid_from = sel_middle(g_dfrom, from);
        /* the game needs both sides: each one names a cell of the other */
        uint8_t keep[MAX_CELLS];
        memcpy(keep, g_dsel, sizeof keep);
        int ok = door_make(g_dfrom_room, g_dfrom, g_room, mid_here);
        if (ok) ok = door_make(g_room, keep, g_dfrom_room, mid_from);
        if (!ok) { status("No room left for the door in this room's data"); return; }
        if (faced) status("Door made. Here it went to the facing wall, as in the game: on the same wall one would walk straight back");
        else status("Door made between room %d and room %d", g_dfrom_room, g_room);
        g_dfrom_room = -1;
        memset(g_dfrom, 0, sizeof g_dfrom);
        memset(g_dsel, 0, sizeof g_dsel);
    } else if (id == ID_DDEL) {
        int k = 0, off = -1;
        for (int i = 0; i < rm->w * rm->d; ++i)
            if (g_dsel_room == g_room && g_dsel[i] && door_off(rm, i) >= 0) { ++k; if (off < 0) off = door_off(rm, i); }
        if (!k) { status("Pick a door first (click one of its cells)"); return; }
        undo_push();
        uint16_t to, at;
        memcpy(&to, rm->data + off, 2);
        memcpy(&at, rm->data + off + 2, 2);
        uint8_t rec[8];
        memcpy(rec, rm->data + off, 8);
        for (int i = 0; i < rm->w * rm->d; ++i) {   /* every cell of this door */
            const int o = door_off(rm, i);
            if (o >= 0 && !memcmp(rm->data + o, rec, 8)) memset(rm->cell[i], 0, sizeof rm->cell[i]);
        }
        /* the other side names a cell of this door: it goes too, or the game
         * would look for a door that is not there */
        if (to < L->nrooms && to != g_room) {
            Room* o = &L->room[to];
            const int oo = at < o->w * o->d ? door_off(o, at) : -1;
            if (oo >= 0) {
                uint8_t orec[8];
                memcpy(orec, o->data + oo, 8);
                for (int i = 0; i < o->w * o->d; ++i) {
                    const int q = door_off(o, i);
                    if (q >= 0 && !memcmp(o->data + q, orec, 8)) memset(o->cell[i], 0, sizeof o->cell[i]);
                }
            }
        }
        memset(g_dsel, 0, sizeof g_dsel);
        status("Door removed, here and in room %d", to);
    } else if (id == ID_DGO) {
        for (int i = 0; i < rm->w * rm->d; ++i) {
            const int off = g_dsel_room == g_room && g_dsel[i] ? door_off(rm, i) : -1;
            if (off < 0) continue;
            uint16_t to, cell;
            memcpy(&to, rm->data + off, 2);
            memcpy(&cell, rm->data + off + 2, 2);
            if (to >= L->nrooms) break;
            g_room = to;
            memset(g_dsel, 0, sizeof g_dsel);
            g_dsel_room = to;
            if (cell < L->room[to].w * L->room[to].d) g_dsel[cell] = 1;
            g_sel = -1;
            fill_lists();
            status("Room %d: the yellow cell is the door on this side", to);
            InvalidateRect(g_gl, NULL, FALSE);
            return;
        }
        status("Pick a door first (click one of its cells)");
    }
    InvalidateRect(g_gl, NULL, FALSE);
}

/* ---- the route, drawn by hand: a click adds a point, a drag moves one */
static void route_point(const Room* rm, int16_t* p, float x, float z) {    /* kept on the floor */
    const float lx = (float)(grid_org(rm->w) - TILE), lz = (float)(grid_org(rm->d) - TILE);
    p[0] = (int16_t)lroundf(x < -lx ? -lx : x > lx ? lx : x);
    p[1] = (int16_t)lroundf(z < -lz ? -lz : z > lz ? lz : z);
}
static void route_click(int mx, int my) {
    Room* rm = &L->room[g_room];
    int16_t pt[MAX_ROUTE][2];
    float x, z, bd = 45 * 45;
    int n = route_get(rm, pt);
    g_drag = 0;
    if (!ray_ground(mx, my, 0, &x, &z)) return;
    g_rpt = -1;
    for (int k = 0; k < n; ++k) {
        const float dx = pt[k][0] - x, dz = pt[k][1] - z;
        if (dx * dx + dz * dz < bd) { bd = dx * dx + dz * dz; g_rpt = k; }
    }
    undo_push();
    if (g_rpt < 0) {
        if (n == MAX_ROUTE) { status("The route is full: %d points", n); return; }
        route_point(rm, pt[n], x, z);
        if (!route_set(rm, pt, n + 1)) { status("No room left for the route in this room's data"); return; }
        g_rpt = n++;
    }
    g_drag = 9;
    status("Route: point %d of %d. Click: a new point. Drag: move it. Del: the last one goes", g_rpt + 1, n);
}

/* placing starts: a click on free floor adds one, on one already there takes it away */
static void start_click(int mx, int my) {
    const Room* rm = &L->room[g_room];
    const int who = g_start - 1;
    float x, z;
    if (!ray_ground(mx, my, 0, &x, &z)) return;
    for (int i = 0; i < L->nstarts; ++i) {
        const Start* t = &L->start[i];
        if (t->who != who || t->room != rm->kind || hypotf(x - (float)t->x, z - (float)t->z) > 60) continue;
        undo_push();
        memmove(&L->start[i], &L->start[i + 1], sizeof(Start) * (size_t)(L->nstarts - i - 1));
        --L->nstarts;
        status("Start taken away");
        return;
    }
    const int c = cell_of(rm->w, x), r = cell_of(rm->d, z);
    if (c < 0 || r < 0 || c >= rm->w || r >= rm->d || (rm->cell[r * rm->w + c][0] & 0x81)) {
        status("Not there: a door, or furniture in the way");
        return;
    }
    if (L->nstarts == MAX_STARTS) return;
    undo_push();
    L->start[L->nstarts++] = (Start){who, rm->kind, (int)lroundf(x), (int)lroundf(z)};
    status("%s can start here. Put as many as you like, in any room: every match takes one", who ? "Tom" : "Jerry");
}

static LRESULT CALLBACK gl_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); paint(); EndPaint(h, &ps); return 0; }
    case WM_LBUTTONDOWN: {
        SetFocus(h);
        SetCapture(h);
        g_mx = g_hover_x = (short)LOWORD(lp);
        g_my = g_hover_y = (short)HIWORD(lp);
        const int ph = palette_hit(g_mx, g_my);
        if (ph == -2 || ph == -3 || ph == -5) { g_pal_tab = ph == -2 ? 0 : ph == -3 ? 1 : 2; g_pal_scroll = 0; g_drag = 0; }
        else if (ph == -6 || ph == -7) { cat_step(ph == -6 ? -1 : 1); g_drag = 0; }
        else if (ph >= 0 && g_pal_tab == 2) {
            const int r = palette_raw(ph);
            if (r < NSHAPES) g_pshape = r;
            else g_ptex_sel = r - NSHAPES;
            if (g_psel >= 0 && g_psel < L->npieces && r >= NSHAPES) {   /* re-texture the selected piece */
                undo_push();
                Piece* pc = &L->piece[g_psel];
                const PTex* t = &g_ptex[g_ptex_sel];
                pc->tpage = t->tpage; pc->clut = t->clut; pc->u0 = t->u0; pc->v0 = t->v0; pc->u1 = t->u1; pc->v1 = t->v1;
            }
            g_drag = 0;
        } else if (g_start && g_mx < view_w()) {
            start_click(g_mx, g_my);
            g_drag = 0;
        } else if (g_route && g_mx < view_w()) {
            route_click(g_mx, g_my);
        } else if (g_doors && g_mx < view_w()) {
            door_click(g_mx, g_my);
            g_drag = 0;
        } else if (g_pal_tab == 2 && g_mx < view_w()) {
            g_drag = 7;
            g_handle = handle_at(g_mx, g_my);
            if (g_handle >= 0) { undo_push(); g_drag = 8; }
            else if (!ray_ground(g_mx, g_my, 0, &g_pa[0], &g_pa[1])) g_drag = 0;
        } else if (ph >= 0) {
            char label[48];
            Model* m;
            palette_entry(ph, label, sizeof label, &m, &g_drag_type);
            if (g_pal_tab == 0) { snprintf(g_drag_name, sizeof g_drag_name, "%s", label); g_drag = 4; }
            else g_drag = 5;
        } else if (g_mx < view_w()) {
            const Room* rm = &L->room[g_room];
            const int i = pick(g_mx, g_my);
            if (i <= -2) {
                g_drag = 6;
                g_drag_spot = -2 - i;
                g_drag_type = L->item[room_item(rm, g_drag_spot)].type;
            } else if (i >= 0) { select_obj(i); undo_push(); g_drag = 1; }
            else g_drag = 3;
        } else g_drag = 0;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        SetFocus(h); SetCapture(h);
        g_mx = (short)LOWORD(lp); g_my = (short)HIWORD(lp);
        g_drag = msg == WM_RBUTTONDOWN ? 2 : 3;
        return 0;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: {
        const int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        const int in_view = x >= 0 && x < view_w() && y >= 0;
        Room* rm = &L->room[g_room];
        if (g_drag == 1) {
            if (!in_view) {          /* dropped on the palette: deleted */
                /* back where the drag started first: its blocked cells are there */
                const Obj* prev = &g_undo[g_nundo - 1]->room[g_room].obj[g_sel];
                rm->obj[g_sel].x = prev->x;
                rm->obj[g_sel].z = prev->z;
                delete_obj(rm, g_sel);
                g_sel = -1;
                status("Deleted (Undo brings it back)");
            } else {
                /* dropped: blocked furniture takes its floor cells if it fits */
                Obj* o = &rm->obj[g_sel];
                const int nx = o->x, nz = o->z;
                Obj* prev = &g_undo[g_nundo - 1]->room[g_room].obj[g_sel];
                int blocks;
                o->x = prev->x; o->z = prev->z;
                if (obj_live(rm, g_sel)) {
                    if (!live_move(rm, g_sel, nx, o->y, nz, o->a))
                        status("It does not fit there (walls, doors, item spots or other furniture)");
                } else if (obj_movable(rm, g_sel, &blocks) && blocks) {
                    if (!obj_place(rm, g_sel, nx, nz, o->a)) status("It does not fit there (walls, doors, item spots or other furniture)");
                } else { o->x = nx; o->z = nz; }
            }
            fill_lists();
        } else if (g_drag == 4 && in_view && rm->nobj < MAX_OBJS) {
            float px, pz;
            if (ray_ground(x, y, 0, &px, &pz)) {
                undo_push();
                const int live = live_add(rm, g_drag_name, (int)lroundf(px), (int)lroundf(pz));
                if (live > 0) {         /* a telly, a radio, a vacuum cleaner...: it works */
                    g_sel = rm->nobj - 1;
                    const int made = routes_ensure(L);
                    fill_lists();
                    if (made) status("Added %s, with a route to drive round on: Route changes it", g_drag_name);
                    else status("Added %s: it works as in the game (its floor cells came along)", g_drag_name);
                    g_drag = 0;
                    ReleaseCapture();
                    InvalidateRect(h, NULL, FALSE);
                    return 0;
                }
                Obj* o = &rm->obj[rm->nobj];
                memset(o, 0, sizeof *o);
                snprintf(o->name, sizeof o->name, "%s", g_drag_name);
                o->x = (int)lroundf(px);
                o->z = (int)lroundf(pz);
                g_sel = rm->nobj++;
                if (!strcmp(o->name, "tt_ladder")) {      /* a ladder: an end of a door, ready to link */
                    const int ok = ladder_put(rm, o, g_dsel);
                    g_dsel_room = g_room;
                    g_doors = 1;
                    SendMessageA(g_ctl[ID_DOORS], BM_SETCHECK, BST_CHECKED, 0);
                    fill_lists();
                    if (ok) status("Ladder: it works as a door. Link from here, then pick cells at the front of the other room and Link here");
                    else status("Ladder added, but its floor is taken by a door or a weapon: move it along the wall");
                    g_drag = 0;
                    ReleaseCapture();
                    InvalidateRect(h, NULL, FALSE);
                    return 0;
                }
                const int pass = tiny_pass(o->name);
                const int blocked = !pass && obj_claim(rm, g_sel);
                routes_ensure(L);
                fill_lists();
                if (pass) status("Added %s: characters walk past it", g_drag_name);
                else if (!live) status("Added %s as decoration: no free floor there for it to work, try further from walls and doors", g_drag_name);
                else if (blocked) status("Added %s: it blocks its floor cells (red with Floor grid) like the level's own furniture", g_drag_name);
                else status("Added %s as decoration: no free floor there (walls, doors, item spots or furniture), characters walk through it", g_drag_name);
            }
        } else if (g_drag == 8) {
            pieces_block(L);
            g_handle = -1;
            status("Wall bent: floors, ramps and stairs that cross it follow it");
        } else if (g_drag == 7) {
            float bx, bz;
            if (abs(x - g_mx) + abs(y - g_my) < 5) {
                g_psel = pick_piece(x, y);
                status(g_psel >= 0 ? "Piece selected: Del deletes, arrows/PgUp/PgDn move, + - height, T thickness, B bend (Shift+B unbend), a texture re-textures it"
                                   : "No piece there: drag on the floor to make one");
            } else if (in_view && ray_ground(x, y, 0, &bx, &bz) && L->npieces < MAX_PIECES) {
                undo_push();
                make_piece(&L->piece[L->npieces], rm->kind, g_pa[0], g_pa[1], bx, bz, GetKeyState(VK_SHIFT) >= 0);
                ++L->npieces;
                g_psel = -1;   /* not selected: the next texture picked is for the next piece */
                pieces_block(L);
                if (!room_connected(rm)) status("Added: careful, a door or weapon spot can no longer be reached");
                else if (g_wall_gaps) status("Added: the wall crosses %d door cell(s), left open", g_wall_gaps);
                else status("Added a %s (%d pieces in the level)", T(g_shape_name[g_pshape]), L->npieces);
                fill_lists();
            }
        } else if (g_drag == 5 && in_view) {
            const int k = pick_spot(x, y, TILE * 1.5f);
            const int at = cell_at(rm, x, y);
            if (k < 0 && at >= 0 && cell_empty(rm->cell[at]) && at % rm->w && at / rm->w && at % rm->w < rm->w - 1 && at / rm->w < rm->d - 1) {
                undo_push();            /* free floor: a new green spot, the weapon in its turn in the list */
                rm->cell[at][0] = 0x0004;
                int spots[256], q = 0;
                const int ns = room_spots(rm, spots, 256);
                while (q < ns && spots[q] != at) ++q;
                const int before = room_item(rm, q);
                set_spot_item(rm, 1 << 20, g_drag_type);
                if (before >= 0) {
                    const Item it = L->item[L->nitems - 1];
                    memmove(&L->item[before + 1], &L->item[before], sizeof(Item) * (size_t)(L->nitems - 1 - before));
                    L->item[before] = it;
                }
                fill_lists();
                status("Weapon added, with a new green spot");
            } else if (k < 0) status("Drop weapons on a green spot or on free floor");
            else { undo_push(); set_spot_item(rm, k, g_drag_type); fill_lists(); }
        } else if (g_drag == 6) {
            const int from = room_item(rm, g_drag_spot);
            if (!in_view && from >= 0) {
                undo_push();
                int spots[256];
                const int ns = room_spots(rm, spots, 256);
                memmove(&L->item[from], &L->item[from + 1], sizeof(Item) * (size_t)(L->nitems - from - 1));
                --L->nitems;
                if (ns > 1 && cell_only_spot(rm->cell[spots[g_drag_spot]])) {
                    rm->cell[spots[g_drag_spot]][0] = 0;
                    status("Weapon removed, with its green spot");
                } else status("Weapon removed: the weapons after it move up one spot");
                fill_lists();
            } else if (in_view && from >= 0) {
                const int k = pick_spot(x, y, TILE * 1.5f);
                if (k >= 0 && k != g_drag_spot) {
                    undo_push();
                    const int to = room_item(rm, k);
                    if (to >= 0) { const int t = L->item[to].type; L->item[to].type = L->item[from].type; L->item[from].type = t; }
                    else set_spot_item(rm, k, L->item[from].type);
                    fill_lists();
                }
            }
        }
        g_drag = 0;
        ReleaseCapture();
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        const int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        g_hover_x = x; g_hover_y = y;
        if (g_drag == 8 && g_psel >= 0 && g_psel < L->npieces && g_handle < L->piece[g_psel].np) {
            float bx, bz;
            if (ray_ground(x, y, 0, &bx, &bz)) {
                const int snap = GetKeyState(VK_SHIFT) >= 0;
                L->piece[g_psel].p[g_handle][0] = snapf(bx, snap);
                L->piece[g_psel].p[g_handle][1] = snapf(bz, snap);
            }
        }
        if (g_drag == 9) {
            float bx, bz;
            int16_t pt[MAX_ROUTE][2];
            Room* rm = &L->room[g_room];
            const int n = route_get(rm, pt);
            if (g_rpt >= 0 && g_rpt < n && ray_ground(x, y, 0, &bx, &bz)) { route_point(rm, pt[g_rpt], bx, bz); route_set(rm, pt, n); }
        }
        if (g_drag == 1 && g_sel > 0 && x < view_w()) {
            float ax, az, bx, bz;
            Obj* o = &L->room[g_room].obj[g_sel];
            if (ray_ground(g_mx, g_my, (float)-o->y, &ax, &az) && ray_ground(x, y, (float)-o->y, &bx, &bz)) {
                o->x += (int)lroundf(bx - ax);
                o->z += (int)lroundf(bz - az);
            }
            g_mx = x; g_my = y;
        } else if (g_drag == 2 && !g_top) {
            g_yaw += (float)(x - g_mx) * 0.4f;
            g_pitch += (float)(y - g_my) * 0.4f;
            if (g_pitch < 5) g_pitch = 5;
            if (g_pitch > 90) g_pitch = 90;
            g_mx = x; g_my = y;
        } else if (g_drag == 3 || (g_drag == 2 && g_top)) {
            float ax, az, bx, bz;
            if (ray_ground(g_mx, g_my, 0, &ax, &az) && ray_ground(x, y, 0, &bx, &bz)) { g_panx -= bx - ax; g_panz -= bz - az; }
            g_mx = x; g_my = y;
        }
        if (g_drag) InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
        ScreenToClient(h, &p);
        if (p.x >= view_w()) g_pal_scroll -= (short)HIWORD(wp) / 120 * (THUMB + 2);
        else g_dist *= (short)HIWORD(wp) > 0 ? 0.9f : 1.1f;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_KEYDOWN: {
        const int big = GetKeyState(VK_SHIFT) < 0 ? TILE : 8;
        const int ctrl = GetKeyState(VK_CONTROL) < 0;
        if (g_route && (wp == VK_DELETE || wp == VK_BACK)) { SendMessageA(g_main, WM_COMMAND, ID_RBACK, 0); return 0; }
        if (g_pal_tab == 2 && g_psel >= 0 && g_psel < L->npieces) {
            const float st = GetKeyState(VK_SHIFT) < 0 ? TILE / 2.0f : 8.0f;
            int done = 1;
            switch (wp) {
            case VK_LEFT: move_piece(-st, 0, 0); break;
            case VK_RIGHT: move_piece(st, 0, 0); break;
            case VK_UP: move_piece(0, 0, st); break;
            case VK_DOWN: move_piece(0, 0, -st); break;
            case VK_PRIOR: move_piece(0, -st, 0); break;
            case VK_NEXT: move_piece(0, st, 0); break;
            case VK_DELETE:
                undo_push();
                memmove(&L->piece[g_psel], &L->piece[g_psel + 1], sizeof(Piece) * (size_t)(L->npieces - g_psel - 1));
                --L->npieces;
                g_psel = -1;
                pieces_block(L);
                status("Piece deleted (Undo brings it back)");
                break;
            default: done = 0;
            }
            if (done) { InvalidateRect(h, NULL, FALSE); return 0; }
        }
        Piece* sp = g_pal_tab == 2 && g_psel >= 0 && g_psel < L->npieces ? &L->piece[g_psel] : NULL;
        if (g_pal_tab == 2 && !lp && (wp == VK_ADD || wp == VK_SUBTRACT)) {
            /* + -: the height of walls, ramps and stairs (sent by WM_CHAR, so
             * any keyboard layout's + and - work, once) */
            const int wallh = (sp ? sp->kind : g_pshape) == PIECE_WALL;
            int* ph = wallh ? &g_piece_h : &g_slope_h;
            const int hs = wallh ? 50 : 20;
            *ph += wp == VK_ADD ? hs : -hs;
            if (*ph < hs) *ph = hs;
            if (*ph > 4000) *ph = 4000;
            if (sp && sp->kind == PIECE_WALL) { undo_push(); sp->h = (float)g_piece_h; }
            else if (sp && sp->kind == PIECE_BLOCK) {
                undo_push();
                for (int k = 0; k < 4; ++k) sp->c[k][1] = -(float)g_slope_h;
            } else if (sp && sp->kind != PIECE_FLOOR && sp->kind != PIECE_WATER) {
                undo_push();
                const float base = fmaxf(fmaxf(sp->c[0][1], sp->c[1][1]), fmaxf(sp->c[2][1], sp->c[3][1]));
                for (int k = 0; k < 4; ++k)
                    if (sp->c[k][1] < base - 1.5f) sp->c[k][1] = base - (float)g_slope_h;
            }
            status("Height %d", *ph);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (g_pal_tab == 2 && wp == 'T') {   /* thickness of walls */
            static const int th[] = {0, 10, 20, 40, 80, 160};
            int k = 0;
            while (k < 5 && th[k] != g_thick) ++k;
            k = (k + (GetKeyState(VK_SHIFT) < 0 ? 5 : 1)) % 6;
            g_thick = th[k];
            if (sp && sp->kind == PIECE_WALL) { undo_push(); sp->thick = (float)g_thick; pieces_block(L); }
            status("Wall thickness %d", g_thick);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (g_pal_tab == 2 && wp == 'B' && sp && sp->kind == PIECE_WALL) {
            undo_push();
            if (GetKeyState(VK_SHIFT) < 0) {   /* straighter: drop the bend point nearest the middle */
                if (sp->np > 2) {
                    const int k = sp->np / 2;
                    memmove(sp->p[k], sp->p[k + 1], sizeof sp->p[0] * (size_t)(sp->np - k - 1));
                    --sp->np;
                }
            } else if (sp->np < MAX_CP) {      /* a bend point in the middle of the longest stretch */
                int best = 0;
                float bl = -1;
                for (int k = 0; k + 1 < sp->np; ++k) {
                    const float l = hypotf(sp->p[k + 1][0] - sp->p[k][0], sp->p[k + 1][1] - sp->p[k][1]);
                    if (l > bl) { bl = l; best = k; }
                }
                const float* a = sp->p[best];
                const float* b = sp->p[best + 1];
                const float mx = (a[0] + b[0]) / 2, mz = (a[1] + b[1]) / 2;
                const float dx = (b[0] - a[0]) / (bl > 0 ? bl : 1), dz = (b[1] - a[1]) / (bl > 0 ? bl : 1);
                memmove(sp->p[best + 2], sp->p[best + 1], sizeof sp->p[0] * (size_t)(sp->np - best - 1));
                sp->p[best + 1][0] = mx - dz * bl / 4;
                sp->p[best + 1][1] = mz + dx * bl / 4;
                ++sp->np;
            }
            pieces_block(L);
            status("Wall with %d points: drag the blue handles to bend it", sp->np);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        switch (wp) {
        case VK_LEFT: move_sel(-big, 0, 0, 0); break;
        case VK_RIGHT: move_sel(big, 0, 0, 0); break;
        case VK_UP: move_sel(0, 0, big, 0); break;
        case VK_DOWN: move_sel(0, 0, -big, 0); break;
        case VK_PRIOR: move_sel(0, -big, 0, 0); break;
        case VK_NEXT: move_sel(0, big, 0, 0); break;
        case 'Q': move_sel(0, 0, 0, GetKeyState(VK_SHIFT) < 0 ? -90 : -15); break;
        case 'E': move_sel(0, 0, 0, GetKeyState(VK_SHIFT) < 0 ? 90 : 15); break;
        case VK_DELETE: SendMessageA(g_main, WM_COMMAND, ID_DEL, 0); break;
        case 'D': if (ctrl) SendMessageA(g_main, WM_COMMAND, ID_DUP, 0); break;
        case 'S': if (ctrl) SendMessageA(g_main, WM_COMMAND, ID_SAVE, 0); break;
        case 'Z': if (ctrl) SendMessageA(g_main, WM_COMMAND, ID_UNDO, 0); break;
        case VK_TAB: g_room = (g_room + 1) % L->nrooms; g_sel = -1; g_psel = -1; fill_lists(); break;
        }
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_CHAR:   /* + and - as typed, whatever key the keyboard layout puts them on */
        if (wp == '+' || wp == '-') return SendMessageA(h, WM_KEYDOWN, wp == '+' ? VK_ADD : VK_SUBTRACT, 0);
        return 0;
    case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

static HWND mk(const char* cls, const char* text, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExA(!strcmp(cls, "EDIT") || !strcmp(cls, "LISTBOX") ? WS_EX_CLIENTEDGE : 0, cls, T(text),
                             WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_main, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageA(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    if (id > 0 && id < 200) g_ctl[id] = c;
    return c;
}

#define PANEL 330
static void layout(void) {
    RECT rc;
    GetClientRect(g_main, &rc);
    MoveWindow(g_gl, 0, 0, rc.right - PANEL, rc.bottom - 22, TRUE);
    MoveWindow(g_ctl[ID_STATUS], 4, rc.bottom - 20, rc.right - 8, 18, TRUE);
    HWND w = GetWindow(g_main, GW_CHILD);
    for (; w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (w == g_gl || w == g_ctl[ID_STATUS]) continue;
        RECT r;
        GetWindowRect(w, &r);
        MapWindowPoints(NULL, g_main, (POINT*)&r, 2);
        const int x = (int)(INT_PTR)GetPropA(w, "x");
        MoveWindow(w, rc.right - PANEL + x, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    }
}

static HWND mkp(const char* cls, const char* text, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = mk(cls, text, style, x, y, w, h, id);
    SetPropA(c, "x", (HANDLE)(INT_PTR)x);
    if (text && *text && strcmp(cls, "EDIT")) SetPropA(c, "en", (HANDLE)text);   /* string literals: kept */
    return c;
}

/* the language: tjedit.ini next to the exe, else the one of Windows */
static void lang_ini(char* p, size_t cap) {
    GetModuleFileNameA(NULL, p, (DWORD)cap);
    char* sl = strrchr(p, '\\');
    snprintf(sl ? sl + 1 : p, cap - (size_t)(sl ? sl + 1 - p : 0), "tjedit.ini");
}
static void load_lang(void) {
    char p[MAX_PATH];
    lang_ini(p, sizeof p);
    int l = (int)GetPrivateProfileIntA("tjedit", "language", -1, p);
    if (l < 0 || l > 6) {
        switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
        case LANG_ITALIAN: l = 1; break;
        case LANG_FRENCH: l = 2; break;
        case LANG_GERMAN: l = 3; break;
        case LANG_SPANISH: l = 4; break;
        case LANG_DUTCH: l = 5; break;
        case LANG_DANISH: l = 6; break;
        default: l = 0;
        }
    }
    g_lang = l;
}
static void fill_pages(void);
static void set_lang(int l) {
    if (l < 0 || l > 6) return;
    g_lang = l;
    fill_pages();
    char p[MAX_PATH], v[8];
    lang_ini(p, sizeof p);
    snprintf(v, sizeof v, "%d", l);
    WritePrivateProfileStringA("tjedit", "language", v, p);
    for (HWND w = GetWindow(g_main, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        const char* en = (const char*)GetPropA(w, "en");
        if (en) SetWindowTextA(w, T(en));
    }
    SetWindowTextA(g_main, T("tjedit - Tom and Jerry in House Trap level editor"));
    fill_lists();
    InvalidateRect(g_gl, NULL, FALSE);
}

/* the pages: after the originals, instead of one of them, or none */
static void fill_pages(void) {
    const int k = (int)SendMessageA(g_ctl[ID_PAGE], CB_GETCURSEL, 0, 0);
    char b[64];
    SendMessageA(g_ctl[ID_PAGE], CB_RESETCONTENT, 0, 0);
    SendMessageA(g_ctl[ID_PAGE], CB_ADDSTRING, 0, (LPARAM)T("after the 15 originals"));
    for (int i = 1; i <= 15; ++i) {
        snprintf(b, sizeof b, T("instead of original %d"), i);
        SendMessageA(g_ctl[ID_PAGE], CB_ADDSTRING, 0, (LPARAM)b);
    }
    SendMessageA(g_ctl[ID_PAGE], CB_ADDSTRING, 0, (LPARAM)T("not in the book"));
    SendMessageA(g_ctl[ID_PAGE], CB_SETCURSEL, (WPARAM)k, 0);
}

static void build_panel(void) {
    int y = 6;
    mkp("STATIC", "Level", 0, 8, y + 3, 40, 18, -1);
    mkp("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 50, y, 90, 300, ID_LEVEL);
    for (int i = 1; i <= g_nlevels; ++i) SendMessageA(g_ctl[ID_LEVEL], CB_ADDSTRING, 0, (LPARAM)lvl_name(i));
    mkp("BUTTON", "Save", 0, 150, y, 55, 24, ID_SAVE);
    mkp("BUTTON", "Reload", 0, 208, y, 55, 24, ID_RELOAD);
    mkp("BUTTON", "Undo", 0, 266, y, 55, 24, ID_UNDO);
    y += 28;
    mkp("STATIC", "New:", 0, 8, y + 3, 40, 18, -1);
    mkp("EDIT", "", ES_AUTOHSCROLL | ES_UPPERCASE, 50, y, 90, 22, ID_NEWNAME);
    mkp("BUTTON", "Save as new", 0, 144, y, 82, 24, ID_NEWLEVEL);
    mkp("BUTTON", "From nothing", 0, 228, y, 94, 24, ID_ZERO);
    y += 28;
    mkp("STATIC", "Page", 0, 8, y + 3, 40, 18, -1);
    mkp("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 50, y, 176, 400, ID_PAGE);
    fill_pages();
    mkp("BUTTON", "Cover...", 0, 228, y, 94, 24, ID_COVER);
    y += 30;
    mkp("STATIC", "Rooms (Tab: next)", 0, 8, y, 200, 16, -1);
    y += 16;
    mkp("LISTBOX", "", LBS_NOTIFY | WS_VSCROLL, 8, y, 314, 96, ID_ROOMS);
    y += 98;
    mkp("BUTTON", "Add a room...", 0, 8, y, 100, 24, ID_RADD);
    mkp("BUTTON", "Tiny Toon...", 0, 216, y, 106, 24, ID_TINY);
    mkp("BUTTON", "Delete room", 0, 112, y, 100, 24, ID_RDEL);
    y += 28;
    mkp("STATIC", "Objects (click, drag; arrows, PgUp/PgDn, Q/E turn)", 0, 8, y, 314, 16, -1);
    y += 16;
    mkp("LISTBOX", "", LBS_NOTIFY | WS_VSCROLL, 8, y, 314, 112, ID_OBJS);
    y += 114;
    mkp("BUTTON", "Delete", 0, 8, y, 70, 24, ID_DEL);
    mkp("BUTTON", "Copy", 0, 82, y, 70, 24, ID_DUP);
    mkp("BUTTON", "Room wider", 0, 156, y, 82, 24, ID_WIDER);
    mkp("BUTTON", "Room deeper", 0, 240, y, 82, 24, ID_DEEPER);
    y += 30;
    mkp("STATIC", "X", 0, 8, y + 3, 10, 16, -1);
    mkp("EDIT", "", ES_AUTOHSCROLL, 20, y, 50, 22, ID_EX);
    mkp("STATIC", "Y", 0, 74, y + 3, 10, 16, -1);
    mkp("EDIT", "", ES_AUTOHSCROLL, 86, y, 50, 22, ID_EY);
    mkp("STATIC", "Z", 0, 140, y + 3, 10, 16, -1);
    mkp("EDIT", "", ES_AUTOHSCROLL, 152, y, 50, 22, ID_EZ);
    mkp("STATIC", "A", 0, 206, y + 3, 10, 16, -1);
    mkp("EDIT", "", ES_AUTOHSCROLL, 218, y, 44, 22, ID_EA);
    mkp("BUTTON", "Set", 0, 266, y, 56, 22, ID_APPLY);
    y += 30;
    mkp("STATIC", "Weapons of this room (on the green spots, in order)", 0, 8, y, 314, 16, -1);
    y += 16;
    mkp("LISTBOX", "", LBS_NOTIFY | WS_VSCROLL, 8, y, 314, 66, ID_ITEMS);
    y += 68;
    y += 4;
    mkp("STATIC", "Random", 0, 8, y, 100, 16, -1);
    y += 16;
    mkp("BUTTON", "Furniture (room)", 0, 8, y, 102, 26, ID_RFURN);
    mkp("BUTTON", "Items (level)", 0, 114, y, 96, 26, ID_RITEMS);
    mkp("BUTTON", "Whole level", 0, 214, y, 108, 26, ID_RLEVEL);
    y += 34;
    mkp("BUTTON", "Room walls", BS_AUTOCHECKBOX, 8, y, 90, 20, ID_WALLS);
    mkp("BUTTON", "Floor grid", BS_AUTOCHECKBOX, 104, y, 90, 20, ID_GRID);
    mkp("BUTTON", "Top view", BS_AUTOCHECKBOX, 200, y, 90, 20, ID_TOP);
    SendMessageA(g_ctl[ID_WALLS], BM_SETCHECK, BST_CHECKED, 0);
    y += 26;
    mkp("BUTTON", "Doors", BS_AUTOCHECKBOX, 8, y + 2, 70, 20, ID_DOORS);
    mkp("BUTTON", "Link from here", 0, 80, y, 82, 24, ID_DFROM);
    mkp("BUTTON", "Link here", 0, 164, y, 76, 24, ID_DHERE);
    mkp("BUTTON", "Delete door", 0, 242, y, 80, 24, ID_DDEL);
    y += 28;
    mkp("BUTTON", "Go to its room", 0, 80, y, 242, 24, ID_DGO);
    y += 28;
    mkp("STATIC", "Start", 0, 8, y + 4, 70, 16, -1);
    mkp("BUTTON", "Jerry", BS_AUTOCHECKBOX | BS_PUSHLIKE, 80, y, 82, 24, ID_SJERRY);
    mkp("BUTTON", "Tom", BS_AUTOCHECKBOX | BS_PUSHLIKE, 164, y, 76, 24, ID_STOM);
    y += 28;
    mkp("BUTTON", "Route", BS_AUTOCHECKBOX, 8, y + 2, 70, 20, ID_ROUTE);
    mkp("BUTTON", "Automatic", 0, 80, y, 82, 24, ID_RAUTO);
    mkp("BUTTON", "Undo point", 0, 164, y, 76, 24, ID_RBACK);
    mkp("BUTTON", "Delete route", 0, 242, y, 80, 24, ID_RCLEAR);
    y += 30;
    mkp("STATIC", "Language", 0, 8, y + 3, 90, 18, -1);
    mkp("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 104, y, 120, 200, ID_LANG);
    for (int i = 0; i < 7; ++i) SendMessageA(g_ctl[ID_LANG], CB_ADDSTRING, 0, (LPARAM)kLangName[i]);
    SendMessageA(g_ctl[ID_LANG], CB_SETCURSEL, (WPARAM)g_lang, 0);
    y += 28;
    mkp("STATIC",
        "Add: drag furniture or a weapon from the right into the room.\n"
        "Delete: drag it back onto the red bar. Weapons go on the\n"
        "green spots; drag one onto another spot to swap them.\n"
        "Right drag: turn the view. Middle drag: move it. Wheel: zoom.\n"
        "Floor grid: blue doors, red blocked cells.\n"
        "Doors: click cells, Link from here, other room, Link here.\n"
        "Route: where the vacuum cleaner or mower drives; click points.",
        0, 8, y, 314, 136, -1);
}

static int edit_int(int id) {
    char b[32];
    GetWindowTextA(g_ctl[id], b, sizeof b);
    return atoi(b);
}

static LRESULT CALLBACK main_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE: if (g_gl) layout(); return 0;
    case WM_CLOSE:
        if (g_dirty && MessageBoxA(h, T("Quit without saving?"), "tjedit", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
        DestroyWindow(h);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wp), code = HIWORD(wp);
        Room* rm = &L->room[g_room];
        char err[512];
        if (id == ID_LANG && code == CBN_SELCHANGE) {
            set_lang((int)SendMessageA(g_ctl[ID_LANG], CB_GETCURSEL, 0, 0));
            SetFocus(g_gl);
            return 0;
        }
        if (id == ID_LEVEL && code == CBN_SELCHANGE) {
            const int n = (int)SendMessageA(g_ctl[ID_LEVEL], CB_GETCURSEL, 0, 0) + 1;
            if (g_dirty && MessageBoxA(h, T("Load another level without saving?"), "tjedit", MB_YESNO) != IDYES) {
                SendMessageA(g_ctl[ID_LEVEL], CB_SETCURSEL, (WPARAM)(g_level - 1), 0);
                return 0;
            }
            load_level(n);
        } else if (id == ID_ROOMS && code == LBN_SELCHANGE) {
            g_room = (int)SendMessageA(g_ctl[ID_ROOMS], LB_GETCURSEL, 0, 0);
            g_sel = -1;
            g_psel = -1;
            g_panx = g_panz = 0;
            fill_lists();
        } else if (id == ID_OBJS && code == LBN_SELCHANGE) {
            select_obj((int)SendMessageA(g_ctl[ID_OBJS], LB_GETCURSEL, 0, 0));
        } else if (id == ID_ADD || id == ID_CHANGE) {
            char name[32];
            const int k = (int)SendMessageA(g_ctl[ID_MODEL], CB_GETCURSEL, 0, 0);
            if (k < 0) return 0;
            SendMessageA(g_ctl[ID_MODEL], CB_GETLBTEXT, (WPARAM)k, (LPARAM)name);
            if (id == ID_ADD) {
                if (rm->nobj == MAX_OBJS) return 0;
                undo_push();
                Obj* o = &rm->obj[rm->nobj++];
                memset(o, 0, sizeof *o);
                snprintf(o->name, sizeof o->name, "%s", name);
                o->x = (int)g_panx;
                o->z = (int)g_panz;
                g_sel = rm->nobj - 1;
            } else if (g_sel >= 0) {
                undo_push();
                snprintf(rm->obj[g_sel].name, sizeof rm->obj[g_sel].name, "%s", name);
            }
            fill_lists();
        } else if (id == ID_DEL && g_sel > 0) {
            undo_push();
            delete_obj(rm, g_sel);
            g_sel = -1;
            fill_lists();
        } else if (id == ID_WIDER || id == ID_DEEPER) {
            const int s = GetKeyState(VK_SHIFT) < 0 ? -1 : 1;   /* Shift: smaller */
            const int own = room_own(rm);
            undo_push();
            if (room_resize(L, g_room, id == ID_WIDER ? (own ? 1 : 2) * s : 0, id == ID_DEEPER ? (own ? 1 : 2) * s : 0)) {
                pieces_block(L);
                if (own) status("Room now %d x %d tiles: walls and doors went along (Shift: smaller)", rm->w, rm->d);
                else status("Room now %d x %d tiles. The game's own walls stay where they were: close the new floor with "
                       "pieces (Pieces tab). Needs the game option \"Open house\" off.", rm->w, rm->d);
            } else {
                free(g_undo[--g_nundo]);
                status(s < 0 ? "Something stands where the room would end" : "Cannot grow this room any more");
            }
            fill_lists();
        } else if (id == ID_DUP && g_sel > 0 && rm->nobj < MAX_OBJS) {
            undo_push();
            rm->obj[rm->nobj] = rm->obj[g_sel];
            rm->obj[rm->nobj].x += TILE;
            g_sel = rm->nobj++;
            const int blocked = obj_claim(rm, g_sel);
            fill_lists();
            if (!blocked) status("Copied as decoration: no free floor there, characters walk through it");
        } else if (id == ID_APPLY && g_sel >= 0) {
            Obj* o = &rm->obj[g_sel];
            move_sel(edit_int(ID_EX) - o->x, edit_int(ID_EY) - o->y, edit_int(ID_EZ) - o->z, edit_int(ID_EA) - o->a);
        } else if (id == ID_IADD || id == ID_ISET || id == ID_IDEL) {
            char b[16];
            const int k = (int)SendMessageA(g_ctl[ID_ITYPE], CB_GETCURSEL, 0, 0);
            const int li = (int)SendMessageA(g_ctl[ID_ITEMS], LB_GETCURSEL, 0, 0);
            const int it = li >= 0 ? (int)SendMessageA(g_ctl[ID_ITEMS], LB_GETITEMDATA, (WPARAM)li, 0) : -1;
            int type = 0;
            if (k >= 0) { SendMessageA(g_ctl[ID_ITYPE], CB_GETLBTEXT, (WPARAM)k, (LPARAM)b); type = atoi(b); }
            if (id == ID_IADD && k >= 0 && L->nitems < MAX_ITEMS) {
                undo_push();
                L->item[L->nitems++] = (Item){rm->kind, type, type == 70 ? 5 : 1};
            } else if (id == ID_ISET && k >= 0 && it >= 0) {
                undo_push();
                L->item[it].type = type;
            } else if (id == ID_IDEL && it >= 0) {
                undo_push();
                memmove(&L->item[it], &L->item[it + 1], sizeof(Item) * (size_t)(L->nitems - it - 1));
                --L->nitems;
            }
            fill_lists();
        } else if (id == ID_RFURN) {
            undo_push();
            random_furniture(rm);
            fill_lists();
        } else if (id == ID_RITEMS) {
            undo_push();
            random_items(L);
            fill_lists();
        } else if (id == ID_RLEVEL) {
            random_level();
        } else if (id == ID_DOORS) {
            g_doors = SendMessageA(g_ctl[ID_DOORS], BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (g_doors) status("Doors: click floor cells to pick them; a door picks all its cells");
            InvalidateRect(g_gl, NULL, FALSE);
            SetFocus(g_gl);
        } else if (id == ID_DFROM || id == ID_DHERE || id == ID_DDEL || id == ID_DGO) {
            door_command(id);
            SetFocus(g_gl);
        } else if (id == ID_WALLS || id == ID_GRID || id == ID_TOP) {
            g_walls = SendMessageA(g_ctl[ID_WALLS], BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_grid = SendMessageA(g_ctl[ID_GRID], BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_top = SendMessageA(g_ctl[ID_TOP], BM_GETCHECK, 0, 0) == BST_CHECKED;
        } else if (id == ID_SJERRY || id == ID_STOM) {
            g_start = SendMessageA(g_ctl[id], BM_GETCHECK, 0, 0) == BST_CHECKED ? id == ID_STOM ? 2 : 1 : 0;
            SendMessageA(g_ctl[id == ID_STOM ? ID_SJERRY : ID_STOM], BM_SETCHECK, BST_UNCHECKED, 0);
            if (g_start) status("Start: click the floor where %s may start; click a mark again to take it away", id == ID_STOM ? "Tom" : "Jerry");
            InvalidateRect(g_gl, NULL, FALSE);
            SetFocus(g_gl);
        } else if (id == ID_ROUTE) {
            g_route = SendMessageA(g_ctl[ID_ROUTE], BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_rpt = -1;
            if (g_route) status("Route: click the floor to add points; once set off, the machine drives along them");
            SetFocus(g_gl);
        } else if (id == ID_RAUTO || id == ID_RBACK || id == ID_RCLEAR) {
            int16_t pt[MAX_ROUTE][2];
            const int n = route_get(rm, pt);
            undo_push();
            if (id == ID_RAUTO) {
                const int k = route_auto(rm);
                if (k) status("Route made round the furniture: %d points", k);
                else status("No free floor for a route here");
            } else if (id == ID_RBACK && n) {
                if (g_rpt >= 0 && g_rpt < n) memmove(pt[g_rpt], pt[g_rpt + 1 < n ? g_rpt + 1 : g_rpt], sizeof pt[0] * (size_t)(n - g_rpt - 1));
                route_set(rm, pt, n - 1);
                status("Route: %d points", n - 1);
            } else if (id == ID_RCLEAR) {
                route_set(rm, pt, 0);
                status(route_machine(rm) >= 0 ? "Route deleted: draw another, or saving makes one by itself" : "Route deleted");
            }
            g_rpt = -1;
            SetFocus(g_gl);
        } else if (id == ID_RADD) {
            int kind, w, d, tiny;
            if (room_dialog(&kind, &w, &d, &tiny)) {
                undo_push();
                if (tiny >= 0 ? tiny_room_new(L, kind, tiny) : room_new(L, kind, w, d)) {
                    g_room = L->nrooms - 1;
                    g_sel = g_psel = -1;
                    g_panx = g_panz = 0;
                    fill_lists();
                    status("New room: turn on Doors to link it to another, then drag furniture in");
                }
            }
        } else if (id == ID_TINY) {
            tiny_dialog();
        } else if (id == ID_RDEL) {
            if (rm->kind == 2) MessageBoxA(h, T("The living room has to stay: every game starts there."), "tjedit", MB_ICONINFORMATION);
            else if (L->nrooms > 1) {
                undo_push();
                room_remove(L, g_room);
                g_room = 0;
                g_sel = g_psel = g_dsel_room = g_dfrom_room = -1;
                fill_lists();
                status("Room deleted with its doors (Undo brings it back)");
            }
        } else if (id == ID_SAVE) {
            const int made = routes_ensure(L);
            int alone = -1;
            for (int r = 0; r < L->nrooms && L->nrooms > 1 && alone < 0; ++r) {
                Door dr[1];
                if (!room_doors(&L->room[r], dr, 1)) alone = r;
            }
            if (level_save(L, g_level, err, sizeof err)) {
                g_dirty = 0;
                fill_lists();
                if (alone >= 0) status("Saved, but room %d has no door: no one can get there", alone);
                else if (made) status("Saved. A route was made for the vacuum cleaner or mower: see Route");
                else status("Saved %s.txt and ITEMS.txt: start the level in the game to play it", lvl_name(g_level));
            } else MessageBoxA(h, err, "tjedit", MB_ICONWARNING);
        } else if (id == ID_NEWLEVEL || id == ID_ZERO) {
            /* a level of one's own in its own folder: what is on screen, or an
             * empty living room (every game starts in the living room) */
            char name[32], p[MAX_PATH + 64], q2[MAX_PATH + 64];
            GetWindowTextA(g_ctl[ID_NEWNAME], name, sizeof name);
            int ok = name[0] != 0, k;
            for (const char* q = name; *q; ++q) ok &= isalnum((unsigned char)*q) || *q == '_' || *q == '-';
            if (sscanf(name, "LEVEL%d", &k) == 1) ok = 0;
            for (int i = 1; i <= g_nlevels; ++i) ok &= _stricmp(name, lvl_name(i)) != 0;
            if (!ok || g_nlevels >= 98) {
                MessageBoxA(h, T("Write a name of its own for the new level: letters and digits, no spaces."), "tjedit", MB_ICONINFORMATION);
                SetFocus(g_ctl[ID_NEWNAME]);
                return 0;
            }
            if (id == ID_ZERO && g_dirty && MessageBoxA(h, T("Load another level without saving?"), "tjedit", MB_YESNO) != IDYES) return 0;
            Page pg;
            page_read(lvl_name(g_level), &pg);      /* the opponent as in the level it comes from */
            if (g_level <= 15) pg.like = g_level;
            static Level fresh;
            const Level* from = L;
            if (id == ID_ZERO) {
                memset(&fresh, 0, sizeof fresh);
                room_new(&fresh, 2, 24, 7);
                from = &fresh;
                pg.like = 1;
            } else routes_ensure(L);
            snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/%s", g_data, name);
            CreateDirectoryA(p, NULL);
            snprintf(g_lvname[++g_nlevels], 32, "%s", name);
            if (!level_save(from, g_nlevels, err, sizeof err)) {
                --g_nlevels;
                MessageBoxA(h, err, "tjedit", MB_ICONWARNING);
                return 0;
            }
            if (id == ID_NEWLEVEL) {                /* the models in the folder of the level it comes from */
                WIN32_FIND_DATAA fd;
                level_path(p, sizeof p, lvl_name(g_level), "*.S3D");
                HANDLE ff = FindFirstFileA(p, &fd);
                if (ff != INVALID_HANDLE_VALUE) {
                    do {
                        level_path(p, sizeof p, lvl_name(g_level), fd.cFileName);
                        level_path(q2, sizeof q2, name, fd.cFileName);
                        CopyFileA(p, q2, TRUE);
                    } while (FindNextFileA(ff, &fd));
                    FindClose(ff);
                }
            }
            SendMessageA(g_ctl[ID_LEVEL], CB_ADDSTRING, 0, (LPARAM)name);
            SetWindowTextA(g_ctl[ID_NEWNAME], "");
            if (id == ID_ZERO) { g_yaw = 0; g_pitch = 18; g_dist = 1500; g_top = 0; SendMessageA(g_ctl[ID_TOP], BM_SETCHECK, 0, 0); }
            load_level(g_nlevels);
            snprintf(pg.line[0], sizeof pg.line[0], "%.16s", name);
            pg.line[1][0] = 0;
            for (char* c = pg.line[0]; *c; ++c) if (*c == '_') *c = ' ';
            page_write(name, &pg);
            Pic shot = view_shot();
            cover_write(name, &shot);
            free(shot.rgb);
            status("New level %s: in the game's book after page 15. Cover changes its name and picture", name);
        } else if (id == ID_COVER && g_level > 15) {
            cover_dialog(lvl_name(g_level));
        } else if (id == ID_PAGE && code == CBN_SELCHANGE && g_level > 15) {
            int pg = (int)SendMessageA(g_ctl[ID_PAGE], CB_GETCURSEL, 0, 0);
            if (pg == 16) pg = -1;
            book_set(lvl_name(g_level), pg);
            if (pg > 0) status("%s is now level %d in the game's book (LEVELS/BOOK.txt)", lvl_name(g_level), pg);
            else if (!pg) status("%s now follows the 15 originals in the game's book (L1 goes there)", lvl_name(g_level));
            else status("%s is in no page of the game's book now", lvl_name(g_level));
            SetFocus(g_gl);
        } else if (id == ID_RELOAD) {
            load_level(g_level);
        } else if (id == ID_UNDO && g_nundo) {
            g_hits_room = -1;
            memcpy(L, g_undo[--g_nundo], sizeof *L);
            free(g_undo[g_nundo]);
            if (g_psel >= L->npieces) g_psel = -1;
            fill_lists();
        }
        InvalidateRect(g_gl, NULL, FALSE);
        /* Give the keys back to the 3D view after a button or a pick in a
         * list. Never on the focus notification a list sends when clicked
         * (LBN_SETFOCUS): taking the focus away there made the list drop
         * the click, so rooms could not be picked. Lists get it back once
         * the click is done (posted). */
        if (id != ID_LEVEL && id != ID_ITYPE && id != ID_MODEL && id < ID_EX) {
            if (id == ID_ROOMS || id == ID_OBJS || id == ID_ITEMS) {
                if (code == LBN_SELCHANGE) PostMessageA(h, WM_APP, 0, 0);
            } else if (code == BN_CLICKED) SetFocus(g_gl);
        }
        return 0;
    }
    case WM_APP:
        if (!(GetKeyState(VK_LBUTTON) & 0x8000)) SetFocus(g_gl);
        else PostMessageA(h, WM_APP, 0, 0);
        return 0;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

static int find_data(const char* arg) {
    const char* cands[] = {arg, "tj_data", "../tj_data", "../../tj_data", "../../../tj_data"};
    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, sizeof exe);
    char* sl = strrchr(exe, '\\');
    if (sl) *sl = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < sizeof cands / sizeof *cands; ++i) {
            if (!cands[i] || !cands[i][0]) continue;
            char p[MAX_PATH], t[MAX_PATH];
            if (pass) snprintf(p, sizeof p, "%s/%s", exe, cands[i]);
            else snprintf(p, sizeof p, "%s", cands[i]);
            snprintf(t, sizeof t, "%s/RESOURCE/LEVELS", p);
            if (GetFileAttributesA(t) != INVALID_FILE_ATTRIBUTES) { snprintf(g_data, sizeof g_data, "%s", p); return 1; }
        }
    return 0;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev;
    char arg[MAX_PATH] = "";
    load_lang();
    char bake_name[32];
    int bake_level = 0;   /* --bake N|NAME: rebuild the level's pieces (cut, blocked cells), save, quit */
    if (cmd && !strncmp(cmd, "--bake ", 7)) {
        snprintf(bake_name, sizeof bake_name, "%.31s", cmd + 7);
        if (strchr(bake_name, ' ')) *strchr(bake_name, ' ') = 0;
        bake_level = 1;
        cmd = strchr(cmd + 7, ' ');
        if (cmd) ++cmd;
    }
    char* tiny = NULL;    /* --import-tiny IMAGE: the models of the Tiny Toon disc, then quit */
    if (cmd && !strncmp(cmd, "--import-tiny ", 14)) {
        tiny = cmd + 14;
        if (*tiny == '"') ++tiny;
        if (strchr(tiny, '"')) *strchr(tiny, '"') = 0;
        cmd = NULL;
    }
    if (cmd && *cmd) {
        snprintf(arg, sizeof arg, "%s", cmd[0] == '"' ? cmd + 1 : cmd);
        char* q = strchr(arg, '"');
        if (q) *q = 0;
    }
    if (!find_data(arg)) {
        MessageBoxA(NULL, T("tj_data not found. Usage: tjedit.exe <path to tj_data>"), "tjedit", MB_ICONERROR);
        return 1;
    }
    g_rng = (uint32_t)time(NULL) * 2654435761u | 1u;
    L = (Level*)calloc(1, sizeof *L);
    list_models();
    scan_levels();
    if (tiny) {
        char msg[512];
        const int n = tiny_import(tiny, msg, sizeof msg);
        printf("%s\n", msg);
        return !n;
    }
    if (bake_level) {
        char err[512];
        bake_level = atoi(bake_name);
        for (int i = 16; i <= g_nlevels; ++i)
            if (!_stricmp(bake_name, lvl_name(i))) bake_level = i;
        if (!level_load(L, bake_level, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
        snprintf(g_lvl_dir, sizeof g_lvl_dir, "%s", lvl_name(bake_level));
        pieces_block(L);
        routes_ensure(L);
        if (!level_save(L, bake_level, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
        printf("%s: %d pieces, %d triangles, %d wall cells left open (doors)\n", lvl_name(bake_level), L->npieces, g_ntri, g_wall_gaps);
        return 0;
    }
    InitCommonControls();
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = main_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "tjedit";
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassA(&wc);
    wc.lpfnWndProc = gl_proc;
    wc.lpszClassName = "tjedit_gl";
    wc.hbrBackground = NULL;
    wc.style = CS_OWNDC;
    RegisterClassA(&wc);
    g_main = CreateWindowA("tjedit", T("tjedit - Tom and Jerry in House Trap level editor"), WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT, CW_USEDEFAULT, 1600, 900, NULL, NULL, inst, NULL);
    g_gl = CreateWindowA("tjedit_gl", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 100, 100, g_main, NULL, inst, NULL);
    g_dc = GetDC(g_gl);
    PIXELFORMATDESCRIPTOR pfd;
    memset(&pfd, 0, sizeof pfd);
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    SetPixelFormat(g_dc, ChoosePixelFormat(g_dc, &pfd), &pfd);
    wglMakeCurrent(g_dc, wglCreateContext(g_dc));
    SelectObject(g_dc, GetStockObject(DEFAULT_GUI_FONT));
    g_font = glGenLists(256);
    wglUseFontBitmapsA(g_dc, 0, 256, g_font);
    load_vram();
    load_floors();
    load_item_models();
    mk("STATIC", "", SS_LEFTNOWORDWRAP, 0, 0, 100, 18, ID_STATUS);
    build_panel();
    collect_item_types();
    layout();
    ShowWindow(g_main, show);
    load_level(1);
    SetFocus(g_gl);
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        if (m.message == WM_KEYDOWN && (m.wParam == VK_TAB) && m.hwnd != g_gl && GetParent(m.hwnd) == g_main) {
            SetFocus(g_gl);
            continue;
        }
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    return 0;
}
