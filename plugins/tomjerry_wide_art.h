/*
 * What is beside the menus' pictures (tomjerry_wide.c): the disc holds them cut
 * at 640x480, so the walls and floors are carried on from the rows of the
 * picture's own edge, and what the edge cuts through is drawn here, as shapes in
 * the picture's coordinates (x below 0, or from 640 on), at the window's size.
 *
 * A line of a scene:
 *   h X Y0 Y1                rows Y0..Y1 as they are at column X, all the way
 *   n Y0 Y1                  as h from the edge itself, mirrored: a texture
 *   v [COLOUR]               as h, softly: a shade, turning into COLOUR far out
 *   r COLOUR X0 Y0 X1 Y1     a box
 *   s COLOUR X W STEP Y0 Y1  stripes, both ways from X
 *   q COLOUR SIZE X Y        squares of a board, both ways, Y0 0 to 480
 *   t COLOUR                 the kitchen floor's tiles, from row 301 down
 *   e COLOUR ALPHA CX CY RX RY   a shadow
 *   c X Y R                  a puff of cloud
 *   p COLOUR WIDTH X,Y ...   a shape and its black outline; X,Y! a corner
 *   l COLOUR WIDTH X,Y ...   a line
 *   m X0 Y0 X1 Y1 FLIP TO DOWN L T R B
 *                            this part of the picture again, TO further (FLIP 1: at TO - X), DOWN
 *                            lower, its four edges fading over L T R B
 *   i K SCALE TURN LINE U V X Y A>B.. U,V ...
 *                            a piece of the game's own picture K (k_sources), read from the
 *                            pack of whoever plays: what is inside the outline (quarters of a
 *                            point), turned (SCALE below 0: mirrored first), its U V put at X Y,
 *                            an outline LINE wide round it; the colour A becomes B, and so on
 *   b X,Y,R ...              a soft cloud round these circles
 *   w D Y>Y1 ...            beside the picture, what is at Y is bent to Y1, over D columns
 * A line after + is only for who has the pack, after - only for who has not.
 */
typedef struct { uint32_t* p; int w, h; float s, x0; float* a;  int bare, soft; float join; } Art;   /* s: window rows a row of the picture; x0: the column of pixel 0; join: the picture's column where the two meet, 0: at its edge; soft: parts of the picture were laid on it */
typedef struct { const uint8_t* rgb; int w; const uint32_t* edge[2]; } ArtPicture;   /* 480 rows of w; if there, its first and last ART_EDGE columns four times as fine */
#define ART_EDGE 84
/* a part of picture k, four times as fine: 1 if it is there */
static int art_source(int k, int x, int y, int w, int h, uint32_t* out);
/* between the points of a picture of w x h, x and y in points */
static uint32_t art_between(const uint32_t* p, int w, int h, float x, float y) {
    x -= 0.5f; y -= 0.5f;
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    if (x > (float)w - 1.001f) x = (float)w - 1.001f;
    if (y > (float)h - 1.001f) y = (float)h - 1.001f;
    const uint32_t fx = (uint32_t)((x - floorf(x)) * 256.0f), fy = (uint32_t)((y - floorf(y)) * 256.0f), w3 = fx * fy >> 8, w1 = fx - w3, w2 = fy - w3, w0 = 256u - fx - fy + w3;
    const uint32_t* q = p + (size_t)y * (size_t)w + (size_t)x;
    const uint32_t rb = ((q[0] & 0xFF00FFu) * w0 + (q[1] & 0xFF00FFu) * w1 + (q[w] & 0xFF00FFu) * w2 + (q[w + 1] & 0xFF00FFu) * w3) >> 8 & 0xFF00FFu;
    const uint32_t g = ((q[0] & 0xFF00u) * w0 + (q[1] & 0xFF00u) * w1 + (q[w] & 0xFF00u) * w2 + (q[w + 1] & 0xFF00u) * w3) >> 8 & 0xFF00u;
    return 0xFF000000u | rb | g;
}

