/* Round-trip test of plugins/tomjerry_levels.c: clang -I plugins tools/res/wec_test.c plugins/tomjerry_levels.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tomjerry_levels.h"
int main(int argc, char** argv) {
    int bad = 0;
    for (int i = 1; i < argc; ++i) {
        FILE* f = fopen(argv[i], "rb"); if (!f) return 2;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        unsigned char* d = malloc(n); fread(d, 1, n, f); fclose(f);
        char* t; uint8_t* w; uint32_t wn; char err[256];
        if (!tj_wec_to_text(d, (uint32_t)n, argv[i], &t)) { printf("%s: no text\n", argv[i]); bad++; continue; }
        if (!tj_wec_from_text(t, &w, &wn, err, sizeof err)) { printf("%s: %s\n", argv[i], err); bad++; continue; }
        int same = wn == (uint32_t)n && !memcmp(w, d, n);
        printf("%s: %s (%ld bytes, text %zu)\n", argv[i], same ? "same" : "DIFFERENT", n, strlen(t));
        bad += !same;
    }
    return bad;
}
