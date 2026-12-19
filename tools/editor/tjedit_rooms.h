/* tjedit - rooms from nothing, routes and live furniture (part of tjedit.c).
 *
 * A room of one's own is an empty box in the look of its kind: its model
 * (RM_xxxxx.S3D in the level's folder) is put together from slices of the
 * game's own walls, in the player's tj_data, with an opening where the floor
 * grid has a door on an edge. It is made again when doors or size change, so
 * walls and doors always agree. */

/* ---- faces in the game's own terms (y down, quads in a Z) ------------------- */
typedef struct { float p[4][3], u[4][2]; int n; uint16_t tp, cl; } SFace;
typedef struct { SFace* f; int n, cap; } SFaces;

static SFace* sf_add(SFaces* s) {
    if (s->n == s->cap) s->f = (SFace*)realloc(s->f, sizeof(SFace) * (size_t)(s->cap = s->cap ? s->cap * 2 : 256));
    return (SFace*)memset(&s->f[s->n++], 0, sizeof(SFace));
}

/* the faces of a game model whose z all lie from z0 to z1, cut to x from a to
 * b, moved by (dx, 0, dz), their height times ky */
static void sf_slice(SFaces* out, const char* model, float a, float b, float z0, float z1, float dx, float dz, float ky) {
    const float plane = z0 + 12;        /* the wall's: its parts a few units off it are put on it, or cracks show */
    const Model* m = model_get(model);
    for (int i = 0; m->ok && i < m->nf; ++i) {
        const Face* f = &m->f[i];
        const int n = f->v[3] < 0 ? 3 : 4;
        static const int z_order[4] = {0, 1, 3, 2};
        SFace s;
        memset(&s, 0, sizeof s);
        s.n = n; s.tp = f->tpage; s.cl = f->clut;
        float x0 = 1e9f, x1 = -1e9f;
        int in = 1;
        for (int k = 0; k < n; ++k) {
            const int j = n == 4 ? z_order[k] : k;
            const float* v = m->v[f->v[j]];
            s.p[k][0] = v[0]; s.p[k][1] = -v[1] * ky; s.p[k][2] = fabsf(v[2] - plane) <= 4 ? plane : v[2];
            s.u[k][0] = f->uv[j][0] * 256.0f - 0.5f; s.u[k][1] = f->uv[j][1] * 256.0f - 0.5f;
            if (v[0] < x0) x0 = v[0];
            if (v[0] > x1) x1 = v[0];
            in &= v[2] >= z0 && v[2] <= z1;
        }
        if (!in || x1 <= a + .5f || x0 >= b - .5f) continue;
        if (x0 >= a - .5f && x1 <= b + .5f) {
            for (int k = 0; k < n; ++k) { s.p[k][0] += dx; s.p[k][2] += dz; }
            *sf_add(out) = s;
            continue;
        }
        static const int tri[2][3] = {{0, 1, 2}, {1, 3, 2}};
        for (int t = 0; t < n - 2; ++t) {
            float q[8][5], w[8][5];
            int c = 3;
            for (int k = 0; k < 3; ++k) { memcpy(q[k], s.p[tri[t][k]], 12); memcpy(q[k] + 3, s.u[tri[t][k]], 8); }
            for (int e = 0; e < 2; ++e) {
                const float lim = e ? b : a, sg = e ? -1.0f : 1.0f;
                int o = 0;
                for (int k = 0; k < c; ++k) {
                    const float* A = q[k];
                    const float* B = q[(k + 1) % c];
                    const float da = sg * (A[0] - lim), db = sg * (B[0] - lim);
                    if (da >= 0) memcpy(w[o++], A, sizeof w[0]);
                    if (da * db < 0) {
                        for (int j = 0; j < 5; ++j) w[o][j] = A[j] + (B[j] - A[j]) * da / (da - db);
                        ++o;
                    }
                }
                memcpy(q, w, sizeof q);
                c = o;
            }
            for (int k = 1; k + 1 < c; ++k) {
                SFace* g = sf_add(out);
                const int ix[3] = {0, k, k + 1};
                g->n = 3; g->tp = s.tp; g->cl = s.cl;
                for (int j = 0; j < 3; ++j) {
                    memcpy(g->p[j], q[ix[j]], 12);
                    memcpy(g->u[j], q[ix[j]] + 3, 8);
                    g->p[j][0] += dx; g->p[j][2] += dz;
                }
            }
        }
    }
}

/* an upright rectangle seen from the front */
static void sf_quad(SFaces* out, float x0, float y0, float x1, float y1, float z, float u0, float v0, float u1, float v1,
                    uint16_t tp, uint16_t cl) {
    SFace* g = sf_add(out);
    const float p[4][5] = {{x0, y0, z, u0, v0}, {x0, y1, z, u0, v1}, {x1, y0, z, u1, v0}, {x1, y1, z, u1, v1}};
    g->n = 4; g->tp = tp; g->cl = cl;
    for (int k = 0; k < 4; ++k) { memcpy(g->p[k], p[k], 12); memcpy(g->u[k], p[k] + 3, 8); }
}

/* ---- the looks -------------------------------------------------------------- */
typedef struct {
    const char* name;              /* RM_name.S3D */
    int d;                         /* rows of the game's own */
    const char* shell; float z;    /* the model the walls are cut from, where its back wall stands */
    float f0, f1, top;             /* the panel repeated along the walls; their height */
    float w0, w1, deep;            /* a window or the like for the back wall (none: w0 = w1) */
    float v0, v1, vz;              /* what one sees behind it */
    unsigned rgb[2];               /* the floor */
    int item[3];                   /* weapons a new room starts with */
} Look;
static const Look kLook[15] = {
    {"HALL", 6, "hall06", 252, 169, 339, 435, 0, 0, 0, 0, 0, 0, {0xb8986e, 0xaf9069}, {11, 36, 27}},
    {"KITCH", 8, "kitchn04", 339, 178, 348, 415, -495, -15, 40, -760, 260, 140, {0xc8c8d4, 0x99adca}, {10, 18, 2}},
    {"LIVIN", 7, "living01", 307, 560, 722, 402, -1060, -700, 35, 0, 0, 0, {0x8282b4, 0x8c8cbe}, {22, 27, 15}},
    {"DININ", 8, "dinroom", 339, 382, 551, 395, -296, 212, 35, 0, 0, 0, {0xb89060, 0xa9834f}, {4, 14, 73}},
    {"LAUND", 6, "washrm01", 255, 172, 341, 415, 0, 0, 0, 0, 0, 0, {0x7f975a, 0x778d53}, {9, 17, 44}},
    {"GAMES", 8, "gamerm03", 339, 43, 213, 508, 0, 0, 0, 0, 0, 0, {0x4a8f69, 0x468663}, {41, 37, 12}},
    {"STUDY", 6, "study03", 254, -292, -103, 424, 84, 389, 35, 0, 0, 0, {0xb8986e, 0xaf9069}, {26, 24, 27}},
    {"GARDE", 12, "garden06", 522, -136, 33, 339, 0, 0, 0, 0, 0, 0, {0x00c800, 0x00b400}, {20, 47, 39}},
    {"ALLEY", 6, "alley06", 254, -1102, -709, 415, 0, 0, 0, 0, 0, 0, {0xc1af92, 0xb09f83}, {47, 51, 20}},
    {"BASEM", 10, "basemt06", 424, -424, -254, 444, 0, 0, 0, 0, 0, 0, {0xc1af92, 0xb09f83}, {10, 44, 9}},
    {"LANDI", 6, "lnding09", 249, 340, 509, 427, 0, 0, 0, 0, 0, 0, {0xb8986e, 0xaf9069}, {45, 42, 15}},
    {"BEDRO", 7, "bedrm08", 297, -974, -804, 438, 0, 0, 0, 0, 0, 0, {0xeb93b2, 0xe888aa}, {16, 36, 35}},
    {"NURSE", 6, "nursery8", 254, -678, -406, 402, -237, 271, 30, -520, 560, 230, {0x7cb7d5, 0x72a9c5}, {71, 40, 50}},
    {"BATHR", 6, "bathrm07", 254, 357, 527, 464, -424, -113, 35, 0, 0, 0, {0x72cbb7, 0x8af6de}, {38, 44, 1}},
    {"ATTIC", 10, NULL, 0, 0, 210, 412, 0, 0, 0, 0, 0, 0, {0x9b7c55, 0xa4845a}, {71, 34, 26}},
};
#define DOOR_HALF 159.5f

