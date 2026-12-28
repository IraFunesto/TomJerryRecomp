/* More characters: Uncle Pecos, Peep and Tiny, modelled for this game and inside the program,
 * so everyone has them, online too.
 *
 * A model's bytes: "WOH3", u16 joints, points, middles, triangles, plain triangles, looks,
 * Tom's side; the joints (3 floats each), the points ({i16 xyz * 64, i8 normal * 120, u8
 * bone, bone, weight of the first}), the middles ({u16, u16}), the triangles ({u16 x 3, kind,
 * pad}), 4 main colours a look, then a colour a triangle, a look at a time.
 *
 * In the game's own model he is only a stand-in (the side's own body painted in his
 * colours): tomjerry_native.c draws the real one (tomjerry_cast_hd.h). */
#ifndef TOMJERRY_MORE_H
#define TOMJERRY_MORE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tomjerry_cast_hd.h"

const char* tj_data_folder(void);
int tj_online_session(void);
int tj_online_playing(void);
int tj_online_cast(void);     /* every PC of this online game has these files */
int psx_mod_native_supported(void);

#include "tomjerry_pecos.h"
#include "tomjerry_peep.h"
#include "tomjerry_tiny.h"
/* (a list of one's own instead of this one) */
#if !defined(TJ_PUBLIC) && __has_include("tomjerry_wotw.h")
#include "tomjerry_wotw.h"
#else
#define WO_MODELS    3
#define WO_PECOS     0
#define WO_PEEP      1
#define WO_TINY      2
#define wo_ours(m)   ((m) >= 0 && (m) < WO_MODELS)
#define CAST_MORE    OUT_END                       /* model * 2 + colours */
#define CAST_ALL     (OUT_END + 2 * WO_MODELS)
static int wo_is(int who) { return who >= CAST_MORE && who < CAST_ALL; }
/* face: k_ic_more's; pick: on the TWO PLAYER page (Tom's side from 5, Jerry's below 0) */
static const struct { const char* file; int8_t pick, face; } k_wo[WO_MODELS] = {{"PECOS", -4, 8}, {"PEEP", -7, 11}, {"TINY", 10, 12}};
static int wo_tom(int who) { return k_wo[(who - CAST_MORE) / 2].pick > 0; }
static int wo_face(int who) { return k_wo[(who - CAST_MORE) / 2].face; }
static int wo_pic(int who) { return who; }
/* languages: ENGLISH, FRENCH, GERMAN, SPANISH, ITALIAN, DUTCH, DANISH */
static const char* const k_wo_name[14][7] = {
    [8] = {"UNCLE PECOS", "ONCLE PECOS", "ONKEL PECOS", "TIO PECOS", "ZIO PECOS", "OOM PECOS", "ONKEL PECOS"},
    [11] = {"PEEP", "PEEP", "PEEP", "PEEP", "PEEP", "PEEP", "PEEP"}, [12] = {"TINY", "TINY", "TINY", "TINY", "TINY", "TINY", "TINY"}};
static const char* const k_wo_dress[1][7] = {{""}};
static const int8_t k_wo_dressed[WO_MODELS] = {-1, -1, -1};
#endif
/* the name under the picture: the costume's, and 2 for the second colours */
static const char* wo_label(int who, uint32_t l) {
    static char s[4][24];
    static int k;
    const int m = (who - CAST_MORE) / 2;
    if (l > 6u) l = 0;
    k = (k + 1) & 3;
    snprintf(s[k], sizeof s[k], "%s%s%s", k_wo_dressed[m] >= 0 ? k_wo_dress[k_wo_dressed[m]][l] : k_wo_name[k_wo[m].face][l], k_wo_dressed[m] < 0 && (k_wo[m].face == 6 || k_wo[m].face == 7) ? " HD" : "", (who - CAST_MORE) & 1 ? " 2" : "");
    return s[k];
}

