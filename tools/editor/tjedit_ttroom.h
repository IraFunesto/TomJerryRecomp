/* Whole rooms of Tiny Toon in a level (TTROOMS.txt, written by tjedit_tiny.h):
 * the room with its furniture, blocked cells, doorways and floor colours; and
 * its ladders, which are doors for a level (there is no climbing in the game). */

#include <commdlg.h>

typedef struct { int kind, w, d, nway; char name[32], shell[32]; uint16_t way[8][16]; uint8_t nw[8]; } TinyRoom;
static TinyRoom g_tiny[32];
static int g_ntiny = -1;

static FILE* tiny_text(void) {
    char p[MAX_PATH];
    snprintf(p, sizeof p, "%s/RESOURCE/GRAPHICS/GAME/TTROOMS.txt", g_data);
    return fopen(p, "r");
}

/* what rooms there are */
static int tiny_scan(void) {
    if (g_ntiny >= 0) return g_ntiny;
    g_ntiny = 0;
    FILE* f = tiny_text();
    if (!f) return 0;
    static char line[32768];
    TinyRoom* t = NULL;
    while (fgets(line, sizeof line, f)) {
        int k, w, d;
        char nm[32];
        if (sscanf(line, "troom %d %d %d %31[^\r\n]", &k, &w, &d, nm) == 4) {
            t = NULL;
            if (g_ntiny == 32 || w < 1 || d < 1 || w * d > MAX_CELLS) continue;
            t = &g_tiny[g_ntiny++];
            memset(t, 0, sizeof *t);
            t->kind = k; t->w = w; t->d = d;
            snprintf(t->name, sizeof t->name, "%s", nm);
        } else if (t && !t->shell[0] && sscanf(line, "object %31s", nm) == 1) {
            snprintf(t->shell, sizeof t->shell, "%s", nm);
            for (char* p = t->shell; *p; ++p) *p = (char)tolower((unsigned char)*p);
        } else if (t && t->nway < 8 && !strncmp(line, "doorway ", 8)) {
            char* p = line + 8;
            strtol(p, &p, 10);
            strtol(p, &p, 10);
            for (char* e; t->nw[t->nway] < 16; p = e) {
                const long c = strtol(p, &e, 10);
                if (e == p) break;
                if (c >= 0 && c < t->w * t->d) t->way[t->nway][t->nw[t->nway]++] = (uint16_t)c;
            }
            ++t->nway;
        }
    }
    fclose(f);
    return g_ntiny;
}

/* the cells of the doorway that cell i belongs to, in a room of Tiny Toon */
static int tiny_way(const Room* rm, int i, uint8_t* sel) {
    if (!rm->nobj || strncmp(rm->obj[0].name, "rm_tt_", 6)) return 0;
    for (int r = 0; r < tiny_scan(); ++r) {
        const TinyRoom* t = &g_tiny[r];
        if (strcmp(t->shell, rm->obj[0].name) || t->w != rm->w || t->d != rm->d) continue;
        for (int k = 0; k < t->nway; ++k)
            for (int j = 0; j < t->nw[k]; ++j)
                if (t->way[k][j] == i) {
                    for (int q = 0; q < t->nw[k]; ++q) sel[t->way[k][q]] = 1;
                    return 1;
                }
    }
    return 0;
}

/* a floor of single colours (grid of w x h, row 0 is row -1 of the room: the
 * front edge) as rectangles of two colours in a checkerboard, the biggest first */
