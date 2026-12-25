/* cast_test GRAPHICS_GAME_FOLDER OUT_FOLDER: writes the models the character
 * option makes (plugins/tomjerry_cast_build.h), to look at them outside the game.
 *   gcc -O2 -I plugins tools/res/cast_test.c -o cast_test -lm */
#include <stdio.h>
#include "tomjerry_cast_build.h"

static uint8_t* load(const char* dir, const char* name, uint32_t* size) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE* f = fopen(p, "rb");
    if (!f) { printf("no %s\n", p); exit(1); }
    fseek(f, 0, SEEK_END); *size = (uint32_t)ftell(f); rewind(f);
    uint8_t* d = malloc(*size + 16u);
    if (fread(d, 1, *size, f) != *size) exit(1);
    fclose(f);
    return d;
}
static void save(const char* dir, const char* name, const char* ext, const uint8_t* d, uint32_t n) {
    char p[1200];
    snprintf(p, sizeof p, "%s/%s.%s", dir, name, ext);
    FILE* f = fopen(p, "wb");
    if (!f) exit(1);
    fwrite(d, 1, n, f); fclose(f);
}
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    static const struct { int who; const char *own, *body, *vct, *out; int plain; } k[] = {
        {CAST_QUACKERS, "QUACKERS", "JMERGE1", "JERRY", "Q1", 0}, {CAST_QUACKERS, "QUACKERS", "JMERGE2", "JERRY", "Q2", 0},
        {CAST_SPIKE, "SPIKE", "TMERGE1", "TOM", "S1", 0}, {CAST_SPIKE, "SPIKE", "TMERGE2", "TOM", "S2", 0}, {CAST_SPIKE, "SPIKE", "TOMVP", "TOMVP", "SVP", 1},
        {CAST_TOODLES, "TOODLES", "TMERGE1", "TOM", "T1", 0}, {CAST_TOODLES, "TOODLES", "TMERGE2", "TOM", "T2", 0}, {CAST_TOODLES, "TOODLES", "TOMVP", "TOMVP", "TVP", 1},
        {CAST_SPIKE, "SPIKE", "TOMC", "TOMC", "SC", 0}, {CAST_TOODLES, "TOODLES", "TOMC", "TOMC", "TC", 0}};
    static CbMesh mesh;
    static uint8_t out[400000];
    for (int i = 0; i < (int)CB_N(k); ++i) {
        char n[64]; uint32_t a, b, c, d, e;
        snprintf(n, sizeof n, "%s.M3D", k[i].own); uint8_t* own = load(argv[1], n, &a);
        snprintf(n, sizeof n, "%s.VCT", k[i].own); uint8_t* ovc = load(argv[1], n, &b);
        snprintf(n, sizeof n, "%s.M3D", k[i].body); uint8_t* body = load(argv[1], n, &c);
        snprintf(n, sizeof n, "%s.VCT", k[i].vct); uint8_t* bvc = load(argv[1], n, &d);
        CbModel mo, mb;
        if (!cb_open(&mo, own, a) || !cb_open(&mb, body, c)) { printf("%s: bad model\n", k[i].out); return 1; }
        if (!cb_mesh(&mesh, k[i].who, &mo, ovc, b, &mb, bvc, d, k[i].plain)) { printf("%s: no mesh\n", k[i].out); return 1; }
        const uint32_t sz = cb_write(out, sizeof out, &mb, &mesh, k[i].who, NULL, 0u);
        printf("%s: %d vertices, %d + %d polygons, %u bytes (room %u), colours %d of %u\n", k[i].out, mesh.nv, mesh.ntri, mesh.nquad, sz, c, 12 + 4 * mesh.nv, d);
        if (!sz) return 1;
        save(argv[2], k[i].out, "M3D", out, sz);
        if (k[i].who != CAST_QUACKERS) {
            snprintf(n, sizeof n, "%s.M3A", k[i].own); uint8_t* eye = load(argv[1], n, &e);
            printf("  eyes: %u\n", cb_write_eyes(out, sizeof out, eye, e, &mesh, k[i].who == CAST_TOODLES));
        }
    }
    /* the faces */
    uint32_t n;
    uint8_t *sheet = load(argv[1], "ONE512.BOT", &n), *inf = load(argv[1], "ONE.INF", &n);
    uint8_t *page = load(argv[1], "TPAGE008.RAW", &n), *cluts = load(argv[1], "TPAGE015.RAW", &n), *eyes = load(argv[1], "TOODLES.M3A", &n);
    uint32_t a;
    uint8_t *mt = load(argv[1], "TOODLES.M3D", &a), *vt = load(argv[1], "TOODLES.VCT", &n);
    CbModel m; CbFace f;
    if (!cb_open(&m, mt, a)) return 1;
    for (int i = 0; i < 8; ++i) {
        printf("face %d: %d", 89 + i, cb_face_read(&f, sheet, inf, 78) && cb_face_write(sheet, inf, 89 + i, &f));
        const int ok = i < 4 ? cb_face_read(&f, sheet, inf, 84 + (i & 1)) : cb_face_draw(&f, &m, vt, 18, 0.6f, page, cluts, eyes, i & 1 ? 1 : 2);
        printf(", %d: %d\n", 97 + i, ok && cb_face_write(sheet, inf, 97 + i, &f));
    }
    /* the portraits of the menu (FEONE.BOT beside GAME) */
    uint8_t* menu = load(argv[1], "../FRONTEND/FEONE.BOT", &n);
    static const struct { const char* name; int bone, role, state; float yaw; } k_pic[] = {
        {"QUACKERS", 5, 0, 0, -0.6f}, {"SPIKE", 3, 1, 0, 0.6f}, {"TOODLES", 18, 1, 2, 0.6f}};
    for (int i = 0; i < 3; ++i) {
        char s[32];
        static float head[CB_HEAD_W * CB_HEAD_H * 4];
        static CbPortrait pic;
        snprintf(s, sizeof s, "%s.M3D", k_pic[i].name); mt = load(argv[1], s, &a);
        snprintf(s, sizeof s, "%s.VCT", k_pic[i].name); vt = load(argv[1], s, &n);
        if (!cb_open(&m, mt, a)) return 1;
        printf("portrait %s: %d\n", k_pic[i].name, cb_head_draw(head, CB_HEAD_W, CB_HEAD_H, &m, vt, k_pic[i].bone, k_pic[i].yaw, page, cluts,
                                                                k_pic[i].state ? eyes : NULL, k_pic[i].state));
        cb_portrait_make(&pic, menu, k_pic[i].role, head);
        save(argv[2], k_pic[i].name, "PIC", (uint8_t*)&pic, sizeof pic);
    }
    save(argv[2], "ONE512", "BOT", sheet, 262144);
    return 0;
}