static HdBody* s_wo[WO_MODELS];
static int8_t s_wo_state[WO_MODELS]; /* 0: not read yet, 1: there, -1: none */
static HdBody* wo_read(const uint8_t* d, size_t size) {
    if (size < 18 || memcmp(d, "WOH3", 4)) return NULL;
    HdBody* w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->bones = cb_u16(d + 4); w->nv = cb_u16(d + 6); w->nm = cb_u16(d + 8); w->nf = cb_u16(d + 10); w->nlow = cb_u16(d + 12); w->looks = cb_u16(d + 14); w->tom = cb_u16(d + 16);
    const size_t nt = (size_t)w->nf + (size_t)w->nlow, need = 18 + 12u * (size_t)w->bones + 12u * (size_t)w->nv + 4u * (size_t)w->nm + 8u * nt + 12u * (size_t)w->looks + 3u * nt * (size_t)w->looks;
    int ok = w->bones == (w->tom ? 31 : 33) && w->looks == HD_LOOKS && w->nv > 0 && w->nv + w->nm <= HD_POINTS && size == need;
    if (ok) ok = (w->v = calloc((size_t)w->nv, sizeof *w->v)) && (w->mid = calloc((size_t)w->nm + 1, sizeof *w->mid)) && (w->f = calloc(nt, sizeof *w->f)) && (w->rgb[0] = calloc(nt, 3)) && (w->rgb[1] = calloc(nt, 3));
    if (!ok) { free(w->v); free(w->mid); free(w->f); free(w->rgb[0]); free(w); return NULL; }
    const uint8_t* e = d + 18;
    memcpy(w->joint, e, 12u * (size_t)w->bones); e += 12 * w->bones;
    w->neck = -1e9f;
    for (int i = 0; i < w->nv; ++i, e += 12) {
        HdPoint* v = &w->v[i];
        for (int k = 0; k < 3; ++k) { v->p[k] = (float)cb_s16(e + 2 * k) / 64.0f; v->n[k] = (float)(int8_t)e[6 + k] / 120.0f; }
        v->b0 = e[9]; v->b1 = e[10]; v->w = (float)e[11] / 255.0f;
        ok &= v->b0 < w->bones && v->b1 < w->bones;
        if (v->b0 == 4 && e[11] == 255 && v->p[1] > w->neck) w->neck = v->p[1];
    }
    for (int i = 0; i < w->nm; ++i, e += 4) { w->mid[i][0] = cb_u16(e); w->mid[i][1] = cb_u16(e + 2); ok &= w->mid[i][0] < w->nv + i && w->mid[i][1] < w->nv + i; }
    for (size_t i = 0; i < nt; ++i, e += 8) { for (int k = 0; k < 3; ++k) ok &= (w->f[i].i[k] = cb_u16(e + 2 * k)) < w->nv + w->nm; w->f[i].kind = e[6]; }
    memcpy(w->tone, e, sizeof w->tone); e += sizeof w->tone;
    for (int l = 0; l < HD_LOOKS; ++l, e += 3 * nt) memcpy(w->rgb[l], e, 3 * nt);
    if (!w->tom && w->neck > w->joint[4][1] + 6.0f) w->neck = w->joint[4][1] + 6.0f;      /* (a moustache hangs lower) */
    if (!ok) w->nv = 0;                                   /* (damaged: left alone) */
    return ok ? w : NULL;
}
static int wo_have(int who) {
    if (!wo_is(who)) return 0;
    const int m = (who - CAST_MORE) / 2;
    if (s_wo_state[m]) return s_wo_state[m] > 0;
    s_wo_state[m] = -1;
    if (wo_ours(m)) { s_wo[m] = m == WO_PECOS ? wo_read(k_pecos, sizeof k_pecos) : m == WO_PEEP ? wo_read(k_peep, sizeof k_peep) : wo_read(k_tiny, sizeof k_tiny); s_wo_state[m] = s_wo[m] ? 1 : -1; return s_wo[m] != NULL; }
#ifdef WO_PERSONAL
    if (!tj_data_folder()[0]) return 0;
    char path[1200];
    snprintf(path, sizeof path, WO_PATH, tj_data_folder(), k_wo[m].file);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    rewind(f);
    uint8_t* d = n > 0 && n < 1 << 22 ? malloc((size_t)n) : NULL;
    if (d && fread(d, 1, (size_t)n, f) == (size_t)n) s_wo[m] = wo_read(d, (size_t)n);
    fclose(f);
    free(d);
    if (s_wo[m]) s_wo_state[m] = 1;
    fprintf(stdout, "TOMJERRY CHARACTERS: %s %s\n", k_wo[m].file, s_wo[m] ? "is there" : "damaged");
    fflush(stdout);
    return s_wo_state[m] > 0;
#else
    return 0;
#endif
}
/* the skin-th look of the character `pick` of the page, 0: none */
static int wo_cast(int pick, int skin) {
    for (int m = 0; m < WO_MODELS; ++m) if (k_wo[m].pick == pick) {
        if (skin < 2) return CAST_MORE + 2 * m + skin;
        skin -= 2;
    }
    return 0;
}
#ifdef WO_PERSONAL
/* what this PC has, one number to compare online (0: nothing). The stand-ins are
 * in the game's memory: they too have to be the same */
