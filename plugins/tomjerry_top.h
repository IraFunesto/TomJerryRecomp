/* The whole level from above (tomjerry_native.c includes this): for who is out of an
 * online match, on their PC alone.
 *
 * The game has no plan of the house: every room is a stage of its own, open at the front.
 * But each door says which door of which room is on its other side, and that gives where
 * the next room stands and which way it is turned (as portals_of, the front doors too):
 * from one room on, all of its floor find their place. The floors stand side by side.
 *
 * Rooms and furniture are drawn as through a doorway (draw_behind). The characters, and
 * what they hold or throw, are taken as they are drawn for some player's view, brought
 * from that view into this one; that happens on every PC for all the views, shown or not. */
#include "psx_modrb.h"
void gpu_write_gp0(uint32_t val);
int gpu_ws_display_width(void);

#define TOP_ROOMS   32
#define TOP_H       400.0f
#define TOP_WORDS   6000
#define TOP_KEPT    32              /* more pictures than a rollback goes back */
#define TOP_WALL    45.0f           /* what of a room stands this far out of its floor is drawn */
#define TOP_GAP     500.0f

typedef struct { uint32_t sect; int kind, on; float c, s, x, z, rx, rz; } TopRoom;    /* room -> level; rx, rz: half its size there */
static struct { uint32_t sig; int n; float lo[2], hi[2]; TopRoom r[TOP_ROOMS]; } s_plan_top;
static struct { float x, z, dist, turn, tilt, to, most; int fresh, aim; } s_eye = {.fresh = 1, .aim = -1};    /* aim: a player, -1 all of it, -2 by hand; to: the distance it goes to, 0: none */
static struct { int n, made, have; uint32_t obj[16]; int nobj; uint32_t w[TOP_WORDS]; struct { int on, x, y; } who[4]; } s_top[TOP_KEPT];
/* Which of them the game's two pictures have. A rollback takes that back with the pictures:
 * what was made for them is still there (in only two places the newer ones had written over it,
 * and a picture made from above was then shown as a normal one, with nothing in it). */
static struct { uint32_t at[2], next; } s_top_of;
static float s_top_r[9], s_top_t[3];
static int64_t s_top_none[9];
static Cam s_top_cam;
static Cone s_top_near;

int tj_top_possible(void) { return s_on && psx_mod_native_supported() && level_room_count() > 1; }
void tj_top_begin(void) { s_eye.fresh = 1; s_eye.aim = -1; }
void tj_top_aim(int player) { s_eye.aim = player; s_eye.to = player >= 0 && s_eye.dist > 3000.0f ? 2300.0f : 0.0f; }
static int top_wanted(void) { return tj_watch_top() && s_on && psx_mod_native_supported() && !psx_modrb_unseen_for(2u); }