/* the pictures' colours (as the disc has them) become the screen's, of 32 steps each */
static uint32_t art_shown(uint32_t c) {
    uint32_t o = 0;
    for (int k = 0; k < 24; k += 8) { uint32_t q = ((c >> k & 255u) + 4u) >> 3; if (q > 31u) q = 31u; o |= (q << 3 | q >> 2) << k; }
    return o;
}
static void art_mix(uint32_t* d, uint32_t c, float a) {
    if (a <= 0.0f) return;
    if (a > 1.0f) a = 1.0f;
    const uint32_t k = (uint32_t)(a * 256.0f + 0.5f), o = *d;
    const uint32_t rb = ((o & 0xFF00FFu) * (256u - k) + (c & 0xFF00FFu) * k) >> 8 & 0xFF00FFu;
    const uint32_t g = ((o & 0xFF00u) * (256u - k) + (c & 0xFF00u) * k) >> 8 & 0xFF00u;
    *d = 0xFF000000u | rb | g;
}
/* the area an outline covers in each pixel, added up along the rows */
static void art_edge(Art* t, float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    const float dir = y0 < y1 ? 1.0f : -1.0f;
    if (y0 > y1) { float k = x0; x0 = x1; x1 = k; k = y0; y0 = y1; y1 = k; }
    if (y1 <= 0.0f || y0 >= (float)t->h) return;
    const float dx = (x1 - x0) / (y1 - y0), wide = (float)t->w;
    if (y0 < 0.0f) { x0 -= y0 * dx; y0 = 0.0f; }
    if (y1 > (float)t->h) y1 = (float)t->h;
    float x = x0;
    for (int y = (int)y0; y < t->h && (float)y < y1; ++y) {
        float* row = t->a + (size_t)y * (size_t)(t->w + 2);
        const float top = y0 > (float)y ? y0 : (float)y, low = y1 < (float)(y + 1) ? y1 : (float)(y + 1), dy = low - top;
        const float xn = x + dx * dy, d = dy * dir;
        float a = x < xn ? x : xn, b = x < xn ? xn : x;
        x = xn;
        if (a >= wide) continue;                   /* right of it all: covers nothing here */
        if (b <= 0.0f) { row[0] += d; continue; }
        if (a < 0.0f) a = 0.0f;
        if (b > wide) b = wide;
        const int ia = (int)a, ib = (int)ceilf(b);
        if (ib <= ia + 1) { const float m = 0.5f * (a + b) - (float)ia; row[ia] += d * (1.0f - m); row[ia + 1] += d * m; }
        else {
            const float s = 1.0f / (b - a), f = a - (float)ia, first = 0.5f * s * (1.0f - f) * (1.0f - f);
            const float l = b - (float)ib + 1.0f, last = 0.5f * s * l * l;
            row[ia] += d * first;
            if (ib == ia + 2) row[ia + 1] += d * (1.0f - first - last);
            else {
                const float one = s * (1.5f - f);
                row[ia + 1] += d * (one - first);
                for (int i = ia + 2; i < ib - 1; ++i) row[i] += d * s;
                row[ib - 1] += d * (1.0f - (one + (float)(ib - ia - 3) * s) - last);
            }
            row[ib] += d * last;
        }
    }
}
static void art_paint(Art* t, uint32_t colour, float alpha) {
    for (int y = 0; y < t->h; ++y) {
        float* row = t->a + (size_t)y * (size_t)(t->w + 2), sum = 0.0f;
        uint32_t* d = t->p + (size_t)y * (size_t)t->w;
        for (int x = 0; x < t->w; ++x) {
            sum += row[x];
            const float c = fabsf(sum);
            if (c > 0.002f) art_mix(d + x, colour, (c < 1.0f ? c : 1.0f) * alpha);
        }
        memset(row, 0, (size_t)(t->w + 2) * sizeof *row);
    }
}
#define ART_POINTS 2048
static void art_polygon(Art* t, const float* xy, int n) {   /* window points */
    for (int i = 0; i < n; ++i) { const int j = (i + 1) % n; art_edge(t, xy[2 * i], xy[2 * i + 1], xy[2 * j], xy[2 * j + 1]); }
}
static void art_stroke(Art* t, const float* xy, int n, float width, int closed) {
    const float r = width * 0.5f;
    float q[32];
    for (int i = 0; i < n - !closed; ++i) {
        const float* a = xy + 2 * i; const float* b = xy + 2 * ((i + 1) % n);
        const float dx = b[0] - a[0], dy = b[1] - a[1], l = sqrtf(dx * dx + dy * dy);
        if (l < 1e-4f) continue;
        const float nx = -dy / l * r, ny = dx / l * r;
        const float box[8] = {a[0] + nx, a[1] + ny, a[0] - nx, a[1] - ny, b[0] - nx, b[1] - ny, b[0] + nx, b[1] + ny};   /* turning as the round ends do */
        art_polygon(t, box, 4);
    }
    if (width > 1.6f) for (int i = 0; i < n; ++i) {
        for (int k = 0; k < 12; ++k) { const float g = (float)k * 0.5235988f; q[2 * k] = xy[2 * i] + r * cosf(g); q[2 * k + 1] = xy[2 * i + 1] + r * sinf(g); }
        art_polygon(t, q, 12);
    }
}
/* the points of a line of a scene, made round between them -> window points */
static int art_points(const Art* t, const char* c, float* out, int closed) {
    float p[128][2]; uint8_t corner[128]; int n = 0, k = 0;
    while (n < 128) {
        char* e;
        while (*c == ' ') ++c;
        const float x = strtof(c, &e);
        if (e == c || *e != ',') break;
        p[n][0] = x; p[n][1] = strtof(e + 1, &e);
        corner[n] = *e == '!';
        c = e + corner[n++];
    }
    for (int i = 0; i < n - !closed && k < ART_POINTS - 9; ++i) {
        const float* b = p[i]; const float* d = p[(i + 1) % n];
        const int ends = !closed && i == 0, ende = !closed && i == n - 2;
        const float* a = corner[i] || ends ? b : p[(i + n - 1) % n];
        const float* f = corner[(i + 1) % n] || ende ? d : p[(i + 2) % n];
        const int steps = corner[i] && corner[(i + 1) % n] ? 1 : 9;
        for (int s = 0; s < steps; ++s, ++k) for (int z = 0; z < 2; ++z) {
            const float u = (float)s / (float)steps, u2 = u * u, u3 = u2 * u;
            const float v = 0.5f * (2.0f * b[z] + (d[z] - a[z]) * u + (2.0f * a[z] - 5.0f * b[z] + 4.0f * d[z] - f[z]) * u2 + (3.0f * b[z] - a[z] - 3.0f * d[z] + f[z]) * u3);
            out[2 * k + z] = z ? v * t->s : (v - t->x0) * t->s;
        }
    }
    if (!closed && n) { out[2 * k] = (p[n - 1][0] - t->x0) * t->s; out[2 * k + 1] = p[n - 1][1] * t->s; ++k; }
    return k;
}
static void art_box(Art* t, uint32_t c, float x0, float y0, float x1, float y1) {
    const float q[8] = {(x0 - t->x0) * t->s, y0 * t->s, (x1 - t->x0) * t->s, y0 * t->s, (x1 - t->x0) * t->s, y1 * t->s, (x0 - t->x0) * t->s, y1 * t->s};
    art_polygon(t, q, 4); art_paint(t, c, 1.0f);
}
static uint32_t art_at(const ArtPicture* f, float x, float y) {   /* between the picture's points */
    if (f->edge[0] && x < (float)ART_EDGE) return art_between(f->edge[0], 4 * ART_EDGE, 1920, 4.0f * x, 4.0f * y);
    if (f->edge[1] && x > (float)(f->w - ART_EDGE)) return art_between(f->edge[1], 4 * ART_EDGE, 1920, 4.0f * (x - (float)(f->w - ART_EDGE)), 4.0f * y);
    x -= 0.5f; y -= 0.5f;
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    if (x > (float)(f->w - 1)) x = (float)(f->w - 1);
    if (y > 479.0f) y = 479.0f;
    const int ix = (int)x, iy = (int)y, jx = ix + 1 < f->w ? ix + 1 : ix, jy = iy < 479 ? iy + 1 : iy;
    const float fx = x - (float)ix, fy = y - (float)iy;
    uint32_t c = 0xFF000000u;
    for (int k = 0; k < 3; ++k) {
        const float a = f->rgb[3 * (iy * f->w + ix) + k], b = f->rgb[3 * (iy * f->w + jx) + k], d = f->rgb[3 * (jy * f->w + ix) + k], e = f->rgb[3 * (jy * f->w + jx) + k];
        c |= (uint32_t)((a + (b - a) * fx) * (1.0f - fy) + (d + (e - d) * fx) * fy + 0.5f) << (16 - 8 * k);
    }
    return c;
}
/* The floor's tiles: their long edges meet at 326.2, 56; one passes 101 further every column. */
/* (measured on the pictures: at the left the rows lie a little higher than at the right) */
static const float k_tiles[2][5] = {{301.6f, 329.9f, 365.86f, 413.95f, 480.0f}, {301.6f, 329.75f, 366.62f, 415.05f, 480.0f}};
static void art_tiles(Art* t, uint32_t colour) {
    for (int r = 0; r < 4; ++r) for (int k = -40; k < 40; ++k) {
        if (!((k + r) & 1)) continue;
        const float* rows = k_tiles[t->join > 320.0f];
        const int blue = colour == 0x023F6Fu;
        const float y0 = rows[r] - (blue && r == 1 ? 0.4f : 0.0f), y1 = rows[r + 1] - (blue && r == 0 ? 0.4f : 0.0f);
        const float a = (y0 - 56.05f) * 0.23911f, b = (y1 - 56.05f) * 0.23911f, m = (float)k - 0.319f;
        const float q[8] = {326.15f + a * m, y0, 326.15f + a * (m + 1.0f), y0, 326.15f + b * (m + 1.0f), y1, 326.15f + b * m, y1};
        float w[8];
        for (int i = 0; i < 4; ++i) { w[2 * i] = (q[2 * i] - t->x0) * t->s; w[2 * i + 1] = q[2 * i + 1] * t->s; }
        art_polygon(t, w, 4);
    }
    art_paint(t, colour, 1.0f);
}
/* a piece of another picture */
static void art_piece(Art* t, const char* c) {
    static float q[2 * ART_POINTS]; float v[8], o[160][2]; uint8_t corner[160]; char* e; int n = 0, x0 = 1 << 20, y0 = 1 << 20, x1 = 0, y1 = 0;
    for (int i = 0; i < 8; ++i) { v[i] = strtof(c, &e); c = e; }
    uint32_t from[4], to[4]; int swaps = 0;
    while (*c == ' ') ++c;
    for (; swaps < 4 && c[0] && c[6] == '>'; ++swaps) { from[swaps] = (uint32_t)strtoul(c, &e, 16); to[swaps] = (uint32_t)strtoul(e + 1, &e, 16); for (c = e; *c == ' ';) ++c; }
    e = (char*)c;
    const float g = v[2] * 0.017453293f, co = cosf(g) * fabsf(v[1]), si = sinf(g) * fabsf(v[1]), flip = v[1] < 0.0f ? -1.0f : 1.0f;
    for (c = e; n < 160; ++n) {
        const float x = strtof(c, &e);
        if (e == c || *e != ',') break;
        const float y = strtof(e + 1, &e);
        corner[n] = *e == '!'; c = e + corner[n];
        if (x < (float)x0) x0 = (int)x;
        if (y < (float)y0) y0 = (int)y;
        if (x > (float)x1) x1 = (int)x;
        if (y > (float)y1) y1 = (int)y;
        const float a = (x * 0.25f - v[4]) * flip, b = y * 0.25f - v[5];
        o[n][0] = (v[6] + a * co - b * si - t->x0) * t->s; o[n][1] = (v[7] + a * si + b * co) * t->s;
    }
    if (n < 3) return;
    int m = 0;
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const float *b = o[i], *d2 = o[j], *a = corner[i] ? b : o[(i + n - 1) % n], *f = corner[j] ? d2 : o[(j + 1) % n];
        for (int k = 0; k < 5; ++k, ++m) for (int z = 0; z < 2; ++z) {
            const float u = (float)k * 0.2f;
            q[2 * m + z] = 0.5f * (2.0f * b[z] + (d2[z] - a[z]) * u + (2.0f * a[z] - 5.0f * b[z] + 4.0f * d2[z] - f[z]) * u * u + (3.0f * b[z] - a[z] - 3.0f * d2[z] + f[z]) * u * u * u);
        }
    }
    x0 = x0 / 4 - 1 < 0 ? 0 : x0 / 4 - 1; y0 = y0 / 4 - 1 < 0 ? 0 : y0 / 4 - 1; x1 = x1 / 4 + 3 > 640 ? 640 : x1 / 4 + 3; y1 = y1 / 4 + 3 > 480 ? 480 : y1 / 4 + 3;
    const int w = x1 - x0, h = y1 - y0;
    uint32_t* p = malloc((size_t)w * (size_t)h * 64u);
    if (p && art_source((int)v[0], x0, y0, w, h, p)) {
        /* its own colours, a little others in each picture */
        for (int i = 0; i < w * h * 16; ++i) {
            for (int k = 0; k < swaps; ++k) {
                const uint32_t was = p[i], a = from[k];
                const int far = abs((int)(was >> 16 & 255u) - (int)(a >> 16 & 255u)) + abs((int)(was >> 8 & 255u) - (int)(a >> 8 & 255u)) + abs((int)(was & 255u) - (int)(a & 255u));
                if (far >= 60) continue;
                p[i] = 0xFF000000u | to[k];
                if (far > 30) art_mix(p + i, was, (float)(far - 30) / 30.0f);
                break;
            }
        }
        art_polygon(t, q, m);
        const float d = 1.0f / (v[1] * v[1]) / t->s;
        for (int y = 0; y < t->h; ++y) {
            float* row = t->a + (size_t)y * (size_t)(t->w + 2), sum = 0.0f;
            for (int x = 0; x < t->w; ++x) {
                sum += row[x];
                const float k = fabsf(sum);
                if (k <= 0.002f) continue;
                const float X = (float)x + 0.5f + (t->x0 - v[6]) * t->s, Y = (float)y + 0.5f - v[7] * t->s;
                const float a = (X * co + Y * si) * d * flip + v[4], b = (Y * co - X * si) * d + v[5];
                art_mix(t->p + (size_t)y * (size_t)t->w + x, art_between(p, 4 * w, 4 * h, 4.0f * (a - (float)x0), 4.0f * (b - (float)y0)), k < 1.0f ? k : 1.0f);
            }
            memset(row, 0, (size_t)(t->w + 2) * sizeof *row);
        }
        if (v[3] > 0.0f) { art_stroke(t, q, m, v[3] * t->s, 1); art_paint(t, 0u, 1.0f); }
    }
    free(p);
}
/* circles run together, their edge as soft as the game's own clouds */
static void art_cloud(Art* t, const char* c) {
    float o[16][3]; int n = 0; char* e;
    for (; n < 16; ++n) {
        o[n][0] = strtof(c, &e); if (e == c) break;
        o[n][1] = strtof(e + 1, &e); o[n][2] = strtof(e + 1, &e); c = e;
    }
    const float soft = 21.0f;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < n; ++i) {
        const float g = o[i][2] + soft + 6.0f;
        x0 = fminf(x0, o[i][0] - g); x1 = fmaxf(x1, o[i][0] + g); y0 = fminf(y0, o[i][1] - g); y1 = fmaxf(y1, o[i][1] + g);
    }
    const int xa = x0 > t->x0 ? (int)((x0 - t->x0) * t->s) : 0, ya = y0 > 0.0f ? (int)(y0 * t->s) : 0;
    for (int y = ya; y < t->h && (float)y < y1 * t->s; ++y) for (int x = xa; x < t->w && (float)x < (x1 - t->x0) * t->s; ++x) {
        const float X = t->x0 + ((float)x + 0.5f) / t->s, Y = ((float)y + 0.5f) / t->s;
        float d = 1e6f;
        for (int i = 0; i < n; ++i) {
            const float q = sqrtf((X - o[i][0]) * (X - o[i][0]) + (Y - o[i][1]) * (Y - o[i][1])) - o[i][2];
            const float k = fmaxf(12.0f - fabsf(d - q), 0.0f) / 12.0f;
            d = fminf(d, q) - k * k * 3.0f;
        }
        const float u = 1.0f - d / soft;
        if (u > 0.0f) art_mix(t->p + (size_t)y * (size_t)t->w + x, 0xF6FFFFu, u >= 1.0f ? 1.0f : u * (0.55f + 0.45f * u * (2.0f - u)));
    }
}
/* the lines that go on from the picture meet it exactly */
static void art_bend(Art* t, int right, const char* c) {
    float at[24], by[24]; int n = 0; char* e;
    const float wide = strtof(c, &e) * t->s;
    for (c = e; n < 24; ++n) {
        const float y = strtof(c, &e);
        if (e == c || *e != '>') break;
        const float to = strtof(e + 1, &e); c = e;
        at[n] = to * t->s; by[n] = (y - to) * t->s;
    }
    uint32_t* was = malloc((size_t)t->h * 4u);
    if (!was || n < 2) { free(was); return; }
    for (int d = 0; d < t->w && (float)d < wide; ++d) {
        uint32_t* col = t->p + (right ? d : t->w - 1 - d);
        const float u = 1.0f - ((float)d + 0.5f) / wide, k = u * u * (3.0f - 2.0f * u);
        for (int y = 0; y < t->h; ++y) was[y] = col[(size_t)y * (size_t)t->w];
        for (int y = 0, i = 0; y < t->h; ++y) {
            const float Y = (float)y + 0.5f;
            if (Y < at[0] || Y > at[n - 1]) continue;
            while (i < n - 2 && Y > at[i + 1]) ++i;
            float from = Y - 0.5f + k * (by[i] + (by[i + 1] - by[i]) * (Y - at[i]) / (at[i + 1] - at[i]));
            from = from < 0.0f ? 0.0f : from > (float)(t->h - 1) ? (float)(t->h - 1) : from;
            const int j = (int)from;
            uint32_t* o = &col[(size_t)y * (size_t)t->w];
            *o = was[j]; art_mix(o, was[j + 1 < t->h ? j + 1 : j], from - (float)j);
        }
    }
    free(was);
}
/* blades of grass along a slope: COLOUR, then its points from left to right; each leans its own way, in tufts */
static void art_grass(Art* t, const char* c) {
    char* e; const uint32_t colour = art_shown((uint32_t)strtoul(c, &e, 16));
    float q[40][2]; int n = 0;
    for (c = e; n < 40; ++n) {
        const float x = strtof(c, &e);
        if (e == c || *e != ',') break;
        q[n][0] = x; q[n][1] = strtof(e + 1, &e); c = e;
    }
    uint32_t r = 0x2545F491u;
    int k = 0;
    for (float x = n ? q[0][0] : 0.0f; n > 1 && x < q[n - 1][0]; ) {
        float a[5];
        for (int i = 0; i < 5; ++i) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; a[i] = (float)(r >> 8 & 0xFFFFu) / 65535.0f; }
        while (k < n - 2 && x > q[k + 1][0]) ++k;
        const float u = (x - q[k][0]) / (q[k + 1][0] - q[k][0]), y = q[k][1] + (q[k + 1][1] - q[k][1]) * u;
        const float tuft = 0.5f + 0.5f * sinf(x * 0.093f) * cosf(x * 0.041f + 1.0f);
        const float high = 4.0f + 5.0f * a[0] + 5.5f * tuft, wide = 3.6f + 3.0f * a[1];
        const float lean = (a[2] < 0.32f ? -1.0f : 1.0f) * (0.35f + 0.85f * a[3]) * high, bow = lean * 0.12f;
        float xy[26];
        for (int i = 0; i < 13; ++i) {   /* up one side to the tip, down the other */
            const float v = i < 7 ? (float)i / 6.0f : (float)(12 - i) / 6.0f, side = i < 7 ? -0.5f : 0.5f;
            const float w = wide * (1.0f - v) * (0.75f + 0.5f * v);
            xy[2 * i] = (x + side * w + bow * v + (lean - bow) * v * v - t->x0) * t->s;
            xy[2 * i + 1] = (y + 3.5f - (high + 3.5f) * (1.0f - (1.0f - v) * (1.0f - v) * 0.35f - 0.65f * (1.0f - v))) * t->s;
        }
        art_polygon(t, xy, 13);
        x += 2.4f + 3.4f * a[4];
    }
    art_paint(t, colour, 1.0f);
}
static void art_line(Art* t, const ArtPicture* f, int right, const char* c) {
    if (*c == '+' || *c == '-') {
        uint32_t some[16];
        if (art_source(0, 0, 0, 1, 1, some) != (*c == '+')) return;
        ++c;
    }
    if (*c == 'i') { art_piece(t, c + 1); return; }
    if (*c == 'w') { art_bend(t, right, c + 1); return; }
    if (*c == 'b') { art_cloud(t, c + 1); return; }
    if (*c == 'g') { art_grass(t, c + 1); return; }
    static float xy[2 * ART_POINTS];
    const char op = *c++;
    float v[11]; int n = 0; uint32_t colour = 0; int none = 0;
    while (*c == ' ') ++c;
    if (strchr("rsqtepl", op) || (op == 'v' && *c)) {
        none = *c == '-';
        char* e; colour = none ? 0u : art_shown((uint32_t)strtoul(c, &e, 16));
        c = none ? c + 1 : e;
    }
    if (op == 'p' || op == 'l') {
        char* e; float w = strtof(c, &e);
        if (w < 4.0f) w *= 0.74f;
        const int k = art_points(t, e, xy, op == 'p');
        if (t->join > 0.0f && op == 'l' && k >= 2 && xy[1] == xy[2 * k - 1])       /* a level line that ends at the edge: as far as they meet */
            for (int i = 0; i < k; ++i) { const float at = t->x0 + xy[2 * i] / t->s, edge = right ? 640.0f : 0.0f; if (fabsf(at - edge) < 1.0f) xy[2 * i] = ((right ? 635.0f : 5.0f) - t->x0) * t->s; }
        if (op == 'p') { if (!none) { art_polygon(t, xy, k); art_paint(t, colour, 1.0f); } colour = 0u; }
        if (w > 0.0f) { art_stroke(t, xy, k, w * t->s, op == 'p'); art_paint(t, colour, 1.0f); }
        return;
    }
    while (n < 11) { char* e; v[n] = strtof(c, &e); if (e == c) break; c = e; ++n; }
    const float x1 = t->x0 + (float)t->w / t->s;
    if (op == 'h' || op == 'v' || op == 'n') {
        const float a = op == 'h' ? v[1] : op == 'n' ? v[0] : 0.0f, b = op == 'h' ? v[2] : op == 'n' ? v[1] : 480.0f;
        for (int y = (int)(a * t->s); y < t->h && (float)y < b * t->s; ++y) {
            const float py = ((float)y + 0.5f) / t->s;
            uint32_t* d = t->p + (size_t)y * (size_t)t->w;
            if (op == 'n') {            /* there and back over the 26 columns of the edge, never the same rows twice running */
                for (int x = 0; x < t->w; ++x) {
                    const float px = t->x0 + ((float)x + 0.5f) / t->s, far = right ? px - 640.0f : -px;
                    const int turn = (int)(far / 26.0f); const float in = far - 26.0f * (float)turn, k = turn & 1 ? 26.0f - in : in;
                    const float yy = py + (float)((turn * 37) % 60 - (turn ? 30 : 0));
                    d[x] = art_at(f, right ? 639.5f - k : 0.5f + k, yy);
                }
                continue;
            }
            uint32_t c0;
            if (op == 'h') c0 = art_at(f, v[0] + 0.5f, py);
            else {                       /* the mean round there */
                uint32_t sum[3] = {0, 0, 0}, k = 0;
                for (int j = -14; j <= 14; j += 2) for (int i = 0; i < 6; ++i, ++k) {
                    const uint32_t q = art_at(f, right ? 639.0f - (float)i : 1.0f + (float)i, py + (float)j);
                    sum[0] += q >> 16 & 255u; sum[1] += q >> 8 & 255u; sum[2] += q & 255u;
                }
                c0 = 0xFF000000u | sum[0] / k << 16 | sum[1] / k << 8 | sum[2] / k;
            }
            for (int x = 0; x < t->w; ++x) {
                d[x] = c0;
                if (op == 'v' && colour) { const float px = t->x0 + ((float)x + 0.5f) / t->s; art_mix(d + x, colour, (right ? px - 640.0f : -px) / 230.0f); }
            }
        }
    } else if (op == 'r') art_box(t, colour, t->join > 0.0f && right && fabsf(v[0] - 640.0f) < 5.0f ? 634.0f : v[0], v[1], v[2], v[3]);
    else if (op == 's') {
        for (float x = v[0] - v[2] * ceilf((v[0] - t->x0) / v[2]); x < x1; x += v[2]) art_box(t, colour, x, v[3], x + v[1], v[4]);
    } else if (op == 'q') {
        const float z = v[0];
        for (int j = -1; j < 9; ++j) for (int i = -12; i < 24; ++i) if (!((i + j) & 1)) {
            const float x = v[1] + z * (float)i, y = v[2] + z * (float)j;
            if (x < x1 && x + z > t->x0) art_box(t, colour, x, y, x + z, y + z);
        }
    } else if (op == 't') art_tiles(t, colour);
    else if (op == 'e') {
        for (int i = 0; i < 64; ++i) { const float g = (float)i * 0.09817477f; xy[2 * i] = (v[1] + v[3] * cosf(g) - t->x0) * t->s; xy[2 * i + 1] = (v[2] + v[4] * sinf(g)) * t->s; }
        art_polygon(t, xy, 64); art_paint(t, colour, v[0]);
    } else if (op == 'm') {
        t->soft = 1;
        const float a = v[4] != 0.0f ? v[5] - v[2] : v[0] + v[5], b = a + v[2] - v[0];
        const int xa = a > t->x0 ? (int)((a - t->x0) * t->s) : 0, xb = b < x1 ? (int)((b - t->x0) * t->s) : t->w;
        for (int y = (int)((v[1] + v[6]) * t->s) < 0 ? 0 : (int)((v[1] + v[6]) * t->s); y < t->h && (float)y < (v[3] + v[6]) * t->s; ++y) for (int x = xa; x < xb; ++x) {
            const float X = t->x0 + ((float)x + 0.5f) / t->s, px = v[4] != 0.0f ? v[5] - X : X - v[5], py = ((float)y + 0.5f) / t->s - v[6];
            const float in[4] = {px - v[0], py - v[1], v[2] - px, v[3] - py};
            float k = 1.0f;
            for (int i = 0; i < 4; ++i) if (in[i] < v[7 + i]) { const float u = in[i] < 0.0f ? 0.0f : in[i] / v[7 + i]; k *= u * u * (3.0f - 2.0f * u); }
            art_mix(t->p + (size_t)y * (size_t)t->w + x, art_at(f, px, py), k);
        }
    } else if (op == 'c') {
        const float cx = (v[0] - t->x0) * t->s, cy = v[1] * t->s, r = v[2] * t->s;
        for (int y = (int)(cy - r) < 0 ? 0 : (int)(cy - r); y < t->h && (float)y < cy + r; ++y)
            for (int x = (int)(cx - r) < 0 ? 0 : (int)(cx - r); x < t->w && (float)x < cx + r; ++x) {
                const float dx = (float)x - cx, dy = (float)y - cy, g = 1.0f - sqrtf(dx * dx + dy * dy) / r;
                if (g > 0.0f) art_mix(t->p + (size_t)y * (size_t)t->w + x, 0xF3FFFFu, g > 0.42f ? 1.0f : g / 0.42f * (g / 0.42f) * (3.0f - 2.0f * g / 0.42f));
            }
    }
}
/* The picture's last columns are not drawn quite as the ones before them, and my lines meet them
 * a little too high or too low. So the two meet a few columns further in, and there what I drew is
 * bent until each line goes on in the picture's: the two columns are laid beside each other as
 * two voices saying the same at other speeds, the least that has to be moved; what counts is
 * where the picture changes, between those places it follows evenly. */