static uint32_t wo_files(void) {
    uint32_t sum = 0;
    for (int m = 0; m < WO_MODELS; ++m) {
        if (wo_ours(m) || !wo_have(CAST_MORE + 2 * m)) continue;
        char path[1200];
        snprintf(path, sizeof path, WO_PATH, tj_data_folder(), k_wo[m].file);
        FILE* f = fopen(path, "rb");
        if (!f) continue;
        static uint8_t b[65536];
        uint32_t c = 2166136261u + (uint32_t)m;
        for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) for (size_t i = 0; i < n; ++i) c = (c ^ b[i]) * 16777619u;
        fclose(f);
        sum += c;
    }
    return sum ? sum * 2u + (psx_mod_native_supported() != 0) : 0u;
}
#else
static uint32_t wo_files(void) { return 0u; }
#endif
static int wo_allowed(void) { return (!tj_online_session() && !tj_online_playing()) || tj_online_cast(); }
static int wo_skins(int pick) { int n = 0; while (wo_cast(pick, n + 1) && wo_have(wo_cast(pick, n + 1))) ++n; return n; }
/* he can be chosen: his file is there, and online on the other PCs too */
static int wo_offered(int pick) { return (wo_ours((wo_cast(pick, 0) - CAST_MORE) / 2) || wo_allowed()) && wo_have(wo_cast(pick, 0)); }

/* where the players' models are: normal, normal, burnt, concertina */
static uint32_t s_hd_model[4][4];
static int32_t s_hd_who[4];

/* The stand-in's 16 colours and their cells of 4 x 4 texels (16 x 16, 4 bits) in
 * the empty corner of the small pictures' sheet, so the game itself sends them
 * to video memory. 1-3 the body by its light, 4 head, 5 hands, 6 feet, 15 white. */