static int room_own(const Room* rm) {
    return rm->nobj && !strncmp(rm->obj[0].name, "rm_", 3) && strncmp(rm->obj[0].name, "rm_tt_", 6) && rm->kind >= 0 && rm->kind < 15;
}

static int cmp_float(const void* a, const void* b) {
    const float x = *(const float*)a, y = *(const float*)b;
    return x < y ? -1 : x > y;
}

/* a wall along x from x0 to x1, its face at z = 0, with doorways */
static void sf_wall(SFaces* out, const Look* k, float x0, float x1, float* door, int nd, int window) {
    float gap[40][2];
    int ng = 0;
    qsort(door, (size_t)nd, sizeof *door, cmp_float);
    float win = 0;
    if (window && k->w1 > k->w0) {          /* the window: as near the middle as the doors let it */
        const float hw = (k->w1 - k->w0) / 2;
        int found = 0;
        for (int s = 0; s < 400 && !found; ++s) {
            const float c = (x0 + x1) / 2 + (float)((s + 1) / 2) * 43.0f * ((s & 1) ? -1.0f : 1.0f);
            if (c - hw < x0 + 20 || c + hw > x1 - 20) continue;
            found = 1;
            for (int i = 0; i < nd; ++i) found &= fabsf(door[i] - c) > hw + DOOR_HALF + 20;
            win = c;
        }
        window = found;
    } else window = 0;
    for (int i = 0, w = window; (i < nd || w) && ng < 40;) {
        const int use_win = w && (i == nd || win < door[i]);
        const float c = use_win ? win : door[i], h = use_win ? (k->w1 - k->w0) / 2 : DOOR_HALF;
        float a = c - h, b = c + h;
        if (a < x0) a = x0;
        if (b > x1) b = x1;
        if (use_win) {
            w = 0;
            const float vx = a - k->w0;
            sf_slice(out, k->shell, k->w0, k->w1, k->z - 12, k->z + k->deep, vx, -k->z, 1);
            if (k->v1 > k->v0) {            /* the view, and the sky further out */
                const float l = k->v0 + vx < x0 ? x0 - vx : k->v0, r = k->v1 + vx > x1 ? x1 - vx : k->v1;
                sf_slice(out, k->shell, l, r, k->z + k->deep, k->z + k->vz, vx, -k->z, 1);
                const float s0 = a - 250 > x0 ? a - 250 : x0, s1 = b + 250 < x1 ? b + 250 : x1;
                sf_quad(out, s0, -k->top, s1, -60, k->vz + 20, 57, 4, 57, 4, 9229, 190);
            }
        } else {                            /* two white posts, the wall open between them */
            ++i;
            sf_slice(out, "hall06", 478 + (a - (c - h)), 797 - (c + h - b), 240, 287, c - h - 478, -254, k->top / 435.0f);
        }
        gap[ng][0] = use_win ? a : a + 8;       /* the wall goes on a little behind the posts */
        gap[ng++][1] = use_win ? b : b - 8;
    }
    float x = x0;
    for (int g = 0; g <= ng; ++g) {
        const float end = g == ng || gap[g][0] > x1 ? x1 : gap[g][0];
        while (x < end - 1) {
            const float w = end - x < k->f1 - k->f0 ? end - x : k->f1 - k->f0;
            if (k->shell) sf_slice(out, k->shell, k->f0, k->f0 + w, k->z - 12, k->z + 35, x - k->f0, -k->z, 1);
            else                            /* the attic: its boards */
                for (int j = 0; j < 3; ++j)
                    sf_quad(out, x, -k->top * (float)(j + 1) / 3, x + w, -k->top * (float)j / 3, 0, 141, 53, 141 + 41 * w / 210,
                            102, 0x2c0e, 0x02bc);
            x += w;
        }
        if (g < ng && gap[g][1] > x) x = gap[g][1];
    }
}

/* the faces as a model file; returns its bytes (malloc) */
static uint8_t* sf_file(const SFaces* s, long* size) {
    int16_t (*v)[3] = (int16_t (*)[3])malloc(sizeof *v * (size_t)(s->n * 4 + 1));
    uint8_t* t3 = (uint8_t*)malloc((size_t)s->n * 16 + 1);
    uint8_t* t4 = (uint8_t*)malloc((size_t)s->n * 20 + 1);
    int nv = 0, n3 = 0, n4 = 0;
    int16_t lo[3] = {32767, 32767, 32767}, hi[3] = {-32768, -32768, -32768};
    for (int i = 0; i < s->n && nv < 8000; ++i) {
        const SFace* f = &s->f[i];
        uint16_t ix[4], uv[4];
        for (int k = 0; k < f->n; ++k) {
            int16_t q[3];
            for (int j = 0; j < 3; ++j) {
                q[j] = (int16_t)lroundf(f->p[k][j]);
                if (q[j] < lo[j]) lo[j] = q[j];
                if (q[j] > hi[j]) hi[j] = q[j];
            }
            int at = nv - 1;
            while (at >= 0 && memcmp(v[at], q, 6)) --at;
            if (at < 0) { at = nv++; memcpy(v[at], q, 6); }
            ix[k] = (uint16_t)(8 * at);
            int a = (int)lroundf(f->u[k][0]), b = (int)lroundf(f->u[k][1]);
            a = a < 0 ? 0 : a > 255 ? 255 : a;
            b = b < 0 ? 0 : b > 255 ? 255 : b;
            uv[k] = (uint16_t)(a | b << 8);
        }
        if (f->n == 3) {
            if (ix[0] == ix[1] || ix[1] == ix[2] || ix[0] == ix[2]) continue;
            const uint16_t r[8] = {ix[0], ix[1], ix[2], uv[2], uv[0], f->cl, uv[1], f->tp};
            memcpy(t3 + 16 * n3++, r, 16);
        } else {
            const uint16_t r[10] = {ix[0], ix[1], ix[2], ix[3], uv[0], f->cl, uv[1], f->tp, uv[2], uv[3]};
            memcpy(t4 + 20 * n4++, r, 20);
        }
    }
    uint8_t* d = (uint8_t*)calloc(1, (size_t)(200 + 8 * nv + 16 * n3 + 20 * n4));
    uint32_t off[7], at = 32;
    memcpy(d, ".S3D", 4);
#define CHUNK(i, tag, cnt)                                        \
    do {                                                          \
        const uint16_t c_[2] = {(uint16_t)(cnt), 0xEEEE};         \
        off[i] = at;                                              \
        memcpy(d + at, tag, 4);                                   \
        memcpy(d + at + 4, c_, 4);                                \
        at += 8;                                                  \
    } while (0)
    CHUNK(0, "VERT", nv);
    for (int i = 0; i < nv; ++i, at += 8) memcpy(d + at, v[i], 6);
    off[1] = at;
    memcpy(d + at, "FRMS\x01\0\0\0\0\0\xcd\xcd", 12);
    at += 12;
    CHUNK(2, "FT3 ", n3);
    memcpy(d + at, t3, (size_t)(16 * n3));
    at += (uint32_t)(16 * n3);
    CHUNK(3, "FT4 ", n4);
    memcpy(d + at, t4, (size_t)(20 * n4));
    at += (uint32_t)(20 * n4);
    CHUNK(4, "GT3 ", 0);
    CHUNK(5, "GT4 ", 0);
    CHUNK(6, "EXTS", 2);
    memcpy(d + at, lo, 6);
    memcpy(d + at + 8, hi, 6);
    at += 60;
#undef CHUNK
    memcpy(d + 4, off, sizeof off);
    free(v); free(t3); free(t4);
    *size = (long)at;
    return d;
}

