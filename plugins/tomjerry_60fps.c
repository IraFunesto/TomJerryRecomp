/*
 * Tom and Jerry in House Trap -- 60 fps (feature sixty-fps).
 *
 * A match advances by one fixed step per picture and shows a picture every
 * second VBlank (0x80013AB8(2) at its start): 30 pictures, 30 steps a second.
 * Showing one every VBlank would play the game at twice the speed. Here the
 * match loop (GAME.OVL 0x8003D64C..0x8003D808) runs at 60 a second, and each
 * step of the game makes two pictures:
 *
 *   first pass   the pads and the game's step as always; then everything that
 *                moved is put halfway between the last step and this one, the
 *                picture is drawn, and the memory is put back as it was
 *   second pass  no step: the same picture the game itself would have drawn
 *
 * So the game plays exactly as at 30: speeds, jumps, the CPU and the random
 * numbers are the same. When the console's CPU has no time for both pictures
 * (the step would come late) the first pass draws the game's own picture and
 * the second is left out, for that step.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"
extern int g_psx_mod_lockstep;   /* online: the PCs must decide alike */

extern uint8_t* memory_get_ram_ptr(void);

#define PLUGIN "tomjerry.60fps"

#define FN_PADS     0x8003D9B4u   /* the loop starts here */
#define FN_VIEW     0x8003EC84u   /* (view): its ordering tables; the drawing starts */
#define FN_CAM_STEP 0x80040A48u   /* (view): the camera follows its character... */
#define FN_CAM_SET  0x80040DC8u   /* ...and ends here (called by others too) */
#define RA_CAM_STEP 0x80040D94u
#define FN_OBJ_POS  0x80042D54u
#define FN_LIGHTS   0x800502E4u   /* after the views: level effects (a timer) */
#define FN_PAUSE    0x8003E1C0u
#define FN_END      0x8003DB18u   /* the match's end; the last call before the flip */

#define DIVIDER    0x800332D8u    /* VBlanks per picture */
#define VBLANKS    0x800332CCu
#define LOOP_END   0x800653B4u    /* the match is over */
#define END_ON     0x800653CCu    /* the CONTINUE? count */
#define STEPS      0x8006B104u
#define FRAME_BUF  0x8006B700u
#define VIEWS      0x8006CA20u
#define CAMERAS    0x8006C780u

int g_tj_half;
static int s_on, s_log;

/* ---- plugin state ---------------------------------------------------------- */
static struct { void* p; uint32_t size; } s_reg[48];
static int s_nreg;
void tj_state_add(void* p, uint32_t size) {
    if (s_nreg < 48) { s_reg[s_nreg].p = p; s_reg[s_nreg++].size = size; }
}
uint32_t tj_state_size(void) {
    uint32_t n = 0;
    for (int i = 0; i < s_nreg; ++i) n += s_reg[i].size;
    return n;
}
void tj_state_save(uint8_t* out) {
    for (int i = 0; i < s_nreg; ++i) { memcpy(out, s_reg[i].p, s_reg[i].size); out += s_reg[i].size; }
}
void tj_state_load(const uint8_t* in) {
    for (int i = 0; i < s_nreg; ++i) { memcpy(s_reg[i].p, in, s_reg[i].size); in += s_reg[i].size; }
}

static struct { void* p; uint32_t size; } s_more[96];
static int s_nmore;
void tj_state_add_more(void* p, uint32_t size) {
    if (s_nmore < 96) { s_more[s_nmore].p = p; s_more[s_nmore++].size = size; }
}
uint32_t tj_state_more_size(void) {
    uint32_t n = 0;
    for (int i = 0; i < s_nmore; ++i) n += s_more[i].size;
    return n;
}
void tj_state_more_save(uint8_t* out) {
    for (int i = 0; i < s_nmore; ++i) { memcpy(out, s_more[i].p, s_more[i].size); out += s_more[i].size; }
}
void tj_state_more_load(const uint8_t* in) {
    for (int i = 0; i < s_nmore; ++i) { memcpy(s_more[i].p, in, s_more[i].size); in += s_more[i].size; }
}

/* (see tomjerry_state.h) A mark left behind made the next match step wrong: with
 * g_tj_pass still 1 the first picture kept nothing, and what was put back at its
 * end was the memory of the step before, over a heap that had gone on. */
