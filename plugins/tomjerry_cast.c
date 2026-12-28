/* Tom and Jerry in House Trap: the characters nobody could play (feature
 * characters). Quackers the duckling can take Jerry's place, Spike the dog or
 * Toodles the cat Tom's: same moves, strength and weapons, their own bodies.
 *
 * Making an actor (0x800418A0) loads its pack (CONJERRY.BIN, CONTOM.BIN: 8 bytes
 * {length, sum}, then the files one after the other), checks the sum, then asks
 * for each file by its number (0x8003FDC4: its place in the pack). At the first
 * of those the pack is written again with the new models in it
 * (tomjerry_cast_build.h), which take less room than the old, and each request
 * is answered with the new place. The parts come from the extracted game files
 * (tj_data), so instant-loading has to be on. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_cast_build.h"
#include "tomjerry_outfit_build.h"
#include "tomjerry_more.h"
#include "tomjerry_icon_build.h"
#include "tomjerry_state.h"

#define PACKAGE      "tomjerry.widescreen"
#define FEATURE      "characters"
#define FN_FILE      0x8003FDC4u     /* (resource, copy) -> its place in the pack */
#define PACK_PTR     0x8006B0F4u
#define PACK_FILES   0x80065D8Cu     /* {s16 0, s16 resource, u32 place, u32 size}.. -1 */
#define RES_INDEX    0x8002AA2Cu
#define RES_JERRY    8u
#define RES_TOM      9u
#define PAUSED_TOM   0x8006A548u     /* -> the text pad 2 pauses with, 52 bytes a language; pad 1's is the next word */
#define LANGUAGES    7
#define LANGUAGE     0x80032620u
#define PAUSED_ROOM  32u             /* bytes for one of ours */
/* the disc's texts, [language][Jerry, Tom] */
static const uint32_t k_paused[LANGUAGES][2] = {
    {0x8003C654u, 0x8003C664u}, {0x8003C700u, 0x8003C710u}, {0x8003C798u, 0x8003C7A4u}, {0x8003C848u, 0x8003C858u},
    {0x8003C8E8u, 0x8003C8FCu}, {0x8003C978u, 0x8003C984u}, {0x8003CA14u, 0x8003CA2Cu}};

const char* tj_data_folder(void);
uint32_t tj_ram_end(void);

/* resource numbers */
enum { SPIKE_FACE = 68, TOODLES_FACE = 70, TMERGE1 = 61, TMERGE2, TOMVP, TOMC, JMERGE1, JMERGE2, V_TOM = 74, V_TOMVP, V_TOMC, V_JERRY, JEYES = 83, JMOUTH, TEYES, TMOUTH };

static int s_as[2];                  /* who plays as Jerry, as Tom */
static uint32_t s_place[4][100];     /* where each file is now, 0: where it was */
static uint32_t s_pack[4];
static uint32_t s_paused[4];         /* the new names' pause texts, one a language; 0: none */
static CbMesh s_mesh;
/* the polygons of a dressed actor's second model: with the hats the pack is a
 * little short (after the game's heap, tomjerry_memory.c) */
#define FAR_POLYS(slot) (0x806D0000u + 0x8000u * (uint32_t)(slot))
#define FAR_ROOM     0x8000u
int tj_big_memory(void);


/* What the players chose on the TWO PLAYER page is g_tj_four.pick, the same on
 * both PCs of an online game. One of Jerry's side against one of Tom's is the
 * game's own match; the other pairs are tomjerry_four.c's. Without the 8 MB
 * heap only a pair the other way round can be, and then the pads are exchanged. */
#define PLAYERS      0x8003264Cu     /* 1, 2 */
#define DEMO         0x8003263Eu     /* 1: the demo plays */
static int two_players(void) { return (int16_t)psx_mod_read_half(PLAYERS) == 2 && psx_mod_read_half(DEMO) != 1u; }
/* 1: in this match the first pad moves Tom */
int tj_cast_swapped(void);
int tj_two_players(void) { return two_players(); }
int tj_cast_swapped(void) { return g_tj_four.pick[0] > 1 && g_tj_four.pick[1] < 2 && two_players() && !tj_four_wanted(); }
/* who plays in Jerry's (0) and Tom's (1) place in the match about to start:
 * alone, the launcher's choice (never online, where it may differ) */
static int cast_as(int actor) {
    if (tj_four_wanted()) return tj_four_cast(actor);
    if (two_players()) return tj_four_cast(g_tj_four.pick[0] > 1 && g_tj_four.pick[1] < 2 ? !actor : actor);
    return tj_online_playing() || (cb_outfit(s_as[actor]) && !tj_big_memory()) ? CAST_OWN : s_as[actor];
}

static uint8_t* file_load(const char* name, uint32_t* size) {
    char path[1200];
    snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/%s", tj_data_folder(), name);
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    rewind(f);
    uint8_t* d = n > 0 && n < 1 << 20 ? malloc((size_t)n) : NULL;
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; }
    fclose(f);
    *size = d ? (uint32_t)n : 0u;
    return d;
}

static int pack_file(int res, uint32_t* at, uint32_t* size) {
    for (uint32_t e = PACK_FILES; e < PACK_FILES + 12u * 100u; e += 12u) {
        const int r = (int16_t)psx_mod_read_half(e + 2u);
        if (r < 0) break;
        if (r == res) { *at = psx_mod_read_word(e + 4u); *size = psx_mod_read_word(e + 8u); return 1; }
    }
    return 0;
}

/* the pictures the costumes start from */
static const CbArt* art(void) {
    static CbArt a;
    uint32_t n;
    if (!a.page) { a.page = file_load("TPAGE008.RAW", &n); if (a.page && n < 32768u) a.page = NULL; }
    if (!a.cluts) { a.cluts = file_load("TPAGE015.RAW", &n); if (a.cluts && n < 32768u) a.cluts = NULL; }
    return a.page && a.cluts ? &a : NULL;
}
static const char* const k_own_file[CAST_COUNT][2] = {{"", ""}, {"QUACKERS.M3D", "QUACKERS.VCT"}, {"SPIKE.M3D", "SPIKE.VCT"}, {"TOODLES.M3D", "TOODLES.VCT"}};
/* a costume's picture for the slot, and (head not NULL) the dressed head as a model */
static int outfit_make(int who, int slot, CbOutfitPic* pic, CbModel* head, uint8_t* vct) {
    const int tom = cb_outfit_tom(who), base = cb_base(who);
    uint32_t n, nv, no = 0, nov = 0;
    uint8_t *d = file_load(tom ? "TMERGE1.M3D" : "JMERGE1.M3D", &n), *v = file_load(tom ? "TOM.VCT" : "JERRY.VCT", &nv);
    uint8_t *od = base ? file_load(k_own_file[base][0], &no) : NULL, *ov = base ? file_load(k_own_file[base][1], &nov) : NULL;
    static CbMesh mesh;
    CbModel m, own;
    const int ok = d && v && art() && cb_open(&m, d, n) &&
        (!base ? cb_dress(&mesh, pic, who, slot, &m, v, nv, art(), 1, 0)
               : od && ov && nov >= 8u && cb_open(&own, od, no) && cb_mesh(&mesh, base, &own, ov, nov, &m, v, nv, 0) && cb_dress_mesh(&mesh, pic, who, slot, m.bones, art(), 1, 0));
    if (ok && head) cb_dress_head(head, vct, &mesh, tom);
    free(d); free(v); free(od); free(ov);
    return ok;
}

/* The i-th model of the pack being made, from s_mesh. The second has the first's
 * polygons (the same body, other movements): used again if they are the same, else
 * they go to the slot's room outside the pack, where the concertina's go too. */
static CbMesh s_full;                    /* the first's: its head springs up on the concertina */
typedef struct { uint8_t *now, *far; uint32_t cap, pack, first, used; int slot; } PackMade;
static uint32_t model_put(PackMade* p, uint32_t at, int i, const CbModel* body, int who) {
    static uint8_t poly[2][24 * CB_POLYS + 16];
    const uint32_t bytes = 16u + 20u * (uint32_t)s_mesh.ntri + 24u * (uint32_t)s_mesh.nquad;
    if (i == 0) p->first = at;
    if (i == 1) {
        const uint32_t tri = p->first + cb_u32(p->now + p->first + 20);
        const uint32_t size = cb_write(p->now + at, p->cap - at, body, &s_mesh, who, poly[0], tri - at);
        if (size && tri + bytes <= at && !memcmp(poly[0], p->now + tri, bytes)) return size;
    }
    if (p->far && (i == 1 || i == 3) && p->used + bytes <= FAR_ROOM) {
        const uint32_t size = cb_write(p->now + at, p->cap - at, body, &s_mesh, who, p->far + p->used, FAR_POLYS(p->slot) + p->used - (p->pack + at));
        if (size) p->used += (bytes + 3u) & ~3u;
        return size;
    }
    return cb_write(p->now + at, p->cap - at, body, &s_mesh, who, NULL, 0u);
}

