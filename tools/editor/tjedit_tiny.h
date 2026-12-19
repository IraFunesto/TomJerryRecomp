/* Tiny Toon Adventures: Plucky's Big Adventure (PlayStation) runs on the same
 * engine as Tom and Jerry in House Trap: same archive, same models (.S3D), same
 * rooms (.WEC). Given the player's own disc image, this brings its furniture
 * and rooms into tj_data:
 *   GRAPHICS/GAME/TT_NAME.S3D      a piece of furniture
 *   GRAPHICS/GAME/RM_TT_NAME.S3D   the walls of a room
 *   GRAPHICS/GAME/TINYTOON.RAW     their textures and palettes (the video memory
 *                                  x 512-1023, y 0-511, 16 bits a texel)
 *   GRAPHICS/GAME/TTROOMS.txt      its rooms: furniture, floor
 * Both games fill the same texture pages, so the palette field of every face
 * gets bit 15, which the PlayStation leaves unused: "from the second memory". */

typedef struct { FILE* f; int raw; } Disc;

static int disc_read(Disc* d, uint32_t lba, uint32_t size, uint8_t* out) {
    for (uint32_t k = 0; k < size; k += 2048, ++lba) {
        const uint32_t n = size - k < 2048 ? size - k : 2048;
        if (_fseeki64(d->f, d->raw ? (int64_t)lba * 2352 + 24 : (int64_t)lba * 2048, SEEK_SET)) return 0;
        if (fread(out + k, 1, n, d->f) != n) return 0;
    }
    return 1;
}

static uint32_t le32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* a file of the root folder */
static int disc_find(Disc* d, const char* name, uint32_t* lba, uint32_t* size) {
    uint8_t s[2048];
    if (!disc_read(d, 16, 2048, s) || memcmp(s + 1, "CD001", 5)) return 0;
    const uint32_t at = le32(s + 156 + 2), len = le32(s + 156 + 10);
    for (uint32_t k = 0; k < len && k < 65536; k += 2048) {
        if (!disc_read(d, at + k / 2048, 2048, s)) return 0;
        for (int o = 0; o + 33 < 2048 && s[o]; o += s[o]) {
            if (s[o] < 34 || o + s[o] > 2048) break;
            const size_t n = strlen(name);
            if (s[o + 32] >= n && !_strnicmp((const char*)s + o + 33, name, n)) {
                *lba = le32(s + o + 2);
                *size = le32(s + o + 10);
                return 1;
            }
        }
    }
    return 0;
}

/* the image a .cue names */
static void cue_image(char* path, size_t cap) {
    char* e = strrchr(path, '.');
    if (!e || _stricmp(e, ".cue")) return;
    long n;
    char* t = (char*)read_all(path, &n);
    char* q = t ? strstr(t, "FILE \"") : NULL;
    char* z = q ? strchr(q + 6, '"') : NULL;
    if (z) {
        *z = 0;
        char* sl = strrchr(path, '\\');
        char* s2 = strrchr(path, '/');
        if (!sl || (s2 && s2 > sl)) sl = s2;
        sl = sl ? sl + 1 : path;
        snprintf(sl, cap - (size_t)(sl - path), "%s", q + 6);
    }
    free(t);
}

typedef struct {
    uint8_t *res, *exe, *ovl;
    uint32_t nres, nexe, novl, base, names;
    int count;
} Tiny;

static const char* tiny_str(const Tiny* t, uint32_t ptr) {
    const uint32_t o = ptr - t->base;
    if (ptr < t->base || o + 48 > t->nexe) return NULL;
    const char* s = (const char*)t->exe + o;
    int k = 0;
    while (k < 47 && s[k] > 32 && s[k] < 127) ++k;
    return k > 4 && !s[k] && memchr(s, '.', (size_t)k) ? s : NULL;
}