#define ART_FIT 5.0f                 /* so far at most, in the picture's rows */
static int art_far(uint32_t a, uint32_t b) {
    int far = 0;
    for (int k = 0; k < 24; k += 8) { const int d = abs((int)(a >> k & 255u) - (int)(b >> k & 255u)); if (d > far) far = d; }
    return far;
}
static void art_fit(Art* t, const ArtPicture* f) {
    const int right = t->join > 320.0f, e = (int)((t->join - t->x0) * t->s), K = (int)(ART_FIT * t->s + 0.5f), n = 2 * K + 1, h = t->h;
    const float reach = 24.0f * t->s;
    if (t->join <= 0.0f || e < 0 || e >= t->w || h < 8) return;
    /* where nothing was drawn as far as that: what is at the edge */
    const int edge = (int)(((right ? 640.0f : 0.0f) - t->x0) * t->s + (right ? 0.5f : -0.5f)), a0 = right ? 0 : edge + 1, a1 = right ? edge : t->w;
    if (edge > 0 && edge < t->w)
        for (int y = 0; y < h; ++y) { uint32_t* d = t->p + (size_t)y * (size_t)t->w; for (int x = a0; x < a1; ++x) if (!(d[x] >> 24)) d[x] = d[edge]; }
    uint32_t* p = malloc((size_t)h * 4u);
    uint8_t* from = malloc((size_t)h * (size_t)n);
    float *was = calloc((size_t)n * 2u, sizeof *was), *now = was ? was + n : 0, *move = malloc((size_t)h * sizeof *move);
    uint32_t* old = malloc((size_t)h * 4u);
    if (p && from && was && move && old) {
        for (int y = 0; y < h; ++y) p[y] = art_at(f, t->join, ((float)y + 0.5f) / t->s);
        for (int y = 0; y < h; ++y) {
            uint8_t* b = from + (size_t)y * (size_t)n;
            for (int d = 0; d < n; ++d) { now[d] = was[d]; b[d] = (uint8_t)d; }
            for (int d = 1; d < n; ++d) if (now[d - 1] + 25.0f < now[d]) { now[d] = now[d - 1] + 25.0f; b[d] = b[d - 1]; }
            for (int d = n - 2; d >= 0; --d) if (now[d + 1] + 25.0f < now[d]) { now[d] = now[d + 1] + 25.0f; b[d] = b[d + 1]; }
            for (int d = 0; d < n; ++d) {
                const int at = y + d - K, far = at < 0 || at >= h ? 60 : art_far(p[y], t->p[(size_t)at * (size_t)t->w + (size_t)e]);
                was[d] = now[d] + (float)(far > 60 ? 60 : far) + 0.2f * (float)abs(d - K);
            }
        }
        int best = 0;
        for (int d = 1; d < n; ++d) if (was[d] < was[best]) best = d;
        for (int y = h - 1; y >= 0; --y) { move[y] = (float)(best - K); best = from[(size_t)y * (size_t)n + (size_t)best]; }
        int last = -1;
        for (int y = 1; y <= h; ++y) {
            const int at = y + (y < h ? (int)move[y] : 0);
            if (y < h && (y == h - 1 || art_far(p[y - 1], p[y + 1]) < 24 || at < 1 || at + 1 >= h ||
                          (art_far(p[y], t->p[(size_t)at * (size_t)t->w + (size_t)e]) > 45 && (art_far(p[y - 1], t->p[(size_t)(at - 1) * (size_t)t->w + (size_t)e]) > 45 ||
                                                                                            art_far(p[y + 1], t->p[(size_t)(at + 1) * (size_t)t->w + (size_t)e]) > 45)))) continue;
            for (int i = last + 1; i < y; ++i)
                move[i] = last < 0 ? (y < h ? move[y] : 0.0f) : y == h ? move[last] : move[last] + (move[y] - move[last]) * (float)(i - last) / (float)(y - last);
            last = y;
        }
        for (int x = 0; x < t->w; ++x) {
            float k = 1.0f - (right ? (float)(x - e) : (float)(e - x)) / reach;
            if (k <= 0.0f) continue;
            k = k >= 1.0f ? 1.0f : k * k * (3.0f - 2.0f * k);
            for (int y = 0; y < h; ++y) old[y] = t->p[(size_t)y * (size_t)t->w + (size_t)x];
            for (int y = 0; y < h; ++y) {
                float v = (float)y + move[y] * k;
                v = v < 0.0f ? 0.0f : v > (float)(h - 1) ? (float)(h - 1) : v;
                const int i = (int)v; uint32_t q = old[i];
                if (i + 1 < h) art_mix(&q, old[i + 1], v - (float)i);
                t->p[(size_t)y * (size_t)t->w + (size_t)x] = q;
            }
        }
    }
    free(p); free(from); free(was); free(move); free(old);
}
/* where the colours beside the edge are a little off the picture's own (it is packed): away over 40 columns */
static void art_seam(Art* t, const ArtPicture* f, int right) {
    const int in = right ? 0 : (int)(t->x0 + (float)t->w / t->s + 0.5f);   /* columns of the picture laid over */
    const float line = t->join > 0.0f ? t->join : right ? 640.0f : (float)in;
    int e = (int)((line - t->x0) * t->s + (right ? 0.5f : -0.5f));
    e = e < 0 ? 0 : e >= t->w ? t->w - 1 : e;
    const int room = right ? t->w - e : e + 1, reach = (int)(40.0f * t->s) < room ? (int)(40.0f * t->s) : room;
    int was[3] = {0, 0, 0};
    for (int y = 0; y < t->h; ++y) {
        uint32_t* d = t->p + (size_t)y * (size_t)t->w;
        const int way = right ? 1 : -1;
        uint32_t sum[3] = {0, 0, 0}, mine = d[e];
        for (int j = -2; j <= 2; ++j) for (int i = 1; i <= 4; ++i) {
            const uint32_t q = art_at(f, right ? (t->join > 0.0f ? line : (float)f->w) - (float)i : line + (float)i, ((float)y + 0.5f) / t->s + (float)j);
            sum[0] += q >> 16 & 255u; sum[1] += q >> 8 & 255u; sum[2] += q & 255u;
        }
        int off[3], big = 0;
        for (int k = 0; k < 3; ++k) { off[k] = (int)(sum[k] / 20u) - (int)(mine >> (16 - 8 * k) & 255u); if (abs(off[k]) > 14) big = 1; }
        for (int k = 0; k < 3; ++k) { const int to = big ? 0 : off[k] * 256; was[k] += (to - was[k]) / 8; }
        for (int x = 0; x < reach; ++x) {
            uint32_t* p = &d[e + way * x]; uint32_t o = 0xFF000000u;
            for (int k = 0; k < 3; ++k) { int v = (int)(*p >> (16 - 8 * k) & 255u) + was[k] * (reach - x) / reach / 256; o |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << (16 - 8 * k); }
            *p = o;
        }
    }
}
static void art_scene(Art* t, const ArtPicture* f, int right, const char* scene) {
    char line[1200];
    int seam = 0;
    while (*scene) {
        int n = 0;
        while (*scene && *scene != '\n') { if (n < (int)sizeof line - 1) line[n++] = *scene; ++scene; }
        if (*scene) ++scene;
        line[n] = 0;
        if (line[0] == '=') { art_fit(t, f); art_seam(t, f, right); seam = 1; if (t->bare) return; }     /* the backdrop is done */
        else if (n) art_line(t, f, right, line);
    }
    art_fit(t, f);
    if (!seam) art_seam(t, f, right);
}