/* the pack again with the actor dressed: every file of the pack is written, the
 * blinking and the mouths too */
static int pack_dress(int slot, int actor, int who, uint32_t pack) {
    static const struct { int model, colours; } k_tom[] = {{TMERGE1, V_TOM}, {TMERGE2, V_TOM}, {TOMVP, V_TOMVP}, {TOMC, V_TOMC}},
                                                k_jerry[] = {{JMERGE1, V_JERRY}, {JMERGE2, V_JERRY}};
    const uint32_t cap = psx_mod_read_word(psx_mod_read_word(RES_INDEX) + 8u * (actor ? RES_TOM : RES_JERRY) + 4u);
    if (cb_outfit_tom(who) != actor || !tj_big_memory() || !art() || cap < 0x10000u || cap > 0x100000u || pack + cap > tj_ram_end()) return 0;
    uint8_t *was = malloc(cap), *now = calloc(1, cap), *far = calloc(1, FAR_ROOM);
    uint32_t place[100] = {0}, at = 8u, a, as, v, vs;
    int ok = was && now && far;
    for (uint32_t i = 0; ok && i < cap; i += 4u) cb_w32(was + i, psx_mod_read_word(pack + i));
    const int n = actor ? CB_N(k_tom) : CB_N(k_jerry);
    PackMade made = {now, far, cap, pack, 0u, 0u, slot};
    for (int i = 0; ok && i < n; ++i) {
        const int res = actor ? k_tom[i].model : k_jerry[i].model, col = actor ? k_tom[i].colours : k_jerry[i].colours;
        CbModel body;
        ok = pack_file(res, &a, &as) && pack_file(col, &v, &vs) && a + as <= cap && v + vs <= cap && cb_open(&body, was + a, as) &&
             cb_dress(&s_mesh, NULL, who, slot, &body, was + v, vs, art(), 0, res == TOMVP) &&
             (body.bones != 7 || cb_spring(&s_mesh, &s_full, who, slot));
        if (ok && i == 0) s_full = s_mesh;
        uint32_t size = ok ? model_put(&made, at, i, &body, who) : 0u;
        if (!size) { ok = 0; break; }
        place[res] = at;
        at += (size + 3u) & ~3u;
        if (!place[col]) {
            if (!(size = cb_write_colours(now + at, cap - at, was + v, &s_mesh))) { ok = 0; break; }
            place[col] = at;
            at += (size + 3u) & ~3u;
        }
        for (int e = 0; i == 0 && e < 2; ++e) {
            const int file = (actor ? TEYES : JEYES) + e;
            if (!pack_file(file, &a, &as) || a + as > cap || !(size = cb_dress_eyes(now + at, cap - at, was + a, as, &s_mesh, who, slot))) continue;
            place[file] = at;
            at += (size + 3u) & ~3u;
        }
    }
    if (ok) {
        for (uint32_t i = 8u; i < cap; i += 4u) psx_mod_write_word(pack + i, cb_u32(now + i));
        for (uint32_t i = 0; i < FAR_ROOM; i += 4u) psx_mod_write_word(FAR_POLYS(slot) + i, cb_u32(far + i));
        memcpy(s_place[slot], place, sizeof place);
        s_pack[slot] = pack;                         /* (the names in the texts stay Tom's and Jerry's) */
    }
    fprintf(stdout, "TOMJERRY CHARACTERS: %s %s costume %d (%u of %u bytes)\n", actor ? "Tom" : "Jerry", ok ? "wears" : "cannot wear", who - OUT_THIEF, at, cap);
    fflush(stdout);
    free(was); free(now); free(far);
    return ok;
}

/* writes the pack at `pack` (guest) again for `wear` (Quackers, Spike, Toodles or
 * a costume of theirs) in place of the actor */
static int pack_rebuild(int slot, int actor, int wear, uint32_t pack) {
    const int who = cb_base(wear), worn = cb_outfit(wear), wo = wo_is(wear);
    static const char* const k_names[CAST_COUNT] = {"", "QUACKERS", "SPIKE", "TOODLES"};
    const uint32_t lang = psx_mod_read_word(LANGUAGE);
#define k_name(w) (wo ? k_wo_name[wo_face(wear)][lang < LANGUAGES ? lang : 0] : k_names[w])
    static const struct { int model, colours; } k_tom[] = {{TMERGE1, V_TOM}, {TMERGE2, V_TOM}, {TOMVP, V_TOMVP}, {TOMC, V_TOMC}},
                                                k_jerry[] = {{JMERGE1, V_JERRY}, {JMERGE2, V_JERRY}};
    const uint32_t cap = psx_mod_read_word(psx_mod_read_word(RES_INDEX) + 8u * (actor ? RES_TOM : RES_JERRY) + 4u);
    if (cap < 0x10000u || cap > 0x100000u || pack + cap > tj_ram_end()) return 0;
    if (worn && (cb_outfit_tom(wear) != actor || !tj_big_memory() || !art())) return 0;
    memset(s_hd_model[slot & 3], 0, sizeof s_hd_model[0]);
    char name[32];
    uint32_t n_m = 0, n_v = 0, n_a = 0, at = 8u;
    snprintf(name, sizeof name, "%s.M3D", k_name(who));
    uint8_t* d_m = wo ? NULL : file_load(name, &n_m);
    snprintf(name, sizeof name, "%s.VCT", k_name(who));
    uint8_t* d_v = wo ? NULL : file_load(name, &n_v);
    uint8_t* d_a = NULL;
    if (who != CAST_QUACKERS && !wo) { snprintf(name, sizeof name, "%s.M3A", k_name(who)); d_a = file_load(name, &n_a); }
    uint8_t *was = malloc(cap), *now = calloc(1, cap), *far = tj_big_memory() ? calloc(1, FAR_ROOM) : NULL;
    CbModel own;
    int ok = (wo ? wo_tom(wear) == actor && wo_have(wear) : d_m && d_v && n_v >= 8u && cb_open(&own, d_m, n_m)) && was && now && (far || !tj_big_memory());
    uint32_t place[100] = {0}, far_used = 0;
    if (ok) {
        for (uint32_t i = 0; i < cap; i += 4u) cb_w32(was + i, psx_mod_read_word(pack + i));
        const int n = actor ? CB_N(k_tom) : CB_N(k_jerry);
        PackMade made = {now, far, cap, pack, 0u, 0u, slot};
        for (int i = 0; ok && i < n; ++i) {
            const int res = actor ? k_tom[i].model : k_jerry[i].model, col = actor ? k_tom[i].colours : k_jerry[i].colours;
            uint32_t a, as, v, vs;
            CbModel body;
            ok = pack_file(res, &a, &as) && pack_file(col, &v, &vs) && a + as <= cap && v + vs <= cap && cb_open(&body, was + a, as) &&
                 (wo ? wo_mesh(&s_mesh, &body, was + v, vs, slot & 3, wo_ours((wear - CAST_MORE) / 2))
                        : cb_mesh(&s_mesh, who, &own, d_v, n_v, &body, was + v, vs, res == TOMVP)) &&
                 (!worn || cb_dress_mesh(&s_mesh, NULL, wear, slot, body.bones, art(), 0, res == TOMVP && who != CAST_TOODLES));
            if (!ok) break;
            if (i == 0) s_full = s_mesh;
            if (body.bones == 7 && !wo && !cb_spring(&s_mesh, &s_full, wear, slot)) { ok = 0; break; }
            uint32_t size = model_put(&made, at, i, &body, wo ? CAST_OWN : who);
            if (!size) { ok = 0; break; }
            place[res] = at;
            at += (size + 3u) & ~3u;
            if (!place[col]) {
                if (!(size = cb_write_colours(now + at, cap - at, was + v, &s_mesh))) { ok = 0; break; }
                place[col] = at;
                at += (size + 3u) & ~3u;
            }
            if (i == 0 && d_a && (size = worn && who != CAST_TOODLES ? cb_dress_eyes(now + at, cap - at, d_a, n_a, &s_mesh, wear, slot) : cb_write_eyes(now + at, cap - at, d_a, n_a, &s_mesh, who == CAST_TOODLES)) != 0) {
                place[TEYES] = at;
                at += (size + 3u) & ~3u;
            }
        }
        far_used = made.used;
    }
    if (ok) {
        for (uint32_t i = 8u; i < cap; i += 4u) psx_mod_write_word(pack + i, cb_u32(now + i));
        for (uint32_t i = 0; far && i < FAR_ROOM; i += 4u) psx_mod_write_word(FAR_POLYS(slot) + i, cb_u32(far + i));
        if (wo) {
            for (int i = 0; i < 4; ++i) s_hd_model[slot & 3][i] = actor ? pack + place[TMERGE1 + i] : i < 2 ? pack + place[JMERGE1 + i] : 0u;
            s_hd_who[slot & 3] = wear;
        }
        memcpy(s_place[slot], place, sizeof place);
        /* "PAUSED BY TOM" in each language: the new name, in the room left at the end */
        const uint32_t text = pack + (cap & ~3u) - LANGUAGES * PAUSED_ROOM;
        s_paused[slot] = at + LANGUAGES * PAUSED_ROOM <= (cap & ~3u) ? text : 0u;
        for (uint32_t l = 0; s_paused[slot] && l < LANGUAGES; ++l) {
            char o[PAUSED_ROOM + 1] = {0}, s[PAUSED_ROOM] = {0};
            for (uint32_t i = 0; i < PAUSED_ROOM; ++i) if (!(o[i] = (char)psx_mod_read_byte(k_paused[l][actor] + i))) break;
            const char* own = actor ? "TOM" : "JERRY";
            char* in = strstr(o, own);
            if (!in) { s_paused[slot] = 0; break; }
            *in = 0;
            snprintf(s, sizeof s, "%s%s%s", o, k_name(who), in + strlen(own));
            for (uint32_t i = 0; i < PAUSED_ROOM; i += 4u) psx_mod_write_word(text + l * PAUSED_ROOM + i, cb_u32((const uint8_t*)s + i));
        }
        s_pack[slot] = pack;
    }
    fprintf(stdout, ok ? "TOMJERRY CHARACTERS: %s plays as %s (%u of %u bytes, %u outside)\n" : "TOMJERRY CHARACTERS: %s cannot play as %s\n",
            k_name(who), actor ? "Tom" : "Jerry", at, cap, far_used);
#undef k_name
    fflush(stdout);
    free(d_m); free(d_v); free(d_a); free(was); free(now); free(far);
    return ok;
}

