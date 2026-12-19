#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tomjerry_levels.h"
static uint8_t* rd(const char* p, uint32_t* n) {
    FILE* f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = (uint32_t)ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t* b = malloc(*n); fread(b, 1, *n, f); fclose(f); return b;
}
int main(int argc, char** argv) {
    uint32_t n; uint8_t* old = rd(argv[1], &n);
    const uint8_t* fin[15]; uint32_t fs[15];
    for (int i = 0; i < 15; ++i) { char p[256]; snprintf(p, sizeof p, "%s/LEVEL%d.WEC", argv[2], i + 1); fin[i] = rd(p, &fs[i]); }
    for (int l = 0; l < 15; ++l) {
        uint8_t* out; uint32_t size; char err[200];
        if (!tj_open_house(old, n, fin[l], fs[l], fin, fs, 15, &out, &size, err, sizeof err)) { printf("%d fail: %s\n", l + 1, err); continue; }
        char p[256]; snprintf(p, sizeof p, "%s/OPEN%d_c.WEC", argv[3], l + 1);
        FILE* f = fopen(p, "wb"); fwrite(out, 1, size, f); fclose(f);
        free(out);
    }
    return 0;
}