static struct { uint32_t key; uint8_t* d; long n; } g_shell[15];

/* the room's own model, made again if its doors or size changed */
static void shell_sync(const Room* rm) {
    if (!room_own(rm)) return;
    float door[4][16];              /* back, left, right, front (which is open) */
    int nd[4] = {0}, last = -1;
    const float hw = (float)grid_org(rm->w), hd = (float)grid_org(rm->d);
    uint32_t key = 2166136261u;
#define MIX(x) (key = (key ^ (uint32_t)(x)) * 16777619u)
    MIX(rm->w); MIX(rm->d); MIX(rm->kind);
    for (int i = 0; i < rm->w * rm->d; ++i) {
        if (!(rm->cell[i][0] & 1)) continue;
        const int off = 8 * i + rm->cell[i][2] - 8 * rm->w * rm->d;
        if (off < 0 || off + 8 > rm->ndata || off == last) continue;
        last = off;
        int16_t at[2];
        memcpy(at, rm->data + off + 4, 4);
        const int x = i % rm->w, y = i / rm->w;
        if (x && y && x < rm->w - 1 && y < rm->d - 1) continue;     /* inside the room: no wall there */
        const int s = at[0] <= -hw + 2 ? 1 : at[0] >= hw - 2 ? 2 : at[1] >= hd - 2 ? 0 : 3;
        const float c = s == 1 ? at[1] : s == 2 ? -at[1] : at[0];
        int known = s == 3;
        for (int k = 0; k < nd[s] && !known; ++k) known = door[s][k] == c;
        if (known || nd[s] == 16) continue;
        door[s][nd[s]++] = c;
        MIX(s);
        MIX((int)c + 100000);
    }
#undef MIX
    if (g_shell[rm->kind].d && g_shell[rm->kind].key == key) return;
    const Look* k = &kLook[rm->kind];
    const float zb = hd - 9;
    SFaces all = {0}, w = {0};
    sf_wall(&w, k, -hw, hw, door[0], nd[0], 1);
    for (int i = 0; i < w.n; ++i) {
        SFace* g = sf_add(&all);
        *g = w.f[i];
        for (int j = 0; j < g->n; ++j) g->p[j][2] += zb;
    }
    for (int s = 1; s < 3; ++s) {       /* the side walls, turned to face the room */
        w.n = 0;
        sf_wall(&w, k, -zb, zb, door[s], nd[s], 0);
        for (int i = 0; i < w.n; ++i) {
            SFace* g = sf_add(&all);
            *g = w.f[i];
            for (int j = 0; j < g->n; ++j) {
                const float x = g->p[j][0], z = g->p[j][2];
                g->p[j][0] = s == 1 ? -z - (hw - 12) : z + (hw - 12);
                g->p[j][2] = s == 1 ? x : -x;
            }
        }
        w.n = 0;                        /* their cut end, in bricks */
        sf_slice(&w, "living01", 1255, 1400, -400, -280, -1305, 291 - hd, k->top / 402.0f);
        for (int i = 0; i < w.n; ++i) {
            SFace* g = sf_add(&all);
            *g = w.f[i];
            for (int j = 0; j < g->n; ++j) g->p[j][0] = s == 1 ? -(g->p[j][0] + hw) : g->p[j][0] + hw;
            for (int q = 0; s == 1 && q + 1 < g->n; q += 2) {   /* mirrored: the corners the other way round */
                float t[5];
                memcpy(t, g->p[q], 12); memcpy(t + 3, g->u[q], 8);
                memcpy(g->p[q], g->p[q + 1], 12); memcpy(g->u[q], g->u[q + 1], 8);
                memcpy(g->p[q + 1], t, 12); memcpy(g->u[q + 1], t + 3, 8);
            }
        }
    }
    free(g_shell[rm->kind].d);
    g_shell[rm->kind].d = sf_file(&all, &g_shell[rm->kind].n);
    g_shell[rm->kind].key = key;
    free(all.f);
    free(w.f);
    Model* m = model_find(rm->obj[0].name);
    if (!m) m = model_new(rm->obj[0].name);
    model_reset(m);
    m->own = 1;
    model_parse(m, g_shell[rm->kind].d, g_shell[rm->kind].n);
}
static void shells_forget(void) {
    for (int k = 0; k < 15; ++k) { free(g_shell[k].d); memset(&g_shell[k], 0, sizeof g_shell[k]); }
}
static void shells_write(const Level* L, const char* dir) {
    for (int r = 0; r < L->nrooms; ++r) {
        const Room* rm = &L->room[r];
        if (!room_own(rm)) continue;
        shell_sync(rm);
        char p[MAX_PATH + 64];
        snprintf(p, sizeof p, "%s/RESOURCE/LEVELS/%s/RM_%s.S3D", g_data, dir, kLook[rm->kind].name);
        FILE* f = fopen(p, "wb");
        if (!f) continue;
        fwrite(g_shell[rm->kind].d, 1, (size_t)g_shell[rm->kind].n, f);
        fclose(f);
    }
}

/* ---- rooms in and out of the level ------------------------------------------- */
static int kind_used(const Level* L, int kind) {
    for (int r = 0; r < L->nrooms; ++r)
        if (L->room[r].kind == kind) return 1;
    return 0;
}

/* an empty room: walls, floor, four places for weapons with three on them,
 * along the front where furniture seldom stands */
