/* Tom and Jerry in House Trap - level files (.WEC) as readable text.
 *
 * Layout of a .WEC (little endian), as the game's parser (GAME.OVL
 * 0x80040088) and its users read it:
 *   u32 offsets[rooms + 1]      room sections, then the model-name table
 *   room: u16 width, u16 depth  floor grid, in tiles
 *         u8 objects, u8 kind   object count; which room of the house (0-14)
 *         u16 grid              offset of the grid from the room (8 + 12 * objects)
 *         objects[]             u16 model (index into the name table), s16 x, y, z, a, b
 *         grid[depth][width]    8 bytes a cell: u16 flags + 3 x u16; with flags bit 0
 *                               the u16 at +4 is an offset from the cell itself to a
 *                               record in the data after the grid (so the grid and its
 *                               data can move together)
 *         data                  the records the cells point to
 *   names: u32 offset[models] (from the file start), then the names, NUL-terminated,
 *          then whatever followed them in the original (kept as "tail")
 * The text form round-trips exactly: wec_to_text + wec_from_text give back the
 * same bytes (checked before a text file is written). */

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tomjerry_levels.h"

typedef struct {
    char* p;
    size_t n, cap;
} Buf;

static int buf_put(Buf* b, const void* s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 4096;
        while (cap < b->n + n + 1) cap *= 2;
        char* p = (char*)realloc(b->p, cap);
        if (!p) return 0;
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
    return 1;
}

static int buf_printf(Buf* b, const char* fmt, ...) {
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof tmp) return 0;
    return buf_put(b, tmp, (size_t)n);
}

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }

#define MAX_MODELS 4096

/* object (model slot) limit of a level: the game's slot table holds 239;
 * the big-memory feature moves it to the 8 MB RAM with 4096 */
int tj_level_slots = 239;
#define MAX_ROOMS 32

/* A model's label in the text: a name listed twice gets ":2", ":3"... */
static void model_label(const char* const* names, int i, char* out, size_t cap) {
    int seen = 0;
    for (int k = 0; k <= i; ++k)
        if (!strcmp(names[k], names[i])) ++seen;
    if (seen > 1) snprintf(out, cap, "%s:%d", names[i], seen);
    else snprintf(out, cap, "%s", names[i]);
}