static int top_hits(const TopRoom* a) {
    for (int i = 0; i < s_plan_top.n; ++i) {
        const TopRoom* b = &s_plan_top.r[i];
        if (b->on && b != a && fabsf(a->x - b->x) < a->rx + b->rx - 40.0f && fabsf(a->z - b->z) < a->rz + b->rz - 40.0f) return 1;
    }
    return 0;
}
static void top_plan(void) {
    const int n = level_room_count() > TOP_ROOMS ? TOP_ROOMS : level_room_count();
    uint32_t sig = (uint32_t)n;
    for (int i = 0; i < n; ++i) sig = sig * 31u + portal_sig(level_room(i));
    if (sig == s_plan_top.sig) return;
    memset(&s_plan_top, 0, sizeof s_plan_top);
    s_plan_top.sig = sig;
    s_plan_top.n = n;
    static Door mine[64];
    for (int i = 0; i < n; ++i) { s_plan_top.r[i].sect = level_room(i); s_plan_top.r[i].kind = psx_mod_read_byte(level_room(i) + 5u); }
    /* two rows: ground floor and cellar, behind them the floors above */
    float right[2] = {0, 0}, back[2] = {1e9f, 1e9f}, front[2] = {-1e9f, -1e9f};
    int row_of[TOP_ROOMS] = {0};
    for (int level = -1; level <= 2; ++level)
        for (int from = 0; from < n; ++from) {
            if (s_plan_top.r[from].on || storey(s_plan_top.r[from].kind) != level) continue;
            Grid g;
            if (!grid_at(s_plan_top.r[from].sect, &g)) continue;
            int group[TOP_ROOMS], count = 0;
            TopRoom* a = &s_plan_top.r[from];
            a->c = 1; a->s = 0; a->x = a->z = 0; a->rx = (float)g.hw; a->rz = (float)g.hd;
            /* its group is laid out by itself (the others off), then moved to its place */
            int kept[TOP_ROOMS];
            for (int i = 0; i < n; ++i) { kept[i] = s_plan_top.r[i].on; s_plan_top.r[i].on = 0; }
            a->on = 1;
            group[count++] = from;
            for (int push = 0; push < 2; ++push)               /* first those that fit; what would lie on another is moved off it */
                for (int k = 0; k < count; ++k) {
                    a = &s_plan_top.r[group[k]];
                    if (!grid_at(a->sect, &g)) continue;
                    int doors = list_doors(&g);
                    if (doors > 64) doors = 64;
                    memcpy(mine, s_doors, sizeof(Door) * (size_t)doors);
                    for (int i = 0; i < doors; ++i) {
                        const Door* d = &mine[i];
                        if (d->wall < 0) continue;
                        const int to = psx_mod_read_half(d->rec), cell = psx_mod_read_half(d->rec + 2u);
                        if (to >= n || kept[to] || s_plan_top.r[to].on || storey(s_plan_top.r[to].kind) != level) continue;
                        TopRoom* b = &s_plan_top.r[to];
                        Grid o;
                        if (!grid_at(b->sect, &o)) continue;
                        const int m = list_doors(&o), c = cell % o.w, r = cell / o.w;
                        const Door* e = NULL;
                        for (int q = 0; q < m && !e; ++q)
                            if (s_doors[q].wall >= 0 && c >= s_doors[q].c0 && c <= s_doors[q].c1 && r >= s_doors[q].r0 && r <= s_doors[q].r1) e = &s_doors[q];
                        if (!e) continue;
                        static const float out[4] = {180, 0, 270, 90};
                        static const float way[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
                        const float th = (out[d->wall] - out[e->wall] + 180.0f) * 3.14159265f / 180.0f, pc = roundf(cosf(th)), ps = roundf(sinf(th));
                        float ax, az, bx, bz;
                        door_mid(&g, d, &ax, &az);
                        door_mid(&o, e, &bx, &bz);
                        const float tx = ax - (bx * pc + bz * ps), tz = az - (-bx * ps + bz * pc);
                        b->c = pc * a->c - ps * a->s;
                        b->s = ps * a->c + pc * a->s;
                        b->x = tx * a->c + tz * a->s + a->x;
                        b->z = -tx * a->s + tz * a->c + a->z;
                        b->rx = fabsf(b->c) * (float)o.hw + fabsf(b->s) * (float)o.hd;
                        b->rz = fabsf(b->s) * (float)o.hw + fabsf(b->c) * (float)o.hd;
                        const float wx = way[d->wall][0] * a->c + way[d->wall][1] * a->s, wz = -way[d->wall][0] * a->s + way[d->wall][1] * a->c;
                        for (int far_ = 0; push && far_ < 200 && top_hits(b); ++far_) { b->x += 50.0f * wx; b->z += 50.0f * wz; }
                        if (top_hits(b)) continue;
                        b->on = 1;
                        group[count++] = to;
                    }
                }
            float lo = 1e9f, hi = -1e9f, zlo = 1e9f, zhi = -1e9f;
            for (int k = 0; k < count; ++k) {
                a = &s_plan_top.r[group[k]];
                lo = fminf(lo, a->x - a->rx); hi = fmaxf(hi, a->x + a->rx);
                zlo = fminf(zlo, a->z - a->rz); zhi = fmaxf(zhi, a->z + a->rz);
            }
            const int row = level > 0;
            const float dx = (right[row] > 0 ? right[row] + TOP_GAP : 0.0f) - lo, dz = -0.5f * (zlo + zhi);
            for (int k = 0; k < count; ++k) {
                s_plan_top.r[group[k]].x += dx;
                s_plan_top.r[group[k]].z += dz;
                row_of[group[k]] = row;
            }
            right[row] = hi + dx;
            back[row] = fminf(back[row], zlo + dz);
            front[row] = fmaxf(front[row], zhi + dz);
            for (int i = 0; i < n; ++i) s_plan_top.r[i].on |= kept[i];
        }
    const float up = right[1] > 0 && right[0] > 0 ? front[0] - back[1] + TOP_GAP : 0.0f, wide = fmaxf(right[0], right[1]);
    for (int i = 0; i < n; ++i) {
        if (!s_plan_top.r[i].on) continue;
        s_plan_top.r[i].x += 0.5f * (wide - right[row_of[i]]);
        if (row_of[i]) s_plan_top.r[i].z += up;
    }
    s_plan_top.hi[0] = wide;
    s_plan_top.lo[1] = right[0] > 0 ? back[0] : back[1];
    s_plan_top.hi[1] = right[1] > 0 ? front[1] + up : front[0];
    if (getenv("TJ_ROOMS_LOG"))
        for (int i = 0; i < n; ++i) {
            const TopRoom* a = &s_plan_top.r[i];
            printf("TOP room %d on %d at %.0f %.0f half %.0f %.0f turn %.0f %.0f\n", a->kind, a->on, a->x, a->z, a->rx, a->rz, a->c, a->s);
        }
}
static const TopRoom* top_room(int kind) {
    for (int i = 0; i < s_plan_top.n; ++i) if (s_plan_top.r[i].on && s_plan_top.r[i].kind == kind) return &s_plan_top.r[i];
    return NULL;
}

/* sideways and away as the camera looks; turn, tilt; near: closer. -1 to 1 each, a frame */
void tj_top_move(float x, float z, float turn, float tilt, float away) {
    if (s_eye.fresh) return;
    const float step = s_eye.dist * 0.014f, c = cosf(s_eye.turn), s = sinf(s_eye.turn);
    if (x != 0 || z != 0 || away != 0) s_eye.to = 0;
    if (x != 0 || z != 0 || (s_eye.aim == -1 && away != 0)) s_eye.aim = -2;
    s_eye.x += step * (x * c + z * s);
    s_eye.z += step * (-x * s + z * c);
    s_eye.turn += turn * 0.03f;
    s_eye.tilt = fminf(1.54f, fmaxf(0.45f, s_eye.tilt - tilt * 0.02f));
    s_eye.dist = fminf(s_eye.most, fmaxf(900.0f, s_eye.dist * (1.0f + 0.025f * away)));
    s_eye.x = fminf(s_plan_top.hi[0], fmaxf(s_plan_top.lo[0], s_eye.x));
    s_eye.z = fminf(s_plan_top.hi[1], fmaxf(s_plan_top.lo[1], s_eye.z));
}
static void top_camera(void) {
    const float xs = s_top_cam.xs, wide = psx_mod_read_half(0x800653E8u) == 512u ? 1.6f : 1.0f;
    if (s_eye.fresh || s_eye.aim == -1) {                   /* all of it in the picture */
        const float w = s_plan_top.hi[0] - s_plan_top.lo[0], d = s_plan_top.hi[1] - s_plan_top.lo[1];
        const float across = (float)gpu_ws_display_width() + 2.0f * (float)psx_mod_widescreen_own_x_margin();
        const float k = s_eye.fresh ? 1.0f : 0.12f, far_ = fmaxf(w * TOP_H * wide * xs / (across > 512.0f ? across : 512.0f), d * TOP_H / 190.0f) * 1.1f;
        if (s_eye.fresh) { s_eye.turn = 0; s_eye.tilt = 1.05f; }
        s_eye.turn -= k * s_eye.turn;
        s_eye.x += k * (0.5f * (s_plan_top.lo[0] + s_plan_top.hi[0]) - s_eye.x);
        s_eye.z += k * (0.5f * (s_plan_top.lo[1] + s_plan_top.hi[1]) - s_eye.z);
        s_eye.dist += k * (far_ - s_eye.dist);
        s_eye.most = 1.4f * far_;
        s_eye.fresh = 0;
    } else if (s_eye.aim >= 0 && s_eye.aim < tj_players()) {        /* gliding there, then along with them */
        const uint32_t a = tj_actor(s_eye.aim);
        const TopRoom* q = top_room((int8_t)psx_mod_read_byte(a + 692u));
        const float x = (float)(int16_t)psx_mod_read_half(a), z = (float)(int16_t)psx_mod_read_half(a + 4u);
        if (q) {
            s_eye.x += 0.12f * (x * q->c + z * q->s + q->x - s_eye.x);
            s_eye.z += 0.12f * (0.5f * (-x * q->s + z * q->c) + q->z - s_eye.z);      /* (half way to the room's middle: before it there is nothing) */
        }
    }
    if (s_eye.to > 0) s_eye.dist += 0.12f * (s_eye.to - s_eye.dist);
    const float cy = cosf(s_eye.turn), sy = sinf(s_eye.turn), ct = cosf(s_eye.tilt), st = sinf(s_eye.tilt);
    const float r[9] = {cy, 0, -sy, -st * sy, ct, -st * cy, sy * ct, st, cy * ct};
    const float at[3] = {s_eye.x - r[6] * s_eye.dist, -r[7] * s_eye.dist, s_eye.z - r[8] * s_eye.dist};
    for (int i = 0; i < 3; ++i) {
        s_top_t[i] = 0;
        for (int k = 0; k < 3; ++k) {
            s_top_r[3 * i + k] = r[3 * i + k] * (i ? 1.0f : wide);
            s_top_t[i] -= s_top_r[3 * i + k] * at[k];
        }
    }
}

static int inverse(const float* a, float* o) {
    const float d = a[0] * (a[4] * a[8] - a[5] * a[7]) - a[1] * (a[3] * a[8] - a[5] * a[6]) + a[2] * (a[3] * a[7] - a[4] * a[6]);
    if (fabsf(d) < 1e-6f) return 0;
    const float k = 1.0f / d;
    o[0] = (a[4] * a[8] - a[5] * a[7]) * k; o[1] = (a[2] * a[7] - a[1] * a[8]) * k; o[2] = (a[1] * a[5] - a[2] * a[4]) * k;
    o[3] = (a[5] * a[6] - a[3] * a[8]) * k; o[4] = (a[0] * a[8] - a[2] * a[6]) * k; o[5] = (a[2] * a[3] - a[0] * a[5]) * k;
    o[6] = (a[3] * a[7] - a[4] * a[6]) * k; o[7] = (a[1] * a[6] - a[0] * a[7]) * k; o[8] = (a[0] * a[4] - a[1] * a[3]) * k;
    return 1;
}
/* o = a b, each 3 x 3 and then the place */
static void chain(const float* a, const float* b, float* o) {
    for (int i = 0; i < 3; ++i) {
        o[9 + i] = a[9 + i];
        for (int j = 0; j < 3; ++j) {
            o[3 * i + j] = 0;
            for (int k = 0; k < 3; ++k) o[3 * i + j] += a[3 * i + k] * b[3 * k + j];
            o[9 + i] += a[3 * i + j] * b[9 + j];
        }
    }
}
static void room_to_top(const TopRoom* q, float* m) {
    const float w[12] = {q->c, 0, q->s, 0, 1, 0, -q->s, 0, q->c, q->x, 0, q->z};
    float eye[12];
    memcpy(eye, s_top_r, sizeof s_top_r);
    memcpy(eye + 9, s_top_t, sizeof s_top_t);
    chain(eye, w, m);
}
/* from the view being drawn, of that room, to this one */
static int view_to_top(int kind, float* m) {
    const TopRoom* q = top_room(kind);
    const uint32_t cam = psx_mod_read_word(CAMERA_PTR) + 72u;
    float v[9], back[12], room[12];
    if (!q) return 0;
    for (uint32_t k = 0; k < 9u; ++k) v[k] = (float)(int16_t)psx_mod_read_half(cam + 2u * k) / 4096.0f;
    if (!inverse(v, back)) return 0;
    for (int i = 0; i < 3; ++i) {
        back[9 + i] = 0;
        for (uint32_t k = 0; k < 3u; ++k) back[9 + i] -= back[3 * i + (int)k] * (float)(int32_t)psx_mod_read_word(cam + 20u + 4u * k);
    }
    room_to_top(q, room);
    chain(room, back, m);
    return 1;
}

static __typeof__(&s_top[0]) top_now(void) { return &s_top[s_top_of.at[psx_mod_read_word(FRAME_BUF) & 1u] % TOP_KEPT]; }
static void top_add(uint32_t w) {
    __typeof__(&s_top[0]) t = top_now();
    if (w && t->n < TOP_WORDS) t->w[t->n++] = w;
}
/* what the functions of the doorways queue goes to this picture's list instead */
static float s_col_was[2];
static void top_open(void) { s_topping = 1; s_nwords = 0; s_col_was[0] = s_col_lo; s_col_was[1] = s_col_hi; s_col_lo = -1200.0f; s_col_hi = 1700.0f; }
static void top_close(void) {
    for (int i = 0; i < s_nwords; ++i) top_add(s_words[i]);
    s_nwords = 0;
    s_topping = 0;
    s_col_lo = s_col_was[0]; s_col_hi = s_col_was[1];
}

/* the rooms */
static void top_rooms(struct CPUState* cpu) {
    __typeof__(&s_top[0]) t = top_now();
    if (t->made || !top_wanted()) return;
    t->made = 1;
    top_plan();
    s_top_cam = (Cam){s_top_none, 0, 0, 0, 256.0f, 119.5f, TOP_H, psx_mod_gte_x_scale()};
    top_camera();
    s_top_near.n = 1;
    s_top_near.pl[0][0] = s_top_near.pl[0][1] = 0; s_top_near.pl[0][2] = 1.0f; s_top_near.pl[0][3] = -NEAR_Z;
    top_open();
    for (int i = 0; i < s_plan_top.n; ++i) {
        const TopRoom* q = &s_plan_top.r[i];
        Grid g;
        if (!q->on || !grid_at(q->sect, &g)) continue;
        Portal p;
        memset(&p, 0, sizeof p);
        p.kind = q->kind; p.dest = q->sect; p.c = q->c; p.s = q->s; p.t[0] = q->x; p.t[2] = q->z;
        /* only what stands in the room: the painted scenes behind its doors and windows lie on its neighbours */
        Cone c = s_top_near;
        float m[12], b[9];
        room_to_top(q, m);
        if (!inverse(m, b)) continue;
        for (int side = 0; side < 4; ++side) {
            const float nx = side == 0 ? 1.0f : side == 1 ? -1.0f : 0, nz = side == 2 ? 1.0f : side == 3 ? -1.0f : 0;
            float* pl = c.pl[c.n++];
            pl[3] = TOP_WALL + (float)(side < 2 ? g.hw : g.hd);
            for (int k = 0; k < 3; ++k) { pl[k] = nx * b[k] + nz * b[6 + k]; pl[3] -= pl[k] * m[9 + k]; }
        }
        draw_behind(cpu, &p, &c, &s_top_cam, MAX_DEPTH - 1);
    }
    top_close();
    for (int i = 0; i < 4; ++i) t->who[i].on = 0;
    for (int i = 0; i < tj_players() && i < 4; ++i) {
        const uint32_t a = tj_actor(i);
        const TopRoom* q = top_room((int8_t)psx_mod_read_byte(a + 692u));
        if (!q || tj_gone(i) || tj_unseen(a)) continue;
        const float up = psx_mod_read_byte(a + 237u) != 190u ? 230.0f : 140.0f;
        const float x = (float)(int16_t)psx_mod_read_half(a), y = (float)(int16_t)psx_mod_read_half(a + 2u) - up, z = (float)(int16_t)psx_mod_read_half(a + 4u);
        float m[12], v[3];
        room_to_top(q, m);
        for (int k = 0; k < 3; ++k) v[k] = m[3 * k] * x + m[3 * k + 1] * y + m[3 * k + 2] * z + m[9 + k];
        if (v[2] < NEAR_Z) continue;
        t->who[i].on = 1;
        t->who[i].x = (int)(s_top_cam.ofx + v[0] * TOP_H / v[2] * s_top_cam.xs);
        t->who[i].y = (int)(s_top_cam.ofy + v[1] * TOP_H / v[2]);
    }
}

/* first view of a picture: nothing of it yet. The rooms at once: the characters of a view are
 * drawn before its floor, and the first player alone in a room was missing here */
static void top_picture(struct CPUState* cpu, uint32_t view) {
    if (view || g_tj_pass) return;
    tj_watch_picture();
    s_top_of.at[psx_mod_read_word(FRAME_BUF) & 1u] = ++s_top_of.next;
    __typeof__(&s_top[0]) t = top_now();
    t->n = t->made = t->have = t->nobj = 0;
    top_rooms(cpu);
}

/* a thing in a hand or in the air, drawn for a view (r, t: its place there). What lies about is the room's */
static void top_thing(uint32_t o, uint32_t model, int kind, const int64_t* r, const int64_t* at) {
    __typeof__(&s_top[0]) t = top_now();
    const uint32_t how = psx_mod_read_byte(o + 236u);
    if (!t->made || t->nobj >= 16 || !is_loose(o) || (how <= 12u && psx_mod_read_word(OBJ_TYPES + 4u * how) == 0x8003F660u)) return;
    for (int i = 0; i < t->nobj; ++i) if (t->obj[i] == o) return;
    float a[12], b[12], m[12];
    if (!view_to_top(kind, a)) return;
    t->obj[t->nobj++] = o;
    for (int k = 0; k < 9; ++k) b[k] = (float)r[k] / 4096.0f;
    for (int k = 0; k < 3; ++k) b[9 + k] = (float)at[k];
    chain(a, b, m);
    top_open();
    portal_model(model, m, &s_top_near, &s_top_cam, 0, 0, NULL, 0, 0);
    top_close();
}

/* the player whose matrix a character's drawing fills, when it is not in this picture yet; -1 */
static int top_player(uint32_t matrix) {
    __typeof__(&s_top[0]) t = top_now();
    if (!t->made) return -1;
    for (int i = 0; i < tj_players() && i < 4; ++i)
        if (matrix - tj_actor(i) - 592u < 64u) return t->have >> i & 1 || tj_unseen(tj_actor(i)) ? -1 : i;
    return -1;
}
/* its faces: x, y, z of each point in the view being drawn */
static void top_actor(int slot, uint32_t tri, uint32_t quad, uint32_t colors, const float* x, const float* y, const float* z) {
    float m[12];
    if (!view_to_top((int8_t)psx_mod_read_byte(tj_actor(slot) + 692u), m)) return;
    top_open();
    for (int q = 0; q < 2; ++q) {
        const uint32_t sec = q ? quad : tri;
        const int nvx = q ? 4 : 3;
        const int32_t n = (int16_t)psx_mod_read_half(sec);
        for (int32_t f = 0; f < n; ++f) {
            const uint32_t e = sec + 4u + (q ? 24u : 20u) * (uint32_t)f, w12 = psx_mod_read_word(e + 12u), w16 = psx_mod_read_word(e + 16u), w20 = q ? psx_mod_read_word(e + 20u) : 0;
            const uint16_t uv[4] = {(uint16_t)w12, (uint16_t)w16, q ? (uint16_t)(w20 >> 16) : psx_mod_read_half(e + 6u), (uint16_t)w20};
            PV v[4];
            int ok = 1;
            for (int k = 0; k < nvx && ok; ++k) {
                const uint32_t off = psx_mod_read_half(e + 2u * (uint32_t)k), i = off >> 3, c = psx_mod_read_word(colors + (off >> 1));
                if (i >= MAX_VERTS / 2) { ok = 0; break; }
                v[k] = (PV){m[0] * x[i] + m[1] * y[i] + m[2] * z[i] + m[9], m[3] * x[i] + m[4] * y[i] + m[5] * z[i] + m[10],
                            m[6] * x[i] + m[7] * y[i] + m[8] * z[i] + m[11], (float)(uv[k] & 0xFF), (float)(uv[k] >> 8),
                            {(float)(c & 0xFF), (float)(c >> 8 & 0xFF), (float)(c >> 16 & 0xFF)}};
                if (v[k].z < NEAR_Z) ok = 0;
            }
            if (!ok) continue;
            const PV *a = &v[0], *b = &v[1], *c = &v[2];
            if (a->x * (b->y * c->z - b->z * c->y) - a->y * (b->x * c->z - b->z * c->x) + a->z * (b->x * c->y - b->y * c->x) >= 0) continue;
            PSXModNativePoly p;
            memset(&p, 0, sizeof p);
            p.code = q ? 0x3C : 0x34;
            p.clut = (uint16_t)(w12 >> 16);
            p.tpage = (uint16_t)(w16 >> 16);
            p.flags = PSX_MOD_NATIVE_BEHIND;
            if (q) { const PV last = v[2]; v[2] = v[3]; v[3] = last; }       /* round it */
            queue_pv(v, nvx, &s_top_cam, &p);
        }
    }
    top_close();
}

static int s_top_shown;
int tj_top_shown(void) { return s_top_shown; }
/* when the list is drawn, over all of it. 0: that picture was not made from above */
int tj_top_draw(int buf, int base, void (*tile)(int, int, int, int, uint32_t), int x[4], int y[4]) {
    __typeof__(&s_top[0]) t = &s_top[s_top_of.at[buf & 1] % TOP_KEPT];
    s_top_shown = t->made;
    if (!t->made) return 0;
    tj_online_whole_picture(1);
    gpu_write_gp0(0xE3000000u | (uint32_t)base << 10);
    gpu_write_gp0(0xE4000000u | (uint32_t)(base + 239) << 10 | 511u);
    gpu_write_gp0(0xE5000000u | (uint32_t)base << 11);
    tile(-512, 0, 1023, 240, 0x281410u);
    tile(500, 0, 1023, 240, 0x281410u);
    for (int i = 0; i < t->n; ++i) gpu_write_gp0(t->w[i]);
    for (int i = 0; i < 4; ++i) { x[i] = t->who[i].on ? t->who[i].x : -9999; y[i] = t->who[i].y; }
    return 1;
}
