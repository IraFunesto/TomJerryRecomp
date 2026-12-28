/* backs.c : which triangles of a piece are seen from their wrong side, where the game would draw nothing.
 * backs IN OUT AROUND : IN = triangles of 9 floats (y down, the front at -z); OUT = a byte each. AROUND 1: from all sides (what is thrown), 0: from the front */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define N 420
static float z[N * N]; static int who[N * N];
int main(int c, char **v) {
    if (c < 4) return 1;
    FILE *f = fopen(v[1], "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); const int n = (int)(ftell(f) / 36); rewind(f);
    float *T = malloc(36u * (size_t)n), *Q = malloc(36u * (size_t)n); unsigned char *o = calloc(1, (size_t)n);
    if (fread(T, 36, (size_t)n, f) != (size_t)n) return 1;
    fclose(f);
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (int i = 0; i < 9 * n; ++i) { if (T[i] < lo[i % 3]) lo[i % 3] = T[i]; if (T[i] > hi[i % 3]) hi[i % 3] = T[i]; }
    const int all = atoi(v[3]);
    for (int yaw = all ? 0 : -75; yaw < (all ? 360 : 76); yaw += all ? 30 : 25) for (int pitch = all ? -20 : 4; pitch <= 50; pitch += all ? 14 : 11) {
        const float a = yaw * .0174533f, b = -pitch * .0174533f, ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b); float R = 1;
        for (int i = 0; i < 3 * n; ++i) {
            const float x = T[3 * i] - (lo[0] + hi[0]) / 2, y = T[3 * i + 1] - (lo[1] + hi[1]) / 2, w = T[3 * i + 2] - (lo[2] + hi[2]) / 2, X = ca * x + sa * w, W = -sa * x + ca * w;
            Q[3 * i] = X; Q[3 * i + 1] = cb * y + sb * W; Q[3 * i + 2] = -sb * y + cb * W;
            if (fabsf(X) > R) R = fabsf(X);
            if (fabsf(Q[3 * i + 1]) > R) R = fabsf(Q[3 * i + 1]);
        }
        for (int i = 0; i < N * N; ++i) { z[i] = 1e9f; who[i] = 0; }
        for (int t = 0; t < n; ++t) {
            float p[3][3]; for (int k = 0; k < 9; ++k) p[k / 3][k % 3] = k % 3 == 2 ? Q[9 * t + k] : Q[9 * t + k] * (N * .48f / R) + N / 2;
            const float e = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]); if (fabsf(e) < 1e-7f) continue;
            int x0 = (int)fminf(p[0][0], fminf(p[1][0], p[2][0])), x1 = (int)fmaxf(p[0][0], fmaxf(p[1][0], p[2][0])) + 1, y0 = (int)fminf(p[0][1], fminf(p[1][1], p[2][1])), y1 = (int)fmaxf(p[0][1], fmaxf(p[1][1], p[2][1])) + 1;
            if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 >= N) x1 = N - 1; if (y1 >= N) y1 = N - 1;
            for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
                const float px = x + .5f, py = y + .5f, a0 = ((p[1][0] - px) * (p[2][1] - py) - (p[1][1] - py) * (p[2][0] - px)) / e, a1 = ((p[2][0] - px) * (p[0][1] - py) - (p[2][1] - py) * (p[0][0] - px)) / e, a2 = 1 - a0 - a1;
                if (a0 < 0 || a1 < 0 || a2 < 0) continue;
                const float d = a0 * p[0][2] + a1 * p[1][2] + a2 * p[2][2] + (e < 0 ? 0 : R * .0015f);     /* two of them back to back: the right one wins */
                if (d < z[y * N + x]) { z[y * N + x] = d; who[y * N + x] = e < 0 ? 0 : t + 1; }
            }
        }
        for (int i = 0; i < N * N; ++i) if (who[i]) o[who[i] - 1] = 1;
    }
    f = fopen(v[2], "wb"); if (!f) return 1; fwrite(o, 1, (size_t)n, f); fclose(f); return 0;
}