int tj_wec_to_text(const uint8_t* d, uint32_t size, const char* title, char** text) {
    *text = NULL;
    if (size < 8) return 0;
    const uint32_t first = rd32(d);
    if (first < 8 || (first & 3) || first > size) return 0;
    const uint32_t rooms = (first - 4) / 4;
    if (rooms > MAX_ROOMS) return 0;
    uint32_t offs[MAX_ROOMS + 1];
    for (uint32_t r = 0; r <= rooms; ++r) {
        offs[r] = rd32(d + 4 * r);
        if (offs[r] > size || (r && offs[r] < offs[r - 1])) return 0;
    }
    /* model names */
    const uint32_t names_at = offs[rooms];
    if (names_at + 4 > size) return 0;
    const uint32_t first_name = rd32(d + names_at);
    if (first_name < names_at || first_name > size || (first_name - names_at) % 4) return 0;
    const uint32_t models = (first_name - names_at) / 4;
    if (!models || models > MAX_MODELS) return 0;
    const char* names[MAX_MODELS];
    uint32_t names_end = 0;
    for (uint32_t i = 0; i < models; ++i) {
        const uint32_t o = rd32(d + names_at + 4 * i);
        if (o >= size || !memchr(d + o, 0, size - o)) return 0;
        names[i] = (const char*)d + o;
        for (const char* c = names[i]; *c; ++c)
            if (!isgraph((unsigned char)*c) || *c == ':' || *c == '#') return 0;
        const uint32_t e = o + (uint32_t)strlen(names[i]) + 1;
        if (e > names_end) names_end = e;
    }

    Buf b = {0};
    int ok = 1;
    ok &= buf_printf(&b, "# Tom and Jerry in House Trap - level %s\n", title);
    static const char kHelp[] =
        "# The game builds this level from this file at every start (the instant\n"
        "# loading plugin, plugins/tomjerry_disc_files.c). Lines starting with #\n"
        "# are comments. Delete the file to get the original level back.\n"
        "#\n"
        "# model NAME                  a model the rooms use (GRAPHICS\\GAME\\NAME.S3D;\n"
        "#                             a name listed twice is NAME:2)\n"
        "# room KIND                   a room of the house (0-14), then:\n"
        "#   size WIDTH DEPTH          its floor grid, in tiles\n"
        "#   object MODEL X Y Z A B    a model placed in the room; the first is the room\n"
        "#                             itself. A looks like the angle in degrees\n"
        "#   row CELL CELL ...         one line per row of the floor grid; \".\" = empty,\n"
        "#                             else four hex words flags:a:b:c (flags 0080 =\n"
        "#                             blocked; with flags bit 0, b is the offset from\n"
        "#                             the cell to its record in the data)\n"
        "#   data HEX ...              the records door cells point to\n"
        "#\n"
        "# Objects can be moved, changed, added or removed; a model must be one of the\n"
        "# game's models (GRAPHICS\\GAME\\*.S3D in the extracted files).\n\n";
    ok &= buf_put(&b, kHelp, sizeof kHelp - 1);
    char label[64];
    for (uint32_t i = 0; i < models; ++i) {
        model_label(names, (int)i, label, sizeof label);
        ok &= buf_printf(&b, "model %s\n", label);
    }
    for (uint32_t r = 0; r < rooms && ok; ++r) {
        const uint32_t a = offs[r], end = offs[r + 1];
        if (a + 8 > end) { ok = 0; break; }
        const uint32_t w = rd16(d + a), dp = rd16(d + a + 2), cnt = d[a + 4], kind = d[a + 5];
        const uint32_t grid = rd16(d + a + 6);
        if (grid != 8 + 12 * cnt || a + grid + 8 * w * dp > end) { ok = 0; break; }
        ok &= buf_printf(&b, "\nroom %u\nsize %u %u\n", kind, w, dp);
        for (uint32_t i = 0; i < cnt; ++i) {
            const uint8_t* o = d + a + 8 + 12 * i;
            const uint32_t m = rd16(o);
            if (m >= models) { ok = 0; break; }
            model_label(names, (int)m, label, sizeof label);
            ok &= buf_printf(&b, "object %s %d %d %d %d %d\n", label, (int16_t)rd16(o + 2),
                             (int16_t)rd16(o + 4), (int16_t)rd16(o + 6), (int16_t)rd16(o + 8),
                             (int16_t)rd16(o + 10));
        }
        const uint8_t* g = d + a + grid;
        for (uint32_t y = 0; y < dp && ok; ++y) {
            ok &= buf_put(&b, "row", 3);
            for (uint32_t x = 0; x < w; ++x) {
                const uint8_t* c = g + 8 * (y * w + x);
                if (!rd32(c) && !rd32(c + 4)) ok &= buf_put(&b, " .", 2);
                else ok &= buf_printf(&b, " %04x:%04x:%04x:%04x", rd16(c), rd16(c + 2),
                                      rd16(c + 4), rd16(c + 6));
            }
            ok &= buf_put(&b, "\n", 1);
        }
        for (uint32_t k = a + grid + 8 * w * dp; k < end && ok; k += 32) {
            ok &= buf_put(&b, "data ", 5);
            for (uint32_t i = k; i < end && i < k + 32; ++i) ok &= buf_printf(&b, "%02x", d[i]);
            ok &= buf_put(&b, "\n", 1);
        }
    }
    if (ok && names_end < size) {
        ok &= buf_put(&b, "\ntail ", 6);
        for (uint32_t i = names_end; i < size; ++i) ok &= buf_printf(&b, "%02x", d[i]);
        ok &= buf_put(&b, "\n", 1);
    }
    if (!ok) { free(b.p); return 0; }
    *text = b.p;
    return 1;
}

