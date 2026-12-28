/* light.c : the light of a room, worked out once for every corner.
 * light IN OUT : IN = u32 triangles, corners, lamps; floats: the light from everywhere, the daylight (r g b each), where it comes from;
 * lamps {x,y,z, r,g,b, reach, size}; triangles 9 floats each, then corners {x,y,z, nx,ny,nz}
 * OUT = {r,g,b} floats a corner. y points down, the camera is at -z. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { float lo[3], hi[3]; int at, n; } Node;     /* n: triangles from at; 0: children at, at+1 */
static float *T; static int *I; static Node *B; static int nb;
static void box(Node *b, int at, int n) {
    for (int a = 0; a < 3; ++a) { b->lo[a] = 1e9f; b->hi[a] = -1e9f; }
    for (int i = at; i < at + n; ++i) for (int k = 0; k < 9; ++k) { float v = T[9 * I[i] + k]; if (v < b->lo[k % 3]) b->lo[k % 3] = v; if (v > b->hi[k % 3]) b->hi[k % 3] = v; }
}
static int axis;
static int cmp(const void *a, const void *b) {
    const float *p = T + 9 * *(const int*)a + axis, *q = T + 9 * *(const int*)b + axis; float d = p[0] + p[3] + p[6] - q[0] - q[3] - q[6]; return d < 0 ? -1 : d > 0;
}
static void split(int k) {
    Node *b = &B[k]; if (b->n <= 4) return;
    axis = 0; for (int a = 1; a < 3; ++a) if (b->hi[a] - b->lo[a] > b->hi[axis] - b->lo[axis]) axis = a;
    qsort(I + b->at, (size_t)b->n, sizeof *I, cmp);
    const int c = nb, h = b->n / 2; nb += 2;
    B[c].at = b->at; B[c].n = h; B[c + 1].at = b->at + h; B[c + 1].n = b->n - h; b->at = c; b->n = 0;
    box(&B[c], B[c].at, B[c].n); box(&B[c + 1], B[c + 1].at, B[c + 1].n); split(c); split(c + 1);
}
/* anything within far? */
static int hit(const float *o, const float *d, float far_) {
    float inv[3]; for (int a = 0; a < 3; ++a) inv[a] = 1.0f / (fabsf(d[a]) < 1e-9f ? 1e-9f : d[a]);
    int st[64], n = 0; st[n++] = 0;
    while (n) {
        const Node *b = &B[st[--n]]; float t0 = 0, t1 = far_;
        for (int a = 0; a < 3; ++a) { float u = (b->lo[a] - o[a]) * inv[a], v = (b->hi[a] - o[a]) * inv[a]; if (u > v) { float w = u; u = v; v = w; } if (u > t0) t0 = u; if (v < t1) t1 = v; }
        if (t0 > t1) continue;
        if (!b->n) { st[n++] = b->at; st[n++] = b->at + 1; continue; }
        for (int i = b->at; i < b->at + b->n; ++i) {
            const float *t = T + 9 * I[i]; float e[3], f[3], p[3], s[3], q[3];
            for (int a = 0; a < 3; ++a) { e[a] = t[3 + a] - t[a]; f[a] = t[6 + a] - t[a]; s[a] = o[a] - t[a]; }
            p[0] = d[1] * f[2] - d[2] * f[1]; p[1] = d[2] * f[0] - d[0] * f[2]; p[2] = d[0] * f[1] - d[1] * f[0];
            float det = e[0] * p[0] + e[1] * p[1] + e[2] * p[2]; if (fabsf(det) < 1e-9f) continue; det = 1 / det;
            float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * det; if (u < 0 || u > 1) continue;
            q[0] = s[1] * e[2] - s[2] * e[1]; q[1] = s[2] * e[0] - s[0] * e[2]; q[2] = s[0] * e[1] - s[1] * e[0];
            float v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * det; if (v < 0 || u + v > 1) continue;
            float w = (f[0] * q[0] + f[1] * q[1] + f[2] * q[2]) * det; if (w > .01f && w < far_) return 1;
        }
    }
    return 0;
}
static float van(uint32_t i) { i = (i << 16) | (i >> 16); i = (i & 0x55555555u) << 1 | (i & 0xAAAAAAAAu) >> 1; i = (i & 0x33333333u) << 2 | (i & 0xCCCCCCCCu) >> 2; i = (i & 0x0F0F0F0Fu) << 4 | (i & 0xF0F0F0F0u) >> 4; i = (i & 0x00FF00FFu) << 8 | (i & 0xFF00FF00u) >> 8; return (float)i * 2.3283064e-10f; }
static float norm(float *v) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 0) for (int a = 0; a < 3; ++a) v[a] /= l; return l; }
int main(int c, char **v) {
    uint32_t h[3]; float E[9], LAMP[16][8]; if (c < 3) return 1;
    FILE *f = fopen(v[1], "rb"); if (!f || fread(h, 4, 3, f) != 3 || h[2] > 16 || fread(E, 4, 9, f) != 9 || fread(LAMP, 32, h[2], f) != h[2]) return 1;
    const int nt = (int)h[0], nv = (int)h[1];
    T = malloc(36u * h[0]); I = malloc(4u * h[0]); B = malloc(sizeof *B * 2u * h[0]); float *P = malloc(24u * h[1]), *O = malloc(12u * h[1]);
    if (fread(T, 36, h[0], f) != h[0] || fread(P, 24, h[1], f) != h[1]) return 1;
    fclose(f);
    for (int i = 0; i < nt; ++i) I[i] = i;
    B[0].at = 0; B[0].n = nt; nb = 1; box(&B[0], 0, nt); split(0);
#pragma omp parallel for schedule(dynamic, 256)
    for (int i = 0; i < nv; ++i) {
        float *p = P + 6 * i, n[3] = {p[3], p[4], p[5]}, a[3] = {fabsf(n[0]) < .7f, fabsf(n[0]) >= .7f, 0}, x[3], y[3], o[3];
        norm(n);
        x[0] = a[1] * n[2] - a[2] * n[1]; x[1] = a[2] * n[0] - a[0] * n[2]; x[2] = a[0] * n[1] - a[1] * n[0]; norm(x);
        y[0] = n[1] * x[2] - n[2] * x[1]; y[1] = n[2] * x[0] - n[0] * x[2]; y[2] = n[0] * x[1] - n[1] * x[0];
        for (int k = 0; k < 3; ++k) o[k] = p[k] + n[k] * .8f;
        float near_ = 0, wide = 0; enum { R = 160 };
        for (int r = 0; r < R; ++r) {
            float u = ((float)r + .5f) / R, w = 6.2831853f * van((uint32_t)r + 1u), s = sqrtf(u), z = sqrtf(1 - u), d[3];
            for (int k = 0; k < 3; ++k) d[k] = s * cosf(w) * x[k] + s * sinf(w) * y[k] + z * n[k];
            near_ += !hit(o, d, 45); wide += !hit(o, d, 260);
        }
        near_ /= R; wide /= R;
        /* a corner that lies inside something else: no light of its own (house.py takes its neighbours') */
        { int in = 0; for (int r = 0; r < 32; ++r) { float u = ((float)r + .5f) / 32, w = 6.2831853f * van((uint32_t)r + 1u), s = sqrtf(u), z = sqrtf(1 - u), d[3]; for (int k = 0; k < 3; ++k) d[k] = s * cosf(w) * x[k] + s * sinf(w) * y[k] + z * n[k]; in += hit(o, d, 13); } if (in >= 29) { O[3 * i] = O[3 * i + 1] = O[3 * i + 2] = -1; continue; } }
        const float ao = .45f * near_ + .55f * wide;
        /* the daylight, from above, in front and to the left */
        float key = 0; float L[3] = {E[6], E[7], E[8]}; norm(L);
        for (int r = 0; r < 24; ++r) {
            float t = 6.2831853f * van((uint32_t)r + 1u), q = .13f * sqrtf(((float)r + .5f) / 24), d[3] = {L[0] + q * cosf(t), L[1] + q * sinf(t) * .6f, L[2] + q * sinf(t)}; norm(d);
            float m = d[0] * n[0] + d[1] * n[1] + d[2] * n[2]; if (m > 0 && !hit(o, d, 900)) key += m / 24;
        }
        float out[3]; for (int k = 0; k < 3; ++k) out[k] = .10f + E[k] * ao + E[3 + k] * key;
        for (int l = 0; l < (int)h[2]; ++l) {
            float sum = 0;
            for (int r = 0; r < 12; ++r) {
                float t = 6.2831853f * van((uint32_t)r + 1u), z = 2 * ((float)r + .5f) / 12 - 1, q = sqrtf(1 - z * z), d[3] = {LAMP[l][0] + LAMP[l][7] * q * cosf(t) - o[0], LAMP[l][1] + LAMP[l][7] * z - o[1], LAMP[l][2] + LAMP[l][7] * q * sinf(t) - o[2]};
                float len = norm(d), m = d[0] * n[0] + d[1] * n[1] + d[2] * n[2]; if (m <= 0 || len > 900) continue;
                if (hit(o, d, len - LAMP[l][7] - 34)) continue;           /* (its own shade does not count) */
                sum += m / 12 / (1 + (len / LAMP[l][6]) * (len / LAMP[l][6]) * 2.2f);
            }
            for (int k = 0; k < 3; ++k) out[k] += LAMP[l][3 + k] * sum;
        }
        memcpy(O + 3 * i, out, 12);
    }
    f = fopen(v[2], "wb"); fwrite(O, 12, h[1], f); fclose(f); return 0;
}