/* The sheet of small pictures, about to be sent to video memory: the faces
 * beside the health bars. The first two of Tom's and Jerry's eight are the
 * normal ones (blinking), the others more and more hurt. */
#define RES_SHEET    227u
#define FACES_JERRY  89
#define FACES_TOM    97
/* With 3 or 4 players both of a side can be there, so nobody's faces are painted
 * over: those of the others have places of their own in the sheet, and its table
 * goes on for them at TJ_FACES (tj_picture), eight a player. */
#define FACE_LOBSTER 108             /* .. 111: a one player level's */
#define FACE_SPIKE   84              /* .. 85: his level's */
#define RA_FACE      0x8004A59Cu
#define FN_SPRITE    0x8004883Cu     /* (x, y, picture, colour) */
static int32_t s_face_out[4];        /* by player, 1: at TJ_FACES */
int g_tj_hud_slot = -1;
static int face_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t n = cpu->gpr[6] & 0xFFFFu;
    if (n < FACES_JERRY || n >= FACES_TOM + 8u) return 0;
    const int who = wo_pic(g_tj_hud_slot >= 0 ? tj_four_cast(g_tj_hud_slot) : cast_as(n >= FACES_TOM));
    const int own_place = g_tj_hud_slot >= 0 && s_face_out[g_tj_hud_slot];
    if (own_place) cpu->gpr[6] = 256u + 8u * (uint32_t)g_tj_hud_slot + (n - FACES_JERRY & 7u);   /* (otherwise painted over the side's own) */
    /* the faces look at the middle of the picture: as drawn, Jerry's and Quackers' to
     * the right, the others' to the left */
    const int x = (int16_t)cpu->gpr[4], right = who == CAST_QUACKERS || (who == CAST_OWN && n < FACES_TOM) || (cb_outfit(who) && !cb_outfit_tom(who)) || (wo_is(who) && !wo_tom(who)),
              turned = (cpu->gpr[31] | 0x80000000u) == RA_FACE && right != (x < 256);
    if (!turned && !own_place) return 0;
    tj_hud_face(x, (int16_t)cpu->gpr[5], cpu->gpr[6], cpu->gpr[7], turned);
    return 1;
}
/* where the sheet has room for faces of 10 x 28 halfwords: {x, y, how many, step right, step down} */
static const int16_t k_face_room[][5] = {{1008, 311, 4, 0, 28}, {976, 448, 4, 10, 0}, {992, 283, 3, 10, 0}};
static int sheet_empty(const uint8_t* sheet, int x, int y, int w, int h) {
    for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) if (cb_u16(sheet + 2 * ((y - 256 + j) * CB_SHEET_W + x - 512 + i))) return 0;
    return 1;
}
typedef struct { int n; int16_t at[40][4]; } FaceRoom;      /* x, y, its colours' x, y */
static void room_own(FaceRoom* r, const uint8_t* inf, int first, int n) {
    for (int i = 0; i < n && r->n < 40; ++i, ++r->n) for (int k = 0; k < 4; ++k) r->at[r->n][k] = (int16_t)cb_u16(inf + 16 * (first + i) + 2 * k);
}
static void room_find(FaceRoom* r, const uint8_t* sheet, const uint8_t* inf) {
    int here[2] = {0, 0}, colours = 0;
    for (int i = 0; i < g_tj_four.n; ++i) if (wo_pic(tj_four_cast(i)) == CAST_OWN) here[g_tj_four.pick[i] > 1] = 1;
    r->n = 0;
    if (!here[0]) room_own(r, inf, FACES_JERRY, 8);
    if (!here[1]) room_own(r, inf, FACES_TOM, 8);
    room_own(r, inf, FACE_LOBSTER, 4);
    for (unsigned k = 0; k < CB_N(k_face_room); ++k) for (int i = 0; i < k_face_room[k][2]; ++i) {
        const int x = k_face_room[k][0] + i * k_face_room[k][3], y = k_face_room[k][1] + i * k_face_room[k][4];
        if (r->n >= 40 || !sheet_empty(sheet, x, y, CB_FACE_W / 4, CB_FACE_H)) continue;
        while (colours < 27 && !sheet_empty(sheet, 576 + 16 * colours, 491, 16, 1)) ++colours;
        if (colours >= 27) break;
        int16_t* a = r->at[r->n++];
        a[0] = (int16_t)x; a[1] = (int16_t)y; a[2] = (int16_t)(576 + 16 * colours++); a[3] = 491;
    }
    room_own(r, inf, FACE_SPIKE, 2);
}
/* A character's eight small faces, from the game's own files: drawn once, while the
 * game starts (portraits_step). */