static struct { int *mark, rest; } s_busy[32];
static int s_nbusy;
void tj_busy(int* mark, int value, int rest) {
    int i = 0;
    while (i < s_nbusy && s_busy[i].mark != mark) ++i;
    if (i == s_nbusy) {
        if (i == 32) { *mark = value; return; }
        s_busy[i].mark = mark;
        s_busy[s_nbusy++].rest = rest;
    }
    *mark = value;
}
int tj_busy_any(void) {
    for (int i = 0; i < s_nbusy; ++i) if (*s_busy[i].mark != s_busy[i].rest) return 1;
    return 0;
}
static int s_old;                    /* test (TJ_ONLINE_REDO=2): as before the marks were put back */
int tj_busy_none(void) {
    int n = 0;
    if (s_old) return tj_busy_any();
    for (int i = 0; i < s_nbusy; ++i) { n += *s_busy[i].mark != s_busy[i].rest; *s_busy[i].mark = s_busy[i].rest; }
    return n;
}

/* this PC's own (the widescreen's HUD tags; the other PC may not even use
 * widescreen): put back by a rollback, never sent */
static struct { void* p; uint32_t size; } s_local[16];
static int s_nlocal;
static void (*s_local_before)(void), (*s_local_after)(void);
void tj_state_add_local(void* p, uint32_t size, void (*before)(void), void (*after)(void)) {
    if (s_nlocal < 16) { s_local[s_nlocal].p = p; s_local[s_nlocal++].size = size; }
    if (before) s_local_before = before;
    if (after) s_local_after = after;
}
uint32_t tj_state_local_size(void) {
    uint32_t n = 0;
    for (int i = 0; i < s_nlocal; ++i) n += s_local[i].size;
    return n;
}
void tj_state_local_save(uint8_t* out) {
    for (int i = 0; i < s_nlocal; ++i) { memcpy(out, s_local[i].p, s_local[i].size); out += s_local[i].size; }
}
void tj_state_local_load(const uint8_t* in) {
    if (s_local_before) s_local_before();
    for (int i = 0; i < s_nlocal; ++i) { memcpy(s_local[i].p, in, s_local[i].size); in += s_local[i].size; }
    if (s_local_after) s_local_after();
}

/* ---- what moved ------------------------------------------------------------ */
#define MAX_OBJ 512
typedef struct {
    uint32_t obj, model;
    uint8_t kind, anim;
    int16_t pos[3], ang[3];
    int8_t room;
    int moved;                     /* this step: was -> now */
    int16_t npos[3], nang[3];
    uint8_t nanim, state;
} Was;
static struct {
    int live;                      /* the loop is being driven */
    uint32_t due;                  /* the VBlank this step should start at */
    uint32_t last;                 /* the VBlank the last pass started at */
    int n;
    Was o[MAX_OBJ];
    int16_t cam[4][3];
    int8_t cam_room[4];
    int cam_ok[4];
    float h[4];
} s_st;
static int s_patched;
static uint32_t s_drawing;         /* the object whose matrix was set last */

static int16_t rs(uint32_t a) { return (int16_t)psx_mod_read_half(a); }
static void ws(uint32_t a, int v) { psx_mod_write_half(a, (uint16_t)(int16_t)v); }
static int ram_ptr(uint32_t a) { return (a >> 24) == 0x80u && (a & 0xFFFFFFu) >= 0x10000u && !(a & 3u); }

static void note(uint32_t o, int room) {
    if (!ram_ptr(o) || s_st.n >= MAX_OBJ) return;
    for (int i = 0; i < s_st.n; ++i) if (s_st.o[i].obj == o) return;
    Was* w = &s_st.o[s_st.n++];
    w->obj = o;
    w->model = psx_mod_read_word(o + 176u);
    w->kind = psx_mod_read_byte(o + 237u);
    w->anim = psx_mod_read_byte(o + 253u);
    w->room = (int8_t)room;
    w->state = psx_mod_read_byte(o + 236u);
    w->moved = 0;
    for (uint32_t k = 0; k < 3; ++k) { w->pos[k] = rs(o + 2u * k); w->ang[k] = rs(o + 24u + 2u * k); }
}