#define GREY "5F5F64"
#define WHITE "F7F7F7"
#define BROWN "A07B4A"
static const char* const k_art[][2] = {
    /* 0: Tom lying, Jerry with the cymbals */
    {"h 2 0 480\n",
     "h 2 0 480\ne 8F7A92 0.75 640 447 160 8\n=\n"
     /* Jerry's body, legs and tail, flying in from the right */
     "p A17748 1.6 692,334! 702,329.8 712,326.8 721,325.4! 712,328.9 703,332.4 696,335.4!\n"
     "+i 6 1.02 0 0.9 117 391 640 352.3 C59D46>A57B4C F8DC9E>EFCDAD 709,1478! 693,1491 672,1501 650,1515 629,1527 609,1538! 627,1545 650,1543 673,1548 695,1559 715,1579 717,1602 698,1617! 692,1638 672,1646 650,1644 629,1638 607,1629 585,1620 564,1623 542,1626 521,1628 499,1629 478,1628 457,1621! 456,1599 456,1577 456,1556 456,1534 456,1512 457,1491! 479,1491 502,1489 524,1490 546,1495 569,1506 591,1522! 615,1514 639,1503 662,1492 686,1481\n"
     "p EECCAA 0 638,363! 638,370.4! 650,369.8 664,367! 664,364! 650,360!\nl 000000 2 638,370.6 650,370 664,367\n"
     "+w 16 331>331 334.2>335.1 352.7>352.7 370.5>370.3 382>382\n"},
    /* 1: Tom pulling a face */
    {"h 634 0 301\nr F7F7F7 -700 301.6 6 480\ne 4A3A3A 0.18 14 409 140 16\nt 90001A\nh 634 299.5 301.8\ne 4A3A3A 0.11 14 409 140 16\n=\n"
     /* tail */
     "+i 0 1.05 0 1.3 203 303 -88 322 606B75>5F5F64 857,1180! 839,1195 818,1209 798,1227 780,1245! 767,1226 759,1205 753,1184 746,1164 735,1143 716,1126 696,1111! 674,1123 652,1130 630,1134 607,1133 585,1125 571,1105! 592,1096 614,1084 634,1066 656,1048 677,1037 699,1025 720,1021 741,1025 763,1035 784,1051 800,1073 810,1094 818,1116 828,1137 840,1159\n"
     "-l 000000 13.6 -96,330 -124,330 -146,312 -150,286 -138,264\n-l " GREY " 10.6 -96,330 -124,330 -146,312 -150,286 -138,264\n"
     "-p " WHITE " 2.2 -144,274! -146,258 -138,242 -124,232! -122,250 -128,266 -133,278! -138,272!\n"
     /* the far leg and foot */
     "-p " GREY " 2.2 -74,322! -62,344 -56,368 -58,392! -38,394! -34,368 -34,340 -40,316!\n"
     "-p " WHITE " 2.2 -60,388! -48,384 -37,389! -22,393 -9,398 -3,406 -8,413 -24,416 -46,415 -62,410 -66,398\n"
     "+i 1 1.02 -5 1.2 86 415.3 -49.3 400.9 345,1701! 344,1678 344,1653 345,1629! 346,1628! 368,1627 390,1627 412,1623 433,1619 451,1631 471,1644 480,1666 474,1688 453,1701 432,1713 411,1713 389,1706 367,1701\n+i 4 -0.68 0 0.9 27.5 456 -70.0 414.0 167,1593! 167,1594! 172,1616 176,1638 180,1660 190,1682 201,1703 208,1725 208,1747 196,1769 175,1785 153,1797 131,1807 109,1815 88,1821 66,1825 44,1826 22,1826 1,1823! 0,1803 0,1781 0,1760 0,1738 0,1717 0,1695 1,1675! 24,1667 48,1657 56,1637 54,1613 52,1589! 74,1588 97,1589 121,1590 144,1591\n+p F7F7F7 0 -55.4,387.5! -51.3,388.8! -48.6,390.3! -45.9,391.5! -41.1,392.0! -41.1,409.2! -44.5,410.6! -47.9,412.6! -51.3,413.6! -55.4,413.6!\n+l 000000 1.7 -55.4,386.7 -51.3,388.2 -48.6,389.7 -45.9,390.8 -41.1,391.3\n+l 000000 1.7 -55.4,414.3 -51.3,414.3 -47.9,413.3 -44.5,411.3 -41.1,409.9\n"
     "+p " GREY " 0 -78,322! -83,345 -82.5,364 -81,381! -61,381! -60.5,362 -58,342 -40,316!\n+l 000000 2.2 -79,326 -83,345 -82.5,364 -81,382\n+l 000000 2.2 -61,382 -60.5,362 -58,342 -44,322\n"
     /* body and chest, leaning over */
     "p " GREY " 2.4 10,239! -8,244 -30,252 -54,264 -78,280 -96,300 -102,322 -94,340 -76,350 -54,348 -34,336 -16,308 0,294 10,288!\n"
     "p B7C7D6 1.8 10,267! -8,272 -26,281 -42,294 -50,308 -46,320 -34,320 -16,305 0,293 10,287!\n"
     /* the near leg and foot */
     "-p " GREY " 0 -100,310! -109,338 -106,366 -100,392! -78,394! -74,370 -66,352 -50,340!\n"
     "-l 000000 2.4 -101,312 -109,338 -106,366 -100,392\n-l 000000 2.4 -78,394 -74,370 -66,354 -56,344\n"
     "-p " WHITE " 2.2 -103,388! -90,384 -78,390! -58,396 -38,402 -28,411 -34,420 -60,423 -88,422 -106,416 -110,402\n"
     "-l 000000 1.6 -44,409 -34,412\n-l 000000 1.6 -52,413 -42,417\n"
     "+i 1 1.11 -5 1.2 86 415.3 -78.4 403.8 345,1701! 344,1678 344,1653 345,1629! 346,1628! 368,1627 390,1627 412,1623 433,1619 451,1631 471,1644 480,1666 474,1688 453,1701 432,1713 411,1713 389,1706 367,1701\n+i 4 -0.74 0 0.9 27.5 456 -101.0 418.0 167,1593! 167,1594! 172,1616 176,1638 180,1660 190,1682 201,1703 208,1725 208,1747 196,1769 175,1785 153,1797 131,1807 109,1815 88,1821 66,1825 44,1826 22,1826 1,1823! 0,1803 0,1781 0,1760 0,1738 0,1717 0,1695 1,1675! 24,1667 48,1657 56,1637 54,1613 52,1589! 74,1588 97,1589 121,1590 144,1591\n+p F7F7F7 0 -85.1,389.1! -80.7,390.6! -77.7,392.2! -74.7,393.5! -69.5,394.0! -69.5,412.8! -73.2,414.3! -77.0,416.4! -80.7,417.6! -85.1,417.6!\n+l 000000 1.7 -85.1,388.3 -80.7,389.9 -77.7,391.5 -74.7,392.8 -69.5,393.3\n+l 000000 1.7 -85.1,418.3 -80.7,418.3 -77.0,417.2 -73.2,415.0 -69.5,413.6\n"
     "+p " GREY " 0 -100,310! -112,336 -115,360 -112.6,382! -90.8,382! -88,366 -76,350 -50,338!\n+l 000000 2.4 -101,312 -112,336 -115,360 -112.6,383\n+l 000000 2.4 -90.8,383 -88,366 -76,350 -58,342\n"
     /* the arm, elbow out */
     "p " GREY " 2.4 10,186! -10,184 -30,187 -48,195 -60,208 -60,222 -48,234 -32,242 -14,247! -3,241! 6,239! -8,234 -20,227 -16,221 10,220.5!\n"
     "p " GREY " 0 -17,245! -13,249! 3,246! 3,241.5! -3,242.5!\nl 000000 1.5 -52,212 -46,206\n"
     "+w 20 175>175 184.7>185.9 220.3>219.2 238.8>239.5 269.7>269.2 294.2>295.5 301>301\n",
     "h 634 0 301\nr F7F7F7 640 301.6 1300 480\nt 90001A\nh 634 299.5 301.8\n"},
    /* 2: Tom and the bowls, blue tiles */
    {"h 634 0 301\nr F7F7F7 -700 301.6 6 480\nt 023F6F\nh 634 299.5 301.8\n",
     "h 634 0 301\nr F7F7F7 640 301.6 1300 480\nt 023F6F\nh 634 299.5 301.8\n=\n"
     "-p " GREY " 2.4 630,351! 648,351 664,346 676,334 682,316 684,296! 699,298! 700,320 694,342 680,360 662,369 646,371 630,370!\n"
     "-p " WHITE " 2.2 683,300! 680,284 685,266 697,250! 704,266 705,284 700,301! 694,295! 689,302!\n"
     "-p " WHITE " 2.3 630,391! 652,388 672,384 690,387 700,396 699,405! 705,412 700,422 688,426 672,425 652,423 630,419!\n"
     "-l 000000 1.7 699,405 688,404\n-l 000000 1.7 694,392 684,394\n"
     "+i 0 0.88 100 1.2 203 303 635 360.5 606B75>5F5F64 857,1180! 839,1195 818,1209 798,1227 780,1245! 767,1226 759,1205 753,1184 746,1164 735,1143 716,1126 696,1111! 674,1123 652,1130 630,1134 607,1133 585,1125 571,1105! 592,1096 614,1084 634,1066 656,1048 677,1037 699,1025 720,1021 741,1025 763,1035 784,1051 800,1073 810,1094 818,1116 828,1137 840,1159\n+i 1 1.45 0 1.2 88 415.7 640 406.3 301,1635! 302,1635! 303,1635! 304,1634! 328,1631! 350,1623 372,1625 394,1626 416,1621 438,1620 455,1634 475,1649 480,1671 470,1692 449,1704 427,1714 405,1712 383,1704 362,1701 340,1703 318,1703 296,1702 274,1699 252,1695 230,1688 208,1672 199,1651 213,1630 235,1625 257,1621 279,1629\n"
     "+w 16 340>340 351>351.8 371>369.5 380>380 391.8>392 420.3>421.5 430>430\n"},
    /* 3: Tom with the mousetrap */
    {"h 2 0 480\n", "h 637 0 480\n"},
    /* 4: Tom in a Tyrolean hat */
    {"r 595885 -700 0 6 390\n"
     "l 101020 1.6 -700,12.5 0,12.5\nl 101020 1.6 -700,34.5 0,34.5\nl 101020 1.6 -700,55.5 0,55.5\nl 101020 1.6 -700,79 0,79\nl 101020 1.6 -700,101 0,101\n"
     "p 403D5B 0 0,137! -260,-6! -700,-6! -700,384! 0,384!\n"
     "l 35324E 1.3 -700,150 0,150\nl 35324E 1.3 -700,172 0,172\nl 35324E 1.3 -700,194 0,194\nl 35324E 1.3 -700,216 0,216\nl 35324E 1.3 -700,238 0,238\nl 35324E 1.3 -700,260 0,260\n"
     "l 35324E 1.3 -700,282 0,282\nl 35324E 1.3 -700,304 0,304\nl 35324E 1.3 -700,326 0,326\nl 35324E 1.3 -700,348 0,348\nl 35324E 1.3 -700,370 0,370\nl 35324E 1.3 -700,128 0,128\nl 35324E 1.3 -700,106 -60,106\nl 35324E 1.3 -700,84 -100,84\nl 35324E 1.3 -700,62 -140,62\nl 35324E 1.3 -700,40 -180,40\n"
     "r 393766 -700 383.5 6 480\nl 000000 2.4 -700,383 0,383\n"
     /* rails and posts of the porch */
     "p 6B688F 2 -700,262! 2,262! 2,274! -700,274!\np 6B688F 2 -700,352! 2,352! 2,362! -700,362!\n"
     "p 6B688F 1.8 -46,274! -36,274! -36,352! -46,352!\np 6B688F 1.8 -84,274! -74,274! -74,352! -84,352!\np 6B688F 1.8 -122,274! -112,274! -112,352! -122,352!\n"
     "p 6B688F 1.8 -206,274! -196,274! -196,352! -206,352!\np 6B688F 1.8 -244,274! -234,274! -234,352! -244,352!\np 6B688F 1.8 -282,274! -272,274! -272,352! -282,352!\n"
     "p 6B688F 1.8 -366,274! -356,274! -356,352! -366,352!\np 6B688F 1.8 -404,274! -394,274! -394,352! -404,352!\np 6B688F 1.8 -442,274! -432,274! -432,352! -442,352!\np 6B688F 1.8 -526,274! -516,274! -516,352! -526,352!\n"
     "p 8F8CBB 2.2 -10,120! 4,120! 4,388! -10,388!\n"
     "p 6F6C93 2.4 -170,30! -146,30! -146,390! -170,390!\nr 8F8CBB -168.8 30 -161 389\nl 000000 1.6 -160,30 -160,389\n"
     "p 6F6C93 2.4 -330,-5! -306,-5! -306,390! -330,390!\nr 8F8CBB -328.8 -5 -321 389\nl 000000 1.6 -320,-5 -320,389\n"
     "p 6F6C93 2.4 -490,-5! -466,-5! -466,390! -490,390!\nr 8F8CBB -488.8 -5 -481 389\nl 000000 1.6 -480,-5 -480,389\n"
     /* the edge of its roof */
     "p 716E94 2.4 6,111.3! -206,-6! -262,-6! 6,141!\n"
     "p 8F8CBB 1.6 6,126! -234,-6! -262,-6! 6,141!\nl 000000 3 6,140.5 -262,-7\n"
     "e 28203E 1 0 414.5 105 23\n=\n"
     /* the tail of the coat */
     "p 9D6922 2.4 10,341! -12,352 -34,366 -54,382 -70,398! -62,418 -46,434! -28,426 -10,419 10,413!\n"
     "p DAA520 1.4 10,366! -14,382 -34,398 -50,414! -40,424! -22,412 -4,400 10,393!\n"
     "p DC0420 1.4 10,371! -11,386 -30,401 -45,415.5! -38,422.5! -22,409 -5,396 10,388!\n"
     "p F0F0F0 0.8 -14,391! -11,396! -6,394! -9,399! -5,403! -11,401! -15,405! -15,400! -20,398! -15,396!\n"
     "l 000000 2.4 10,341 -12,352 -34,366 -54,382 -70,398\nl 000000 2.4 -70,398 -62,418 -46,434\n"
     "+w 20 101>100.7 107.5>108.6 122.3>122.8 136.8>137.7 150>150 335>335 345.3>346.8 372.9>369.6 380>373.2 392.7>387 398>391.6 415.6>418.5 430>430\n",
     "r 716E95 640 0 648 384\nr 908EBC 640 0 646 384\n"
     "r 595885 648 0 1300 384\n"
     "l 101020 1.6 650,12.5 1300,12.5\nl 101020 1.6 650,34.5 1300,34.5\nl 101020 1.6 650,56 1300,56\nl 101020 1.6 650,79 1300,79\nl 101020 1.6 650,101 1300,101\nl 101020 1.6 650,123.5 1300,123.5\n"
     "l 101020 1.6 650,146 1300,146\nl 101020 1.6 650,168.5 1300,168.5\nl 101020 1.6 650,191 1300,191\nl 101020 1.6 650,213.5 1300,213.5\nl 101020 1.6 650,236 1300,236\nl 101020 1.6 650,258.5 1300,258.5\n"
     "l 101020 1.6 650,281 1300,281\nl 101020 1.6 650,303.5 1300,303.5\nl 101020 1.6 650,326 1300,326\nl 101020 1.6 650,348.5 1300,348.5\nl 101020 1.6 650,371 1300,371\n"
     /* a dark window */
     "p 716E95 2.4 790,70! 930,70! 930,250! 790,250!\np 8F8CBB 2.2 780,250! 940,250! 940,264! 780,264!\np 403D5B 2 802,82! 918,82! 918,238! 802,238!\n"
     "p 5A5784 0 806,238! 850,82! 886,82! 842,238!\np 716E95 1.8 856,82! 864,82! 864,238! 856,238!\np 716E95 1.8 802,156! 918,156! 918,164! 802,164!\n"
     "l 000000 2.6 648,-4 648,383\nr 393766 640 383.6 1300 480\nl 000000 2.6 636,382.6 1300,382.6\n"},
    /* 5: Tom on the rope */
    {"h 634 0 301\nr F7F7F7 -700 301.6 6 480\ne 101010 0.19 75 429.5 135 35.5\nt 8E0018\nh 634 299.5 301.8\ne 101010 0.09 75 429.5 135 35.5\n=\n"
     "p 7B0516 2.2 20,40! 2,50! -9,58! -10,66! 10,71!\n"
     "p D70228 2.4 8,69.5! -9,66! -13,68! -12,75! -7,80! 2,86! 10,89!\nl A8021B 2 6,78 -7,75\n"
     "+w 16 40>40 49.4>50.7 69>69 95>95\n",
     "h 634 0 301\nr F7F7F7 640 301.6 1300 480\nt 8E0018\nh 634 299.5 301.8\n=\n"
     "p " WHITE " 2 632,408! 639,413 643,421 641,428! 632,424!\n"},
    /* 6: the main menu, Tom looking round the corner */
    {"r 4FAE31 -700 0 6 346\ns F7D000 -27.6 27.8 55.9 0 346\nh 636 346 480\ne 61668F 1 75 444 113 26.4\ne 61668F 1 -32 441 36 10\n=\n"
     /* tail */
     "e 61668F 1 -20 447 44 11\n=\n"
     "+i 0 1.35 0 1.5 203 303 -18 328 606B75>5F5F64 857,1180! 839,1195 818,1209 798,1227 780,1245! 767,1226 759,1205 753,1184 746,1164 735,1143 716,1126 696,1111! 674,1123 652,1130 630,1134 607,1133 585,1125 571,1105! 592,1096 614,1084 634,1066 656,1048 677,1037 699,1025 720,1021 741,1025 763,1035 784,1051 800,1073 810,1094 818,1116 828,1137 840,1159\n"
     /* he stands as Jerry does: one leg crossed over the other, on the tip of its foot */
     "+p F7F7F7 2.6 -39,380! -46.5,386 -49.5,395 -46.5,405 -38,416 -27,426 -16,434! 4,434! 5.6,412! 5,408.5 3,405.6 0,403.6 -5,399 -9,390 -11,382!\n+l 000000 2 -14,404.5 -7,405.5 -2,411 -1.4,418\n"
     "+i 1 -1.50 5 1.2 86 415.3 -3 436.8 345,1701! 344,1678 344,1653 345,1629! 346,1628! 368,1627 390,1627 412,1623 433,1619 451,1631 471,1644 480,1666 474,1688 453,1701 432,1713 411,1713 389,1706 367,1701\n"
     "+p F7F7F7 0 6.0,417.0! 0.0,419.0! -4.0,421.2! -8.0,422.9! -15.0,423.6! -15.0,449.0! -10.0,451.0! -5.0,453.9! 0.0,455.4! 6.0,455.4!\n+l 000000 2.1 6.0,415.9 0.0,418.0 -4.0,420.2 -8.0,421.9 -15.0,422.6\n+l 000000 2.1 6.0,456.4 0.0,456.4 -5.0,454.9 -10.0,452.0 -15.0,450.0\n"
     "+p " GREY " 2.6 8,353! 8,387! 0,384 -5.5,382.8 -8.6,386 -8.6,391! -13,387! -15.5,394! -20,388! -24,394! -28,387.5! -33,390.5! -39.5,384.5! -41,374 -39,364 -33,360 -23,353 -12,350!\n"
     "+l 000000 2.2 -3,383.2 -8,381.8 -13,378\n"
     "+p " GREY " 2.6 12,246! 0,256.3 -13,272 -24,290 -31,309 -32.5,326 -28,340 -18,349.5 -8,352.8 0,353.2! 12,354.6!\n"
     "-l 000000 17.4 -22,352 -52,362 -78,354 -96,330 -100,298 -112,272\n-l " GREY " 14 -22,352 -52,362 -78,354 -96,330 -100,298 -112,272\n"
     "-p " WHITE " 2.4 -109,284! -120,270 -124,252 -120,232! -106,242 -96,256 -93,276! -99,270! -103,281!\n"
     "-p " WHITE " 2.6 10,418.5! -4,420 -40,424 -58,430 -62,444 -52,454 -20,456 12,457!\n"
     /* back and seat */
     "-p " GREY " 2.6 12,246! 0,257 -13,272 -24,290 -31,310 -33,332 -30,352 -22,368 -11,379 0,384 12,388!\n"
     "-l 000000 2.8 12,354.4 0,353.3 -10,351 -18,346\n"
     /* elbow and ear */
     "p " GREY " 2.4 6,180! 0.8,184.6 -0.7,188.5 0.3,193 2,196.5! 8,196!\n"
     "p " GREY " 2.4 8,20.5! -2,22 -12,24.5 -22,28! -12,28.6 0,29.2! 8,29!\n"
     "+w 22 12>12 21.7>22 29>29.2 40>40 245>245 257.2>256.3 353.2>353 383.7>384.3 403.2>405 417.3>418 455.8>456.5 468>468\n",
     "r 4FAE31 640 0 1300 346\ns F7D000 643.6 27.8 55.9 0 346\nh 636 346 480\n"},
    /* 7: the picnic */
    {"r B2E0F0 -700 0 6 480\nb 0,61,13 -16,57,15 -34,64,10\nm 0 0 8 284 1 0 0 0 0 7 16\nm 0 0 24 112 1 0 0 0 0 22 20\n"
     "b -92,128,9 -104,148,14 -114,170,15 -134,188,9\nb -176,42,12 -198,50,15 -222,64,9\nb -92,8,8 -112,2,12\n"
     "b -262,176,9 -284,164,15 -308,172,12 -330,186,7\nb -376,50,8 -394,66,14 -404,92,12 -424,108,7\nb -470,196,10 -494,206,14 -522,200,10\nb -560,74,11 -584,66,15 -610,78,9\n"
     "p 78C020 0 6,394! -60,404 -112,417 -150,421 -220,424 -330,424 -480,418 -700,408! -700,490! 6,490!\n"
     "g 78C020 -700,408 -590,414 -480,418 -400,422 -330,424 -220,424 -150,421 -124,418\n"
     "+i 8 -1.75 0 0 578 314 -14 297 2256,1289! 2266,1275! 2312,1250! 2321,1256! 2328,1336! 2341,1343! 2346,1320! 2383,1290! 2396,1298! 2413,1356! 2402,1390! 2408,1402! 2418,1382! 2450,1360! 2461,1366! 2461,1412! 2448,1436! 2460,1442! 2470,1437! 2511,1426! 2521,1434! 2504,1476! 2512,1482! 2536,1494! 2560,1518! 2560,1580! 2256,1580!\n"
     "+w 14 295>295 305.8>306.5 320>320\n",
     "r B2E0F0 640 0 1300 480\nb 632,51,15 650,51,14 668,60,9\nb 632,294,22 656,298,17 680,308,9\nm 632 0 640 330 1 1280 0 7 0 0 20\nm 616 0 640 120 1 1280 0 22 0 0 20\nm 616 240 640 330 1 1280 0 22 20 0 20\n"
     "b 712,176,8 730,160,14 754,150,12 772,136,7\nb 756,24,9 776,14,14 800,18,10\nb 826,96,8 840,112,14 846,138,13 866,156,8\n"
     "b 912,232,10 934,222,15 960,232,10\nb 928,58,10 952,46,15 980,56,11 1000,70,6\nb 1052,150,9 1072,164,14 1098,158,11\nb 1130,40,10 1154,48,14 1180,42,9\n"
     "p 78C020 0 632,386! 646,385 660,386 678,389 694,391 720,395 780,402 860,406 960,402 1100,394 1300,390! 1300,490! 632,490!\n"
     "g 78C020 643,385.5 660,386 678,389 694,391 720,395 780,402 860,406 960,402 1100,394 1300,390\n"},
    /* 8: Tom in the armchair */
    {"r A67FAE -700 0 6 480\np D57F90 0 6,357! -500,490! -700,490! -700,-6! 6,-6!\n"
     "p C1BEBE 0 6,358! -700,543! -700,553! 6,368!\np DFDFE0 0 6,368! -700,553! -700,570! 6,385!\n"
     "l 000000 2.4 6,358 -700,543\nl 000000 3 6,385 -700,570\n",
     "h 636 0 480\n"},
    /* 9: Tom on the black and white tiles */
    {"r F7F7F7 -700 0 6 480\nq 171717 60 -120 0.7\n=\n"
     "e 101010 0.18 -4 212 44 9\n"
     "p " WHITE " 0 4,172.6! -8,174 -16,184 -8,205 4,208!\n"
     "+i 2 1.25 -70 1.2 49 216 3 203.5 311,888! 290,895 268,905 246,905 224,901 202,895 181,885 162,865 154,843 161,824 182,829 204,842! 198,820 194,798 202,776 202,755 201,733 211,712 231,714 245,735 256,757 269,779 282,801 289,822 297,844 305,866\n"
     "-p " WHITE " 2.5 10,176! 0,171 -10,169 -21,172 -28,180 -27,188! -34,192 -35,201 -28,207! -26,214 -16,218 -6,215 0,212 10,208!\n"
     "-l 000000 1.7 -27,188 -14,189\n-l 000000 1.7 -28,207 -14,204\n-l 000000 1.6 4,203 0,200 -5,199\n"
     "+w 14 160>160 171.7>171.7 198.3>201 213>212.8 225>225\n",
     "r F7F7F7 640 0 1300 480\nq 171717 60 720 0.7\n"},
    /* 10: only what is round it goes on; 11: a texture; 12: plain */
    {"v\n", "v\n"},
    {"n 0 480\n", "n 0 480\n"},
    {"h 2 0 480\n", "h 637 0 480\n"},
    {"v E00A25\n", "v E00A25\n"},
    /* 14: the copyright notice: the porch by night */
    {"h 2 0 480\nr 9C7494 -700 145 6 156\nr A27794 -700 156 6 164\nr A87994 -700 164 6 172\nr B07A94 -700 172 6 181\nr CE8C8C -700 303 6 314\n"
     "l 000000 2.6 -92,0 -92,382\nl 000000 2.6 -104,0 -104,382\nl 000000 2.6 -230,0 -230,382\nl 000000 2.6 -242,0 -242,382\nl 000000 2.6 -368,0 -368,382\nl 000000 2.6 -380,0 -380,382\n=\n"
     "+p 464646 0.9 6,154.5! -52,180.8! -57,184.3 -56,191.2 -52,195.2! 6,169.9!\n-p 464646 1.4 6,154.5! -52,180.8! -57,184.3 -56,191.2 -52,195.2! 6,169.9!\n",
     "h 638 0 102\nr 7B4A6B 640 38 1300 56\nr 8B5A5F 640 100 1300 250\nr AD7373 640 250 1300 362\nr 733131 640 362 1300 480\n"
     "l 000000 1.8 640,124 1300,124\nl 000000 1.8 640,148 1300,148\nl 000000 1.8 640,173 1300,173\nl 000000 1.8 640,199 1300,199\nl 000000 1.8 640,226 1300,226\nl 000000 1.8 640,254 1300,254\nl 000000 1.8 640,283 1300,283\nl 000000 1.8 640,313 1300,313\nl 000000 2.6 640,362 1300,362\n"
     "p 673E3E 2.6 654,132! 838,28! 838,250! 654,250!\np AD7373 0 654,250! 838,230! 838,264! 654,264!\np A56B73 2.6 654,250! 838,226! 838,236! 654,262!\n"
     "p CA8888 0 630,120! 655,120! 655,369! 636,374! 630,374!\nl 000000 2.8 655,120! 655,369! 636,374.5!\n"
     "p CA8888 2.6 838,-6! 862,-6! 862,369! 838,376!\nl 000000 2 850,-6 850,372\n"
     "p A96F6F 2.6 630,115.5! 640,109.3! 852,-22! 900,-22! 640,122.7! 630,128.5!\np D69494 2.6 630,128.5! 640,122.7! 872,-7! 900,-7! 640,139! 630,144.5!\n=\n"},
};