static int room_new(Level* L, int kind, int w, int d) {
    if (L->nrooms == MAX_ROOMS || kind < 0 || kind > 14 || kind_used(L, kind)) return 0;
    if (w < 8 || d < 5 || w * d > 4000) return 0;
    Room* rm = &L->room[L->nrooms++];
    const Look* k = &kLook[kind];
    memset(rm, 0, sizeof *rm);
    rm->kind = kind; rm->w = w; rm->d = d; rm->nobj = 1;
    snprintf(rm->obj[0].name, sizeof rm->obj[0].name, "rm_%s", k->name);
    for (char* p = rm->obj[0].name; *p; ++p) *p = (char)tolower((unsigned char)*p);
    const int c[4] = {w / 6 + 1, w / 2 - 1, w - 2 - w / 6, w / 3};
    for (int i = 0; i < 4; ++i) rm->cell[w + c[i]][0] = i == 3 ? 0x8004 : 0x0004;
    for (int i = 0; i < 3 && L->nitems < MAX_ITEMS; ++i) L->item[L->nitems++] = (Item){kind, k->item[i], 1};
    if (L->ntiles < MAX_TILES) L->tiles[L->ntiles++] = (Tiles){kind, -9, -9, 9999, 9999, {k->rgb[0], k->rgb[1]}};
    return 1;
}

/* the room goes, with its doors in the other rooms and all that is kept by its kind */
static void room_remove(Level* L, int r) {
    const int kind = L->room[r].kind;
    int n = 0;
    memmove(&L->room[r], &L->room[r + 1], sizeof(Room) * (size_t)(L->nrooms - r - 1));
    memmove(L->pblk[r], L->pblk[r + 1], sizeof L->pblk[0] * (size_t)(L->nrooms - r - 1));
    --L->nrooms;
    memset(L->pblk[L->nrooms], 0, sizeof L->pblk[0]);
    for (int q = 0; q < L->nrooms; ++q) {
        Room* rm = &L->room[q];
        static uint8_t done[MAX_DATA];
        memset(done, 0, sizeof done);
        for (int i = 0; i < rm->w * rm->d; ++i) {
            if (!(rm->cell[i][0] & 1)) continue;
            const int off = 8 * i + rm->cell[i][2] - 8 * rm->w * rm->d;
            if (off < 0 || off + 8 > rm->ndata) continue;
            uint16_t to;
            memcpy(&to, rm->data + off, 2);
            if (done[off] == 2 || (!done[off] && to == r)) {
                done[off] = 2;
                memset(rm->cell[i], 0, sizeof rm->cell[i]);
                continue;
            }
            if (!done[off] && to > r) { --to; memcpy(rm->data + off, &to, 2); }
            done[off] = 1;
        }
    }
    for (int i = 0; i < L->nitems; ++i) if (L->item[i].room != kind) L->item[n++] = L->item[i];
    L->nitems = n;
    n = 0;
    for (int i = 0; i < L->npieces; ++i) if (L->piece[i].room != kind) L->piece[n++] = L->piece[i];
    L->npieces = n;
    n = 0;
    for (int i = 0; i < L->ntiles; ++i) if (L->tiles[i].room != kind) L->tiles[n++] = L->tiles[i];
    L->ntiles = n;
    n = 0;
    for (int i = 0; i < L->nstarts; ++i) if (L->start[i].room != kind) L->start[n++] = L->start[i];
    L->nstarts = n;
}

/* ax columns more (or less) on each side, az rows at the front and the back.
 * The centre stays put (objects keep their places); in a room of one's own
 * the doors on its edges go with the walls. The other rooms' doors name cells
 * of this one: they are given the new numbers. */
static int room_resize(Level* L, int r, int ax, int az) {
    Room* rm = &L->room[r];
    const int w = rm->w, d = rm->d, W = w + 2 * ax, D = d + 2 * az, own = room_own(rm);
    if (W < 6 || D < 4 || W * D > 4000) return 0;
    static uint16_t cell[MAX_CELLS][4];
    static uint8_t blk[MAX_CELLS], done[MAX_DATA];
    static int to[MAX_CELLS];
    memset(cell, 0, sizeof cell);
    memset(blk, 0, sizeof blk);
    for (int y = 0; y < d; ++y)
        for (int x = 0; x < w; ++x) {
            const int i = y * w + x;
            int X = x + ax, Y = y + az;
            to[i] = -1;
            if (own && (rm->cell[i][0] & 1)) {      /* a door on an edge stays on it */
                const int off = 8 * i + rm->cell[i][2] - 8 * w * d;
                int16_t at[2] = {0, 0};
                if (off >= 0 && off + 8 <= rm->ndata) memcpy(at, rm->data + off + 4, 4);
                if (x == 0 && at[0] <= -grid_org(w) + 2) X = 0;
                else if (x == w - 1 && at[0] >= grid_org(w) - 2) X = W - 1;
                else if (y == 0) Y = 0;
                else if (y == d - 1) Y = D - 1;
            }
            if (X < 0 || X >= W || Y < 0 || Y >= D) {
                if (!cell_empty(rm->cell[i]) && !cell_plain_block(rm->cell[i])) return 0;   /* something would go */
                continue;
            }
            const int j = Y * W + X;
            to[i] = j;
            if (cell_empty(rm->cell[i])) continue;
            if (!cell_empty(cell[j])) return 0;
            memcpy(cell[j], rm->cell[i], sizeof cell[0]);
            for (int k = 1; k < 4; ++k)
                if (cell[j][k]) cell[j][k] = (uint16_t)(cell[j][k] + 8 * (W * D - w * d) - 8 * (j - i));
            blk[j] = L->pblk[r][i];
        }
    memset(done, 0, sizeof done);
    for (int i = 0; own && i < w * d; ++i) {        /* where one comes out: on the new edge */
        if (!(rm->cell[i][0] & 1)) continue;
        const int off = 8 * i + rm->cell[i][2] - 8 * w * d;
        if (off < 0 || off + 8 > rm->ndata || done[off]) continue;
        done[off] = 1;
        int16_t at[2];
        memcpy(at, rm->data + off + 4, 4);
        if (at[0] <= -grid_org(w) + 2) at[0] = (int16_t)(1 - grid_org(W));
        else if (at[0] >= grid_org(w) - 2) at[0] = (int16_t)(grid_org(W) - 1);
        else if (at[1] <= -grid_org(d) + 2) at[1] = (int16_t)(1 - grid_org(D));
        else if (at[1] >= grid_org(d) - 2) at[1] = (int16_t)(grid_org(D) - 1);
        memcpy(rm->data + off + 4, at, 4);
    }
    memcpy(rm->cell, cell, sizeof cell);
    memcpy(L->pblk[r], blk, sizeof blk);
    rm->w = W;
    rm->d = D;
    for (int q = 0; q < L->nrooms; ++q) {
        Room* o = &L->room[q];
        memset(done, 0, sizeof done);
        for (int i = 0; i < o->w * o->d; ++i) {
            if (!(o->cell[i][0] & 1)) continue;
            const int off = 8 * i + o->cell[i][2] - 8 * o->w * o->d;
            if (off < 0 || off + 8 > o->ndata || done[off]) continue;
            done[off] = 1;
            uint16_t rec[2];
            memcpy(rec, o->data + off, 4);
            if (rec[0] != r || rec[1] >= w * d || to[rec[1]] < 0) continue;
            rec[1] = (uint16_t)to[rec[1]];
            memcpy(o->data + off, rec, 4);
        }
    }
    return 1;
}