/* every character and object of the loaded rooms */
static void each_object(void (*fn)(uint32_t o, int room)) {
    for (int v = 0; v < tj_players(); ++v) {
        const uint32_t a = tj_actor(v);
        if (ram_ptr(a)) fn(a, (int8_t)psx_mod_read_byte(a + 692u));
    }
    for (int v = 0; v < tj_players(); ++v) {
        const uint32_t a = tj_actor(v), held = ram_ptr(a) ? psx_mod_read_word(a + 368u) : 0;
        if (held) fn(held, (int8_t)psx_mod_read_byte(a + 692u));
    }
    uint32_t r;
    for (int k = 0; (r = tj_room_slot(k)) != 0; ++k) {
        if (psx_mod_read_byte(r + 830u) != 0) continue;
        /* its lists: what is drawn, what moves, what can be taken */
        static const uint32_t head[3] = {776u, 800u, 816u}, next[3] = {180u, 204u, 212u};
        for (int l = 0; l < 3; ++l) {
            uint32_t o = psx_mod_read_word(r + head[l]);
            for (int guard = 0; guard < 256 && ram_ptr(o); ++guard, o = psx_mod_read_word(o + next[l]))
                fn(o, (int8_t)psx_mod_read_byte(r + 831u));
        }
    }
}
/* before the step */
static void note_all(void) {
    s_st.n = 0;
    each_object(note);
}

/* The step and the drawing give objects back to the heap and make new ones in
 * their place, anywhere in it (a room one walks into is made in one go). An
 * address noted before may now be the middle of another object: nothing is
 * written to what is not in the game's lists any more. */
#define LIVE_SLOTS 4096u
static uint32_t s_live[LIVE_SLOTS];
static void live_add(uint32_t o, int room) {
    (void)room;
    uint32_t i = (o >> 2) * 2654435761u >> 20;
    for (uint32_t k = 0; k < LIVE_SLOTS && s_live[i] && s_live[i] != o; ++k) i = (i + 1u) % LIVE_SLOTS;
    s_live[i] = o;
}
static void live_all(void) {
    memset(s_live, 0, sizeof s_live);
    each_object(live_add);
}
static int is_live(uint32_t o) {
    uint32_t i = (o >> 2) * 2654435761u >> 20;
    for (uint32_t k = 0; k < LIVE_SLOTS && s_live[i]; ++k) { if (s_live[i] == o) return 1; i = (i + 1u) % LIVE_SLOTS; }
    return 0;
}

static int mid_angle(int a, int b) {
    int d = (b - a) & 4095;
    if (d >= 2048) d -= 4096;
    return d > 1200 || d < -1200 ? b : a + d / 2;
}

/* after the step: where everything is now */
static void measure(void) {
    live_all();
    for (int i = 0; i < s_st.n; ++i) {
        Was* w = &s_st.o[i];
        const uint32_t o = w->obj;
        w->moved = 0;
        if (!is_live(o) || psx_mod_read_byte(o + 237u) != w->kind) continue;
        if (i < tj_players() && (int8_t)psx_mod_read_byte(o + 692u) != w->room) continue;
        /* in a hand (2) it is where the hand is, and its own place is an old one: let go of, it does not come from there */
        if (i >= tj_players() && (w->state == 2u) != (psx_mod_read_byte(o + 236u) == 2u)) continue;
        for (uint32_t k = 0; k < 3; ++k) { w->npos[k] = rs(o + 2u * k); w->nang[k] = rs(o + 24u + 2u * k); }
        w->nanim = psx_mod_read_byte(o + 253u);
        if (psx_mod_read_word(o + 176u) != w->model) w->anim = w->nanim;
        if (abs(w->npos[0] - w->pos[0]) > 130 || abs(w->npos[1] - w->pos[1]) > 130 || abs(w->npos[2] - w->pos[2]) > 130) continue;
        w->moved = memcmp(w->pos, w->npos, 6) != 0 || memcmp(w->ang, w->nang, 6) != 0;
    }
}

static void put(int mid) {
    live_all();
    for (int i = 0; i < s_st.n; ++i) {
        const Was* w = &s_st.o[i];
        if (!w->moved || !is_live(w->obj)) continue;
        for (uint32_t k = 0; k < 3; ++k) {
            ws(w->obj + 2u * k, mid ? (w->pos[k] + w->npos[k]) >> 1 : w->npos[k]);
            ws(w->obj + 24u + 2u * k, mid ? mid_angle(w->ang[k], w->nang[k]) : w->nang[k]);
        }
    }
    s_patched = mid;
}

int tj_half_pose(uint32_t model, int frame) {
    if (g_tj_half != 1) return -1;
    for (int i = 0; i < s_st.n; ++i) {
        const Was* w = &s_st.o[i];
        if (w->obj == s_drawing) return w->model == model && w->nanim == frame && w->anim != frame ? w->anim : -1;
    }
    return -1;
}

/* ---- the memory the drawing changes ------------------------------------------
 * The overlay's data (cameras, characters, particles), all but the part with
 * the ordering tables' pointers and the buffer in use;
 * every object's own structure (in the heap). What is left is only written to
 * be drawn: packets, tables, scratch. TJ60_CHECK=n compares all of the memory
 * for n steps and lists in draw_writes.txt what the first pass left changed. */