static const CbFace* face_small(int who, int frame) {
    static CbFace s_face[CAST_ALL][8];
    static uint8_t s_has[CAST_ALL][8], *s_sheet, *s_inf;
    if (who <= 0 || who >= CAST_ALL || frame < 0 || frame > 7 || (wo_is(who) && !wo_have(who))) return NULL;
    if (!s_has[who][frame]) {
        uint32_t n = 0, m = 0;
        if (!s_sheet && (s_sheet = file_load("ONE512.BOT", &n)) && n < 2u * CB_SHEET_W * 256u) { free(s_sheet); s_sheet = NULL; }
        if (!s_inf && (s_inf = file_load("ONE.INF", &m)) && m < 16u * 112u) { free(s_inf); s_inf = NULL; }
        if (!s_sheet || !s_inf || !ic_small(&s_face[who][frame], s_sheet, s_inf, who, frame)) return NULL;
        s_has[who][frame] = 1;
    }
    return &s_face[who][frame];
}
static void faces_put(uint32_t at) {
    const int four = tj_four_wanted(), n = four ? g_tj_four.n : 2;
    enum { SIZE = 2 * CB_SHEET_W * 256 };
    uint32_t n_i;
    uint8_t* inf = file_load("ONE.INF", &n_i);
    uint8_t *was = malloc(SIZE), *now = malloc(SIZE);
    memset(s_face_out, 0, sizeof s_face_out);
    if (inf && n_i >= 16u * 112u && was && now && at + SIZE <= tj_ram_end()) {
        for (uint32_t i = 0; i < SIZE; i += 4u) cb_w32(was + i, psx_mod_read_word(at + i));
        memcpy(now, was, SIZE);
        static FaceRoom room;
        int next = 0;
        if (four) room_find(&room, was, inf);
        for (int p = 0; p < n; ++p) {
            const int cast = four ? tj_four_cast(p) : cast_as(p), who = wo_pic(cast);
            if (wo_is(cast) && wo_have(cast)) wo_sheet(now, p, cast);
            if (who == CAST_OWN) continue;
            if (cb_outfit(cast)) {                        /* the clothes' picture */
                static CbOutfitPic pic;
                if (!outfit_make(who, p, &pic, NULL, NULL)) continue;
                for (int j = 0; j < OUT_H; ++j) memcpy(now + 2 * (CB_SHEET_W * (64 * p + j) + OUT_X - 512), pic.image[j], 2 * OUT_W);
            }
            int same = p;
            for (int q = 0; four && q < p; ++q) if (wo_pic(tj_four_cast(q)) == who && s_face_out[q]) { same = q; break; }
            if (same < p) {
                for (uint32_t i = 0; i < 128u; i += 4u) psx_mod_write_word(TJ_FACES + 128u * (uint32_t)p + i, psx_mod_read_word(TJ_FACES + 128u * (uint32_t)same + i));
                s_face_out[p] = 1;
                continue;
            }
            if (four && next + 8 > room.n) continue;
            for (int i = 0; i < 8; ++i) {
                const CbFace* f = face_small(who, i);
                uint8_t e[16] = {0};
                if (!f) break;
                if (four) {
                    for (int k = 0; k < 4; ++k) cb_w16(e + 2 * k, (uint16_t)room.at[next + i][k]);
                    cb_w16(e + 8, CB_FACE_W / 4); cb_w16(e + 10, CB_FACE_H);
                    for (uint32_t k = 0; k < 16u; k += 4u) psx_mod_write_word(TJ_FACES + 128u * (uint32_t)p + 16u * (uint32_t)i + k, cb_u32(e + k));
                }
                (void)cb_face_write(now, four ? e : inf, four ? 0 : (p ? FACES_TOM : FACES_JERRY) + i, f);
                if (four && i == 7) { s_face_out[p] = 1; next += 8; }
            }
        }
        for (uint32_t i = 0; i < SIZE; i += 4u)
            if (cb_u32(now + i) != cb_u32(was + i)) psx_mod_write_word(at + i, cb_u32(now + i));
    }
    free(inf); free(was); free(now);
}

static int file_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const int res = (int)(cpu->gpr[4] & 0xFFFFu);
    /* The faces of the levels' own Spike (level 10) and Toodles: the game asks
     * for them without a copy of their own, in a pack it then lets go; the
     * players' packs land on it and changing their expression
     * wrote over whatever those bytes said, the picture being drawn too. */
    if ((res == SPIKE_FACE || res == TOODLES_FACE) && !(cpu->gpr[5] & 0xFFu)) {
        cpu->gpr[5] = 1u;
        return 0;
    }
    if (res == (int)RES_SHEET && !(cpu->gpr[5] & 0xFFu) && (tj_four_wanted() || cast_as(0) != CAST_OWN || cast_as(1) != CAST_OWN) && tj_data_folder()[0]) {
        uint32_t at, size;
        if (pack_file(res, &at, &size) && size == 2u * CB_SHEET_W * 256u) faces_put(psx_mod_read_word(PACK_PTR) + at);
        return 0;
    }
    const int actor = (res >= TMERGE1 && res <= TOMC) || (res >= V_TOM && res <= V_TOMC) || res == TEYES || res == TMOUTH ? 1
                    : res == JMERGE1 || res == JMERGE2 || res == V_JERRY || res == JEYES || res == JMOUTH ? 0 : -1;
    if (actor < 0 || (cpu->gpr[5] & 0xFFu)) return 0;
    const int slot = tj_four_wanted() ? g_tj_making : actor;
    const uint32_t pack = psx_mod_read_word(PACK_PTR);
    if (res == TMERGE1 || res == JMERGE1) {
        s_pack[slot] = 0;
        s_paused[slot] = 0;
        memset(s_hd_model[slot & 3], 0, sizeof s_hd_model[0]);
        if (cast_as(slot) != CAST_OWN && tj_data_folder()[0]) (void)(cb_outfit(cast_as(slot)) && cb_base(cast_as(slot)) == CAST_OWN ? pack_dress : pack_rebuild)(slot, actor, cast_as(slot), pack);
    }
    if (!s_pack[slot] || s_pack[slot] != pack) return 0;
    /* a face of the old one: none (the game goes without) */
    cpu->gpr[2] = s_place[slot][res] ? pack + s_place[slot][res] : 0u;
    return 1;
}

/* ---- the TWO PLAYER page: each player's character ----------------------------
 *
 * The page (FRONTEND.OVL 0x80046D70) shows Jerry over GIOCATORE 1 and Tom over
 * GIOCATORE 2, no choice. Here left and right on a player's own pad go through
 * all of them, the same as the other's too. The name is written under each
 * picture, and the portraits are put in video memory over Jerry's and Tom's. */
#define FN_TEXT      0x8004776Cu     /* (text, x, y, w; h, grey, shining, centred) */
#define RA_PAGE      0x80046E1Cu     /* the page's first text: once a picture */
#define FN_DRAW      0x800224F0u     /* (packet): straight to the GPU */
#define FN_SOUND     0x8001507Cu     /* (sound, volume) */
#define MENU_SHEET   0x80050E20u     /* -> FEONE.INF, 16 bytes a picture, the last 2 unused */
#define PORTRAIT(r)  (16u * (132u + (uint32_t)(r)))
#define EDGE_P1      0x8003272Cu     /* pressed just now, one word a player */
#define BTN_LEFT     0x0080u
#define BTN_SIDES    0x00A0u         /* left, right */
#define FN_MATCH     0x8004DD30u     /* called at the end of the players' set-up */
#define RA_MATCH     0x80041638u
#define ACTOR_JERRY  0x8006CA28u
#define ACTOR_TOM    0x8006CE50u

extern int g_psx_call_bail;
void psx_dispatch_call(struct CPUState* cpu, uint32_t address, uint32_t ra);
static int s_calling;
uint32_t g_tj_ret;
/* a function of the game's, from a stack frame of our own (`room` bytes at sp + 64 are the caller's) */
static int guest_call(struct CPUState* cpu, uint32_t fn, uint32_t room, const uint32_t* args, int n) {
    uint32_t gpr[32];
    const uint32_t hi = cpu->hi, lo = cpu->lo, pc = cpu->pc;
    memcpy(gpr, cpu->gpr, sizeof gpr);
    const uint32_t sp = gpr[29] - 64u - room;
    cpu->gpr[29] = sp;
    for (int i = 0; i < n; ++i) {
        if (i < 4) cpu->gpr[4 + i] = args[i];
        else psx_mod_write_word(sp + 4u * (uint32_t)i, args[i]);
    }
    cpu->pc = 0;
    tj_busy(&s_calling, 1, 0);
    psx_dispatch_call(cpu, fn, gpr[31]);
    s_calling = 0;
    if (g_psx_call_bail || cpu->pc != 0) return 0;
    g_tj_ret = cpu->gpr[2];
    memcpy(cpu->gpr, gpr, sizeof gpr);
    cpu->hi = hi; cpu->lo = lo; cpu->pc = pc;
    return 1;
}

int tj_call(struct CPUState* cpu, uint32_t fn, const uint32_t* args, int n) { return guest_call(cpu, fn, 0u, args, n); }

/* w x h halfwords into video memory at (x, y), 250 or fewer words at a time */
static int vram_put(struct CPUState* cpu, int x, int y, int w, int h, const uint8_t* data) {
    const int rows = 500 / w;
    const uint32_t room = 1024u, at = cpu->gpr[29] - room;
    for (int j = 0; j < h; j += rows) {
        const int n = h - j < rows ? h - j : rows;
        const uint32_t words = (uint32_t)(w * n + 1) / 2u;
        psx_mod_write_word(at, 0x00FFFFFFu | (3u + words) << 24);
        psx_mod_write_word(at + 4u, 0xA0000000u);
        psx_mod_write_word(at + 8u, (uint32_t)(y + j) << 16 | (uint32_t)x);
        psx_mod_write_word(at + 12u, (uint32_t)n << 16 | (uint32_t)w);
        for (uint32_t i = 0; i < words; ++i) psx_mod_write_word(at + 16u + 4u * i, cb_u32(data + 2 * w * j + 4 * i));
        const uint32_t a[1] = {at};
        if (!guest_call(cpu, FN_DRAW, room, a, 1)) return 0;
    }
    return 1;
}