/* ---- the route of the vacuum cleaner and the mower ---------------------------
 * The machine is a trap: armed, it goes off when somebody comes near, and
 * drives once round, from point to point back to the first. The
 * points are a record of the room ({u16 count, u16 0, count x {s16 x, z, x, z}}:
 * the game's own levels have every point twice over, 8 bytes each) that
 * a floor cell names (flag 0x0002, its fourth field). The game stops dead in a
 * room with one of the machines and no route, so one is always made. */
#define MAX_ROUTE 48
static int route_cell(const Room* rm) {
    for (int i = 0; i < rm->w * rm->d; ++i)
        if ((rm->cell[i][0] & 2) && rm->cell[i][3]) return i;
    return -1;
}
static int route_get(const Room* rm, int16_t (*pt)[2]) {
    const int i = route_cell(rm);
    if (i < 0) return 0;
    const int off = 8 * i + rm->cell[i][3] - 8 * rm->w * rm->d;
    uint16_t n;
    if (off < 0 || off + 4 > rm->ndata) return 0;
    memcpy(&n, rm->data + off, 2);
    if (n > MAX_ROUTE || off + 4 + 8 * n > rm->ndata) return 0;
    for (int k = 0; k < n; ++k) memcpy(pt[k], rm->data + off + 4 + 8 * k, 4);
    return n;
}
static int route_set(Room* rm, int16_t (*pt)[2], int n) {
    const int old = route_cell(rm);
    int end = rm->ndata;
    if (old >= 0) {                     /* the place of the old one is used again if it is the last */
        const int off = 8 * old + rm->cell[old][3] - 8 * rm->w * rm->d;
        uint16_t c = 0;
        if (off >= 0 && off + 4 <= rm->ndata) memcpy(&c, rm->data + off, 2);
        if (off >= 0 && off + 4 + 8 * c == rm->ndata) end = off;
    }
    if (n && end + 4 + 8 * n > MAX_DATA) return 0;
    if (old >= 0) { rm->cell[old][0] &= (uint16_t)~2; rm->cell[old][3] = 0; }
    rm->ndata = end;
    if (!n) return 1;
    const uint16_t head[2] = {(uint16_t)n, 0};
    memcpy(rm->data + end, head, 4);
    for (int k = 0; k < 2 * n; ++k) memcpy(rm->data + end + 4 + 4 * k, pt[k / 2], 4);
    rm->ndata = end + 4 + 8 * n;
    int c = cell_of(rm->w, pt[0][0]), r = cell_of(rm->d, pt[0][1]);
    c = c < 0 ? 0 : c >= rm->w ? rm->w - 1 : c;
    r = r < 0 ? 0 : r >= rm->d ? rm->d - 1 : r;
    const int i = r * rm->w + c;
    rm->cell[i][0] |= 2;
    rm->cell[i][3] = (uint16_t)(end + 8 * rm->w * rm->d - 8 * i);
    return 1;
}
static int route_machine(const Room* rm) {
    for (int i = 1; i < rm->nobj; ++i)
        if (!strcmp(rm->obj[i].name, "vacuum") || !strcmp(rm->obj[i].name, "mower")) return i;
    return -1;
}

/* the boxes of the furniture that stands in the way: what blocks its floor or
 * stands up from it, and water (not a rug, nor a lamp on a table; a tree's
 * crown is no obstacle, its trunk is in the cells) */
typedef struct { float x0, z0, x1, z1; } SolidBox;
static int solid_boxes(const Room* rm, int but, SolidBox* s, int cap) {
    int n = 0, cells[512];
    for (int i = 1; i < rm->nobj && n < cap; ++i) {
        if (i == but) continue;
        const int k = footprint(rm, &rm->obj[i], cells, 512);
        int full = 0;
        for (int q = 0; q < k && q < 512; ++q) full += (rm->cell[cells[q]][0] & 0x80) != 0;
        const Model* md = model_get(rm->obj[i].name);       /* the model's y is up, the object's down */
        const int stands = md->ok && md->min[1] - (float)rm->obj[i].y < 60 && md->max[1] - (float)rm->obj[i].y > 60 && strncmp(rm->obj[i].name, "tree", 4);
        if (!stands && strncmp(rm->obj[i].name, "pond", 4) && (!k || 2 * full < (k < 512 ? k : 512))) continue;
        obj_box(&rm->obj[i], &s[n].x0, &s[n].z0, &s[n].x1, &s[n].z1);
        ++n;
    }
    return n;
}
static float solid_dist(const SolidBox* s, int n, float x, float z) {
    float best = 1e9f;
    for (int i = 0; i < n; ++i) {
        const float dx = x < s[i].x0 ? s[i].x0 - x : x > s[i].x1 ? x - s[i].x1 : 0;
        const float dz = z < s[i].z0 ? s[i].z0 - z : z > s[i].z1 ? z - s[i].z1 : 0;
        best = fminf(best, hypotf(dx, dz));
    }
    return best;
}
/* how much of the route runs into furniture or walls */
static int route_hits(const Room* rm) {
    static SolidBox s[MAX_OBJS];
    int16_t pt[MAX_ROUTE][2];
    const int n = route_get(rm, pt), m = route_machine(rm);
    if (n < 2 || m < 0) return 0;
    const int ns = solid_boxes(rm, m, s, MAX_OBJS);
    SolidBox me;
    obj_box(&rm->obj[m], &me.x0, &me.z0, &me.x1, &me.z1);
    int hit = 0;
    for (int k = 0; k < n; ++k) {
        const float ax = pt[k][0], az = pt[k][1], bx = pt[(k + 1) % n][0], bz = pt[(k + 1) % n][1];
        const int steps = (int)(hypotf(bx - ax, bz - az) / 15) + 1;
        for (int q = 0; q < steps; ++q) {
            const float x = ax + (bx - ax) * (float)q / (float)steps, z = az + (bz - az) * (float)q / (float)steps;
            const int c = cell_of(rm->w, x), r = cell_of(rm->d, z);
            const int block = c >= 0 && r >= 0 && c < rm->w && r < rm->d && (rm->cell[r * rm->w + c][0] & 0x80);
            hit += solid_dist(s, ns, x, z) < 30 || (block && solid_dist(&me, 1, x, z) > 60);
        }
    }
    return hit;
}