#define OBJ_BYTES 512u
static const struct { uint32_t lo, hi; } k_span[] = {
    {0x65000u, 0x6B600u}, {0x6B860u, 0x7C760u},
    {0x6F0000u, 0x6F3000u},            /* 8 MB: the rooms, players 3 and 4 (tomjerry_four.c) */
};
#define NSPAN (sizeof k_span / sizeof *k_span)
static uint8_t s_keep[0x1A800 + MAX_OBJ * OBJ_BYTES];
static uint8_t s_host[1u << 19];    /* the plugins' state (tj_state_*) */
static int s_check, s_kept;         /* kept: between the first pass's step and its end */
static uint8_t *s_all, *s_hits;

/* The drawing also gives objects back to the heap (an effect that ends, an
 * item that disappears) and takes new ones. The objects and their lists are
 * put back, so the heap must be too: else the second pass gives the same
 * block back twice and the heap breaks. What malloc and free change is the
 * word before every block and the heap's own six words at its start. */
#define HEAP_PTR   0x800326C8u      /* {first block, end, first free, last free, size, free} */
#define HEAP_WORDS 6u
#define MAX_BLOCKS 8192u
static struct { uint32_t n, at[MAX_BLOCKS], word[MAX_BLOCKS]; } s_heap;
static void heap_keep(void) {
    const uint32_t* ram = (const uint32_t*)memory_get_ram_ptr();
    const uint32_t ctl = psx_mod_read_word(HEAP_PTR) & 0xFFFFFFu;
    s_heap.n = 0;
    if (ctl < 0x10000u || ctl + 4u * HEAP_WORDS > 0x800000u || (ctl & 3u)) return;
    for (uint32_t i = 0; i < HEAP_WORDS; ++i) { s_heap.at[s_heap.n] = ctl + 4u * i; s_heap.word[s_heap.n++] = ram[(ctl >> 2) + i]; }
    uint32_t a = ram[ctl >> 2] & 0xFFFFFFu;
    const uint32_t end = ram[(ctl >> 2) + 1u] & 0xFFFFFFu;
    while (a < end && end <= 0x800000u && !(a & 3u) && s_heap.n < MAX_BLOCKS) {
        const uint32_t w = ram[a >> 2];
        s_heap.at[s_heap.n] = a;
        s_heap.word[s_heap.n++] = w;
        a += (w & 0x7FFFFFFCu) + 4u;
    }
}
static void heap_back(void) {
    uint32_t* ram = (uint32_t*)memory_get_ram_ptr();
    for (uint32_t i = 0; i < s_heap.n; ++i) ram[s_heap.at[i] >> 2] = s_heap.word[i];
    s_heap.n = 0;
}

/* The objects' own blocks. Which they are, and how long, is settled once, when
 * they are kept: an object noted before the step may be gone by now, and the
 * word before it is then whatever the memory held. Asked again when all was put
 * back, after the drawing had made something new there, it could answer
 * otherwise: every object after it got the one before's data, a list closed on
 * itself, and the match stood still or broke. So: only blocks of the heap in
 * use, by the heap's own chain, and the same ones both ways. */
#define MAX_KEEP 1024u
static struct { uint32_t n, used, lo, hi, at[MAX_KEEP], len[MAX_KEEP]; } s_blk;
static uint32_t block_len(uint32_t at) {     /* 0: no block in use starts there */
    uint32_t lo = HEAP_WORDS, hi = s_heap.n;
    while (lo < hi) {
        const uint32_t m = (lo + hi) / 2u;
        if (s_heap.at[m] < at - 4u) lo = m + 1u; else hi = m;
    }
    return lo < s_heap.n && s_heap.at[lo] == at - 4u && s_heap.word[lo] >> 31 ? s_heap.word[lo] & 0x7FFFFFFFu : 0u;
}
static void keep_block(uint32_t o, int room) {
    const uint32_t at = o & 0x7FFFFFu;
    if (at < 0x80000u || (at >= 0x6F0000u && at < 0x700000u) || is_live(o)) return;   /* (the characters are in the data) */
    live_add(o, room);
    /* never past its end: the next block may be an ordering table in use */
    uint32_t n = block_len(at);
    if (n < 192u || s_blk.n >= MAX_KEEP) return;
    if (n > OBJ_BYTES) n = OBJ_BYTES;
    if (s_blk.used + n > MAX_OBJ * OBJ_BYTES) return;
    if (!s_blk.n || at < s_blk.lo) s_blk.lo = at;
    if (!s_blk.n || at + n > s_blk.hi) s_blk.hi = at + n;
    s_blk.at[s_blk.n] = at;
    s_blk.len[s_blk.n++] = n;
    s_blk.used += n;
}
static void spans(int back) {
    uint8_t *ram = memory_get_ram_ptr(), *k = s_keep;
    for (unsigned i = 0; i < NSPAN; ++i) {
        const uint32_t n = k_span[i].hi - k_span[i].lo;
        if (back) memcpy(ram + k_span[i].lo, k, n); else memcpy(k, ram + k_span[i].lo, n);
        k += n;
    }
    if (!back) {
        memset(s_live, 0, sizeof s_live);
        s_blk.n = s_blk.used = 0;
        for (int i = 0; i < s_st.n; ++i) keep_block(s_st.o[i].obj, 0);
        each_object(keep_block);                   /* those the step has made */
    }
    for (uint32_t i = 0; i < s_blk.n; ++i) {
        if (back) memcpy(ram + s_blk.at[i], k, s_blk.len[i]); else memcpy(k, ram + s_blk.at[i], s_blk.len[i]);
        k += s_blk.len[i];
    }
}