static uint8_t* menu_sheet(void) {
    char path[1200];
    enum { SIZE = 2 * CB_MENU_W * 256 };
    snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/FRONTEND/FEONE.BOT", tj_data_folder());
    FILE* f = fopen(path, "rb");
    uint8_t* d = f ? malloc(SIZE) : NULL;
    if (d && fread(d, 1, SIZE, f) != SIZE) { free(d); d = NULL; }
    if (f) fclose(f);
    return d;
}

static CbPortrait s_pic[CAST_ALL + 1];       /* Jerry, Quackers, Spike, Toodles, Tom, the costumes, the others */
static int pic_of(int role, int who) { who = wo_pic(who); return who == CAST_OWN ? (role ? CAST_COUNT : 0) : cb_outfit(who) || wo_is(who) ? who + 1 : who; }
static int portrait_make(int role, int who) {
    static uint8_t s_made[CAST_ALL + 1];
    if (wo_is(who) && !wo_have(who)) return -1;
    who = wo_pic(who);
    const int slot = pic_of(role, who);
    if (!s_made[slot]) {
        uint8_t* sheet = menu_sheet();
        int ok = sheet != NULL;
        if (ok && who == CAST_OWN) cb_portrait_read(&s_pic[slot], sheet, role);
        else if (ok) ic_portrait(&s_pic[slot], sheet, who);
        free(sheet);
        if (!ok) return -1;                              /* the name says it all the same */
        s_made[slot] = 1;
    }
    return slot;
}
/* All of them while the game starts: drawn only when shown (20 ms each) the page of
 * the characters stood still a moment as it opened, and at each new costume. */
static void portraits_step(int i) {
    if (!tj_data_folder()[0]) return;
    if (!i) { (void)portrait_make(0, CAST_OWN); (void)portrait_make(1, CAST_OWN); return; }
    (void)portrait_make(wo_is(i) ? wo_tom(i) : i > 1 && i < CAST_COUNT, i);
    for (int frame = 0; frame < 8; ++frame) (void)face_small(wo_pic(i), frame);
}
/* a player's picture in the place of the page's own (Jerry's, Tom's); the
 * sheet's table remembers (its unused halfword, 0 the own one): it is loaded
 * again with the sheet */
static int portrait_show(struct CPUState* cpu, int player) {
    const uint32_t mark = psx_mod_read_word(MENU_SHEET) + PORTRAIT(player) + 14u;
    const int who = g_tj_four.pick[player], own = pic_of(player, CAST_OWN), pic = pic_of(who > 1, tj_four_cast(player)), now = pic == own ? 0 : pic + 1;
    if ((int)psx_mod_read_half(mark) == now) return 1;
    const int slot = portrait_make(who > 1, tj_four_cast(player));
    if (slot < 0) return 1;
    psx_mod_write_half(mark, (uint16_t)now);
    return vram_put(cpu, 960, 256 + CB_PIC * player, CB_PIC / 2, CB_PIC, &s_pic[slot].px[0][0]) &&
           vram_put(cpu, 704, 487 + player, 256, 1, (const uint8_t*)s_pic[slot].pal);
}

/* ---- the same page for 3 and 4 players ------------------------------------------
 * L1 and R1 change how many play, L2 and R2 the rule: everyone for himself, or
 * Jerry's side against Tom's. Each player takes any of the five with Square on
 * the own pad, the same as another too. The game's title, pictures and the
 * players' names make room for four small pictures, in video memory the menus
 * leave free (640..895, 0..127; their colours in the rows after). */
#define RA_PAGE_P1   0x80046E9Cu     /* PLAYER 1, PLAYER 2 */
#define RA_PAGE_P2   0x80046EE8u
#define BTN_L        0x0400u
#define BTN_R        0x0800u
#define BTN_RULE     0x0300u         /* L2, R2 */
static const char* const k_five[5] = {"JERRY", "QUACKERS", "TOM", "SPIKE", "TOODLES"};
int tj_cast_extra(int pick, int skin) { const int w = wo_cast(pick, skin); return w && (wo_ours((w - CAST_MORE) / 2) || wo_allowed()) && wo_have(w) ? w : CAST_OWN; }
int tj_cast_wide(int actor) {
    const int who = actor < 0 ? CAST_OWN : cast_as(actor);
    static const uint8_t k[14] = {0, 62, 68, 58, [12] = 60};     /* (by wo_face; 12: Tiny) */
    return wo_is(who) && wo_face(who) < 14 ? k[wo_face(who)] : 0;
}
uint32_t tj_cast_files(void) { return tj_big_memory() ? wo_files() : 0u; }
static const char* const k_costume[LANGUAGES][OUT_END - OUT_THIEF] = {
    {"THIEF", "FRENCHMAN", "POLICEMAN", "TYROLEAN", "MUSKETEER", "SWIMMER", "WINTER", "SAILOR", "MUSKETEER", "SWIMSUIT", "HOLIDAY", "COWBOY", "SHERIFF", "DEVIL", "SKIER", "PILOT", "BEACH", "EXPLORER", "GALA"},
    {"VOLEUR", "FRANCAIS", "POLICIER", "TYROLIEN", "MOUSQUETAIRE", "BAIGNEUR", "HIVER", "MARIN", "MOUSQUETAIRE", "MAILLOT", "VACANCES", "COWBOY", "SHERIF", "DIABLE", "SKIEUR", "AVIATEUR", "PLAGE", "EXPLORATRICE", "GALA"},
    {"DIEB", "FRANZOSE", "POLIZIST", "TIROLER", "MUSKETIER", "BADEHOSE", "WINTER", "MATROSE", "MUSKETIER", "BADEANZUG", "URLAUB", "COWBOY", "SHERIFF", "TEUFEL", "SKIFAHRER", "PILOT", "STRAND", "FORSCHERIN", "GALA"},
    {"LADRON", "FRANCES", "POLICIA", "TIROLES", "MOSQUETERO", "BANISTA", "INVIERNO", "MARINERO", "MOSQUETERO", "BANADOR", "VACACIONES", "VAQUERO", "SHERIFF", "DIABLO", "ESQUIADOR", "AVIADOR", "PLAYA", "EXPLORADORA", "GALA"},
    {"LADRO", "FRANCESE", "POLIZIOTTO", "TIROLESE", "MOSCHETTIERE", "BAGNANTE", "INVERNO", "MARINAIO", "MOSCHETTIERE", "COSTUME", "VACANZA", "COWBOY", "SCERIFFO", "DIAVOLO", "SCIATORE", "AVIATORE", "SPIAGGIA", "ESPLORATRICE", "GRAN SERA"},
    {"DIEF", "FRANSMAN", "AGENT", "TIROLER", "MUSKETIER", "ZWEMMER", "WINTER", "MATROOS", "MUSKETIER", "BADPAK", "VAKANTIE", "COWBOY", "SHERIFF", "DUIVEL", "SKIER", "PILOOT", "STRAND", "ONTDEKKER", "GALA"},
    {"TYV", "FRANSKMAND", "BETJENT", "TYROLER", "MUSKETER", "BADEDRENG", "VINTER", "MATROS", "MUSKETER", "BADEDRAGT", "FERIE", "COWBOY", "SHERIF", "DJAEVEL", "SKILOBER", "PILOT", "STRAND", "EVENTYRER", "GALLA"}};
static const char* pick_name(int p) {
    const uint32_t l = psx_mod_read_word(LANGUAGE);
    const int who = tj_four_cast(p);
    return wo_is(who) ? wo_label(who, l) : cb_outfit(who) ? k_costume[l < LANGUAGES ? l : 0][who - OUT_THIEF] : k_five[g_tj_four.pick[p] < 0 ? 0 : g_tj_four.pick[p] > 4 ? 2 : g_tj_four.pick[p]];
}
void tj_music_keep(struct CPUState* cpu);
/* Each player chooses in two steps: left and right the character, Cross takes it;
 * left and right the costume (everyone has some), Cross takes it. Triangle goes
 * a step back. On one PC the page is left once player 1 is ready, and with it
 * whoever has begun to choose (there may be one controller only); online
 * everybody is there, and all have to be ready. */