static const uint8_t* tiny_file(const Tiny* t, const char* name, uint32_t* size) {
    for (int i = 0; i < t->count; ++i) {
        const char* s = tiny_str(t, le32(t->exe + t->names + 4 * i));
        if (!s || _stricmp(s, name)) continue;
        const uint32_t at = le32(t->res + 8 * i) * 2048u, n = le32(t->res + 8 * i + 4);
        if (at > t->nres || n > t->nres - at) return NULL;
        *size = n;
        return t->res + at;
    }
    return NULL;
}

/* faces take texels and palette from the second memory */
static int tiny_mark(uint8_t* d, uint32_t n) {
    if (n < 32 || memcmp(d, ".S3D", 4)) return 0;
    for (int c = 0; c < 7; ++c) {
        const uint32_t o = le32(d + 4 + 4 * c);
        if (o < 32 || o + 8 > n) continue;
        const uint32_t k = d[o + 4] | d[o + 5] << 8;
        const uint32_t sz = !memcmp(d + o, "FT3 ", 4) ? 16 : !memcmp(d + o, "FT4 ", 4) ? 20 : 0;
        if (o + 8 + k * sz > n) return 0;
        for (uint32_t i = 0; i < k * sz; i += sz ? sz : 1) d[o + 8 + i + 11] |= 0x80;
    }
    return 1;
}

static int write_all(const char* name, const void* d, size_t n) {
    char p[MAX_PATH + 64];
    snprintf(p, sizeof p, "%s/RESOURCE/GRAPHICS/GAME/%s", g_data, name);
    FILE* f = fopen(p, "wb");
    const int ok = f && fwrite(d, 1, n, f) == n;
    if (f) fclose(f);
    return ok;
}

static const char* const kTinyRooms[22] = {
    "Bike shed", "Bell tower", "Padded cell", "Boys' toilets", "Girls' toilets", "History class", "Music class", "Boiler room",
    "Laboratory", "Library", "Impersonation class", "Store room", "Gym", "Theatre", "Canteen", "Museum",
    "Corridor 1", "Corridor 2", "Corridor 3", "Corridor 4", "Corridor 5", "Corridor 6"};