static void lists_check(const char* when);
static void shade_all(void);
static void keep_all(void) {
    if (tj_state_size() > sizeof s_host) { fprintf(stderr, "TOMJERRY 60FPS: state too big\n"); abort(); }
    lists_check("after the step");
    shade_all();
    heap_keep();
    spans(0);
    tj_state_save(s_host);
    s_kept = 1;
    if (s_check) memcpy(s_all, memory_get_ram_ptr(), 0x800000u);
}

static void check(void) {
    const uint8_t* ram = memory_get_ram_ptr();
    for (uint32_t a = 0; a < 0x800000u; a += 4u) if (memcmp(ram + a, s_all + a, 4)) s_hits[a >> 2] = 1;
    if (--s_check) return;
    FILE* f = fopen("draw_writes.txt", "w");
    for (uint32_t a = 0; f && a < 0x200000u; ++a) {
        if (!s_hits[a]) continue;
        uint32_t e = a, gap = 0;
        for (uint32_t b = a; b < 0x200000u && gap < 8; ++b) { if (s_hits[b]) { e = b; gap = 0; } else ++gap; }
        fprintf(f, "%08x..%08x %u\n", 0x80000000u + 4u * a, 0x80000000u + 4u * e + 3u, 4u * (e - a + 1));
        a = e;
    }
    if (f) fclose(f);
}

/* Some packets are part of what is put back (the health bars are in the
 * characters' structures): those of this picture's list, which the GPU is yet
 * to draw, stay as they are. The second pass writes them again. */
#define LIST_HEADS 0x8006B670u      /* {ordering table, ..} of each buffer */
#define LIST_LEN   0x8006B684u
static uint32_t s_pk[256 * 17];
static int s_npk;
static int in_spans(uint32_t a) {
    for (unsigned i = 0; i < NSPAN; ++i) if (a >= k_span[i].lo && a < k_span[i].hi) return 1;
    if (s_blk.n && a >= s_blk.lo && a < s_blk.hi)
        for (uint32_t i = 0; i < s_blk.n; ++i) if (a - s_blk.at[i] < s_blk.len[i]) return 1;
    return 0;
}
static void list_packets(void) {
    const uint32_t* ram = (const uint32_t*)memory_get_ram_ptr();
    const uint32_t buf = (psx_mod_read_word(FRAME_BUF) ^ 1u) & 1u;
    uint32_t a = psx_mod_read_word(LIST_HEADS + 8u * buf) + 4u * psx_mod_read_half(LIST_LEN) - 4u;
    s_npk = 0;
    for (int guard = 0; guard < 60000; ++guard) {
        a &= 0xFFFFFFu;
        if (a >= 0x800000u || (a & 3u)) break;
        const uint32_t tag = ram[a >> 2], n = tag >> 24;
        if (n && n <= 15u && s_npk < 256 && in_spans(a)) {
            uint32_t* k = s_pk + 17 * s_npk++;
            k[0] = a;
            memcpy(k + 1, ram + (a >> 2), 4u * (n + 1u));
        }
        a = tag;
    }
}

