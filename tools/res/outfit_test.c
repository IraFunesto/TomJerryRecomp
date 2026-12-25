/* outfit_test GRAPHICS_GAME_FOLDER OUT_FOLDER: writes the dressed models and
 * their pictures (plugins/tomjerry_outfit_build.h), to look at them outside the game.
 *   gcc -O2 -I plugins tools/res/outfit_test.c -o outfit_test -lm */
#include <stdio.h>
#include "tomjerry_outfit_build.h"
static uint8_t* load(const char* dir, const char* name, uint32_t* size) {
    char p[1200]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE* f = fopen(p, "rb"); if (!f) { printf("no %s\n", p); exit(1); }
    fseek(f, 0, SEEK_END); *size = (uint32_t)ftell(f); rewind(f);
    uint8_t* d = malloc(*size + 16u); if (fread(d, 1, *size, f) != *size) exit(1);
    fclose(f); return d;
}
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    static const char* const name[] = {"THIEF", "FRENCH", "POLICE", "TYROL", "MUSKETJ", "BATHER", "WINTER", "SAILOR", "MUSKETT", "SWIMSUIT", "HOLIDAY", "COWBOY", "SHERIFF", "DEVIL", "SKIER", "PILOT", "BEACH", "EXPLORER", "GALA"};
    static const struct { const char *body, *vct, *tag; int bare; } k_body[] = {{"TMERGE1", "TOM", "", 0}, {"TOMVP", "TOMVP", "_VP", 1}, {"TOMC", "TOMC", "_C", 0}, {"JMERGE1", "JERRY", "", 0}};
    static const char* const k_cast[] = {"", "QUACKERS", "SPIKE", "TOODLES"};
    static CbMesh mesh; static CbOutfitPic pic; static uint8_t out[400000];
    uint32_t n, nv, nb, no = 0, nov = 0;
    const CbArt art = {load(argv[1], "TPAGE008.RAW", &n), load(argv[1], "TPAGE015.RAW", &n)};
    for (int who = OUT_THIEF; who < OUT_END; ++who) for (int b = cb_outfit_tom(who) ? 0 : 3; b < (cb_outfit_tom(who) ? 3 : 4); ++b) {
        char s[64], p[1200]; CbModel m, own = {0};
        const int cast = cb_base(who);
        snprintf(s, sizeof s, "%s.M3D", k_body[b].body); uint8_t* d = load(argv[1], s, &nb);
        snprintf(s, sizeof s, "%s.VCT", k_body[b].vct); uint8_t* v = load(argv[1], s, &nv);
        uint8_t *od = NULL, *ov = NULL;
        if (cast) {
            snprintf(s, sizeof s, "%s.M3D", k_cast[cast]); od = load(argv[1], s, &no);
            snprintf(s, sizeof s, "%s.VCT", k_cast[cast]); ov = load(argv[1], s, &nov);
        }
        const int slot = who & 3;
        int ok = cb_open(&m, d, nb);
        if (ok && cast) ok = cb_open(&own, od, no) && cb_mesh(&mesh, cast, &own, ov, nov, &m, v, nv, k_body[b].bare) && cb_dress_mesh(&mesh, &pic, who, slot, m.bones, &art, 1, k_body[b].bare && cast != CAST_TOODLES);
        else if (ok) ok = cb_dress(&mesh, &pic, who, slot, &m, v, nv, &art, 1, k_body[b].bare);
        if (!ok) { printf("%s%s: no\n", name[who - OUT_THIEF], k_body[b].tag); continue; }
        static CbMesh full;
        if (m.bones == 7 && !cb_spring(&mesh, &full, who, slot)) printf("no spring\n");
        if (b == 0) full = mesh;
        const uint32_t size = cb_write(out, sizeof out, &m, &mesh, cast, NULL, 0u);
        printf("%s%s: %d vertices (%d), %d (%d) + %d polygons, %u bytes (%u), %d colours\n", name[who - OUT_THIEF], k_body[b].tag, mesh.nv, m.nv, mesh.ntri, m.ntri, mesh.nquad, size, nb, pic.n);
        snprintf(p, sizeof p, "%s/%s%s.M3D", argv[2], name[who - OUT_THIEF], k_body[b].tag); FILE* f = fopen(p, "wb"); fwrite(out, 1, size, f); fclose(f);
        if (b % 3 == 0) { snprintf(p, sizeof p, "%s/%s.PIC", argv[2], name[who - OUT_THIEF]); f = fopen(p, "wb"); fputc(slot, f); fwrite(pic.image, 1, sizeof pic.image, f); fclose(f); }
    }
    return 0;
}