/* the rooms of THEWORLD.WEC (wec.py has the layout) as text */
static int tiny_rooms(const Tiny* t, char (*shell)[32], int* nshell) {
    uint32_t n;
    const uint8_t* w = tiny_file(t, "LEVELS\\THEWORLD.WEC", &n);
    if (!w || n < 8) return 0;
    const uint32_t nr = (le32(w) - 4) / 4;
    if (!nr || nr > 32 || 4 * nr + 4 > n) return 0;
    const uint32_t names = le32(w + 4 * nr);
    /* the floors: table {s8 kind, 3, u32 pointer, 4} up to a negative kind, then
     * 57 colours, then the colour numbers, w x (d + 1) a room, in that order */
    const uint8_t* tab = NULL;
    uint32_t low = 0xFFFFFFFFu;
    for (uint32_t o = 0; t->ovl && !tab && o + 12 * (nr + 1) + 240 < t->novl; o += 4) {
        uint32_t seen = 0, k;
        for (k = 0; k < nr; ++k) {
            const uint8_t* e = t->ovl + o + 12 * k;
            if (e[0] >= 32 || e[1] || e[2] || e[3] || (seen >> e[0] & 1) || e[7] != 0x80) break;
            seen |= 1u << e[0];
        }
        if (k == nr && t->ovl[o + 12 * nr] == 0xFF) tab = t->ovl + o;
    }
    for (uint32_t k = 0; tab && k < nr; ++k)
        if (le32(tab + 12 * k + 4) < low) low = le32(tab + 12 * k + 4);
    const uint8_t* rgb = tab ? tab + 12 * nr + 24 : NULL;
    char path[MAX_PATH + 64];
    snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/TTROOMS.txt", g_data);
    FILE* f = fopen(path, "w");
    if (!f) return 0;
    fprintf(f, "# The rooms of Tiny Toon Adventures: Plucky's Big Adventure (made by the\n"
               "# editor from your own disc). troom KIND W D NAME, then its walls and\n"
               "# furniture (MODEL X Y Z ANGLE), its blocked cells, doorways and floor colours.\n");
    int made = 0;
    for (uint32_t r = 0; r < nr; ++r) {
        const uint32_t a = le32(w + 4 * r);
        if (a + 8 > n) break;
        const int rw = w[a] | w[a + 1] << 8, rd = w[a + 2] | w[a + 3] << 8, no = w[a + 4], kind = w[a + 5];
        const uint32_t g = a + (w[a + 6] | w[a + 7] << 8);
        if (g + 8u * (uint32_t)(rw * rd) > n) break;
        fprintf(f, "\ntroom %d %d %d %s\n", kind, rw, rd, kind < 22 ? kTinyRooms[kind] : "Room");
        for (int i = 0; i < no; ++i) {
            const uint8_t* o = w + a + 8 + 12 * i;
            const uint32_t ni = names + 4u * (uint32_t)(o[0] | o[1] << 8);
            if (ni + 4 > n || le32(w + ni) >= n) continue;
            char nm[24];
            snprintf(nm, sizeof nm, "%.20s", (const char*)w + le32(w + ni));
            _strupr(nm);
            int16_t v[4];
            memcpy(v, o + 2, 8);
            if (!i && *nshell < 32) snprintf(shell[(*nshell)++], 32, "%s", nm);
            fprintf(f, "object %s%s %d %d %d %d\n", i ? "TT_" : "RM_TT_", nm, v[0], v[1], v[2], v[3]);
        }
        fprintf(f, "blocked");
        for (int c = 0; c < rw * rd; ++c)
            if (w[g + 8 * c] & 0x80 && !(w[g + 8 * c] & 1)) fprintf(f, " %d", c);
        fprintf(f, "\n");
        /* its doorways: where one comes out (x, z), then the floor cells under them */
        for (int c = 0; c < rw * rd; ++c) {
            const uint32_t at = g + 8u * (uint32_t)c;
            const uint32_t rec = at + (w[at + 4] | w[at + 5] << 8);
            if (!(w[at] & 1) || rec + 8 > n) continue;
            int first = 1;                   /* the cells of one door have records alike */
            for (int b = 0; b < c && first; ++b) {
                const uint32_t ab = g + 8u * (uint32_t)b, rb = ab + (w[ab + 4] | w[ab + 5] << 8);
                first = !(w[ab] & 1) || rb + 8 > n || memcmp(w + rb, w + rec, 8);
            }
            if (!first) continue;
            int16_t p[2];
            memcpy(p, w + rec + 4, 4);
            fprintf(f, "doorway %d %d ", p[0], p[1]);
            for (int b = c; b < rw * rd; ++b) {
                const uint32_t ab = g + 8u * (uint32_t)b, rb = ab + (w[ab + 4] | w[ab + 5] << 8);
                if ((w[ab] & 1) && rb + 8 <= n && !memcmp(w + rb, w + rec, 8)) fprintf(f, " %d", b);
            }
            fprintf(f, "\n");
        }
        for (uint32_t k = 0; tab && k < nr; ++k) {
            const uint8_t* e = tab + 12 * k;
            if (e[0] != kind) continue;
            const uint8_t* c = rgb + 228 + (le32(e + 4) - low);
            if (c + rw * (rd + 1) > t->ovl + t->novl) break;
            for (int y = 0; y <= rd; ++y) {
                fprintf(f, "floor");
                for (int x = 0; x < rw; ++x) {
                    const int ix = c[rw * y + x] < 57 ? c[rw * y + x] : 0;
                    fprintf(f, " %02x%02x%02x", rgb[4 * ix], rgb[4 * ix + 1], rgb[4 * ix + 2]);
                }
                fprintf(f, "\n");
            }
        }
        ++made;
    }
    fclose(f);
    return made;
}