/* test: what the first picture changes in the objects' links and calls */
static struct { uint32_t n, o[1024]; uint8_t known[1024], b[1024][192]; } *s_shade;
static void shade_add(uint32_t o, int room) {
    (void)room;
    if (s_shade->n >= 1024 || (o & 0xFFFFFFu) < 0x80000u || (o & 0xFFFFFFu) >= 0x6F0000u) return;
    for (uint32_t i = 0; i < s_shade->n; ++i) if (s_shade->o[i] == o) return;
    s_shade->o[s_shade->n] = o;
    s_shade->known[s_shade->n] = 0;
    for (int i = 0; i < s_st.n; ++i) if (s_st.o[i].obj == o) s_shade->known[s_shade->n] = 1;
    memcpy(s_shade->b[s_shade->n++], memory_get_ram_ptr() + (o & 0x7FFFFFu), 192);
}
static void shade_all(void) {
    if (!getenv("TJ_LISTS")) return;
    if (!s_shade) s_shade = calloc(1, sizeof *s_shade);
    s_shade->n = 0;
    each_object(shade_add);
}
static void shade_check(void) {
    static int said[2][48];
    if (!s_shade) return;
    for (uint32_t i = 0; i < s_shade->n; ++i)
        for (uint32_t k = 0; k < 192; k += 4)
            if (memcmp(s_shade->b[i] + k, memory_get_ram_ptr() + (s_shade->o[i] & 0x7FFFFFu) + k, 4) && !said[s_shade->known[i]][k / 4]++) {
                uint32_t w; memcpy(&w, s_shade->b[i] + k, 4);
                printf("TJ SHADE step %u: %s object %08X +%u was %08X, left %08X\n", psx_mod_read_word(STEPS), s_shade->known[i] ? "kept" : "NEW", s_shade->o[i], k, w, psx_mod_read_word(s_shade->o[i] + k)); fflush(stdout);
            }
}

/* test (TJ_LISTS=1): every object in the rooms' lists must be a block of the
 * heap in use; says the first place where one is not, and the biggest counts */
static int s_lists;
static void lists_check(const char* when) {
    static int bad, most_all, most_one, most_new;
    if (!s_lists) return;
    const uint32_t* ram = (const uint32_t*)memory_get_ram_ptr();
    uint32_t r;
    int all = 0, one_ = 0, fresh = 0;
    for (int k = 0; (r = tj_room_slot(k)) != 0; ++k) {
        if (psx_mod_read_byte(r + 830u) != 0) continue;
        static const uint32_t head[3] = {776u, 800u, 816u}, next[3] = {180u, 204u, 212u};
        for (int l = 0; l < 3; ++l) {
            int n = 0;
            uint32_t from = r;
            for (uint32_t o = psx_mod_read_word(r + head[l]); o; from = o, o = psx_mod_read_word(o + next[l])) {
                const uint32_t at = o & 0xFFFFFFu;
                if ((at >= 0x65000u && at < 0x7C760u) || (at >= 0x6F0000u && at < 0x700000u)) { if (++n > 3000) break; continue; }   /* the characters */
                const uint32_t w = ram_ptr(o) && (o & 0xFFFFFFu) < 0x800000u ? ram[((o & 0xFFFFFFu) >> 2) - 1u] : 0;
                if (!(w >> 31) || (w & 0x7FFFFFFFu) < 192u || ++n > 3000) {
                    if (bad++ < 12) { printf("TJ LISTS BAD %s step %u room %d list %d no %d: %08X (before it %08X), head %08X\n", when, psx_mod_read_word(STEPS), (int8_t)psx_mod_read_byte(r + 831u), l, n, o, from, w); fflush(stdout); }
                    break;
                }
                if (l == 0) {
                    int known = 0;
                    for (int i = 0; i < s_st.n && !known; ++i) known = s_st.o[i].obj == o;
                    fresh += !known;
                }
            }
            all += n;
            if (n > one_) one_ = n;
        }
    }
    if (all > most_all || one_ > most_one || fresh > most_new) {
        if (all > most_all) most_all = all;
        if (one_ > most_one) most_one = one_;
        if (fresh > most_new) most_new = fresh;
        printf("TJ LISTS most: %d in all, %d in one list, %d new in a step (%s), noted %d\n", most_all, most_one, most_new, when, s_st.n); fflush(stdout);
    }
}

/* test (TJ_HEAP): what the first picture did to the heap, and whether a packet that stays
 * lies in the heap at all, or over the word before a block */