/* ---- text -> .WEC ------------------------------------------------------- */

typedef struct {
    uint32_t kind, w, d;
    int has_size;
    Buf objs;    /* 12-byte records */
    Buf cells;   /* 8-byte records */
    Buf data;
} Room;

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int put16(Buf* b, uint32_t v) {
    uint8_t x[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    return buf_put(b, x, 2);
}
static int put32(Buf* b, uint32_t v) {
    uint8_t x[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    return buf_put(b, x, 4);
}

static int parse_int(const char* s, long lo, long hi, long* out) {
    char* e;
    long v = strtol(s, &e, 10);
    if (!*s || *e || v < lo || v > hi) return 0;
    *out = v;
    return 1;
}

static int add_hex(Buf* b, const char* s) {
    for (; *s; s += 2) {
        int h = hexval(s[0]), l = s[1] ? hexval(s[1]) : -1;
        if (h < 0 || l < 0) return 0;
        uint8_t v = (uint8_t)(h << 4 | l);
        if (!buf_put(b, &v, 1)) return 0;
    }
    return 1;
}

int tj_wec_from_text(const char* text, uint8_t** out, uint32_t* out_size, char* err,
                     size_t errcap) {
    *out = NULL;
    *out_size = 0;
    char* names[MAX_MODELS];
    int models = 0;
    Room rooms[MAX_ROOMS];
    int nrooms = 0;
    Buf tail = {0};
    memset(rooms, 0, sizeof rooms);
    int line_no = 0, ok = 1;
    const char* p = text;
    char line[4096];
    char msg[200] = "";
    while (*p && ok) {
        const char* e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        ++line_no;
        if (n >= sizeof line) { snprintf(msg, sizeof msg, "line too long"); ok = 0; break; }
        memcpy(line, p, n);
        line[n] = 0;
        p = e ? e + 1 : p + n;
        char* hash = strchr(line, '#');
        if (hash) *hash = 0;
        char* tok[64];
        int nt = 0;
        for (char* s = strtok(line, " \t\r"); s && nt < 64; s = strtok(NULL, " \t\r")) tok[nt++] = s;
        if (!nt) continue;
        Room* rm = nrooms ? &rooms[nrooms - 1] : NULL;
        if (!strcmp(tok[0], "model") && nt == 2) {
            if (models == MAX_MODELS || strlen(tok[1]) > 31) { snprintf(msg, sizeof msg, "too many models"); ok = 0; break; }
            names[models++] = strdup(tok[1]);
        } else if (!strcmp(tok[0], "room") && nt == 2) {
            long v;
            if (nrooms == MAX_ROOMS || !parse_int(tok[1], 0, 255, &v)) { snprintf(msg, sizeof msg, "bad room"); ok = 0; break; }
            rooms[nrooms++].kind = (uint32_t)v;
        } else if (!strcmp(tok[0], "size") && nt == 3 && rm) {
            long w, d;
            if (!parse_int(tok[1], 1, 255, &w) || !parse_int(tok[2], 1, 255, &d)) { snprintf(msg, sizeof msg, "bad size"); ok = 0; break; }
            rm->w = (uint32_t)w;
            rm->d = (uint32_t)d;
            rm->has_size = 1;
        } else if (!strcmp(tok[0], "object") && nt == 7 && rm) {
            int m = -1;
            for (int i = 0; i < models; ++i)
                if (!strcmp(names[i], tok[1])) m = i;
            if (m < 0) {   /* a model not listed yet: added to the list */
                if (models == MAX_MODELS || strlen(tok[1]) > 31 || strchr(tok[1], ':')) { snprintf(msg, sizeof msg, "unknown model %s", tok[1]); ok = 0; break; }
                names[models] = strdup(tok[1]);
                m = models++;
            }
            ok &= put16(&rm->objs, (uint32_t)m);
            for (int i = 2; i < 7 && ok; ++i) {
                long v;
                if (!parse_int(tok[i], -32768, 32767, &v)) { snprintf(msg, sizeof msg, "bad number %s", tok[i]); ok = 0; break; }
                ok &= put16(&rm->objs, (uint32_t)v & 0xFFFFu);
            }
        } else if (!strcmp(tok[0], "row") && rm) {
            for (int i = 1; i < nt && ok; ++i) {
                if (!strcmp(tok[i], ".")) { ok &= put32(&rm->cells, 0) && put32(&rm->cells, 0); continue; }
                unsigned h[4];
                char c;
                if (sscanf(tok[i], "%4x:%4x:%4x:%4x%c", &h[0], &h[1], &h[2], &h[3], &c) != 4) { snprintf(msg, sizeof msg, "bad cell %s", tok[i]); ok = 0; break; }
                for (int k = 0; k < 4; ++k) ok &= put16(&rm->cells, h[k]);
            }
        } else if (!strcmp(tok[0], "data") && rm) {
            for (int i = 1; i < nt && ok; ++i)
                if (!add_hex(&rm->data, tok[i])) { snprintf(msg, sizeof msg, "bad data"); ok = 0; }
        } else if (!strcmp(tok[0], "tail")) {
            for (int i = 1; i < nt && ok; ++i)
                if (!add_hex(&tail, tok[i])) { snprintf(msg, sizeof msg, "bad tail"); ok = 0; }
        } else {
            snprintf(msg, sizeof msg, "unknown line \"%s\"", tok[0]);
            ok = 0;
        }
    }
    /* model labels NAME:k are the k-th listing of NAME: the file stores the name */
    for (int i = 0; i < models; ++i) {
        char* c = strchr(names[i], ':');
        if (c) *c = 0;
    }
    if (ok && (!nrooms || !models)) { snprintf(msg, sizeof msg, "no rooms or no models"); ok = 0; }
    if (ok && models > tj_level_slots) {
        snprintf(msg, sizeof msg, "%d objects, the game holds %d (turn on No PS1 memory limit)", models, tj_level_slots);
        ok = 0;
    }
    for (int r = 0; r < nrooms && ok; ++r) {
        Room* rm = &rooms[r];
        if (!rm->has_size || rm->cells.n != (size_t)8 * rm->w * rm->d) {
            snprintf(msg, sizeof msg, "room %d: the rows do not match its size", r + 1);
            ok = 0;
        } else if (rm->objs.n / 12 > 255 || !rm->objs.n) {
            snprintf(msg, sizeof msg, "room %d: 1 to 255 objects", r + 1);
            ok = 0;
        }
    }
    Buf o = {0};
    if (ok) {
        uint32_t offs[MAX_ROOMS + 1];
        for (int i = 0; i <= nrooms; ++i) ok &= put32(&o, 0);
        for (int r = 0; r < nrooms && ok; ++r) {
            Room* rm = &rooms[r];
            while (o.n % 4) ok &= buf_put(&o, "", 1);
            offs[r] = (uint32_t)o.n;
            const uint32_t cnt = (uint32_t)(rm->objs.n / 12);
            ok &= put16(&o, rm->w) && put16(&o, rm->d);
            uint8_t cb[2] = {(uint8_t)cnt, (uint8_t)rm->kind};
            ok &= buf_put(&o, cb, 2) && put16(&o, 8 + 12 * cnt);
            ok &= buf_put(&o, rm->objs.p, rm->objs.n) && buf_put(&o, rm->cells.p, rm->cells.n);
            if (rm->data.n) ok &= buf_put(&o, rm->data.p, rm->data.n);
        }
        while (o.n % 4) ok &= buf_put(&o, "", 1);
        offs[nrooms] = (uint32_t)o.n;
        const size_t names_at = o.n;
        for (int i = 0; i < models; ++i) ok &= put32(&o, 0);
        for (int i = 0; i < models && ok; ++i) {
            const uint32_t at = (uint32_t)o.n;
            memcpy(o.p + names_at + 4 * i, &at, 4);
            ok &= buf_put(&o, names[i], strlen(names[i]) + 1);
        }
        if (tail.n) ok &= buf_put(&o, tail.p, tail.n);
        for (int i = 0; ok && i <= nrooms; ++i) memcpy(o.p + 4 * i, &offs[i], 4);
        if (!ok && !msg[0]) snprintf(msg, sizeof msg, "out of memory");
    }
    for (int i = 0; i < models; ++i) free(names[i]);
    for (int r = 0; r < nrooms; ++r) { free(rooms[r].objs.p); free(rooms[r].cells.p); free(rooms[r].data.p); }
    free(tail.p);
    if (!ok) {
        free(o.p);
        if (err) snprintf(err, errcap, "line %d: %s", line_no, msg);
        return 0;
    }
    *out = (uint8_t*)o.p;
    *out_size = (uint32_t)o.n;
    return 1;
}

/* ---- ALLROOMS --------------------------------------------------------------
 * The pre-release test level, made loadable: see tomjerry_levels.h and
 * docs/HIDDEN_CONTENT.md. */

typedef struct {
    const uint8_t* d;
    uint32_t size, rooms, names_at, name_count;
} Wec;

static int wec_open(Wec* w, const uint8_t* d, uint32_t size) {
    if (size < 8) return 0;
    const uint32_t first = rd32(d);
    if (first < 8 || first % 4 || first > size) return 0;
    w->d = d;
    w->size = size;
    w->rooms = (first - 4) / 4;
    w->names_at = rd32(d + 4 * w->rooms);
    if (w->names_at + 4 > size) return 0;
    const uint32_t first_name = rd32(d + w->names_at);
    if (first_name <= w->names_at || first_name > size) return 0;
    w->name_count = (first_name - w->names_at) / 4;
    return 1;
}

static const char* wec_name(const Wec* w, uint32_t i) {
    if (i >= w->name_count) return "";
    const uint32_t o = rd32(w->d + w->names_at + 4 * i);
    return o < w->size ? (const char*)w->d + o : "";
}

/* room r: header, objects of `obj` bytes, grid at +grid, ends at the next room */
typedef struct {
    uint32_t at, end, grid, w, d, count, kind;
} WRoom;

static int wec_room(const Wec* w, uint32_t r, WRoom* out) {
    out->at = rd32(w->d + 4 * r);
    out->end = rd32(w->d + 4 * (r + 1));
    if (out->at + 8 > out->end || out->end > w->size) return 0;
    const uint8_t* h = w->d + out->at;
    out->w = rd16(h);
    out->d = rd16(h + 2);
    out->count = h[4];
    out->kind = h[5];
    out->grid = rd16(h + 6);
    return out->at + out->grid + 8 * out->w * out->d <= out->end;
}

static uint32_t door_diff(const Wec* a, const WRoom* ra, const Wec* b, const WRoom* rb) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < ra->w * ra->d; ++i) {
        const int da = rd16(a->d + ra->at + ra->grid + 8 * i) & 1;
        const int db = rd16(b->d + rb->at + rb->grid + 8 * i) & 1;
        n += da != db;
    }
    return n;
}