enum { STEP_WHO, STEP_SKIN, STEP_READY };
#define BTN_CROSS    0x4000u
#define BTN_TRIANGLE 0x1000u
enum { ROW_WHO, ROW_HEALTH, ROW_SPECIALS };       /* up and down: each its own, the specials player 1's */
static struct { uint32_t seen, held[4], stick[2], hid[2]; int32_t step[4], begun[4], row[4], health[2]; } s_choose = {.health = {100, 100}};
/* health at the start, of 100: the game's own two, and ours for players 3 and 4 */
#define HEALTH_P1    0x80032640u
int tj_cast_health(int p) { return p < 2 ? (int16_t)psx_mod_read_half(HEALTH_P1 + 2u * (uint32_t)p) : s_choose.health[p - 2]; }
static void health_step(int p, int way) {
    int v = tj_cast_health(p) + way;
    v = v < 5 ? 5 : v > 100 ? 100 : v;                       /* (the game's own ends) */
    if (p < 2) psx_mod_write_half(HEALTH_P1 + 2u * (uint32_t)p, (uint16_t)v); else s_choose.health[p - 2] = v;
}
static int skins(int pick) { int n = 0; if (pick < 0 || pick > 4) return wo_skins(pick); while (pick < 5 && n < 7 && k_cast_wear[pick][n]) ++n; return n; }
int tj_cast_wear(int pick, int skin) { return skin > 0 && skin <= skins(pick) && tj_big_memory() ? k_cast_wear[pick][skin - 1] : 0; }
static int has_skins(int p) { return tj_big_memory() && skins(g_tj_four.pick[p]); }
static void pick_step(int p, int way) {
    int32_t *who = &g_tj_four.pick[p], *skin = &g_tj_four.skin[p];
    if (s_choose.step[p] == STEP_SKIN) { const int n = skins(*who) + 1; *skin = (*skin + way + n) % n; return; }
    if (s_choose.step[p] == STEP_READY) return;
    *skin = 0;
    /* Jerry (0), Quackers, Uncle Pecos (-4), Peep (-7); Tom (2), Spike, Toodles, Tiny (10); who is not there is passed over */
    static const int8_t k_order[18] = {0, -3, 1, -1, -2, -4, -5, -6, -7, 2, 9, 3, 4, 5, 6, 7, 8, 10};
    int at = 0;
    for (int i = 0; i < 18; ++i) if (k_order[i] == *who) at = i;
    do at = (at + way + 18) % 18; while ((k_order[at] < 0 || k_order[at] > 4) && !wo_offered(k_order[at]));
    *who = k_order[at];
}
/* the sides' colours, on the page and in the match (everyone for himself: the
 * green of the game's own bars) */
const uint8_t g_tj_colour[2][3] = {{245, 170, 30}, {60, 130, 255}};
static const char* const k_words[LANGUAGES][3] = {   /* players, everyone for himself, teams */
    {"PLAYERS", "ALL AGAINST ALL", "TEAMS"}, {"JOUEURS", "CHACUN POUR SOI", "EQUIPES"}, {"SPIELER", "JEDER GEGEN JEDEN", "TEAMS"},
    {"JUGADORES", "TODOS CONTRA TODOS", "EQUIPOS"}, {"GIOCATORI", "TUTTI CONTRO TUTTI", "SQUADRE"}, {"SPELERS", "IEDER VOOR ZICH", "TEAMS"},
    {"SPILLERE", "ALLE MOD ALLE", "HOLD"}};

/* The page repaints only the inside of its panel, a slanted shape beside Tom:
 * what is written outside stays there for good. So the texts keep inside. */
static int panel_x(int x, int y, int width) {
    const int left = y < 130 ? 196 - (y > 85 ? 48 * (y - 85) / 45 : 0) : y < 202 ? 149 : 141 - 17 * (y - 202) / 187, right = 543;
    if (x + width > right) x = right - width;
    return x < left + 1 ? left + 1 : x;
}
static int text_lit(struct CPUState* cpu, const char* t, int middle, int y, int size, int lit) {
    char s[32] = {0};
    const int n = snprintf(s, sizeof s, "%s", t);
    const uint32_t text = cpu->gpr[29] - 32u, a[8] = {text, (uint32_t)panel_x(middle - n * size / 2, y, n * size), (uint32_t)y, (uint32_t)size, (uint32_t)size, 0u, (uint32_t)lit, 0u};
    for (uint32_t i = 0; i < sizeof s; i += 4u) psx_mod_write_word(text + i, cb_u32((const uint8_t*)s + i));
    return guest_call(cpu, FN_TEXT, 32u, a, 8);
}
static int text_at(struct CPUState* cpu, const char* t, int middle, int y, int size) { return text_lit(cpu, t, middle, y, size, 0); }
static int packet_put(struct CPUState* cpu, const uint32_t* w, uint32_t n) {
    const uint32_t at = cpu->gpr[29] - 64u, a[1] = {at};
    psx_mod_write_word(at, 0x00FFFFFFu | n << 24);
    for (uint32_t i = 0; i < n; ++i) psx_mod_write_word(at + 4u + 4u * i, w[i]);
    return guest_call(cpu, FN_DRAW, 64u, a, 1);
}
#define XY(x, y) ((uint32_t)(uint16_t)(int16_t)(y) << 16 | (uint16_t)(int16_t)(x))
/* the game's two pictures (packets in the page's frame), shown or not */
static void two_pictures(uint32_t sp, int on) {
    for (uint32_t p = sp + 32u; p <= sp + 180u; p += 148u) {
        static const uint32_t bar[4] = {18u, 26u, 34u, 42u}, empty[4] = {134u, 138u, 142u, 146u}, pic[4] = {54u, 62u, 70u, 78u};
        for (int i = 0; i < 4; ++i) {
            psx_mod_write_half(p + bar[i], (uint16_t)(on ? i < 2 ? 254 : 274 : 700));
            psx_mod_write_half(p + empty[i], (uint16_t)(on ? i < 2 ? 254 : 274 : 700));
            psx_mod_write_half(p + pic[i], (uint16_t)(on ? i < 2 ? 160 : 285 : 700));
        }
    }
}
int tj_big_memory(void);
static struct { uint32_t seen, have; int32_t shown[4]; } s_four;   /* the same on every PC online */
#define s_seen  s_four.seen
#define s_have  s_four.have
#define s_shown s_four.shown
/* The page's own reading of the pads is not enough: it has two lines, moved by
 * player 1 alone, and left and right are the health on the first. So the game is
 * told only what it still does by itself, the specials. What is held must stay as
 * it was read: a press is what is held now and was not a moment ago, and without
 * it every picture was a new press. It is hidden for the page's own use only. */