static void half_watch(void) {
    static int on = -1;
    static uint32_t halves, changed, inside, told;
    if (on < 0) on = getenv("TJ_HEAP") != NULL;
    if (!on) return;
    const uint32_t* ram = (const uint32_t*)memory_get_ram_ptr();
    ++halves;
    uint32_t diff = 0;
    for (uint32_t i = 0; i < s_heap.n; ++i) diff += ram[s_heap.at[i] >> 2] != s_heap.word[i];
    changed += diff != 0;
    for (int i = 0; i < s_npk; ++i) {
        const uint32_t a = s_pk[17 * i], e = a + 4u * ((s_pk[17 * i + 1] >> 24) + 1u);
        if (a >= k_span[0].lo && a < k_span[1].hi) { if (e <= k_span[1].hi) continue; }
        else if (a >= 0x6F0000u) continue;
        ++inside;
        for (uint32_t j = HEAP_WORDS; j < s_heap.n; ++j)
            if (s_heap.at[j] + 4u > a && s_heap.at[j] < e && told < 40u) {
                ++told;
                printf("TOMJERRY HEAP: step %u: a packet at %06X of %u bytes lies over the head of block %06X (%08X -> %08X)\n", psx_mod_read_word(STEPS), a, e - a, s_heap.at[j], s_heap.word[j], ram[s_heap.at[j] >> 2]);
            }
    }
    if (halves % 3000u == 0u) { printf("TOMJERRY HALVES: %u first pictures, the heap changed in %u, %u packets in the objects\n", halves, changed, inside); fflush(stdout); }
}
static void put_back(void) {
    if (!s_kept && !s_old) return;  /* nothing of this step is kept: never put back an older one */
    s_kept = 0;
    list_packets();
    half_watch();
    heap_back();
    spans(1);
    for (int i = 0; i < s_npk; ++i) {
        const uint32_t* k = s_pk + 17 * i;
        memcpy(memory_get_ram_ptr() + k[0], k + 1, 4u * ((k[1] >> 24) + 1u));
    }
    tj_state_load(s_host);
    shade_check();
    lists_check("after the first picture");
    if (s_check) check();
}

/* ---- the loop ------------------------------------------------------------------ */
static int wanted(void) {
    return psx_mod_native_supported() && psx_mod_read_word(LOOP_END) == 0 && psx_mod_read_half(END_ON) == 0;
}

static int pads_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    if (!s_on) return 0;
    const uint32_t now = psx_mod_read_word(VBLANKS);
    if (g_tj_half == 1) {             /* the second pass of a step */
        g_tj_half = 2;
        psx_mod_write_word(STEPS, psx_mod_read_word(STEPS) - 1u);
        s_st.last = now;
        return 1;
    }
    lists_check(g_tj_half == 2 ? "after the second picture" : "after a single picture");
    g_tj_half = 0;
    if (now - s_st.last > 8u || !s_st.live) { s_st.live = 1; s_st.due = now; s_st.n = 0; memset(s_st.cam_ok, 0, sizeof s_st.cam_ok); }
    s_st.last = now;
    /* a step is due every second VBlank; late: this one gets one picture */
    /* online never: the emulated GPU's time depends on each PC's view (the
     * width drawn), so lateness would differ and so would the games */
    static int halves = -1;           /* test (TJ_HALVES): two pictures always, as online, however fast it runs */
    if (halves < 0) halves = getenv("TJ_HALVES") != NULL;
    const int late = !g_psx_mod_lockstep && !halves && (int32_t)(now - s_st.due) > 1;
    s_st.due += 2u;
    if ((int32_t)(now - s_st.due) > 6) s_st.due = now;
    if (wanted()) {
        psx_mod_write_word(DIVIDER, 1u);
        if (!late) g_tj_half = 1;
    } else {
        psx_mod_write_word(DIVIDER, 2u);
        s_st.due = now + 2u;
    }
    note_all();
    tj_native_heights(s_st.h);
    return 0;
}

/* the step's logic: once */
static int logic_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    return g_tj_half == 2;
}

static int view_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (g_tj_half == 1 && !g_tj_pass && (cpu->gpr[4] & 0xFFFFu) == 0) keep_all();
    return 0;
}

static int cam_step_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu; (void)address;
    if (g_tj_half == 1 && s_patched) put(0);     /* the camera follows the real place */
    return 0;
}