static void tiny_floor(Level* l, int kind, const unsigned* g, int w, int h) {
    static uint8_t done[MAX_CELLS + 256];
    memset(done, 0, sizeof done);
    for (int at = 0; at < w * h; ++at) {
        if (done[at]) continue;
        const int c0 = at % w, q0 = at / w, odd = (c0 + q0 - 1) & 1;
        int best = 0, bx = c0, by = q0;
        unsigned bp[2] = {g[at], g[at]};
        for (int v = 0; v < 2; ++v) {
            unsigned p[2] = {g[at], g[at]};
            if (v) p[!odd] = c0 + 1 < w ? g[at + 1] : c0 ? g[at - 1] : g[at];
            int x = c0, y = q0;
            while (x + 1 < w && !done[q0 * w + x + 1] && g[q0 * w + x + 1] == p[(x + q0) & 1]) ++x;
            for (int ok = 1; y + 1 < h; ++y) {
                for (int i = c0; i <= x && ok; ++i) ok = !done[(y + 1) * w + i] && g[(y + 1) * w + i] == p[(i + y) & 1];
                if (!ok) break;
            }
            if ((x - c0 + 1) * (y - q0 + 1) > best) { best = (x - c0 + 1) * (y - q0 + 1); bx = x; by = y; memcpy(bp, p, sizeof p); }
        }
        for (int y = q0; y <= by; ++y) for (int x = c0; x <= bx; ++x) done[y * w + x] = 1;
        if (l->ntiles < MAX_TILES) l->tiles[l->ntiles++] = (Tiles){kind, c0, q0 - 1, bx, by - 1, {bp[0], bp[1]}};
    }
}

/* four places for weapons, far from each other and from the doorways */
static void tiny_spots(Room* rm, const TinyRoom* t) {
    int got[4], n = 0;
    for (; n < 4; ++n) {
        int best = -1, bi = -1;
        for (int i = 0; i < rm->w * rm->d; ++i) {
            const int c = i % rm->w, r = i / rm->w;
            if (!c || !r || c == rm->w - 1 || r == rm->d - 1 || !cell_empty(rm->cell[i])) continue;
            int gap = 1 << 30;
            for (int k = 0; k < n; ++k) {
                const int dx = got[k] % rm->w - c, dz = got[k] / rm->w - r, q = dx * dx + 2 * dz * dz;
                if (q < gap) gap = q;
            }
            for (int k = 0; k < t->nway; ++k)
                for (int j = 0; j < t->nw[k]; ++j) {
                    const int dx = t->way[k][j] % rm->w - c, dz = t->way[k][j] / rm->w - r, q = 4 * (dx * dx + dz * dz);
                    if (q < gap) gap = q;
                }
            if (gap > best) { best = gap; bi = i; }
        }
        if (bi < 0) break;
        got[n] = bi;
        rm->cell[bi][0] = n == 3 ? 0x8004 : 0x0004;
    }
}

/* Tiny Toon's room number which, as the level's room kind */
static int tiny_room_new(Level* l, int kind, int which) {
    if (l->nrooms == MAX_ROOMS || kind < 0 || kind > 14 || kind_used(l, kind) || which < 0 || which >= tiny_scan()) return 0;
    const TinyRoom* t = &g_tiny[which];
    FILE* f = tiny_text();
    if (!f) return 0;
    Room* rm = &l->room[l->nrooms];
    memset(rm, 0, sizeof *rm);
    rm->kind = kind; rm->w = t->w; rm->d = t->d;
    static char line[32768];
    static unsigned floor_[MAX_CELLS + 256];
    int on = 0, rows = 0;
    while (fgets(line, sizeof line, f)) {
        int k;
        if (sscanf(line, "troom %d", &k) == 1) { on = k == t->kind; continue; }
        if (!on) continue;
        if (!strncmp(line, "object ", 7) && rm->nobj < MAX_OBJS) {
            Obj* o = &rm->obj[rm->nobj];
            if (sscanf(line + 7, "%31s %d %d %d %d", o->name, &o->x, &o->y, &o->z, &o->a) != 5) continue;
            for (char* p = o->name; *p; ++p) *p = (char)tolower((unsigned char)*p);
            ++rm->nobj;
        } else if (!strncmp(line, "blocked", 7)) {
            char* p = line + 7;
            for (char* e;; p = e) {
                const long c = strtol(p, &e, 10);
                if (e == p) break;
                if (c >= 0 && c < rm->w * rm->d) rm->cell[c][0] = 0x0080;
            }
        } else if (!strncmp(line, "floor", 5) && (rows + 1) * rm->w <= MAX_CELLS + 256) {
            char* p = line + 5;
            for (int x = 0; x < rm->w; ++x) floor_[rows * rm->w + x] = (unsigned)strtoul(p, &p, 16);
            ++rows;
        }
    }
    fclose(f);
    if (!rm->nobj) return 0;
    ++l->nrooms;
    tiny_spots(rm, t);
    tiny_floor(l, kind, floor_, rm->w, rows);
    const Look* k = &kLook[kind];
    for (int i = 0; i < 3 && l->nitems < MAX_ITEMS; ++i) l->item[l->nitems++] = (Item){kind, k->item[i], 1};
    return 1;
}