#define WO_X     512
#define WO_Y     400
#define WO_CLUT(slot) (uint16_t)((300 + (slot)) << 6 | WO_X >> 4)
#define WO_PAGE  0x3418u
#define WO_UV(i) (uint16_t)((4 * ((i) & 3) + 2) | (WO_Y - 256 + 4 * ((i) >> 2) + 2) << 8)
static void wo_sheet(uint8_t* sheet, int slot, int who) {
    for (int j = 0; j < 16; ++j) for (int i = 0; i < 4; ++i) cb_w16(sheet + 2 * ((WO_Y - 256 + j) * CB_SHEET_W + WO_X - 512 + i), (uint16_t)(0x1111 * (4 * (j / 4) + i)));
    const HdBody* w = s_wo[(who - CAST_MORE) / 2];
    for (int i = 1; i < 16; ++i) {
        static const float k_light[4] = {0, 0.70f, 0.86f, 1.05f};
        const uint8_t* c = w->tone[(who - CAST_MORE) & 1][i < 4 ? 0 : i < 7 ? i - 3 : 0];
        uint16_t v = 0;
        for (int k = 0; k < 3; ++k) { const int t = i > 6 ? 31 : (int)((float)c[k] * (i < 4 ? k_light[i] : 1.0f)) >> 3; v |= (uint16_t)((t > 31 ? 31 : t) << 5 * k); }
        cb_w16(sheet + 2 * ((300 + slot - 256) * CB_SHEET_W + WO_X - 512 + i), v ? v : 0x0421);
    }
}
const HdBody* tj_hd_body(uint32_t model, HdTexel* t) {
    int at = -1;
    for (int i = 0; i < 16 && at < 0; ++i) if (model && s_hd_model[i / 4][i % 4] == model) at = i;
    if (at < 0 || !wo_have(s_hd_who[at / 4])) return NULL;
    const int who = s_hd_who[at / 4] - CAST_MORE;
    *t = (HdTexel){WO_UV(15), WO_CLUT(at / 4), WO_PAGE, at % 4 == 2, at % 4 == 3, (const uint8_t (*)[3])s_wo[who / 2]->rgb[who & 1]};
    return s_wo[who / 2];
}
static void wo_paint(uint8_t* e, int q, int colour, int slot) {
    const uint16_t uv = WO_UV(colour), clut = WO_CLUT(slot), tpage = WO_PAGE;
    if (q) { cb_w16(e + 4, uv); cb_w16(e + 6, clut); cb_w16(e + 8, uv); cb_w16(e + 10, tpage); cb_w16(e + 12, uv); cb_w16(e + 14, uv); }
    else   { cb_w16(e, uv); cb_w16(e + 6, uv); cb_w16(e + 8, clut); cb_w16(e + 10, uv); cb_w16(e + 12, tpage); }
}

/* the stand-in for one of the side's models: its own body in his colours; of the
 * concertina the folds only, when his own head is drawn on them */
static int wo_mesh(CbMesh* o, const CbModel* body, const uint8_t* body_vct, uint32_t body_vct_size, int slot_, int pecos) {
    const int slot = slot_;
    memset(o, 0, sizeof *o);
    memset(o->face, 0xFF, sizeof o->face);
    memset(o->from, -1, sizeof o->from);
    static CbPart same[CB_BONES];
    for (int i = 0; i < CB_BONES; ++i) same[i] = (CbPart){(int8_t)i, (int8_t)i, 1, 1, 1};
    const CbSource src = {same, CB_BONES, NULL, 0, 0, NULL, 0, 0, 0};
    if (!cb_add(o, body, body_vct, body_vct_size, &src, 0)) return 0;
    const int spring = body->bones == 7, tom = body->bones == 31, headless = spring && (pecos || psx_mod_native_supported());      /* (Pecos: the same on every PC, online) */
    for (int q = 0; q < 2; ++q) {
        int n = 0;
        for (int f = 0; f < (q ? o->nquad : o->ntri); ++f) {
            const uint16_t* x = q ? o->quad[f].i : o->tri[f].i;
            int low = CB_BONES, high = 0;
            for (int k = 0; k < 3 + q; ++k) { const int b = o->v[x[k] >> 3].bone; low = b < low ? b : low; high = b > high ? b : high; }
            if (headless && low == 6) continue;
            int c = 2;
            if (spring) c = low == 6 ? 4 : low & 1 ? 2 : 1;
            else if (low == high && (low == 4 || (!tom && (low == 19 || low == 20)))) c = 4;
            else if ((low >= 8 && high <= 11) || (low >= 15 && high <= 18)) c = 5;
            else if (tom ? (low >= 21 && high <= 22) || (low >= 25 && high <= 26) : (low >= 23 && high <= 24) || (low >= 27 && high <= 28)) c = 6;
            if (q) { o->quad[n] = o->quad[f]; wo_paint(o->quad[n++].w, 1, c, slot); }
            else   { o->tri[n] = o->tri[f]; wo_paint(o->tri[n++].w, 0, c, slot); }
        }
        if (q) o->nquad = n; else o->ntri = n;
    }
    return 1;
}
#endif