static const SolidBox* g_solid;         /* while a route is being made: what to keep how far from */
static int g_nsolid;
static float g_room_for;
static int route_clear(const Room* rm, const uint8_t* bad, int a, int b) {    /* a straight line over free floor */
    const int w = rm->w;
    const float ax = (float)(a % w), ay = (float)(a / w), bx = (float)(b % w), by = (float)(b / w);
    const int n = (int)(hypotf(bx - ax, by - ay) * 4) + 1;
    for (int k = 0; k <= n; ++k) {
        const float t = (float)k / (float)n;
        for (int q = 0; q < 4; ++q)     /* as wide as the machine, nearly */
            if (bad[(int)lroundf(ay + (by - ay) * t + (q & 1 ? .35f : -.35f)) * w + (int)lroundf(ax + (bx - ax) * t + (q & 2 ? .35f : -.35f))])
                return 0;
        if (g_room_for > 0 && solid_dist(g_solid, g_nsolid, ((ax + (bx - ax) * t) + .5f) * TILE - (float)grid_org(w),
                                         ((ay + (by - ay) * t) + .5f) * TILE - (float)grid_org(rm->d)) < g_room_for - 4) return 0;
    }
    return 1;
}
/* a round of its own: along the edges of the free floor about the machine,
 * past the furniture, `room_for` away from it */
static int route_try(Room* rm, float room_for) {
    static uint8_t bad[MAX_CELLS], reach[MAX_CELLS];
    static int cost[MAX_CELLS], from[MAX_CELLS], path[MAX_CELLS * 2];
    const int w = rm->w, d = rm->d, m = route_machine(rm);
    for (int i = 0; i < w * d; ++i) {
        const int x = i % w, y = i / w;
        bad[i] = (rm->cell[i][0] & 0x80) || !x || !y || x == w - 1 || y == d - 1;
    }
    static SolidBox solid[MAX_OBJS];
    g_solid = solid;
    g_nsolid = solid_boxes(rm, m, solid, MAX_OBJS);
    g_room_for = room_for;
    int mc = w / 2, mr = d / 2;
    if (m >= 0) {
        int cells[512];
        const int n = footprint(rm, &rm->obj[m], cells, 512);
        for (int k = 0; k < n && k < 512; ++k) {
            const int x = cells[k] % w, y = cells[k] / w;
            if (x && y && x < w - 1 && y < d - 1) bad[cells[k]] = 0;
        }
        for (int i = 0; i < w * d; ++i)
            if (room_for > 0 && solid_dist(solid, g_nsolid, (float)cell_x(rm, i % w), (float)cell_z(rm, i / w)) < room_for) bad[i] = 1;
        mc = cell_of(w, (float)rm->obj[m].x);
        mr = cell_of(d, (float)rm->obj[m].z);
    }
    int x0 = mc - 6 < 1 ? 1 : mc - 6, x1 = mc + 6 > w - 2 ? w - 2 : mc + 6;
    if (x1 < x0 + 3) { x0 = 1; x1 = w - 2; }
    const int want[6][2] = {{x0, 1}, {(x0 + x1) / 2, 1}, {x1, 1}, {x1, d - 2}, {(x0 + x1) / 2, d - 2}, {x0, d - 2}};
    /* the floor that hangs together with the machine's place */
    int start = -1, bd = 1 << 30, qh = 0, qt = 0;
    for (int i = 0; i < w * d; ++i) {
        const int dx = i % w - mc, dy = i / w - mr;
        if (!bad[i] && dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; start = i; }
    }
    if (start < 0) return 0;
    memset(reach, 0, sizeof reach);
    reach[start] = 1;
    path[qt++] = start;
    while (qh < qt) {
        const int i = path[qh++];
        const int nb[4] = {i - 1, i + 1, i - w, i + w};     /* the edge is bad: never out of the grid */
        for (int k = 0; k < 4; ++k)
            if (!bad[nb[k]] && !reach[nb[k]]) { reach[nb[k]] = 1; path[qt++] = nb[k]; }
    }
    int stop[6], ns = 0;
    for (int t = 0; t < 6; ++t) {
        int best = -1;
        bd = 1 << 30;
        for (int i = 0; i < w * d; ++i) {
            const int dx = i % w - want[t][0], dy = i / w - want[t][1];
            if (reach[i] && dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = i; }
        }
        if (!ns || (best != stop[ns - 1] && (t < 5 || best != stop[0]))) stop[ns++] = best;
    }
    int np = 0, leg[8] = {0}, nleg = 0;
    for (int s = 0; s < ns && ns > 1; ++s) {            /* the cheapest way to the next, off the furniture if it can */
        const int a = stop[s], b = stop[(s + 1) % ns];
        for (int i = 0; i < w * d; ++i) cost[i] = 1 << 30;
        cost[a] = 0;
        from[a] = -1;
        for (int again = 1; again;) {
            again = 0;
            for (int i = 0; i < w * d; ++i) {
                if (cost[i] == 1 << 30) continue;
                const int nb[4] = {i - 1, i + 1, i - w, i + w};
                for (int k = 0; k < 4; ++k) {
                    const int j = nb[k];
                    if (!reach[j]) continue;
                    int tight = 2;
                    const int by[4] = {j - 1, j + 1, j - w, j + w};
                    for (int q = 0; q < 4; ++q) tight += (rm->cell[by[q]][0] & 0x80) != 0;
                    if (cost[i] + tight < cost[j]) { cost[j] = cost[i] + tight; from[j] = i; again = 1; }
                }
            }
        }
        int n = 0;
        for (int i = b; i >= 0 && n < MAX_CELLS; i = from[i]) ++n;
        if (np + n > MAX_CELLS * 2) break;
        int k = np + n;
        for (int i = b; i >= 0 && k > np; i = from[i]) path[--k] = i;
        np += n - 1;                    /* its last cell is the first of the next */
        leg[++nleg] = np;
    }
    int16_t pt[MAX_ROUTE][2];
    int n = 0;
    for (int s = 0; s < nleg; ++s)
        for (int i = leg[s]; i < leg[s + 1] && n < MAX_ROUTE;) {    /* only the corners */
            pt[n][0] = (int16_t)cell_x(rm, path[i] % w);
            pt[n++][1] = (int16_t)cell_z(rm, path[i] / w);
            int j = i + 1;
            while (j + 1 <= leg[s + 1] && route_clear(rm, bad, path[i], path[j + 1])) ++j;
            i = j;
        }
    if (n < 2) {                        /* hardly any floor: to and fro */
        n = 2;
        pt[0][0] = (int16_t)(cell_x(rm, start % w) - 20);
        pt[1][0] = (int16_t)(pt[0][0] + 40);
        pt[0][1] = pt[1][1] = (int16_t)cell_z(rm, start / w);
    }
    if (m >= 0) {                       /* it leaves for the first point and comes home from the last: where it passes nearest */
        int first = 0;
        float best = 1e18f;
        for (int k = 0; k < n; ++k) {
            const int16_t *a = pt[(k + n - 1) % n], *b = pt[k];
            const float vx = (float)(b[0] - a[0]), vz = (float)(b[1] - a[1]), px = (float)(rm->obj[m].x - a[0]), pz = (float)(rm->obj[m].z - a[1]);
            const float ll = vx * vx + vz * vz;
            float t = ll > 0 ? (px * vx + pz * vz) / ll : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            const float dd = (px - vx * t) * (px - vx * t) + (pz - vz * t) * (pz - vz * t);
            if (dd < best - 1) { best = dd; first = k; }
        }
        int16_t q[MAX_ROUTE][2];
        for (int k = 0; k < n; ++k) memcpy(q[k], pt[(first + k) % n], 4);
        memcpy(pt, q, sizeof pt[0] * (size_t)n);
    }
    return route_set(rm, pt, n) ? n : 0;
}
/* as far from the furniture as the game's own routes (65), or nearer where
 * that would close too much of the floor */