int tj_allrooms_upgrade(const uint8_t* old, uint32_t old_size, const uint8_t* const* finals,
                        const uint32_t* final_sizes, int count, int (*exists)(const char* name),
                        uint8_t** wec, uint32_t* size, char* err, size_t errcap) {
    static const char* const kRename[][2] = {
        {"matress", "kmatress"}, {"fridge", "frimain"}, {"longunit", "units01"},
        {"trunkc", "trunkclo"}, {"studydsk", "studydes"},
    };
    Wec w;
    Buf b = {0};
    char** names = NULL;
    int ok = 0;
    if (!wec_open(&w, old, old_size) || w.rooms > 64) {
        snprintf(err, errcap, "ALLROOMS.WEC is not the level file we know");
        return 0;
    }
    names = (char**)calloc(w.name_count, sizeof *names);
    if (!names) return 0;
    for (uint32_t i = 0; i < w.name_count; ++i) names[i] = strdup(wec_name(&w, i));
    /* header: room offsets, filled in below */
    for (uint32_t i = 0; i <= w.rooms; ++i)
        if (!put32(&b, 0)) goto done;
    for (uint32_t r = 0; r < w.rooms; ++r) {
        WRoom room;
        if (!wec_room(&w, r, &room) || room.grid < 8 + 10 * room.count) {
            snprintf(err, errcap, "ALLROOMS room %u is damaged", r);
            goto done;
        }
        /* the final room it becomes */
        const Wec* best_w = NULL;
        WRoom best_r;
        Wec fw[16];
        uint32_t best = 0xFFFFFFFFu;
        for (int f = 0; f < count && f < 16; ++f) {
            if (!wec_open(&fw[f], finals[f], final_sizes[f])) continue;
            for (uint32_t k = 0; k < fw[f].rooms; ++k) {
                WRoom fr;
                if (!wec_room(&fw[f], k, &fr) || fr.kind != room.kind || fr.w != room.w ||
                    fr.d != room.d || !fr.count)
                    continue;
                const uint32_t diff = door_diff(&w, &room, &fw[f], &fr);
                if (diff < best) { best = diff; best_w = &fw[f]; best_r = fr; }
            }
        }
        if (!best_w) {
            snprintf(err, errcap, "no final room like ALLROOMS room %u (kind %u)", r, room.kind);
            goto done;
        }
        const uint32_t shell = rd16(old + room.at + 8);
        const char* final_shell = wec_name(best_w, rd16(best_w->d + best_r.at + 8));
        if (shell < w.name_count) {
            free(names[shell]);
            names[shell] = strdup(final_shell);
        }
        /* the room: header, 12-byte objects, grid with item spots, data */
        while (b.n % 4) if (!buf_put(&b, "", 1)) goto done;
        const uint32_t at = (uint32_t)b.n;
        memcpy(b.p + 4 * r, &at, 4);
        if (!put16(&b, room.w) || !put16(&b, room.d) || !buf_put(&b, &old[room.at + 4], 2) ||
            !put16(&b, 8 + 12 * room.count))
            goto done;
        for (uint32_t i = 0; i < room.count; ++i)
            if (!buf_put(&b, old + room.at + 8 + 10 * i, 10) || !put16(&b, 0)) goto done;
        for (uint32_t i = 0; i < room.w * room.d; ++i) {
            uint8_t cell[8];
            memcpy(cell, old + room.at + room.grid + 8 * i, 8);
            const uint8_t* fc = best_w->d + best_r.at + best_r.grid + 8 * i;
            static const uint8_t zero[8];
            if ((rd16(fc) & 4) && !(rd16(fc) & 1) && !memcmp(cell, zero, 8)) {
                cell[0] = fc[0];
                cell[1] = fc[1];
            }
            if (!buf_put(&b, cell, 8)) goto done;
        }
        const uint32_t data = room.at + room.grid + 8 * room.w * room.d;
        if (!buf_put(&b, old + data, room.end - data)) goto done;
    }
    while (b.n % 4) if (!buf_put(&b, "", 1)) goto done;
    {
        const uint32_t names_at = (uint32_t)b.n;
        memcpy(b.p + 4 * w.rooms, &names_at, 4);
        for (uint32_t i = 0; i < w.name_count; ++i)
            if (!put32(&b, 0)) goto done;
        for (uint32_t i = 0; i < w.name_count; ++i) {
            for (size_t k = 0; k < sizeof kRename / sizeof kRename[0]; ++k)
                if (!strcmp(names[i], kRename[k][0])) {
                    free(names[i]);
                    names[i] = strdup(kRename[k][1]);
                }
            if (exists && !exists(names[i])) {
                snprintf(err, errcap, "the game has no model \"%s\"", names[i]);
                goto done;
            }
            const uint32_t o = (uint32_t)b.n;
            memcpy(b.p + names_at + 4 * i, &o, 4);
            if (!buf_put(&b, names[i], strlen(names[i]) + 1)) goto done;
        }
        /* what follows the names in the old file */
        const uint32_t last = rd32(old + w.names_at + 4 * (w.name_count - 1));
        const uint8_t* e = memchr(old + last, 0, old_size - last);
        if (e && !buf_put(&b, e + 1, (size_t)(old + old_size - (e + 1)))) goto done;
    }
    *wec = (uint8_t*)b.p;
    *size = (uint32_t)b.n;
    b.p = NULL;
    ok = 1;
done:
    if (names)
        for (uint32_t i = 0; i < w.name_count; ++i) free(names[i]);
    free(names);
    free(b.p);
    return ok;
}

