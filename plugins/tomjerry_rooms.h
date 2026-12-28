/* tomjerry_rooms.h : the house in high detail (Vulkan, OpenGL), included by tomjerry_native.c.
 *
 * <tj_data>/ROOMS/<NAME>.TJR (tools/rooms/house.py) has for models of the game -- rooms,
 * furniture, what one throws and the traps -- thousands of triangles drawn in their place,
 * with the light on them worked out beforehand, and which of the original faces stay. A model
 * is known by its own bytes. Only the picture changes: walls, objects and doors are the
 * game's, so online everybody has his own choice (the option "rooms", at any time). Without
 * the files, or with TJ_PLAIN_ROOMS=1, the original. */
extern const char* tj_data_folder(void);
#define FINE_MODELS 512
#define FINE_FLOOR 0x8000u          /* + kind: a floor; its key is its size in tiles */
typedef struct { uint32_t key, n, id; uint16_t nkeep, floor_kind; const uint16_t* keep; const uint8_t* corner; float lo[3], hi[3]; } FineModel;
static FineModel s_fine[FINE_MODELS];
static int s_nfine = -1, s_fine_on = 1;
void tj_rooms_choose(int fine) { s_fine_on = fine; }

/* "TJR2", models; each: key, keep, floor, triangles; keep x (section | 256: true depth, face); triangles x 48 */
static void fine_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* b = size > 8 ? (uint8_t*)malloc((size_t)size) : NULL;
    const int whole = b && fread(b, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    if (!whole || memcmp(b, "TJR2", 4)) { free(b); return; }
    uint32_t n;
    memcpy(&n, b + 4, 4);
    long at = 8;
    for (uint32_t i = 0; i < n && s_nfine < FINE_MODELS && at + 12 <= size; ++i) {   /* (b stays: the models are in it) */
        FineModel* m = &s_fine[s_nfine];
        memset(m, 0, sizeof *m);
        memcpy(&m->key, b + at, 4); memcpy(&m->nkeep, b + at + 4, 2); memcpy(&m->floor_kind, b + at + 6, 2); memcpy(&m->n, b + at + 8, 4);
        at += 12;
        if (m->n > 1000000u || at + 4L * m->nkeep + (long)PSX_MOD_FINE_BYTES * (long)m->n > size) return;
        m->keep = (const uint16_t*)(b + at);
        at += 4L * m->nkeep;
        m->corner = b + at;
        at += (long)PSX_MOD_FINE_BYTES * (long)m->n;
        for (int a = 0; a < 3; ++a) { m->lo[a] = 1e9f; m->hi[a] = -1e9f; }
        for (uint32_t k = 0; k < 3u * m->n; ++k) {
            int16_t p[3];
            memcpy(p, m->corner + 16u * k, 6);
            for (int a = 0; a < 3; ++a) {
                const float v = (float)p[a] / 16.0f;
                if (v < m->lo[a]) m->lo[a] = v;
                if (v > m->hi[a]) m->hi[a] = v;
            }
        }
        ++s_nfine;
    }
}
static int fine_ready(void) {
    if (!s_fine_on || !psx_mod_native_fine_supported()) return 0;
    if (s_nfine < 0) {
        s_nfine = 0;
        const char* d = getenv("TJ_ROOMS_DIR");
        static const char* const names[] = {"HALL", "KITCHEN", "LIVING", "DINING", "LAUNDRY", "GAMES", "STUDY", "GARDEN", "ALLEY",
                                            "CELLAR", "LANDING", "BEDROOM", "NURSERY", "BATHROOM", "ATTIC", "THINGS"};
        char path[1200];
        for (size_t i = 0; i < sizeof names / sizeof names[0] && !getenv("TJ_PLAIN_ROOMS"); ++i) {
            if (d) snprintf(path, sizeof path, "%s/%s.TJR", d, names[i]);
            else snprintf(path, sizeof path, "%s/ROOMS/%s.TJR", tj_data_folder(), names[i]);
            fine_file(path);
        }
    }
    return s_nfine > 0;
}
static uint32_t bytes_sig(uint32_t at, uint32_t n, uint32_t sig);
/* the model's corners and faces, as tools/rooms/house.py reads them in its file */
/* A fire, the clock, a fuse: the game writes other pictures into some of the model's faces as
 * time goes by (its FRMS block: frames, triangles, quads; first {face, clut, page, its uv},
 * then for each frame {clut, page, uv shift} a face). Those faces are not part of the key,
 * and what moves is a model of its own for each frame (FINE_PART | frame, the same key). */