static int route_auto(Room* rm) {
    static const float kRoom[4] = {64, 46, 28, 0};
    float round[4], most = 0;
    int n = 0;
    for (int go = 0; go < 2; ++go)      /* measure the rounds, then take the roomiest that is no mere strip */
        for (int k = 0; k < 4; ++k) {
            if (go && round[k] < 0.6f * most) continue;
            n = route_try(rm, kRoom[k]);
            if (go) return n;
            int16_t pt[MAX_ROUTE][2];
            const int m = route_get(rm, pt);
            float a = 0;
            for (int q = 0; q < m; ++q) a += (float)pt[q][0] * pt[(q + 1) % m][1] - (float)pt[(q + 1) % m][0] * pt[q][1];
            round[k] = fabsf(a);
            most = fmaxf(most, round[k]);
        }
    return n;
}
static int routes_ensure(Level* L) {
    int made = 0;
    for (int r = 0; r < L->nrooms; ++r)
        if (route_machine(&L->room[r]) >= 0 && route_cell(&L->room[r]) < 0) made += route_auto(&L->room[r]) > 0;
    return made;
}

/* ---- live furniture -----------------------------------------------------------
 * What makes the telly, the radio, the bed or the vacuum cleaner work are the
 * floor cells round it: flags 0x18 name by their second field, 0x60 by their
 * third, a record {u16 object of the room, u8, u8}. They go with the object
 * when it moves, and come along when one is added. */
typedef struct { int c, r, fld, off; uint16_t bits; uint8_t pq[2]; } Trig;
#define MAX_TRIG 256
static const uint16_t kTrigBits[3] = {0, 0x18, 0x60};
static int trig_off(const Room* rm, int i, int fld) {
    const uint16_t* c = rm->cell[i];
    if ((c[0] & 1) || !(c[0] & kTrigBits[fld]) || !c[fld]) return -1;
    const int off = 8 * i + c[fld] - 8 * rm->w * rm->d;
    return off >= 0 && off + 4 <= rm->ndata ? off : -1;
}
static int trigs_of(const Room* rm, int obj, Trig* t, int cap) {
    int n = 0;
    for (int i = 0; i < rm->w * rm->d; ++i)
        for (int f = 1; f < 3; ++f) {
            const int off = trig_off(rm, i, f);
            uint16_t o;
            if (off < 0) continue;
            memcpy(&o, rm->data + off, 2);
            if (o != obj || n == cap) continue;
            t[n++] = (Trig){i % rm->w, i / rm->w, f, off, (uint16_t)(rm->cell[i][0] & kTrigBits[f]),
                            {rm->data[off + 2], rm->data[off + 3]}};
        }
    return n;
}
static int obj_live(const Room* rm, int i) {
    Trig t[1];
    return i > 0 && trigs_of(rm, i, t, 1) > 0;
}

static void trigs_take(Room* rm, const Trig* t, int n) {
    for (int k = 0; k < n; ++k) {
        uint16_t* c = rm->cell[t[k].r * rm->w + t[k].c];
        c[0] &= (uint16_t)~kTrigBits[t[k].fld];
        c[t[k].fld] = 0;
    }
}
/* a weapon's green spot in the way: to the nearest free cell */
static int spot_shift(Room* rm, int i) {
    uint16_t* c = rm->cell[i];
    int best = -1, bd = 1 << 30;
    if (c[0] & 1) return 0;
    if (!(c[0] & 4)) return 1;
    if ((c[0] & ~0x8004) || c[1] || c[2] || c[3]) return 0;
    for (int y = 1; y < rm->d - 1; ++y)
        for (int x = 1; x < rm->w - 1; ++x) {
            const int dx = x - i % rm->w, dy = y - i / rm->w, q = dx * dx + dy * dy;
            if (cell_empty(rm->cell[y * rm->w + x]) && q < bd) { bd = q; best = y * rm->w + x; }
        }
    if (best < 0) return 0;
    rm->cell[best][0] = c[0];
    c[0] = 0;
    return 1;
}
/* in a room of one's own the weapons' spots make way for furniture put on
 * them or right beside them */
static void spots_clear(Room* rm, const Obj* o) {
    static uint8_t near_[MAX_CELLS];
    int cells[512];
    if (!room_own(rm)) return;
    const int n = footprint(rm, o, cells, 512), all = rm->w * rm->d;
    memset(near_, 0, sizeof near_);
    for (int k = 0; k < n && k < 512; ++k)
        for (int q = 0; q < 9; ++q) {
            const int x = cells[k] % rm->w + q % 3 - 1, y = cells[k] / rm->w + q / 3 - 1;
            if (x >= 0 && y >= 0 && x < rm->w && y < rm->d) near_[y * rm->w + x] = 1;
        }
    for (int i = 0; i < all; ++i)       /* held, so that no spot lands here */
        if (near_[i] && cell_empty(rm->cell[i])) { rm->cell[i][0] = 0x0080; near_[i] = 2; }
    for (int i = 0; i < all; ++i)
        if (near_[i] == 1 && (rm->cell[i][0] & 4) && spot_shift(rm, i)) { rm->cell[i][0] = 0x0080; near_[i] = 2; }
    for (int i = 0; i < all; ++i)
        if (near_[i] == 2) rm->cell[i][0] = 0;
}
static void floor_yield(Room* rm, const Obj* o) {
    static Trig t[MAX_TRIG];
    int cells[512];
    g_yield.n = 0;
    if (!room_own(rm)) return;
    g_yield.n = route_get(rm, g_yield.pt);
    if (g_yield.n) route_set(rm, g_yield.pt, 0);
    for (int i = 1; i < rm->nobj; ++i) g_yield.live[i] = (uint16_t)trigs_of(rm, i, t, MAX_TRIG);
    const int n = footprint(rm, o, cells, 512);
    for (int k = 0; k < n && k < 512; ++k) {
        uint16_t* c = rm->cell[cells[k]];
        if ((c[0] & 0x78) && !(c[0] & ~0x78) && !c[3]) c[0] = c[1] = c[2] = 0;
    }
}
static int floor_yielded(Room* rm) {
    static Trig t[MAX_TRIG];
    if (!room_own(rm)) return 1;
    for (int i = 1; i < rm->nobj; ++i)
        if (2 * trigs_of(rm, i, t, MAX_TRIG) < g_yield.live[i]) return 0;
    return !g_yield.n || route_set(rm, g_yield.pt, g_yield.n);
}
static int trigs_put(Room* rm, const Trig* t, int n, int dc, int dr) {
    for (int k = 0; k < n; ++k) {
        const int c = t[k].c + dc, r = t[k].r + dr;
        if (c < 0 || r < 0 || c >= rm->w || r >= rm->d) return 0;
        uint16_t* q = rm->cell[r * rm->w + c];
        if (!spot_shift(rm, r * rm->w + c) || (q[0] & kTrigBits[t[k].fld]) || q[t[k].fld]) return 0;
        q[0] |= t[k].bits;
        q[t[k].fld] = (uint16_t)(t[k].off + 8 * rm->w * rm->d - 8 * (r * rm->w + c));
    }
    return 1;
}
static int floor_take(Room* rm, const Obj* o) {     /* its floor cells, 0 if a door or a weapon is there */
    int cells[512];
    const int n = footprint(rm, o, cells, 512);
    for (int k = 0; k < n && k < 512; ++k) {
        if (!spot_shift(rm, cells[k])) return 0;
        rm->cell[cells[k]][0] |= 0x80;
    }
    return n > 0;
}
static void floor_free(Room* rm, const Obj* o) {
    int cells[512];
    const int n = footprint(rm, o, cells, 512);
    for (int k = 0; k < n && k < 512; ++k) rm->cell[cells[k]][0] &= (uint16_t)~0x80;
}

