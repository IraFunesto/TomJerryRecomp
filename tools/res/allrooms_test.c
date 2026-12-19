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
    uint8_t* out; uint32_t size; char err[200];
    if (!tj_allrooms_upgrade(old, n, fin, fs, 15, NULL, &out, &size, err, sizeof err)) { printf("fail: %s\n", err); return 1; }
    FILE* f = fopen(argv[3], "wb"); fwrite(out, 1, size, f); fclose(f);
    char* text; if (!tj_wec_to_text(out, size, "ALLROOMS", &text)) { printf("to_text failed\n"); return 1; }
    uint8_t* back; uint32_t bs; if (!tj_wec_from_text(text, &back, &bs, err, sizeof err) || bs != size || memcmp(back, out, size)) { printf("round trip differs %s\n", err); return 1; }
    printf("ok %u bytes\n", size); return 0;
}