static int cam_set_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_on || (cpu->gpr[31] & 0x1FFFFFFFu) != (RA_CAM_STEP & 0x1FFFFFFFu)) return 0;
    const int idx = (int16_t)(cpu->gpr[4] & 0xFFFFu), v = idx + 2 * g_tj_pass;
    if (idx < 0 || idx > 1) return 0;
    const uint32_t cam = CAMERAS + 32u * (uint32_t)idx + 8u, who = psx_mod_read_word(VIEWS + 4u * (uint32_t)idx);
    const int8_t room = (int8_t)psx_mod_read_byte(who + 692u);
    if (g_tj_half == 1) {
        if (v == 0) { measure(); tj_native_heights_mid(s_st.h); }
        put(1);
        int ok = s_st.cam_ok[v] && s_st.cam_room[v] == room;
        int16_t c[3];
        for (uint32_t k = 0; k < 3; ++k) { c[k] = rs(cam + 2u * k); if (abs(c[k] - s_st.cam[v][k]) > 200) ok = 0; }
        for (uint32_t k = 0; ok && k < 3; ++k) ws(cam + 2u * k, (c[k] + s_st.cam[v][k]) >> 1);
        return 0;
    }
    for (uint32_t k = 0; k < 3; ++k) s_st.cam[v][k] = rs(cam + 2u * k);
    s_st.cam_room[v] = room;
    s_st.cam_ok[v] = 1;
    return 0;
}

static int obj_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    s_drawing = cpu->gpr[4];
    if (s_log > 0 && s_drawing == psx_mod_read_word(VIEWS) && s_drawing != 0) {   /* test */
        --s_log;
        printf("TJ60 half %d x %d z %d turn %d camera %d vblank %u\n", g_tj_half, rs(s_drawing), rs(s_drawing + 4u), rs(s_drawing + 26u),
               rs(CAMERAS + 8u), psx_mod_read_word(VBLANKS));
    }
    return 0;
}

/* the BIOS random numbers the drawing takes (sparks, flames) are the step's:
 * the first pass gets some of its own */
static int rand_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    static uint32_t seed = 1u;
    if (g_tj_half != 1 || !s_kept) return 0;
    seed = seed * 0x41C64E6Du + 0x3039u;
    cpu->gpr[2] = (seed >> 16) & 0x7FFFu;
    return 1;
}

/* after the views: what counts time, or may stop the loop, belongs to the
 * second pass */
static int tail_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    if (g_tj_half != 1) return 0;
    if ((address & 0x1FFFFFFFu) == (FN_END & 0x1FFFFFFFu)) {
        put_back();
        s_patched = 0;
        cpu->gpr[2] = 0;
    }
    return 1;
}

static void activate(void) {
    if (!s_on) {
        tj_state_add_more(&s_st, sizeof s_st);
        tj_state_add_more(&s_patched, sizeof s_patched);
        tj_state_add_more(&s_drawing, sizeof s_drawing);
        tj_state_add_more(&g_tj_half, sizeof g_tj_half);
        tj_state_add_more(&s_kept, sizeof s_kept);
        tj_state_add_more(s_keep, sizeof s_keep);
        tj_state_add_more(&s_heap, sizeof s_heap);
        tj_state_add_more(&s_blk, sizeof s_blk);
        tj_state_add_more(s_host, sizeof s_host);
    }
    s_on = 1;
    const char* d = getenv("TJ60_LOG");
    s_log = d && *d ? atoi(d) : 0;
    s_lists = getenv("TJ_LISTS") != NULL;
    s_old = (d = getenv("TJ_ONLINE_REDO")) != NULL && *d == '2';
    d = getenv("TJ60_CHECK");
    s_check = d && *d ? atoi(d) : 0;
    if (s_check) { s_all = malloc(0x800000u); s_hits = calloc(0x200000u, 1); }
}

PSX_MOD_CONSTRUCTOR(tomjerry_60fps_register) {
    static const uint32_t logic[] = {0x80050150u, 0x80040664u, 0x800649C4u, 0x80045D24u, 0x8004B938u, 0x80045318u};
    (void)psx_mod_register_function_filter_plugin(PLUGIN, 0x80018F2Cu, rand_filter);
    static const uint32_t tail[] = {FN_LIGHTS, FN_PAUSE, FN_END};
    (void)psx_mod_register_activation_plugin(PLUGIN, activate);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_PADS, pads_filter);
    for (unsigned i = 0; i < sizeof logic / sizeof *logic; ++i)
        (void)psx_mod_register_function_filter_plugin(PLUGIN, logic[i], logic_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_VIEW, view_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_CAM_STEP, cam_step_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_CAM_SET, cam_set_filter);
    (void)psx_mod_register_function_filter_plugin(PLUGIN, FN_OBJ_POS, obj_filter);
    for (unsigned i = 0; i < sizeof tail / sizeof *tail; ++i)
        (void)psx_mod_register_function_filter_plugin(PLUGIN, tail[i], tail_filter);
}