#define PAGE_IDLE    0x80052E48u     /* pictures until the page goes back by itself */
#define HELD_P1      0x80032744u     /* held, one word a player */
#define STICK_P1     0x800332B4u     /* across, down; 6 bytes a player */
#define BTN_UP       0x0010u
#define BTN_DOWN     0x0040u
#define BTN_WAYS     0x00F0u
static void page_held_back(void) {
    for (uint32_t p = 0; p < 2u; ++p) {
        if (s_choose.hid[p]) psx_mod_write_word(HELD_P1 + 4u * p, psx_mod_read_word(HELD_P1 + 4u * p) | s_choose.hid[p]);
        s_choose.hid[p] = 0;
    }
}
/* what a player pressed just now, and holds; the stick counts as the arrows */
static uint32_t page_keys(int p, int fresh, uint32_t* held) {
    if (p > 1) {
        *held = tj_four_buttons(p);
        const uint32_t edge = fresh ? 0u : *held & ~s_choose.held[p];
        s_choose.held[p] = *held;
        return edge;
    }
    const uint32_t at = STICK_P1 + 6u * (uint32_t)p, x = psx_mod_read_byte(at), y = psx_mod_read_byte(at + 1u);
    const uint32_t stick = (x < 0x1Eu ? BTN_LEFT : x >= 0xE7u ? BTN_SIDES & ~BTN_LEFT : 0u) | (y < 0x1Eu ? BTN_UP : y >= 0xE7u ? BTN_DOWN : 0u);
    uint32_t edge = psx_mod_read_word(EDGE_P1 + 4u * (uint32_t)p);
    if (!fresh) edge |= stick & ~s_choose.stick[p];
    s_choose.stick[p] = stick;
    *held = psx_mod_read_word(HELD_P1 + 4u * (uint32_t)p) | stick;
    psx_mod_write_byte(at, 128u); psx_mod_write_byte(at + 1u, 128u);
    return edge;
}
/* the arrows on a player's row; 1: something to hear */
static int page_ways(int p, uint32_t edge, uint32_t held) {
    int32_t* row = &s_choose.row[p];
    const int32_t was = *row, last = p ? ROW_HEALTH : ROW_SPECIALS;
    if (edge & BTN_UP && *row > ROW_WHO) --*row;
    if (edge & BTN_DOWN && *row < last) ++*row;
    if (*row != was) return 1;
    if (s_choose.step[p] == STEP_READY) return 0;
    if (*row == ROW_HEALTH && held & BTN_SIDES) health_step(p, held & BTN_LEFT ? -1 : 1);
    if (*row != ROW_WHO || !(edge & BTN_SIDES)) return 0;
    pick_step(p, edge & BTN_LEFT ? -1 : 1);
    const int32_t mine = g_tj_four.pick[p];
    if (!tj_big_memory() && p < 2 && (mine > 1) == (g_tj_four.pick[p ^ 1] > 1)) { g_tj_four.pick[p ^ 1] = mine > 1 ? 0 : 2; s_choose.step[p ^ 1] = STEP_WHO; }     /* the other goes across */
    return 1;
}
/* the page's buttons, before the game sees them: (edge, page) -> page */
#define FN_ACTION    0x8004F820u
#define RA_CHOOSE    0x800470ACu
static int choose_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_CHOOSE || !tj_data_folder()[0]) return 0;
    const uint32_t now = psx_mod_read_word(0x800332CCu);
    const int fresh = now - s_choose.seen > 8u, n = g_tj_four.n, online = tj_online_playing();
    if (fresh) tj_music_keep(cpu);
    s_choose.seen = now;
    if (fresh) { memset(s_choose.step, 0, sizeof s_choose.step); memset(s_choose.begun, 0, sizeof s_choose.begun); memset(s_choose.row, 0, sizeof s_choose.row); }
    int sound = 0, back = 0;
    for (int p = 0; p < 4; ++p) {
        if (p >= n) { s_choose.step[p] = s_choose.begun[p] = s_choose.row[p] = 0; continue; }
        uint32_t held;
        const uint32_t edge = page_keys(p, fresh, &held);
        if (held & BTN_WAYS) psx_mod_write_word(PAGE_IDLE, 1800u);
        if (page_ways(p, edge, held)) sound = 2;
        if (!p) {
            const uint32_t ways = s_choose.row[0] == ROW_SPECIALS && sound != 2 ? edge & BTN_SIDES : 0u;
            psx_mod_write_word(EDGE_P1, (psx_mod_read_word(EDGE_P1) & ~BTN_WAYS) | ways);
            cpu->gpr[19] = s_choose.row[0] == ROW_SPECIALS;                                        /* the page's line */
        }
        int32_t* step = &s_choose.step[p];
        if (edge & (BTN_CROSS | BTN_SIDES)) s_choose.begun[p] = 1;
        if (edge & BTN_CROSS && *step != STEP_READY) { *step = *step == STEP_WHO && has_skins(p) ? STEP_SKIN : STEP_READY; sound = 5; }
        else if (edge & BTN_TRIANGLE) {
            if (*step) { *step = *step == STEP_READY && has_skins(p) ? STEP_SKIN : STEP_WHO; sound = 4; }
            else { s_choose.begun[p] = 0; back |= p == 0; }
        }
    }
    int go = s_choose.step[0] == STEP_READY;
    for (int p = 1; p < n; ++p) go &= s_choose.step[p] == STEP_READY || (online ? tj_online_lost(p) : !s_choose.begun[p]);
    if (go) { memset(s_choose.step, 0, sizeof s_choose.step); memset(s_choose.begun, 0, sizeof s_choose.begun); }
    else if (sound) { const uint32_t a[2] = {(uint32_t)sound, 15u}; if (!guest_call(cpu, FN_SOUND, 0u, a, 2)) return 1; }
    for (uint32_t p = 0; p < 2u; ++p) {
        const uint32_t held = psx_mod_read_word(HELD_P1 + 4u * p);
        if ((go || back) && !p) continue;                        /* (with Cross the page does not look at the first's) */
        s_choose.hid[p] = held & BTN_SIDES;
        psx_mod_write_word(HELD_P1 + 4u * p, held & ~BTN_SIDES);
    }
    cpu->gpr[4] = go ? BTN_CROSS : back ? BTN_TRIANGLE : 0u;      /* (the game makes the sound of these) */
    return 0;
}
/* under the name: what left and right change now */
static const char* step_text(int p) { return s_choose.step[p] == STEP_SKIN ? "SKIN" : s_choose.step[p] == STEP_READY ? "OK" : ""; }

int tj_four_page_shown(void) { return g_tj_four.n > 2 && psx_mod_read_word(0x800332CCu) - s_seen < 8u; }
static int four_page(struct CPUState* cpu) {
    const uint32_t now = psx_mod_read_word(0x800332CCu), sp = cpu->gpr[29];
    const uint32_t e = psx_mod_read_word(EDGE_P1);
    int sound = 0;
    if (now - s_seen > 8u) s_have = 0;
    s_seen = now;
    const int online = tj_online_playing();              /* as many as there are PCs */
    if (!online && e & (BTN_L | BTN_R)) { g_tj_four.n = e & BTN_R ? g_tj_four.n % 4 + (g_tj_four.n == 4 ? 2 : 1) : g_tj_four.n == 2 ? 4 : g_tj_four.n - 1; sound = 1; }
    const int n = g_tj_four.n;
    const uint32_t l = psx_mod_read_word(LANGUAGE);
    const char* const* w = k_words[l < LANGUAGES ? l : 0];
    char t[40];
    two_pictures(sp, n < 3);
    if (n > 2) {
        if (e & BTN_RULE) { g_tj_four.teams = !g_tj_four.teams; sound = 1; }
    }
    if (sound) { const uint32_t a[2] = {2u, 15u}; if (!guest_call(cpu, FN_SOUND, 0u, a, 2)) return 0; }
    if (n < 3) {
        if (online) return 1;
        snprintf(t, sizeof t, "L1 R1   3-4 %s", w[0]);
        return text_at(cpu, t, 346, 108, 12);
    }
    snprintf(t, sizeof t, "%d %s", n, w[0]);
    if (!text_at(cpu, t, 340, 78, 30)) return 0;
    const int step = n == 4 ? 104 : 130, first = 345 - step * (n - 1) / 2;
    int longest = 0;
    for (int p = 0; p < n; ++p) { const int l = (int)strlen(pick_name(p)); longest = l > longest ? l : longest; }
    for (int p = 0; p < n; ++p) {
        const int who = g_tj_four.pick[p], pic_n = pic_of(who > 1, tj_four_cast(p)), mid = first + step * p, x = mid - 50, y = 152;
        (void)portrait_make(who > 1, tj_four_cast(p));
        const CbPortrait* c = &s_pic[pic_n];
        if (!(s_have >> p & 1u) || s_shown[p] != pic_n) {
            if (!vram_put(cpu, 640 + 64 * p, 0, CB_PIC / 2, CB_PIC, &c->px[0][0]) || !vram_put(cpu, 640, 128 + p, 256, 1, (const uint8_t*)c->pal)) return 0;
            s_shown[p] = pic_n;
            s_have |= 1u << p;
        }
        static const uint8_t k_green[3] = {0, 255, 0};
        const uint8_t* k = tj_four_teams() ? g_tj_colour[who > 1] : k_green;
        const uint32_t bar[5] = {0x28000000u | k[0] | (uint32_t)k[1] << 8 | (uint32_t)k[2] << 16, XY(x + 11, y + 57), XY(x + 78, y + 57), XY(x + 11, y + 71), XY(x + 78, y + 71)};
        const int left = x + 11 + 67 * tj_cast_health(p) / 100;
        const uint32_t gone[5] = {0x280000FFu, XY(left, y + 57), XY(x + 78, y + 57), XY(left, y + 71), XY(x + 78, y + 71)};
        const uint32_t clut = (uint32_t)((128 + p) << 6 | 640 >> 4) << 16, page = (uint32_t)(1 << 7 | (10 + p)) << 16;
        /* only what is ours: past it the page has whatever the book left there */
        const uint32_t last = CB_PIC - 1, pic[9] = {0x2C808080u, XY(x, y), clut, XY(x + 78, y), page | last, XY(x, y + 76), last << 8, XY(x + 78, y + 76), last << 8 | last};
        if (!packet_put(cpu, bar, 5) || (left < x + 78 && !packet_put(cpu, gone, 5)) || !packet_put(cpu, pic, 9)) return 0;
        snprintf(t, sizeof t, "%d", p + 1);
        if (!text_at(cpu, t, mid, 134, 16)) return 0;
        const int choosing = s_choose.step[p] != STEP_READY;
        const int life = choosing && s_choose.row[p] == ROW_HEALTH, lit = choosing && s_choose.row[p] <= ROW_HEALTH;
        if (life) snprintf(t, sizeof t, "< %d >", tj_cast_health(p));      /* (no room for arrows beside the bar) */
        else snprintf(t, sizeof t, lit ? "<%s>" : "%s", pick_name(p));
        const int row = (n == 4 && longest > 7) || longest > 10 ? 242 + 13 * (p & 1) : 250;      /* (long ones on two rows) */
        if (!text_lit(cpu, t, life ? mid - 8 : mid, row, life ? 13 : 11, lit)) return 0;
        if (*step_text(p) && !text_at(cpu, step_text(p), mid, 268, 13)) return 0;
    }
    snprintf(t, sizeof t, "L1 R1   %d %s", n, w[0]);
    if (!online && !text_at(cpu, t, 340, 284, 12)) return 0;
    snprintf(t, sizeof t, "L2 R2   %s", w[tj_four_teams() ? 2 : 1]);
    return text_at(cpu, t, 340, 308, 12);
}