/* move a live object with its cells; 0 (nothing changed) if it does not fit */
static int live_move(Room* rm, int i, int x, int y, int z, int a) {
    static Room save;
    static Trig t[MAX_TRIG];
    Obj* o = &rm->obj[i];
    const int n = trigs_of(rm, i, t, MAX_TRIG);
    save = *rm;
    floor_free(rm, o);
    trigs_take(rm, t, n);
    const int dc = cell_of(rm->w, (float)x) - cell_of(rm->w, (float)o->x);
    const int dr = cell_of(rm->d, (float)z) - cell_of(rm->d, (float)o->z);
    o->x = x; o->y = y; o->z = z; o->a = a;
    if (floor_take(rm, o) && trigs_put(rm, t, n, dc, dr) && room_connected(rm)) return 1;
    *rm = save;
    return 0;
}

/* add a piece of furniture with the cells that make it work, as a level of
 * the game has it: 1 done, 0 no room for them there, -1 it is not a live one */
static int live_add(Room* rm, const char* name, int x, int z) {
    static Level src;
    static Room save;
    static Trig t[MAX_TRIG], best[MAX_TRIG];
    static char none[64][32];           /* known not to be live */
    static int nnone;
    for (int k = 0; k < nnone; ++k) if (!strcmp(none[k], name)) return -1;
    int n = 0, w = 0, d = 0, same = 0;
    Obj from;
    memset(&from, 0, sizeof from);
    for (int lv = 1; lv <= 15 && !same; ++lv) {
        char err[256];
        if (!level_load(&src, lv, err, sizeof err)) continue;
        for (int r = 0; r < src.nrooms && !same; ++r)
            for (int i = 1; i < src.room[r].nobj; ++i) {
                const Room* s = &src.room[r];
                if (strcmp(s->obj[i].name, name)) continue;
                const int k = trigs_of(s, i, t, MAX_TRIG);
                if (!k || (n && s->kind != rm->kind)) continue;
                n = k;
                memcpy(best, t, sizeof t[0] * (size_t)k);
                from = s->obj[i];
                w = s->w; d = s->d;
                same = s->kind == rm->kind;
                break;
            }
    }
    if (!n) {
        if (nnone < 64) snprintf(none[nnone++], 32, "%s", name);
        return -1;
    }
    if (rm->nobj == MAX_OBJS) return 0;
    const int kc = (int)lroundf((float)(x - from.x + grid_org(rm->w) - grid_org(w)) / TILE);
    const int kr = (int)lroundf((float)(z - from.z + grid_org(rm->d) - grid_org(d)) / TILE);
    const int base = rm->ndata, id = rm->nobj;
    save = *rm;
    for (int k = 0; k < n; ++k) {       /* equal records once */
        const uint8_t rec[4] = {(uint8_t)id, (uint8_t)(id >> 8), best[k].pq[0], best[k].pq[1]};
        int at = base;
        while (at < rm->ndata && memcmp(rm->data + at, rec, 4)) at += 4;
        if (at + 4 > MAX_DATA) { *rm = save; return 0; }
        if (at == rm->ndata) { memcpy(rm->data + at, rec, 4); rm->ndata += 4; }
        best[k].off = at;
    }
    static Room ready;
    ++rm->nobj;
    ready = *rm;
    /* the nearest place it fits in, at most five tiles away. Cells that would
     * lie outside the room may go (it stands nearer to a wall here), not more
     * than a third of them */
    for (int all = 1; all >= 0; --all) {
        static uint8_t tried[11][11];
        memset(tried, 0, sizeof tried);
        for (;;) {
            int bi = -1, bj = 0, bd = 1 << 30;
            for (int i = 0; i < 11; ++i)
                for (int j = 0; j < 11; ++j) {
                    const int q = (i - 5) * (i - 5) + (j - 5) * (j - 5);
                    if (!tried[i][j] && q < bd) { bd = q; bi = i; bj = j; }
                }
            if (bi < 0) break;
            tried[bi][bj] = 1;
            const int c = kc + bi - 5, r = kr + bj - 5;
            int in = 0;
            for (int k = 0; k < n; ++k) {
                const int tc = best[k].c + c, tr = best[k].r + r;
                if (tc >= 0 && tr >= 0 && tc < rm->w && tr < rm->d) t[in++] = best[k];
            }
            if (in < n && (all || 3 * in < 2 * n)) continue;
            Obj* o = &rm->obj[id];
            *o = from;
            o->x += c * TILE - grid_org(rm->w) + grid_org(w);
            o->z += r * TILE - grid_org(rm->d) + grid_org(d);
            float x0, z0, x1, z1;
            obj_box(o, &x0, &z0, &x1, &z1);
            int ok = x0 > (float)-grid_org(rm->w) && x1 < (float)grid_org(rm->w) && z0 > (float)-grid_org(rm->d) && z1 < (float)grid_org(rm->d);
            for (int i = 1; i < id && ok; ++i) {    /* not into other furniture */
                float a0, b0, a1, b1;
                if (rm->obj[i].y < -20 || rm->obj[i].y > 20) continue;
                obj_box(&rm->obj[i], &a0, &b0, &a1, &b1);
                if (model_get(rm->obj[i].name)->max[1] < 12) continue;      /* a rug */
                ok = x1 <= a0 || a1 <= x0 || z1 <= b0 || b1 <= z0;
            }
            if (ok && floor_take(rm, o) && trigs_put(rm, t, in, c, r) && room_connected(rm)) return 1;
            *rm = ready;
        }
    }
    *rm = save;
    return 0;
}

/* object i is about to go: its cells with it, and the records that name the
 * objects after it count one less */
static void trigs_drop(Room* rm, int i) {
    static Trig t[MAX_TRIG];
    static uint8_t done[MAX_DATA];
    const int n = trigs_of(rm, i, t, MAX_TRIG);
    if (n) floor_free(rm, &rm->obj[i]);
    trigs_take(rm, t, n);
    memset(done, 0, sizeof done);
    for (int c = 0; c < rm->w * rm->d; ++c)
        for (int f = 1; f < 3; ++f) {
            const int off = trig_off(rm, c, f);
            uint16_t o;
            if (off < 0 || done[off]) continue;
            done[off] = 1;
            memcpy(&o, rm->data + off, 2);
            if (o > i && o < rm->nobj) { --o; memcpy(rm->data + off, &o, 2); }
        }
}
