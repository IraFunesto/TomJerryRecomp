/* icon_test GRAPHICS_FOLDER OUT.raw: the drawn faces (plugins/tomjerry_icon_build.h)
 * outside the game: the large ones, then 8 small ones each, as r, g, b, a bytes.
 *   gcc -O2 -I plugins tools/res/icon_test.c -o icon_test -lm */
#include <stdio.h>
#include "tomjerry_outfit_build.h"
#include "tomjerry_icon_build.h"
static uint8_t* load(const char* dir, const char* name) {
    char p[1200]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE* f = fopen(p, "rb"); if (!f) { printf("no %s\n", p); exit(1); }
    fseek(f, 0, SEEK_END); const long n = ftell(f); rewind(f);
    uint8_t* d = calloc(1, (size_t)n + 16); if (fread(d, 1, (size_t)n, f) != (size_t)n) exit(1); fclose(f); return d;
}
static void put(FILE* f, const uint8_t* px, const uint16_t* pal, int n) {
    for (int i = 0; i < n; ++i) { const uint16_t c = pal[px[i]]; const uint8_t o[4] = {(uint8_t)((c & 31) << 3), (uint8_t)((c >> 5 & 31) << 3), (uint8_t)((c >> 10 & 31) << 3), c ? 255 : 0}; fwrite(o, 1, 4, f); }
}
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    uint8_t *menu = load(argv[1], "FRONTEND/FEONE.BOT"), *sheet = load(argv[1], "GAME/ONE512.BOT"), *inf = load(argv[1], "GAME/ONE.INF");
    FILE* f = fopen(argv[2], "wb");
    int k[OUT_END - 1], n = 0;
    for (int i = 1; i < OUT_END; ++i) k[n++] = i;
    for (int i = 0; i < n; ++i) { static CbPortrait o; ic_portrait(&o, menu, k[i]); put(f, &o.px[0][0], o.pal, CB_PIC * CB_PIC); }
    for (int i = 0; i < n; ++i) for (int e = 0; e < 8; ++e) { CbFace o; if (!ic_small(&o, sheet, inf, k[i], e)) printf("no face %d %d\n", i, e); put(f, &o.px[0][0], o.pal, CB_FACE_W * CB_FACE_H); }
    fclose(f);
    return 0;
}