/* what one walks past: no body in the game (custom_class in plugins/tomjerry_memory.c) */
static int tiny_pass(const char* name) {
    static const char* const k[] = {"ladder", "poster", "nticebd", "door", "laser", "court", "towel", "labcoat", "blkbrd02",
                                    "tofham", "eye", "whiz", "steam", "mshole", "rig", "bkdrop", "mirror2", "menu1", "fireex2", "bell1"};
    if (strncmp(name, "tt_", 3)) return 0;
    for (size_t i = 0; i < sizeof k / sizeof *k; ++i)
        if (!strncmp(name + 3, k[i], strlen(k[i]))) return 1;
    return 0;
}

/* a ladder goes against the back wall, and the cells under it are picked as a
 * door's end. 0: something is in the way */
static int ladder_put(Room* rm, Obj* o, uint8_t* sel) {
    int c = (o->x + grid_org(rm->w)) / TILE;
    c = c < 1 ? 1 : c > rm->w - 2 ? rm->w - 2 : c;
    const int row = (rm->d - 1) * rm->w;
    o->x = cell_x(rm, c);
    o->z = grid_org(rm->d) - 40;
    o->a = 270;
    memset(sel, 0, MAX_CELLS);
    for (int k = -1; k <= 1; ++k)
        if (!cell_empty(rm->cell[row + c + k]) && !cell_plain_block(rm->cell[row + c + k])) return 0;
    for (int k = -1; k <= 1; ++k) sel[row + c + k] = 1;
    return 1;
}

/* after an import: everything read before is read again */
static void tiny_reload(void) {
    for (int i = 0; i < g_ntex; ++i) glDeleteTextures(1, &g_tex[i].tex);
    g_ntex = 0;
    for (int i = 0; i < g_nmodels; ++i) {
        Model* m = g_models[i];
        if (strncmp(m->name, "tt_", 3) && strncmp(m->name, "rm_tt_", 6)) continue;
        char p[MAX_PATH + 64];
        long n;
        snprintf(p, sizeof p, "%s/RESOURCE/GRAPHICS/GAME/%s.S3D", g_data, m->name);
        uint8_t* d = read_all(p, &n);
        model_reset(m);
        if (d) model_parse(m, d, n);
        free(d);
    }
    g_nmodelnames = 0;
    list_models();
    free(g_model_rooms);
    g_model_rooms = NULL;
    g_ptex_built = 0;
    g_ntiny = -1;
    load_vram();
}
static void tiny_dialog(void) {
    char file[MAX_PATH] = "", msg[512];
    OPENFILENAMEA of;
    memset(&of, 0, sizeof of);
    of.lStructSize = sizeof of;
    of.hwndOwner = g_main;
    of.lpstrTitle = T("The disc of Tiny Toon Adventures: Plucky's Big Adventure");
    of.lpstrFilter = "BIN, CUE, ISO, IMG\0*.bin;*.cue;*.iso;*.img\0";
    of.lpstrFile = file;
    of.nMaxFile = sizeof file;
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameA(&of)) return;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    const int n = tiny_import(file, msg, sizeof msg);
    if (n) {
        tiny_reload();
        g_pal_tab = 0;
        g_cat[0] = CAT_TINY;
        g_pal_scroll = 0;
    }
    MessageBoxA(g_main, msg, "tjedit", n ? MB_ICONINFORMATION : MB_ICONWARNING);
    InvalidateRect(g_gl, NULL, FALSE);
}
