/* see.c : a picture of fine models, drawn without the game. see IN OUT W H: IN = u32 triangles, float eye[3], yaw, pitch, f
 * (f < 0: parallel, -f = dots a unit), then positions (9 floats each), then colours (9 floats, 0..1) */
#define main light_main
#include "light.c"
#undef main
static float *Q;
static int first(const float *o, const float *d, float *u_, float *v_) {
    float inv[3], far_ = 1e9f; int got = -1; for (int a = 0; a < 3; ++a) inv[a] = 1.0f / (fabsf(d[a]) < 1e-9f ? 1e-9f : d[a]);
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
            float det = e[0] * p[0] + e[1] * p[1] + e[2] * p[2]; if (det < 1e-9f) continue; det = 1 / det;      /* only what faces the eye */
            float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * det; if (u < 0 || u > 1) continue;
            q[0] = s[1] * e[2] - s[2] * e[1]; q[1] = s[2] * e[0] - s[0] * e[2]; q[2] = s[0] * e[1] - s[1] * e[0];
            float v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * det; if (v < 0 || u + v > 1) continue;
            float w = (f[0] * q[0] + f[1] * q[1] + f[2] * q[2]) * det; if (w > .01f && w < far_) { far_ = w; got = I[i]; *u_ = u; *v_ = v; }
        }
    }
    return got;
}
int main(int c, char **v) {
    uint32_t nt; float g[6]; if (c < 5) return 1; const int W = atoi(v[3]), H = atoi(v[4]);
    FILE *f = fopen(v[1], "rb"); if (!f || fread(&nt, 4, 1, f) != 1 || fread(g, 4, 6, f) != 6) return 1;
    T = malloc(36u * nt); Q = malloc(36u * nt); I = malloc(4u * nt); B = malloc(sizeof *B * 2u * nt); if (fread(T, 36, nt, f) != nt || fread(Q, 36, nt, f) != nt) return 1;
    fclose(f); for (int i = 0; i < (int)nt; ++i) I[i] = i;
    B[0].at = 0; B[0].n = (int)nt; nb = 1; box(&B[0], 0, (int)nt); split(0);
    const float cy = cosf(g[3]), sy = sinf(g[3]), cp = cosf(g[4]), sp = sinf(g[4]); uint8_t *o = malloc(3u * (size_t)W * (size_t)H);
#pragma omp parallel for schedule(dynamic, 8)
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        float s[3] = {0};
        for (int k = 0; k < 4; ++k) {
            float X = (float)x - (float)W / 2 + ((float)(k & 1) + .5f) / 2, Y = (float)y - (float)H / 2 + ((float)(k >> 1) + .5f) / 2, a[3], e[3], d[3] = {0, 0, 1}, u, w; const float F = fabsf(g[5]);
            float l[3] = {0, 0, 0}; if (g[5] > 0) { d[0] = X / F; d[1] = Y / F; } else { l[0] = X / F; l[1] = Y / F; l[2] = -4000; }
#define RT(q, r) do { float y1 = q[1] * cp + q[2] * sp, z1 = -q[1] * sp + q[2] * cp; r[0] = q[0] * cy + z1 * sy; r[1] = y1; r[2] = -q[0] * sy + z1 * cy; } while (0)
            RT(d, a); RT(l, e); for (int i = 0; i < 3; ++i) e[i] += g[i]; norm(a);
            int t = first(e, a, &u, &w); for (int i = 0; i < 3; ++i) s[i] += t < 0 ? .36f : Q[9 * t + i] * (1 - u - w) + Q[9 * t + 3 + i] * u + Q[9 * t + 6 + i] * w;
        }
        for (int i = 0; i < 3; ++i) { float q = s[i] / 4; o[3 * (y * W + x) + i] = (uint8_t)(255 * (q < 0 ? 0 : q > 1 ? 1 : q)); }
    }
    f = fopen(v[2], "wb"); fprintf(f, "P6 %d %d 255\n", W, H); fwrite(o, 3, (size_t)W * (size_t)H, f); fclose(f); return 0;
}