static int page_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_calling && (cpu->gpr[31] | 0x80000000u) == RA_PAGE) page_held_back();
    if (!s_calling && tj_big_memory() && tj_data_folder()[0]) {
        const uint32_t ra = cpu->gpr[31] | 0x80000000u;
        if (ra == RA_PAGE) {
            if (!four_page(cpu)) return 1;
            if (g_tj_four.n > 2) return 1;
        } else if ((ra == RA_PAGE_P1 || ra == RA_PAGE_P2) && g_tj_four.n > 2) return 1;
    }
    if (s_calling || (cpu->gpr[31] | 0x80000000u) != RA_PAGE || !tj_data_folder()[0]) return 0;
    const uint32_t sheet = psx_mod_read_word(MENU_SHEET);
    if (sheet < 0x80010000u || sheet >= tj_ram_end()) return 0;
    const uint32_t sp = cpu->gpr[29];
    for (int p = 0; p < 2; ++p) {
        if (!portrait_show(cpu, p)) return 1;
        const uint32_t e = sheet + PORTRAIT(p), q = sp + (p ? 224u : 76u);
        const uint32_t v0 = psx_mod_read_half(e + 2u) & 0xFFu, v1 = v0 + CB_PIC;
        psx_mod_write_byte(q + 13u, (uint8_t)v0); psx_mod_write_byte(q + 21u, (uint8_t)v0);
        psx_mod_write_byte(q + 29u, (uint8_t)v1); psx_mod_write_byte(q + 37u, (uint8_t)v1);
        psx_mod_write_half(q + 14u, (uint16_t)(psx_mod_read_half(e + 6u) << 6 | psx_mod_read_half(e + 4u) >> 4));
        char s[24];
        const int mid = p ? 439 : 224, choosing = s_choose.step[p] != STEP_READY, who = choosing && s_choose.row[p] == ROW_WHO;
        snprintf(s, sizeof s, who ? "< %s >" : "%s", pick_name(p));
        if (!text_lit(cpu, s, mid, 288, 16, who)) return 1;
        if (choosing && s_choose.row[p] == ROW_HEALTH && (!text_lit(cpu, "<", mid - 74, 256, 18, 1) || !text_lit(cpu, ">", mid + 74, 256, 18, 1))) return 1;
        if (*step_text(p) && !text_at(cpu, step_text(p), p ? 439 : 224, 306, 13)) return 1;
    }
    return 0;
}

static void swap_words(uint32_t a, uint32_t b) {
    const uint32_t v = psx_mod_read_word(a);
    psx_mod_write_word(a, psx_mod_read_word(b));
    psx_mod_write_word(b, v);
}
void tj_cast_paused(int pad, int slot) {
    const int role = g_tj_four.pick[slot] > 1;
    for (uint32_t l = 0; l < LANGUAGES; ++l)
        psx_mod_write_word(PAUSED_TOM + 52u * l + (pad ? 0u : 4u), s_paused[slot] ? s_paused[slot] + l * PAUSED_ROOM : k_paused[l][role]);
}
/* the match's two actors are made */
static int match_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_MATCH) return 0;
    if (tj_ready_wait(cpu)) return 1;
    const int swap = tj_cast_swapped();
    if (swap) {
        for (uint32_t i = 668u; i <= 680u; i += 4u) swap_words(ACTOR_JERRY + i, ACTOR_TOM + i);   /* stick, held, pressed, touched */
        swap_words(ACTOR_JERRY + 684u, ACTOR_TOM + 684u);                                         /* health now and at the start */
    }
    /* who paused is told by the pad: the name of the character it moves */
    const int four = tj_four_wanted();
    for (uint32_t l = 0; l < LANGUAGES; ++l) for (int pad = 0; pad < 2; ++pad) {
        const int role = four ? g_tj_four.pick[pad] > 1 : pad ^ swap, slot = four ? pad : role;
        psx_mod_write_word(PAUSED_TOM + 52u * l + (pad ? 0u : 4u), s_paused[slot] ? s_paused[slot] + l * PAUSED_ROOM : k_paused[l][role]);
    }
    return 0;
}

static void cast_activate(void) {
    char v[32];
    psx_mod_add_startup_work(CAST_ALL, portraits_step);
    static const struct { const char* name; int who; } k[] = {{"quackers", CAST_QUACKERS}, {"thief", OUT_THIEF}, {"french", OUT_FRENCH},
        {"musketeer", OUT_MUSKET_J}, {"swimmer", OUT_BATHER}, {"winter", OUT_WINTER}, {"sailor", OUT_SAILOR}, {"skier", OUT_SKIER}, {"pilot", OUT_PILOT},
        {"spike", CAST_SPIKE}, {"toodles", CAST_TOODLES}, {"police", OUT_POLICE}, {"tyrolean", OUT_TYROL},
        {"musketeer", OUT_MUSKET_T}, {"swimsuit", OUT_SWIMSUIT}, {"holiday", OUT_HOLIDAY}, {"cowboy", OUT_COWBOY}, {"sheriff", OUT_SHERIFF}, {"devil", OUT_DEVIL}, {"beach", OUT_BEACH}, {"explorer", OUT_EXPLORER}, {"gala", OUT_GALA}};
    s_as[0] = s_as[1] = CAST_OWN;
    for (int a = 0; a < 2; ++a) {
        if (!psx_mod_option_value(PACKAGE, FEATURE, a ? "tom" : "jerry", v, sizeof v)) continue;
        for (int i = a ? 9 : 0; i < (a ? (int)CB_N(k) : 9); ++i) if (!strcmp(v, k[i].name)) s_as[a] = k[i].who;
    }
    const char* test = getenv("TJ4_TEST");
    if (test && *test) return;
    for (int a = 0; a < 2; ++a) {
        const int base = cb_base(s_as[a]), p = g_tj_four.pick[a] = a ? base == CAST_SPIKE ? 3 : base == CAST_TOODLES ? 4 : 2 : base == CAST_QUACKERS;
        g_tj_four.skin[a] = 0;
        for (int i = 0; i < 7; ++i) if (cb_outfit(s_as[a]) && k_cast_wear[p][i] == s_as[a]) g_tj_four.skin[a] = i + 1;
    }
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_cast_plugin) {
    (void)psx_mod_register_activation_plugin("tomjerry.characters", cast_activate);
    (void)psx_mod_register_function_filter_plugin("tomjerry.characters", FN_FILE, file_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.characters", FN_SPRITE, face_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.characters", FN_TEXT, page_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.characters", FN_MATCH, match_filter);
    tj_state_add_more(s_place, sizeof s_place);
    tj_state_add_more(s_pack, sizeof s_pack);
    tj_state_add_more(s_paused, sizeof s_paused);
    tj_state_add_more(s_face_out, sizeof s_face_out);
    tj_state_add_more(&s_four, sizeof s_four);
    tj_state_add_more(&s_choose, sizeof s_choose);
    tj_state_add_more(s_hd_model, sizeof s_hd_model);
    tj_state_add_more(s_hd_who, sizeof s_hd_who);
    (void)psx_mod_register_function_filter_plugin("tomjerry.characters", FN_ACTION, choose_filter);
}