#define FINE_PART 0x4000u
static int fine_frames(uint32_t model, uint32_t* tri, int* quads) {
    const uint32_t f = model + psx_mod_read_word(model + 8u);
    const int k = psx_mod_read_half(f + 4u), t = psx_mod_read_half(f + 6u), q = psx_mod_read_half(f + 8u);
    if (psx_mod_read_word(f) != 0x534D5246u || k < 1 || k > 64 || t + q < 1 || t + q > 64) return 0;
    *tri = (uint32_t)t; *quads = q;
    return k;
}
/* the frame the model is in now */
static int fine_frame(uint32_t model) {
    uint32_t t;
    int q;
    const int k = fine_frames(model, &t, &q);
    if (!k) return 0;
    const uint32_t f = model + psx_mod_read_word(model + 8u) + 12u, sec = t ? 0 : 1;
    const uint32_t e = model + psx_mod_read_word(model + 12u + 4u * sec) + 8u + (sec ? 20u : 16u) * psx_mod_read_half(f);
    const uint16_t clut = psx_mod_read_half(e + 10u), uv = psx_mod_read_half(e + 8u), uv0 = psx_mod_read_half(f + 6u);
    for (int i = 1; i < k; ++i) {
        const uint32_t w = f + 12u * t + 14u * (uint32_t)q + 6u * (t + (uint32_t)q) * (uint32_t)(i - 1);
        if (psx_mod_read_half(w) == clut && (uint16_t)(uv0 + psx_mod_read_half(w + 4u)) == uv) return i;
    }
    return 0;
}
static FineModel* fine_part(const FineModel* m, int frame) {
    for (int i = 0; m && i < s_nfine; ++i) if (s_fine[i].floor_kind == (FINE_PART | (unsigned)frame) && s_fine[i].key == m->key) return &s_fine[i];
    return NULL;
}
static FineModel* fine_of(uint32_t model, uint32_t vs, int nv, const int n[4]) {
    if (nv <= 0 || !fine_ready()) return NULL;
    uint32_t nt = 0;
    int nq = 0;
    const int moves = fine_frames(model, &nt, &nq);
    const uint32_t rec = model + psx_mod_read_word(model + 8u) + 12u;
    uint32_t key = bytes_sig(vs + 8u, 8u * (uint32_t)nv, 0x544Au);
    for (uint32_t s = 0; s < 4u; ++s) {
        const uint32_t faces = model + psx_mod_read_word(model + 12u + 4u * s) + 8u, z = s & 1u ? 20u : 16u;
        const int own = !moves || s > 1u ? 0 : s ? nq : (int)nt;
        for (int at = 0; at <= n[s];) {                      /* the runs between the faces that change */
            int next = n[s];
            for (int i = 0; i < own; ++i) {
                const int f = psx_mod_read_half(rec + (s ? 12u * nt + 14u * (uint32_t)i : 12u * (uint32_t)i));
                if (f >= at && f < next) next = f;
            }
            key = bytes_sig(faces + z * (uint32_t)at, z * (uint32_t)(next - at), key);
            at = next + 1;
            if (next == n[s]) break;
        }
    }
    FineModel* m = NULL;
    for (int i = 0; i < s_nfine && !m; ++i) if (s_fine[i].key == key && !s_fine[i].floor_kind) m = &s_fine[i];
    if (getenv("TJ_ROOMS_LOG")) { printf("TJ FINE %d %d %d %d %d key %08X %s\n", nv, n[0], n[1], n[2], n[3], key, m ? "yes" : "NO"); fflush(stdout); }
    return m;
}
/* the board along the floor's front edge, so many tiles long */
static FineModel* fine_band(int tiles) {
    if (!fine_ready()) return NULL;
    for (int i = 0; i < s_nfine; ++i) if (s_fine[i].floor_kind == 0x2000u && s_fine[i].key == (uint32_t)tiles) return &s_fine[i];
    return NULL;
}
static FineModel* fine_floor(int kind, int w, int d) {
    if (!fine_ready()) return NULL;
    for (int i = 0; i < s_nfine; ++i)
        if (s_fine[i].floor_kind == (FINE_FLOOR | (unsigned)kind) && s_fine[i].key == ((uint32_t)w << 16 | (uint32_t)d)) return &s_fine[i];
    return NULL;
}
/* 0: gone; 1: stays; 2: stays, at its true depth */
static int fine_keeps(const FineModel* m, int sec, int face) {
    for (int i = 0; i < m->nkeep; ++i)
        if ((m->keep[2 * i] & 255) == sec && m->keep[2 * i + 1] == face) return m->keep[2 * i] & 256 ? 2 : 1;
    return 0;
}
/* its number on the card */
static uint32_t fine_id(FineModel* m) {
    if (m->n && !psx_mod_native_room_model_ok(m->id)) m->id = psx_mod_native_room_fine(m->corner, m->n);
    return m->id;
}
/* the word that draws it; how: as for the model's own faces; dx, dz: the model's shift */
static uint32_t fine_word(FineModel* m, const PSXModNativeRoom* how, int dx, int dz) {
    const uint32_t id = fine_id(m);
    if (!id) return 0;
    PSXModNativeRoom o;
    memcpy(&o, how, offsetof(PSXModNativeRoom, cuts) + (size_t)how->ncuts * sizeof how->cuts[0]);
    for (int a = 0; a < 3; ++a) {
        if (!o.behind) for (int b = 0; b < 4; ++b) o.m[a][b] = (float)how->rt[a][b] / (b < 3 ? 4096.0f : 1.0f);
        o.m[a][3] += o.m[a][0] * (float)dx + o.m[a][2] * (float)dz;
    }
    return psx_mod_native_room(id, &o);
}