/* returns the number of models brought in, 0 with a message */
static int tiny_import(const char* image, char* msg, size_t cap) {
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s", image);
    cue_image(path, sizeof path);
    Disc d = {fopen(path, "rb"), 0};
    if (!d.f) { snprintf(msg, cap, "%s: %s", T("cannot open"), path); return 0; }
    uint8_t s[16];
    d.raw = fread(s, 1, 16, d.f) == 16 && !s[0] && s[1] == 0xFF && s[10] == 0xFF && !s[11];
    Tiny t;
    memset(&t, 0, sizeof t);
    uint32_t lr, le;
    int made = 0;
    static char shell[32][32];
    int nshell = 0;
    if (!disc_find(&d, "SLUS_013.93", &le, &t.nexe) && !disc_find(&d, "SLES_", &le, &t.nexe)) {
        snprintf(msg, cap, "%s", T("This is not the disc of Tiny Toon Adventures: Plucky's Big Adventure."));
        fclose(d.f);
        return 0;
    }
    if (disc_find(&d, "RESOURCE.RES", &lr, &t.nres) && t.nres < 200u << 20 && t.nexe < 4u << 20 &&
        (t.res = (uint8_t*)malloc(t.nres)) && (t.exe = (uint8_t*)malloc(t.nexe)) && disc_read(&d, lr, t.nres, t.res) &&
        disc_read(&d, le, t.nexe, t.exe)) {
        t.base = le32(t.exe + 0x18) - 0x800;
        /* the names of the archive's files: the longest table of pointers to names */
        for (uint32_t o = 0x800; o + 4 <= t.nexe; o += 4) {
            int k = 0;
            while (o + 4u * (uint32_t)k + 4 <= t.nexe && tiny_str(&t, le32(t.exe + o + 4 * k))) ++k;
            if (k > t.count) { t.count = k; t.names = o; }
            o += 4u * (uint32_t)k;
        }
        uint32_t n;
        const uint8_t* ov = tiny_file(&t, "GAME.OVL", &n);
        if (ov) { t.ovl = (uint8_t*)ov; t.novl = n; }
        static uint8_t vram[512][1024];
        memset(vram, 0, sizeof vram);
        int pages = 0;
        for (int p = 8; p < 32; ++p) {
            char nm[64];
            snprintf(nm, sizeof nm, "GRAPHICS\\GAME\\TPAGE%03d.RAW", p);
            const uint8_t* q = tiny_file(&t, nm, &n);
            if (!q || n != 32768) continue;
            for (int y = 0; y < 256; ++y) memcpy(&vram[y + (p >= 16 ? 256 : 0)][((p & 15) - 8) * 128], q + 128 * y, 128);
            ++pages;
        }
        if (pages >= 8 && tiny_rooms(&t, shell, &nshell) && write_all("TINYTOON.RAW", vram, sizeof vram))
            for (int i = 0; i < t.count; ++i) {
                const char* nm = tiny_str(&t, le32(t.exe + t.names + 4 * i));
                const char* e = nm ? strrchr(nm, '.') : NULL;
                const char* b = nm ? strrchr(nm, '\\') : NULL;
                if (!e || _stricmp(e, ".S3D") || !b) continue;
                const uint8_t* q = tiny_file(&t, nm, &n);
                uint8_t* c = q ? (uint8_t*)malloc(n) : NULL;
                char bn[32], out[64];
                snprintf(bn, sizeof bn, "%.*s", (int)(e - b - 1), b + 1);
                int room = 0;
                for (int k = 0; k < nshell; ++k) room |= !_stricmp(shell[k], bn);
                snprintf(out, sizeof out, "%s%s.S3D", room ? "RM_TT_" : "TT_", bn);
                if (c) {
                    memcpy(c, q, n);
                    made += tiny_mark(c, n) && write_all(out, c, n);
                }
                free(c);
            }
    }
    if (made) snprintf(msg, cap, T("%d models and %d rooms of Tiny Toon are now in the editor."), made, nshell);
    else snprintf(msg, cap, "%s", T("This is not the disc of Tiny Toon Adventures: Plucky's Big Adventure."));
    free(t.res);
    free(t.exe);
    fclose(d.f);
    return made;
}