/* ---- Every door open -------------------------------------------------------
 * See tomjerry_levels.h and tools/res/openhouse.py (the same, in Python). */

static uint32_t door_diff_cells(const Wec* a, const WRoom* ra, const Wec* b, const WRoom* rb) {
    return door_diff(a, ra, b, rb);
}

/* the final room of this kind and size whose doors match ALLROOMS' room best */
static int best_final(const Wec* old, const WRoom* ar, const Wec* fw, int count, int* level,
                      WRoom* room) {
    uint32_t best = 0xFFFFFFFFu;
    for (int f = 0; f < count; ++f)
        for (uint32_t k = 0; k < fw[f].rooms; ++k) {
            WRoom fr;
            if (!wec_room(&fw[f], k, &fr) || fr.kind != ar->kind || fr.w != ar->w ||
                fr.d != ar->d || !fr.count)
                continue;
            const uint32_t diff = door_diff_cells(old, ar, &fw[f], &fr);
            if (diff < best) { best = diff; *level = f; *room = fr; }
        }
    return best != 0xFFFFFFFFu;
}

int tj_open_house(const uint8_t* old, uint32_t old_size, const uint8_t* base, uint32_t base_size,
                  const uint8_t* const* finals, const uint32_t* final_sizes, int count,
                  uint8_t** wec, uint32_t* size, char* err, size_t errcap) {
    Wec ow, bw, fw[16];
    Buf b = {0};
    static const char* names[MAX_MODELS];
    uint32_t name_count = 0;
    int ok = 0;
    if (count > 16) count = 16;
    if (!wec_open(&ow, old, old_size) || !wec_open(&bw, base, base_size) || ow.rooms > 64) {
        snprintf(err, errcap, "level files not as expected");
        return 0;
    }
    for (int f = 0; f < count; ++f)
        if (!wec_open(&fw[f], finals[f], final_sizes[f])) {
            snprintf(err, errcap, "level %d not as expected", f + 1);
            return 0;
        }
    for (uint32_t i = 0; i <= ow.rooms; ++i)
        if (!put32(&b, 0)) goto done;
    for (uint32_t r = 0; r < ow.rooms; ++r) {
        WRoom ar, shell_room, src;
        int shell_level = 0, src_level = 0;
        const Wec* src_w;
        if (!wec_room(&ow, r, &ar) || !best_final(&ow, &ar, fw, count, &shell_level, &shell_room)) {
            snprintf(err, errcap, "no final room for house room %u", r);
            goto done;
        }
        /* the base level's own room of this kind, else the best final one */
        int own = 0;
        for (uint32_t k = 0; k < bw.rooms && !own; ++k)
            if (wec_room(&bw, k, &src) && src.kind == ar.kind && src.w == ar.w && src.d == ar.d &&
                src.count)
                own = 1;
        if (own) {
            src_w = &bw;
        } else {
            src_level = shell_level;
            src = shell_room;
            src_w = &fw[src_level];
        }
        /* objects: the shell with all the doors, then the room's furniture */
        uint16_t models[256];
        for (uint32_t i = 0; i < src.count && i < 256; ++i) {
            const char* n = i ? wec_name(src_w, rd16(src_w->d + src.at + 8 + 12 * i))
                              : wec_name(&fw[shell_level], rd16(fw[shell_level].d + shell_room.at + 8));
            /* one entry an object, as in the game's levels (the game keeps
             * each object's copy of its model in the slot of its entry) */
            if (name_count >= (uint32_t)tj_level_slots) { snprintf(err, errcap, "too many objects"); goto done; }
            models[i] = (uint16_t)name_count;
            names[name_count++] = n;
        }
        while (b.n % 4) if (!buf_put(&b, "", 1)) goto done;
        const uint32_t at = (uint32_t)b.n;
        memcpy(b.p + 4 * r, &at, 4);
        if (!put16(&b, ar.w) || !put16(&b, ar.d) || !buf_put(&b, &src_w->d[src.at + 4], 1) ||
            !buf_put(&b, &old[ar.at + 5], 1) || !put16(&b, 8 + 12 * src.count))
            goto done;
        for (uint32_t i = 0; i < src.count; ++i)
            if (!put16(&b, models[i]) || !buf_put(&b, src_w->d + src.at + 8 + 12 * i + 2, 10)) goto done;
        /* grid: the room's cells without its doors, with the plan's doors;
         * door records after the room's own data */
        const uint32_t cells = ar.w * ar.d;
        const uint32_t src_data = src.at + src.grid + 8 * cells;
        const uint32_t src_data_len = src.end - src_data;
        uint32_t records = 0;
        for (uint32_t i = 0; i < cells; ++i) {
            uint8_t cell[8];
            memcpy(cell, src_w->d + src.at + src.grid + 8 * i, 8);
            if (rd16(cell) & 1) memset(cell, 0, 8);
            const uint8_t* oc = old + ar.at + ar.grid + 8 * i;
            if (rd16(oc) & 1) {
                const uint32_t rec_at = 8 * cells + src_data_len + 8 * records++;
                const uint32_t rel = rec_at - 8 * i;
                memcpy(cell, oc, 8);
                cell[4] = (uint8_t)rel;
                cell[5] = (uint8_t)(rel >> 8);
            }
            if (!buf_put(&b, cell, 8)) goto done;
        }
        if (!buf_put(&b, src_w->d + src_data, src_data_len)) goto done;
        for (uint32_t i = 0; i < cells; ++i) {
            const uint8_t* oc = old + ar.at + ar.grid + 8 * i;
            if (!(rd16(oc) & 1)) continue;
            const uint32_t rec = ar.at + ar.grid + 8 * i + rd16(oc + 4);
            if (rec + 8 > ar.end) { snprintf(err, errcap, "door record outside room %u", r); goto done; }
            if (!buf_put(&b, old + rec, 8)) goto done;
        }
    }
    while (b.n % 4) if (!buf_put(&b, "", 1)) goto done;
    {
        const uint32_t names_at = (uint32_t)b.n;
        memcpy(b.p + 4 * ow.rooms, &names_at, 4);
        for (uint32_t i = 0; i < name_count; ++i)
            if (!put32(&b, 0)) goto done;
        for (uint32_t i = 0; i < name_count; ++i) {
            const uint32_t o = (uint32_t)b.n;
            memcpy(b.p + names_at + 4 * i, &o, 4);
            if (!buf_put(&b, names[i], strlen(names[i]) + 1)) goto done;
        }
        /* what follows the names in the base level */
        const uint32_t last = rd32(base + bw.names_at + 4 * (bw.name_count - 1));
        const uint8_t* e = memchr(base + last, 0, base_size - last);
        if (e && !buf_put(&b, e + 1, (size_t)(base + base_size - (e + 1)))) goto done;
    }
    *wec = (uint8_t*)b.p;
    *size = (uint32_t)b.n;
    b.p = NULL;
    ok = 1;
done:
    free(b.p);
    return ok;
}
