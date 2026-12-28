#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#include <stdint.h>
#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"
uint32_t tj_ram_end(void); /* tomjerry_memory.c */
void tj_pieces_load(const char* folder, const char* level); /* tomjerry_native.c */
const char* tj_book_level(uint32_t level);                   /* tomjerry_book.c */
void tj_models_level(void);                                  /* tomjerry_memory.c */
#include "tomjerry_levels.h"

/* Tom and Jerry in House Trap - the disc as readable files.
 *
 * The disc holds one data archive, RESOURCE.RES: sector 0 is its index
 * (239 x {first sector inside the archive, size in bytes}), then every
 * resource of the game -- the frontend and game overlays, levels (.WEC),
 * models (.M3D/.S3D), textures (.TIM/.RAW), sound banks (.SGD/.SMP), texts,
 * the music (MUSIC1.XAR, XA audio) and the two films (.STR). The executable
 * keeps the original file names in a table (0x8002A500: name of resource
 * i + 1 at entry i; resource 0, the frontend overlay, has none).
 *
 * When the disc is extracted ([runtime] disc_folder) the archive is written
 * as those files, under RESOURCE/ with their original paths
 * (RESOURCE/LEVELS/LEVEL1/LEVEL1.WEC, RESOURCE/GRAPHICS/GAME/TOMC.M3D...):
 * data as plain files, the XA music and the films as raw 2352-byte sectors.
 * The game still reads the same sectors -- the folder is verified sector by
 * sector against the image. */

#define EXE_PATH       "SLES_031.81"
#define EXE_LOAD       0x80010000u      /* t_addr of the PS-X EXE */
#define NAME_TABLE     0x8002A500u
#define RES_ENTRIES    239u
#define RES_SECTOR     2048u

static int printable_path(const char* s) {
    if (!*s) return 0;
    for (; *s; ++s)
        if (*s < 0x21 || *s > 0x7E || *s == ':' || *s == '/') return 0;
    return 1;
}

static int split_resource(const char* path, uint32_t lba, uint32_t sectors,
                          PSXModDiscReadFn read, PSXModDiscFindFn find, void* ctx,
                          PSXModDiscPart* parts, int max_parts) {
    if (strcmp(path, "RESOURCE.RES") != 0 || sectors < 2 || max_parts < (int)RES_ENTRIES + 1)
        return 0;
    uint8_t index[RES_SECTOR];
    if (!read(ctx, lba, 1, index)) return 0;
    uint32_t off[RES_ENTRIES], size[RES_ENTRIES];
    for (uint32_t i = 0; i < RES_ENTRIES; ++i) {
        memcpy(&off[i], index + 8u * i, 4);
        memcpy(&size[i], index + 8u * i + 4u, 4);
        /* in order, inside the archive, after the index */
        if (off[i] < 1u || off[i] >= sectors || (i && off[i] <= off[i - 1])) return 0;
    }

    /* the names, from the executable on the same disc */
    uint8_t* exe = NULL;
    uint32_t exe_lba = 0, exe_size = 0;
    if (find(ctx, EXE_PATH, &exe_lba, &exe_size) && exe_size > 0x800u && exe_size < 0x200000u) {
        const uint32_t n = (exe_size + RES_SECTOR - 1u) / RES_SECTOR;
        exe = (uint8_t*)calloc(n, RES_SECTOR);
        if (exe && !read(ctx, exe_lba, n, exe)) { free(exe); exe = NULL; }
    }
    const char* names[RES_ENTRIES];
    int named = 0;
    if (exe) {
        uint32_t t_addr;
        memcpy(&t_addr, exe + 0x18, 4);
        named = t_addr == EXE_LOAD;
        for (uint32_t i = 1; named && i < RES_ENTRIES; ++i) {
            uint32_t p;
            const uint32_t at = NAME_TABLE - EXE_LOAD + 0x800u + 4u * (i - 1u);
            if (at + 4u > exe_size) { named = 0; break; }
            memcpy(&p, exe + at, 4);
            const uint32_t s = p - EXE_LOAD + 0x800u;
            if (p < EXE_LOAD || s >= exe_size || !memchr(exe + s, 0, exe_size - s)) {
                named = 0;
                break;
            }
            names[i] = (const char*)exe + s;
            if (!printable_path(names[i]) || strlen(names[i]) >= 100u) named = 0;
            for (uint32_t k = 1; named && k < i; ++k)
                if (!strcmp(names[k], names[i])) named = 0;
        }
    }

    int n = 0;
    snprintf(parts[n].path, sizeof parts[n].path, "INDEX.BIN");
    parts[n].lba = lba;
    parts[n].size = RES_SECTOR;
    ++n;
    for (uint32_t i = 0; i < RES_ENTRIES; ++i, ++n) {
        if (named && i)
            snprintf(parts[n].path, sizeof parts[n].path, "%s", names[i]);
        else if (named)
            snprintf(parts[n].path, sizeof parts[n].path, "FRONTEND.OVL");
        else
            snprintf(parts[n].path, sizeof parts[n].path, "%03u.BIN", i);
        parts[n].lba = lba + off[i];
        parts[n].size = size[i];
    }
    free(exe);
    fprintf(stdout, "TOMJERRY FILES: RESOURCE.RES extracted as %u files%s\n", RES_ENTRIES,
            named ? " with their original names" : "");
    return n;
}

/* ---- Instant loading ----------------------------------------------------
 *
 * Every data load of the game is synchronous: the resource loader
 * (0x80017B1C) and the CD library's own file search (0x8001CDE8) do
 * CdControl(CdlSetloc, pos), CdRead(sectors, buf, mode), CdReadSync(0, 0)
 * through the PsyQ CD library linked into the executable. The hooks answer
 * the read itself:
 *
 *   CdControl(CdlSetloc, pos)   the position is remembered; the command still
 *                               reaches the drive (it does not move the head),
 *                               so any read the drive does next is unchanged
 *   CdRead(n, buf, mode)        the n sectors from the remembered position, as
 *                               the drive delivers them (the mod's disc patches
 *                               applied), written to RAM as a completed CD DMA
 *   CdReadSync(mode, result)    0 (complete) after such a read
 *
 * so every load is instant. The music (MUSIC1.XAR, XA audio) and the films
 * (.STR) inside RESOURCE.RES are streamed by the drive in real time: reads
 * positioned in them, whole-sector modes, and anything after the archive are
 * left to the drive. The hooks are function filters on the library functions
 * listed in game.toml (mod_function_entry_funcs). */

#define FN_CONTROL   0x8001A788u   /* CdControl(com, param, result) */
#define FN_READ      0x8001D41Cu   /* CdRead(sectors, buf, mode) */
#define FN_SYNC      0x8001D51Cu   /* CdReadSync(mode, result) */
#define STAT_IDLE    0x02u         /* drive status: motor on */
#define MAX_STREAMS  8

static uint32_t s_res_lba, s_entry_off[RES_ENTRIES + 1u];
static uint8_t s_loaded[RES_ENTRIES];
static int s_ready;                        /* the archive's extent is known */
static uint32_t s_data_end;                /* first sector past RESOURCE.RES */
static uint32_t s_stream_lba[MAX_STREAMS], s_stream_end[MAX_STREAMS];
static int s_streams;
static uint32_t s_pos;
static int s_pos_valid, s_read_done;
static uint8_t* s_buf;
static uint32_t s_buf_cap;

static void find_streams(void) {
    uint32_t lba = 0, size = 0;
    uint8_t index[RES_SECTOR];
    s_ready = 1;
    s_streams = 0;
    s_data_end = 0;
    if (!psx_mod_disc_file_extent("RESOURCE.RES", &lba, &size) ||
        !psx_mod_read_cd_sectors(lba, 1, index))
        return;
    const uint32_t sectors = (size + RES_SECTOR - 1u) / RES_SECTOR;
    for (uint32_t i = 0; i < RES_ENTRIES; ++i) {
        uint32_t off, len, next;
        memcpy(&off, index + 8u * i, 4);
        memcpy(&len, index + 8u * i + 4u, 4);
        if (i + 1u < RES_ENTRIES) memcpy(&next, index + 8u * (i + 1u), 4);
        else next = sectors;
        if (off >= next || next > sectors) return;   /* not the index we know */
        /* a stream is stored as Form 2 sectors: more bytes than 2048 a sector */
        if (len > (next - off) * RES_SECTOR && s_streams < MAX_STREAMS) {
            s_stream_lba[s_streams] = lba + off;
            s_stream_end[s_streams] = lba + next;
            ++s_streams;
        }
    }
    s_data_end = lba + sectors;
    s_res_lba = lba;
    for (uint32_t i = 0; i < RES_ENTRIES; ++i) memcpy(&s_entry_off[i], index + 8u * i, 4);
    s_entry_off[RES_ENTRIES] = sectors;
    fprintf(stdout, "TOMJERRY LOADING: data up to LBA %u, %d streams left to the drive\n",
            s_data_end, s_streams);
    fflush(stdout);
}

static int data_range(uint32_t lba, uint32_t n) {
    if (!s_ready) find_streams();
    if (!s_data_end || lba + n > s_data_end || lba + n < lba) return 0;
    for (int i = 0; i < s_streams; ++i)
        if (lba < s_stream_end[i] && lba + n > s_stream_lba[i]) return 0;
    return 1;
}

/* Which resources the game loads: the first read of each is reported with
 * its name (from the executable's name table in RAM), so a play-through
 * shows what is used and what never is. */

static void note_load(uint32_t lba, uint32_t n) {
    if (!s_res_lba || lba < s_res_lba) return;
    const uint32_t rel = lba - s_res_lba;
    for (uint32_t i = 0; i < RES_ENTRIES; ++i) {
        if (rel + n <= s_entry_off[i] || rel >= s_entry_off[i + 1u]) continue;
        if (s_loaded[i]) continue;
        s_loaded[i] = 1;
        char name[100] = "FRONTEND.OVL";
        if (i) {
            const uint32_t p = psx_mod_read_word(NAME_TABLE + 4u * (i - 1u));
            uint32_t k = 0;
            if (p >= 0x80010000u && p < tj_ram_end())
                for (; k + 1u < sizeof name; ++k)
                    if (!(name[k] = (char)psx_mod_read_byte(p + k))) break;
            name[k] = 0;
        }
        fprintf(stdout, "TOMJERRY LOAD %3u %s\n", i, name);
        fflush(stdout);
    }
}

/* ---- Levels as text --------------------------------------------------------
 *
 * The game does not read the level files on the disc (LEVELS\LEVELn\*.WEC):
 * they are inside GRAPHICS\GAME\CONGAME.BIN (resource 7), a pack of the
 * game's models, textures and levels that GAME.OVL loads whole before each
 * level and reads through a table (0x80065D8C: s16 resource, u32 offset in
 * the pack, u32 size, 12 bytes an entry, -1 ends it). The level selector
 * (0x8003E7C4, called with the level number right after the pack is loaded)
 * copies the level's file out of the pack.
 *
 * Each level is written once as readable text next to its file
 * (RESOURCE/LEVELS/LEVELn/LEVELn.txt, see plugins/tomjerry_levels.c). When
 * the selector runs, the text of the level about to be played is read back;
 * if it gives other bytes than the original, they are written into the pack
 * in RAM -- in the level's own place when they fit, otherwise over the other
 * levels' files (only one level is played at a time, and the pack is loaded
 * again for the next) -- and the table entry is pointed at them. The pack
 * never grows: the game has no memory to spare past it. A text the game
 * cannot use (a syntax error) is reported and the original level kept.
 *
 * Every door open (feature "open-house"): the level is played in the whole
 * house, on the plan of ALLROOMS -- its own rooms as they are, with the doors
 * the final level keeps closed opened, and the other rooms from the final
 * levels (tj_open_house).
 *
 * ALLROOMS (feature "allrooms", which needs "level-text"): the unused pre-release test level, all 15
 * rooms in one house, converted to the final format (tj_allrooms_upgrade) and
 * written as LEVELS/ALLROOMS.txt, is played in place of level 1. */

#define RES_PACK        7u            /* GRAPHICS\GAME\CONGAME.BIN */
#define RES_LEVEL1      87u           /* LEVELS\LEVEL1\LEVEL1.WEC ... LEVEL15 = 101 */
#define RES_ALLROOMS    102u          /* LEVELS\ALLROOMS.WEC */
#define LEVELS          15u
#define GAME_OVL_BASE   0x8003BD40u
#define PACK_TABLE      0x80065D8Eu   /* first entry's resource field */
#define MODEL_TABLE     0x800657C8u   /* s16 class, s16 resource, u32 offset, u32 size */
#define LEVEL_TABLE     0x8003BD7Cu   /* u16 resource of each level */
#define PACK_PTR        0x8006B0F4u
#define FN_SELECT_LEVEL 0x8003E7C4u   /* (level 1..15) */
#define FN_RESLOAD      0x80017B1Cu   /* (resource, buffer, flags) */
#define RES_INDEX_PTR   0x8002AA2Cu   /* -> {lba, size} a resource */
#define LEVEL_VAR       0x80032628u   /* level to play, from 0 */

static char s_folder[1024];
/* the extracted disc folder (tj_data), "" until set: tomjerry_memory.c reads models there */
const char* tj_data_folder(void) { return s_folder; }
static int s_levels_on, s_allrooms_on, s_open_on, s_texts_written, s_loading_on;
static uint8_t* s_allrooms_old;
static uint32_t s_allrooms_old_size;
static uint8_t *s_pack_orig, *s_ovl;   /* as on the disc */
static uint32_t s_pack_orig_size, s_ovl_size;
static uint32_t s_dirty_lo, s_dirty_hi; /* pack bytes we changed in RAM */

static void disc_folder(const char* folder) {
    snprintf(s_folder, sizeof s_folder, "%s", folder);
    {   /* the high-definition textures, if made (tools/hd) */
        char hd[1100];
        snprintf(hd, sizeof hd, "%s/HD", folder);
        psx_mod_set_hd_textures(getenv("TJ_HD_DIR") ? getenv("TJ_HD_DIR") : hd, 1);      /* a test's own pack */
    }
}

static int read_file(const char* path, char** out, size_t* size) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* b = n >= 0 ? (char*)malloc((size_t)n + 1) : NULL;
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return 0; }
    fclose(f);
    b[n] = 0;
    *out = b;
    *size = (size_t)n;
    return 1;
}

/* How many of the models an own level names are nowhere to be found (the first
 * in `first`). The game stops for good on a model it does not know, while it
 * loads the level: a level made with objects of Tiny Toon, copied to a PC where
 * they were never imported, did just that. Such a level is not in the book. */
int tj_level_missing(const char* name, char* first, size_t cap) {
    char path[1200], *text = NULL, m[64];
    size_t size = 0;
    int missing = 0;
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.txt", s_folder, name, name);
    if (!read_file(path, &text, &size)) return 1;
    for (char* p = text; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        if (sscanf(p, " model %63[A-Za-z0-9_-]", m) != 1) continue;
        for (char* c = m; *c; ++c) *c = (char)toupper((unsigned char)*c);
        const int tiny = !strncmp(m, "TT_", 3) || !strncmp(m, "RM_TT_", 6);
        int have = 0;
        const char* const where[] = {name, ""};
        for (int i = 0; i < 2 && !have; ++i) {
            if (i == 0) snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.S3D", s_folder, where[i], m);
            else snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/%s.S3D", s_folder, m);
            FILE* f = fopen(path, "rb");
            if (f) { have = 1; fclose(f); }
        }
        if (have && tiny) {                 /* their textures, a file apart */
            snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/TINYTOON.RAW", s_folder);
            FILE* f = fopen(path, "rb");
            if (f) fclose(f); else have = 0;
        }
        for (uint32_t i = 0; i < 239u && !have; ++i) {   /* on the disc: the game's list of its files */
            const uint32_t at = psx_mod_read_word(0x8002A4FCu + 4u * i);
            char want[80], got[80];
            snprintf(want, sizeof want, "GRAPHICS\\GAME\\%s.S3D", m);
            size_t k = 0;
            for (; k + 1 < sizeof got; ++k) { got[k] = (char)toupper(psx_mod_read_byte(at + (uint32_t)k)); if (!got[k]) break; }
            got[k] = 0;
            have = !strcmp(got, want);
        }
        if (!have && !missing++ && first) snprintf(first, cap, "%s", m);
    }
    free(text);
    return missing;
}

/* ---- Own levels -------------------------------------------------------------
 *
 * A level of one's own is a folder LEVELS/NAME with NAME.txt (and ITEMS.txt,
 * PIECES.txt), like those of the 15 original levels. They follow those in the
 * level book (tomjerry_book.c); LEVELS/BOOK.txt can put one instead of an
 * original level:  page 1 VILLA  -- that level's files stay as they are. Read
 * at every level start. */
static const char* own_level(uint32_t level) {
    static char name[64];
    static int written;
    char path[1200], *text = NULL, got[64];
    size_t size = 0;
    const char* chosen = tj_book_level(level);
    if (chosen) return chosen;
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/BOOK.txt", s_folder);
    if (!read_file(path, &text, &size)) {
        FILE* f = written ? NULL : fopen(path, "wb");
        written = 1;
        if (f) {
            fputs("# Tom and Jerry in House Trap - the pages of the level book\n"
                  "#\n"
                  "# The levels of one's own (folders LEVELS/NAME with a NAME.txt) follow the 15\n"
                  "# original ones by themselves. tjedit writes this file.\n"
                  "# page NUMBER NAME   1-15: instead of that original level; over 15: after\n"
                  "#                    them, in this order\n"
                  "# hide NAME          not in the book\n\n", f);
            fclose(f);
        }
        return NULL;
    }
    name[0] = 0;
    for (char* p = text; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        unsigned n;
        if (sscanf(p, " page %u %63[A-Za-z0-9_-]", &n, got) == 2 && n == level) snprintf(name, sizeof name, "%s", got);
    }
    free(text);
    if (!name[0]) return NULL;
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.txt", s_folder, name, name);
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stdout, "TOMJERRY LEVELS: BOOK.txt, page %u: no %s/%s.txt, the original is played\n", level, name, name);
        return NULL;
    }
    fclose(f);
    if (tj_level_missing(name, got, sizeof got)) {
        fprintf(stdout, "TOMJERRY LEVELS: %s lacks the model %s, the original is played\n", name, got);
        return NULL;
    }
    return name;
}

static char s_dir[64];
/* the folder of the level being played ("" before the first one) */
const char* tj_level_folder(void) { return s_dir; }

/* the folder the level is played from: LEVELn, or the own level's */
static const char* level_dir(uint32_t level) {
    char* dir = s_dir;
    const char* own = own_level(level);
    if (own) snprintf(dir, sizeof s_dir, "%s", own);
    else snprintf(dir, sizeof s_dir, "LEVEL%u", level);
    return dir;
}

/* The original bytes of resource i (as the drive delivers them). */
static uint8_t* read_resource(uint32_t i, uint32_t* size) {
    if (!s_ready) find_streams();
    if (!s_res_lba || i >= RES_ENTRIES) return NULL;
    uint8_t index[RES_SECTOR];
    if (!psx_mod_read_cd_sectors(s_res_lba, 1, index)) return NULL;
    uint32_t len;
    memcpy(&len, index + 8u * i + 4u, 4);
    const uint32_t sectors = (len + RES_SECTOR - 1u) / RES_SECTOR;
    if (!len || sectors > s_entry_off[i + 1u] - s_entry_off[i]) return NULL;
    uint8_t* b = (uint8_t*)malloc((size_t)sectors * RES_SECTOR);
    if (b && !psx_mod_read_cd_sectors(s_res_lba + s_entry_off[i], sectors, b)) { free(b); b = NULL; }
    if (b) *size = len;
    return b;
}

/* entry k of the pack table in the overlay file: resource, offset, size */
static int pack_entry(uint32_t k, int16_t* res, uint32_t* off, uint32_t* len) {
    const uint32_t t = PACK_TABLE - GAME_OVL_BASE + 12u * k;
    if (t + 10u > s_ovl_size) return 0;
    memcpy(res, s_ovl + t, 2);
    if (*res == -1) return 0;
    memcpy(off, s_ovl + t + 2u, 4);
    memcpy(len, s_ovl + t + 6u, 4);
    return *off + *len <= s_pack_orig_size;
}

static int find_level(uint32_t res, uint32_t* k_out, uint32_t* off, uint32_t* len) {
    int16_t r;
    for (uint32_t k = 0; pack_entry(k, &r, off, len); ++k)
        if ((uint32_t)r == res) { *k_out = k; return 1; }
    return 0;
}

/* does the game have this model? (lowercase name, as levels list them) */
static int model_exists(const char* name) {
    char want[64];
    snprintf(want, sizeof want, "GRAPHICS\\GAME\\%s.S3D", name);
    for (char* p = want; *p; ++p) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
    for (uint32_t t = MODEL_TABLE - GAME_OVL_BASE; t + 12u <= s_ovl_size; t += 12u) {
        int16_t cls, res;
        memcpy(&cls, s_ovl + t, 2);
        memcpy(&res, s_ovl + t + 2u, 2);
        if (cls == -1) break;
        if (res < 1 || res >= (int)RES_ENTRIES) continue;
        const uint32_t p = psx_mod_read_word(NAME_TABLE + 4u * (uint32_t)(res - 1));
        uint32_t k = 0;
        for (; want[k]; ++k)
            if ((char)psx_mod_read_byte(p + k) != want[k]) break;
        if (!want[k] && !psx_mod_read_byte(p + k)) return 1;
    }
    return 0;
}

static int load_originals(void) {
    if (s_pack_orig && s_ovl) return 1;
    free(s_pack_orig);
    free(s_ovl);
    s_pack_orig = read_resource(RES_PACK, &s_pack_orig_size);
    s_ovl = read_resource(1u, &s_ovl_size);
    return s_pack_orig && s_ovl;
}

static void write_text(const char* path, const uint8_t* wec, uint32_t size, const char* title) {
    char* text = NULL;
    uint8_t* back = NULL;
    uint32_t back_size = 0;
    if (tj_wec_to_text(wec, size, title, &text) &&
        tj_wec_from_text(text, &back, &back_size, NULL, 0) && back_size == size &&
        !memcmp(back, wec, size)) {
        FILE* f = fopen(path, "wb");
        if (f) { fputs(text, f); fclose(f); }
    }
    free(back);
    free(text);
}

/* First use: every level, and ALLROOMS, as text when there is none yet. */
static void write_texts(void) {
    uint32_t k, off, len;
    char path[1200], title[96];
    const uint8_t* finals[LEVELS];
    uint32_t sizes[LEVELS];
    int count = 0;
    for (uint32_t level = 1; level <= LEVELS; ++level) {
        if (!find_level(RES_LEVEL1 + level - 1u, &k, &off, &len)) continue;
        finals[count] = s_pack_orig + off;
        sizes[count++] = len;
        snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/LEVEL%u/LEVEL%u.txt", s_folder, level, level);
        FILE* f = fopen(path, "rb");
        if (f) { fclose(f); continue; }
        snprintf(title, sizeof title, "LEVEL%u (LEVELS\\LEVEL%u\\LEVEL%u.WEC)", level, level, level);
        write_text(path, s_pack_orig + off, len, title);
    }
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/ALLROOMS.txt", s_folder);
    FILE* f = fopen(path, "rb");
    if (f) { fclose(f); return; }
    uint32_t old_size = 0;
    uint8_t* old = read_resource(RES_ALLROOMS, &old_size);
    uint8_t* wec = NULL;
    uint32_t size = 0;
    char err[200] = "";
    if (old && tj_allrooms_upgrade(old, old_size, finals, sizes, count, model_exists, &wec, &size,
                                   err, sizeof err))
        write_text(path, wec, size,
                   "ALLROOMS (LEVELS\\ALLROOMS.WEC), the unused pre-release test level with all 15 "
                   "rooms, converted to the final format. Played as level 1 when the launcher's "
                   "ALLROOMS option is on");
    else
        fprintf(stdout, "TOMJERRY LEVELS: ALLROOMS not converted (%s)\n", err);
    free(wec);
    free(old);
}

static void ram_write(uint32_t addr, const uint8_t* src, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) psx_mod_write_byte(addr + i, src[i]);
}

static void ram_table_entry(uint32_t k, uint32_t off, uint32_t len) {
    const uint32_t at = PACK_TABLE + 12u * k;
    psx_mod_write_half(at + 2u, (uint16_t)off);
    psx_mod_write_half(at + 4u, (uint16_t)(off >> 16));
    psx_mod_write_half(at + 6u, (uint16_t)len);
    psx_mod_write_half(at + 8u, (uint16_t)(len >> 16));
}

/* the level's bytes from its text, NULL when unchanged or unusable */
static uint8_t* level_from_text(const char* path, const char* label, const uint8_t* orig,
                                uint32_t orig_len, uint32_t* size) {
    char* text = NULL;
    size_t text_size = 0;
    uint8_t* wec = NULL;
    char err[256];
    if (!read_file(path, &text, &text_size)) return NULL;
    if (!tj_wec_from_text(text, &wec, size, err, sizeof err)) {
        fprintf(stdout, "TOMJERRY LEVELS: %s not used (%s)\n", label, err);
        wec = NULL;
    } else if (orig && *size == orig_len && !memcmp(wec, orig, orig_len)) {
        free(wec);
        wec = NULL;
    }
    free(text);
    return wec;
}

/* the levels' files: one block at the end of the pack */
static void wec_region(uint32_t* lo, uint32_t* hi) {
    uint32_t k, off, len;
    *lo = 0xFFFFFFFFu;
    *hi = 0;
    for (uint32_t l = 0; l < LEVELS; ++l)
        if (find_level(RES_LEVEL1 + l, &k, &off, &len)) {
            if (off < *lo) *lo = off;
            if (off + len > *hi) *hi = off + len;
        }
}

/* The bytes level `level` is played with; NULL when it is the original. */
static uint8_t* level_bytes(uint32_t level, uint32_t* size, char* label, size_t label_cap) {
    uint32_t k, off, len;
    char path[1200];
    uint8_t* wec;
    if (!find_level(psx_mod_read_half(LEVEL_TABLE + 2u * (level - 1u)), &k, &off, &len) &&
        !find_level(RES_LEVEL1 + level - 1u, &k, &off, &len))
        return NULL;
    const char* own = own_level(level);
    if (own) {
        snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.txt", s_folder, own, own);
        snprintf(label, label_cap, "%s.txt", own);
        wec = level_from_text(path, label, NULL, 0, size);
        if (wec) return wec;
    }
    if (s_allrooms_on && level == 1u) {
        snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/ALLROOMS.txt", s_folder);
        snprintf(label, label_cap, "ALLROOMS.txt");
        return level_from_text(path, label, NULL, 0, size);
    }
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/LEVEL%u/LEVEL%u.txt", s_folder, level, level);
    snprintf(label, label_cap, "LEVEL%u.txt", level);
    wec = level_from_text(path, label, s_pack_orig + off, len, size);
    if (!s_open_on) return wec;
    /* the whole house: the level's rooms plus the others, every door open */
    if (!s_allrooms_old) s_allrooms_old = read_resource(RES_ALLROOMS, &s_allrooms_old_size);
    const uint8_t* finals[LEVELS];
    uint32_t sizes[LEVELS], fk, foff, flen;
    int count = 0;
    for (uint32_t l = 1; l <= LEVELS; ++l)
        if (find_level(RES_LEVEL1 + l - 1u, &fk, &foff, &flen)) {
            finals[count] = s_pack_orig + foff;
            sizes[count++] = flen;
        }
    uint8_t* open = NULL;
    uint32_t open_size = 0;
    char err[200] = "";
    if (s_allrooms_old &&
        tj_open_house(s_allrooms_old, s_allrooms_old_size, wec ? wec : s_pack_orig + off,
                      wec ? *size : len, finals, sizes, count, &open, &open_size, err, sizeof err)) {
        free(wec);
        *size = open_size;
        snprintf(label + strlen(label), label_cap - strlen(label), ", every door open");
        return open;
    }
    fprintf(stdout, "TOMJERRY LEVELS: doors not opened (%s)\n", err);
    return wec;
}

/* The pack as the game loads it (instant loading on): everything before the
 * levels' files, then only the level about to be played -- about 200 KB less
 * than the original, room the whole house's furniture needs. */
static uint8_t* s_short;
static uint32_t s_short_len, s_short_level, s_short_wec, s_index_size;

/* ---- Sounds ---------------------------------------------------------------
 *
 * A level's sound bank (LEVELn.SGD, its samples LEVELn.SMP) holds only the
 * sounds of what that level has, and a table of GAME.OVL (pointers at
 * 0x8006AEF8, 80 bytes a level, the level's at [0x8006B0F8]) turns the game's
 * 80 sounds into the bank's numbers, 81 for one that is not there: a bomb in
 * level 2 goes off in silence. Own levels, random weapons and edited levels
 * put anything anywhere, so the bank loaded is one made of all 16: the
 * level's own sounds first, the missing ones from the first bank that has
 * them. Equal samples are kept once. All 80 would take 739 KB, the sound
 * memory has 516: left out are those of one special level each (5, 10, 14 and
 * 15: their goals, 46-64 and 79), and what still does not fit.
 *
 * SGD: "SFXCSGD", u16 streams, samples, tones, sounds (from +8); samples
 * {u16, u16 flags, u16 address / 64, u16 size / 16}, the last one the memory
 * left over (flags 4); tones {u8 sample, 7 bytes}; sounds {u16 number, u16
 * offset from here}; definitions {u16 size, type, volume, 0, s16 tone[]}: one
 * tone, four in type 2. */
#define RES_BANK1   10u               /* AUDIO\GAME\LEVEL1.SGD, .SMP, LEVEL2.SGD ... */
#define BANKS       16u               /* 1-14, 14's second, 15 */
#define SOUNDS      80u
#define NO_SOUND    81u
#define SOUND_PTRS  0x8006AEF4u       /* + 4 * level */
#define SOUND_14B   0x8006ADA8u
#define SOUND_TABLE 0x8006B0F8u
#define SPU_UNITS   8192u             /* of 64 bytes */

typedef struct { uint8_t* sgd; uint8_t* smp; uint32_t sgd_len, smp_len, sgd_res, smp_res; const uint8_t* table; } Bank;
static Bank s_bank[BANKS];
static int s_banks_state;             /* 0 not read, 1 read, -1 unusable */
static uint8_t s_mix_sgd[8192], *s_mix_smp, s_mix_table[SOUNDS];
static uint32_t s_mix_sgd_len, s_mix_smp_len, s_mix_bank = BANKS, s_over_res;

static uint32_t rd16(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8; }
static void wr16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static uint8_t* resource_bytes(uint32_t res, uint32_t* len) {
    *len = psx_mod_read_word(psx_mod_read_word(RES_INDEX_PTR) + 8u * res + 4u);
    const uint32_t n = (*len + RES_SECTOR - 1u) / RES_SECTOR;
    uint8_t* b = n && n < 512u ? (uint8_t*)malloc(n * RES_SECTOR) : NULL;
    if (b && !psx_mod_read_cd_sectors(s_res_lba + s_entry_off[res], n, b)) { free(b); b = NULL; }
    return b;
}

/* no mixed bank: said once, or some weapon is silent and nobody knows why */
static int mix_not(int line) {
    static int s_said;
    if (s_said != line) { s_said = line; fprintf(stdout, "TOMJERRY SOUNDS: the level's own bank only (%d)\n", line); fflush(stdout); }
    return 0;
}

static int banks_read(void) {
    if (s_banks_state) return s_banks_state > 0;
    s_banks_state = -1;
    for (uint32_t b = 0; b < BANKS; ++b) {
        Bank* k = &s_bank[b];
        k->sgd_res = RES_BANK1 + 2u * b;
        k->smp_res = k->sgd_res + 1u;
        uint32_t t = SOUND_14B;
        if (b != 14u) memcpy(&t, s_ovl + SOUND_PTRS - GAME_OVL_BASE + 4u * (b < 14u ? b + 1u : 15u), 4);
        if (t < 0x8006A000u || t > SOUND_PTRS - SOUNDS) return mix_not(__LINE__);
        k->table = s_ovl + (t - GAME_OVL_BASE);
        k->sgd = resource_bytes(k->sgd_res, &k->sgd_len);
        k->smp = resource_bytes(k->smp_res, &k->smp_len);
        if (!k->sgd || !k->smp || k->sgd_len < 16u || memcmp(k->sgd, "SFXCSGD", 7) || rd16(k->sgd + 8)) return mix_not(__LINE__);
    }
    s_banks_state = 1;
    return 1;
}

/* the definition of a bank's sound, NULL if it has none */
static const uint8_t* bank_sound(const Bank* k, uint32_t number) {
    const uint32_t ns = rd16(k->sgd + 10), nt = rd16(k->sgd + 12), ni = rd16(k->sgd + 14);
    const uint32_t ids = 16u + 8u * (ns + nt);
    for (uint32_t i = 0; i < ni && ids + 4u * i + 4u <= k->sgd_len; ++i) {
        if (rd16(k->sgd + ids + 4u * i) != number) continue;
        const uint32_t at = ids + rd16(k->sgd + ids + 4u * i + 2u);
        return at + 16u <= k->sgd_len && at + rd16(k->sgd + at) <= k->sgd_len ? k->sgd + at : NULL;
    }
    return NULL;
}

static int mix_make(uint32_t own) {
    if (s_mix_bank == own) return 1;
    if (!banks_read()) return mix_not(__LINE__);
    if (!s_mix_smp) s_mix_smp = (uint8_t*)malloc(SPU_UNITS * 64u);
    if (!s_mix_smp) return mix_not(__LINE__);
    s_mix_bank = BANKS;
    static uint8_t samples[256][8], tones[256][8], defs[SOUNDS][32];
    static uint8_t have[SOUNDS];
    uint32_t ns = 0, nt = 0, ni = 0, first = 0, at = 0;
    for (uint32_t i = 0; i < rd16(s_bank[own].sgd + 10); ++i) {
        const uint8_t* e = s_bank[own].sgd + 16u + 8u * i;
        if (!(rd16(e + 2) & 5u) && (!first || rd16(e + 4) < first)) first = rd16(e + 4);
    }
    memset(s_mix_table, (int)NO_SOUND, sizeof s_mix_table);
    memset(have, 0, sizeof have);
    for (uint32_t turn = 0; turn < 2u * SOUNDS; ++turn) {        /* the level's own, then the others */
        const uint32_t snd = turn % SOUNDS;
        const Bank* k = NULL;
        const uint8_t* d = NULL;
        if (have[snd] || (turn >= SOUNDS && ((snd >= 46u && snd <= 64u) || snd == 79u))) continue;
        for (uint32_t b = turn >= SOUNDS; b <= (turn < SOUNDS ? 0u : BANKS) && !d; ++b) {
            k = &s_bank[b ? b - 1u : own];
            if (k->table[snd] && k->table[snd] < NO_SOUND) d = bank_sound(k, k->table[snd]);
        }
        if (!d) continue;
        const uint32_t size = rd16(d), kns = rd16(k->sgd + 10), knt = rd16(k->sgd + 12);
        if (size > sizeof defs[0]) return mix_not(__LINE__);
        uint8_t* out = defs[snd];
        const uint32_t ns_was = ns, nt_was = nt, at_was = at;
        int fits = 1;
        memcpy(out, d, size);
        for (uint32_t j = 0; fits && j < (rd16(d + 2) == 2u ? 4u : 1u); ++j) {
            const uint32_t t = rd16(d + 8u + 2u * j);
            if (t >= knt) continue;                      /* -1: none */
            uint8_t tone[8];
            memcpy(tone, k->sgd + 16u + 8u * (kns + t), 8);
            if (tone[0] >= kns) return mix_not(__LINE__);
            const uint8_t* e = k->sgd + 16u + 8u * tone[0];
            uint32_t base = 0;
            for (uint32_t i = 0; i < kns; ++i) {
                const uint8_t* q = k->sgd + 16u + 8u * i;
                if (!(rd16(q + 2) & 5u) && (!base || rd16(q + 4) < base)) base = rd16(q + 4);
            }
            const uint32_t from = (rd16(e + 4) - base) * 64u, len = rd16(e + 6) * 16u;
            if ((rd16(e + 2) & 5u) || from + len > k->smp_len) return mix_not(__LINE__);
            uint32_t m = 0;
            while (m < ns && (rd16(samples[m] + 6) * 16u != len ||
                              memcmp(s_mix_smp + (rd16(samples[m] + 4) - first) * 64u, k->smp + from, len))) ++m;
            if (m == ns) {
                const uint32_t units = (len + 63u) / 64u;
                if (ns >= 250u || first + at + units > SPU_UNITS) { fits = 0; break; }
                wr16(samples[m], m + 1u);
                wr16(samples[m] + 2, rd16(e + 2));
                wr16(samples[m] + 4, first + at);
                wr16(samples[m] + 6, len / 16u);
                memset(s_mix_smp + at * 64u, 0, units * 64u);
                memcpy(s_mix_smp + at * 64u, k->smp + from, len);
                at += units;
                ++ns;
            }
            tone[0] = (uint8_t)m;
            uint32_t n = 0;
            while (n < nt && memcmp(tones[n], tone, 8)) ++n;
            if (n == nt) { if (nt == 256u) return mix_not(__LINE__); memcpy(tones[nt++], tone, 8); }
            wr16(out + 8u + 2u * j, n);
        }
        if (!fits) { ns = ns_was; nt = nt_was; at = at_was; continue; }
        have[snd] = 1;
        ++ni;
        s_mix_table[snd] = (uint8_t)(snd + 1u);
    }
    /* what is left of the sound memory */
    memset(samples[ns], 0, 8);
    wr16(samples[ns] + 2, 4);
    wr16(samples[ns] + 4, first + at);
    wr16(samples[ns] + 6, SPU_UNITS - first - at);
    ++ns;
    uint8_t* o = s_mix_sgd;
    memset(o, 0, sizeof s_mix_sgd);
    memcpy(o, s_bank[own].sgd, 10);
    wr16(o + 10, ns); wr16(o + 12, nt); wr16(o + 14, ni);
    memcpy(o + 16, samples, 8u * ns);
    memcpy(o + 16u + 8u * ns, tones, 8u * nt);
    const uint32_t idx = 16u + 8u * (ns + nt);
    uint32_t end = idx + 4u * ni;
    for (uint32_t i = 0, snd = 0; snd < SOUNDS; ++snd) {
        if (!have[snd]) continue;
        const uint32_t size = rd16(defs[snd]);
        if (end + size > sizeof s_mix_sgd) return mix_not(__LINE__);
        wr16(o + idx + 4u * i, snd + 1u);
        wr16(o + idx + 4u * i + 2u, end - idx);
        memcpy(o + end, defs[snd], size);
        end += size;
        ++i;
    }
    s_mix_sgd_len = (end + 63u) & ~63u;
    s_mix_smp_len = at * 64u;
    s_mix_bank = own;
    fprintf(stdout, "TOMJERRY SOUNDS: %u sounds, %u samples, %u bytes\n", ni, ns - 1u, s_mix_smp_len);
    fflush(stdout);
    return 1;
}

/* the game loads a level's bank: ours instead (the sectors come from
 * sounds_overlay), with the sizes in the game's index and the level's table */
static void sounds_load(uint32_t res) {
    s_over_res = 0;
    if (res < RES_BANK1 || res >= RES_BANK1 + 2u * BANKS || !s_levels_on || !s_loading_on || !s_folder[0] ||
        !s_res_lba || !tj_big_memory() || !load_originals())
        return;
    const uint32_t own = (res - RES_BANK1) / 2u;
    if (!mix_make(own)) return;
    const uint32_t index = psx_mod_read_word(RES_INDEX_PTR), table = psx_mod_read_word(SOUND_TABLE);
    if (!((res - RES_BANK1) & 1u)) {
        if (table < 0x8006A000u || table > SOUND_PTRS - SOUNDS) return;
        for (uint32_t i = 0; i < SOUNDS; ++i) psx_mod_write_byte(table + i, s_mix_table[i]);
        psx_mod_write_word(index + 8u * s_bank[own].sgd_res + 4u, s_mix_sgd_len);
        psx_mod_write_word(index + 8u * s_bank[own].smp_res + 4u, s_mix_smp_len);
    }
    s_over_res = res;
}

static void sounds_overlay(uint32_t lba, uint32_t n, uint8_t* buf) {
    if (!s_over_res) return;
    const uint32_t first = s_res_lba + s_entry_off[s_over_res];
    const int smp = (int)((s_over_res - RES_BANK1) & 1u);
    const uint8_t* from = smp ? s_mix_smp : s_mix_sgd;
    const uint32_t len = smp ? s_mix_smp_len : s_mix_sgd_len;
    for (uint32_t i = 0; i < n; ++i) {
        if (lba + i < first || (lba + i - first) * RES_SECTOR >= len) continue;
        const uint32_t at = (lba + i - first) * RES_SECTOR, m = len - at < RES_SECTOR ? len - at : RES_SECTOR;
        memcpy(buf + i * RES_SECTOR, from + at, m);
        memset(buf + i * RES_SECTOR + m, 0, RES_SECTOR - m);
    }
}

static int resload_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    sounds_load(cpu->gpr[4] & 0xFFFFu);
    if ((cpu->gpr[4] & 0xFFFFu) != RES_PACK) return 0;
    free(s_short);
    s_short = NULL;
    s_short_level = 0;
    const uint32_t index_size = psx_mod_read_word(RES_INDEX_PTR) + 8u * RES_PACK + 4u;
    if (s_index_size) psx_mod_write_word(index_size, s_index_size);   /* the original */
    const uint32_t level = psx_mod_read_word(LEVEL_VAR) + 1u;
    if (!s_levels_on || !s_loading_on || !s_folder[0] || level < 1u || level > LEVELS ||
        psx_mod_read_half(LEVEL_TABLE) != RES_LEVEL1 || !load_originals())
        return 0;
    if (!s_texts_written) {
        write_texts();
        s_texts_written = 1;
    }
    uint32_t lo, hi, k, off, len, size = 0;
    char label[96];
    wec_region(&lo, &hi);
    if (lo >= hi || lo < 8u || hi > s_pack_orig_size) return 0;
    uint8_t* wec = level_bytes(level, &size, label, sizeof label);
    const uint8_t* bytes = wec;
    if (!wec) {
        if (!find_level(RES_LEVEL1 + level - 1u, &k, &off, &len)) return 0;
        bytes = s_pack_orig + off;
        size = len;
        snprintf(label, sizeof label, "the original");
    }
    s_short_len = lo + size;
    s_short = (uint8_t*)malloc(s_short_len);
    if (!s_short) { free(wec); return 0; }
    memcpy(s_short, s_pack_orig, lo);
    memcpy(s_short + lo, bytes, size);
    uint32_t payload = s_short_len - 8u, sum = 0;
    for (uint32_t i = 8; i < s_short_len; ++i) sum += s_short[i];
    memcpy(s_short, &payload, 4);
    memcpy(s_short + 4, &sum, 4);
    free(wec);
    s_short_level = level;
    s_short_wec = size;
    /* the size the game allocates and reads */
    if (!s_index_size) s_index_size = psx_mod_read_word(index_size);
    psx_mod_write_word(index_size, s_short_len);
    fprintf(stdout, "TOMJERRY LEVELS: level %u from %s (%u bytes), pack %u bytes\n", level, label,
            size, s_short_len);
    fflush(stdout);
    return 0;
}

/* sectors of the pack, read from the short pack */
static void short_pack_overlay(uint32_t lba, uint32_t n, uint8_t* buf) {
    if (!s_short) return;
    const uint32_t first = s_res_lba + s_entry_off[RES_PACK];
    for (uint32_t i = 0; i < n; ++i) {
        if (lba + i < first) continue;
        const uint32_t at = (lba + i - first) * RES_SECTOR;
        if (at >= s_short_len) continue;
        const uint32_t m = s_short_len - at < RES_SECTOR ? s_short_len - at : RES_SECTOR;
        memcpy(buf + i * RES_SECTOR, s_short + at, m);
        memset(buf + i * RES_SECTOR + m, 0, RES_SECTOR - m);
    }
}

/* ---- Items (weapons and the rest) ------------------------------------------
 *
 * What lies about in each room is not in the level file: GAME.OVL has one
 * table a level (pointers at 0x80068958, the tables themselves 0x8006851C up
 * to it), 3 bytes an entry {s8 room kind 0-14, s8 item type, u8 most at a
 * time}, -1 ends it. Entering a room, the game (0x8004FBFC) puts the room's
 * items, in table order, on the floor grid's item spots (cells with flag
 * 0x0004) while fewer than "most" of that type are about.
 *
 * Written as RESOURCE/LEVELS/LEVELn/ITEMS.txt and read back at every level
 * start (only one level is played at a time, so its table is written over the
 * area of all 15). Feature "random-items": every start gives each entry a
 * random item type from those the game's tables use. */

#define ITEM_PTRS   0x80068958u
#define ITEM_AREA   0x8006851Cu   /* first table; all 15 up to ITEM_PTRS */
#define ITEM_MAX    ((ITEM_PTRS - ITEM_AREA) / 3u - 1u)

static int s_random_items_on;
static uint32_t s_rng = 0x2545F491u;

static uint32_t rng_next(void) {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

/* the level's table in the overlay file; returns the entry count */
static int items_orig(uint32_t level, const uint8_t** out) {
    uint32_t p;
    memcpy(&p, s_ovl + ITEM_PTRS - GAME_OVL_BASE + 4u * (level - 1u), 4);
    if (p < ITEM_AREA || p >= ITEM_PTRS) return -1;
    const uint8_t* t = s_ovl + (p - GAME_OVL_BASE);
    int n = 0;
    while (t + 3 * n < s_ovl + (ITEM_PTRS - GAME_OVL_BASE) && t[3 * n] != 0xFFu) ++n;
    *out = t;
    return n;
}

static void items_write_text(uint32_t level) {
    char path[1200];
    if (own_level(level)) return;
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/LEVEL%u/ITEMS.txt", s_folder, level);
    FILE* f = fopen(path, "rb");
    if (f) { fclose(f); return; }
    const uint8_t* t;
    const int n = items_orig(level, &t);
    if (n < 0 || !(f = fopen(path, "wb"))) return;
    fprintf(f,
            "# Tom and Jerry in House Trap - what lies about in the rooms of LEVEL%u\n"
            "# (weapons and the rest). Read back at every start of the level\n"
            "# (plugins/tomjerry_disc_files.c). Delete the file to get the original.\n"
            "#\n"
            "# item ROOM TYPE [MOST]\n"
            "#   ROOM  the room kind, as \"room\" in LEVEL%u.txt (0-14)\n"
            "#   TYPE  the item (1-73); by the look of their models (names guessed):\n"
            "#     1 banana        2 cake          3 ball          4 jelly\n"
            "#     5 blocks        7 tacks         9 broom        10 spatula\n"
            "#    11 umbrella     12 baseball bat 13 ice lolly    14 fish\n"
            "#    15 vase         16 mallet       17 iron         18 rolling pin\n"
            "#    19 stick        20 shovel       21 anvil        22 mousetrap\n"
            "#    24 papers       26 pencil       27 book         28 bomb\n"
            "#    30 present      31 hammer       32 sledgehammer 33 sword\n"
            "#    34 spring       35 screwdriver  36 alarm clock  37 racket\n"
            "#    38 plunger      39 apple        40 baby rattle  41 golf club\n"
            "#    42 roller skate 43 butter       44 brush        45 fly swatter\n"
            "#    47 branch       48 oil slick    50 toy hammer   51 beach ball\n"
            "#    68 cheese       69 ladle        71 toy block    72 firecrackers\n"
            "#    73 milk bottle\n"
            "#    70 level special (several at a time)\n"
            "#   MOST  how many of that type at a time (default 1)\n"
            "# Entering a room, its items go on the floor grid's item spots (cells\n"
            "# with flag 0004, not 8004), in this order, one a spot.\n\n",
            level, level);
    for (int i = 0; i < n; ++i)
        fprintf(f, "item %d %d %u\n", (int8_t)t[3 * i], (int8_t)t[3 * i + 1], t[3 * i + 2]);
    fclose(f);
}

/* ITEMS.txt -> table bytes (3 an entry, no terminator); -1 on a bad line */
static int items_read_text(uint32_t level, uint8_t* out, int cap) {
    char path[1200];
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/ITEMS.txt", s_folder, level_dir(level));
    char* text = NULL;
    size_t size = 0;
    if (!read_file(path, &text, &size)) return -1;
    int n = 0, line = 0, ok = 1;
    for (char* p = text; *p && ok;) {
        char* e = strchr(p, '\n');
        if (e) *e = 0;
        ++line;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p && *p != '#' && *p != '\r') {
            int room, type, most = 1;
            const int got = sscanf(p, "item %d %d %d", &room, &type, &most);
            if (got < 2 || room < 0 || room > 14 || type < 0 || type > 127 || most < 1 ||
                most > 255 || n >= cap) {
                fprintf(stdout, "TOMJERRY ITEMS: ITEMS.txt of level %u not used (line %d)\n",
                        level, line);
                ok = 0;
            } else {
                out[3 * n] = (uint8_t)room;
                out[3 * n + 1] = (uint8_t)type;
                out[3 * n + 2] = (uint8_t)most;
                ++n;
            }
        }
        p = e ? e + 1 : p + strlen(p);
    }
    free(text);
    return ok ? n : -1;
}

/* At the level selector: the original tables back, then this level's. */
static void items_apply(uint32_t level) {
    const uint32_t area = ITEM_PTRS - ITEM_AREA;
    ram_write(ITEM_AREA, s_ovl + (ITEM_AREA - GAME_OVL_BASE), area + 4u * LEVELS);
    items_write_text(level);
    static uint8_t t[3 * 400];
    int n = items_read_text(level, t, (int)ITEM_MAX);
    const uint8_t* orig;
    const int n_orig = items_orig(level, &orig);
    if (n < 0) {
        if (n_orig < 0) return;
        memcpy(t, orig, 3u * (uint32_t)n_orig);
        n = n_orig;
    }
    int changed = n != n_orig || memcmp(t, orig, 3u * (uint32_t)n) != 0;
    if (s_random_items_on) {
        /* the item types the game's tables use, but the level's special 70 */
        uint8_t pool[128];
        int np = 0;
        for (uint32_t l = 1; l <= LEVELS; ++l) {
            const uint8_t* o;
            const int c = items_orig(l, &o);
            for (int i = 0; i < c; ++i) {
                const uint8_t ty = o[3 * i + 1];
                int seen = ty == 70u;
                for (int j = 0; j < np && !seen; ++j) seen = pool[j] == ty;
                if (!seen && np < 128) pool[np++] = ty;
            }
        }
        if (!tj_online_playing()) s_rng ^= (uint32_t)time(NULL) * 2654435761u;   /* online: the host's, sent at the start */
        for (int i = 0; i < n && np; ++i)
            if (t[3 * i + 1] != 70u) t[3 * i + 1] = pool[rng_next() % (uint32_t)np];
        changed = 1;
    }
    if (!changed) return;
    t[3 * n] = 0xFFu;
    ram_write(ITEM_AREA, t, 3u * (uint32_t)n + 1u);
    psx_mod_write_word(ITEM_PTRS + 4u * (level - 1u), ITEM_AREA);
    fprintf(stdout, "TOMJERRY ITEMS: level %u, %d items%s\n", level, n,
            s_random_items_on ? " (random types)" : " from ITEMS.txt");
    fflush(stdout);
}

/* ---- where the two start ----------------------------------------------------
 * The game puts both in room kind 2 (0x80041484): Jerry always at x -400, Tom
 * at 200, or at one of the room's doors when the CPU plays him. A level's
 * PIECES.txt can say where instead, as many places as it likes:
 *   start jerry ROOM X Z        (ROOM: the room's kind)
 *   start tom ROOM X Z
 * Each match takes one for each, Tom's in Jerry's room or the next one. The room is the byte
 * +692 the game reads back after making the character (0x800418A0), so it goes
 * in before; the place goes in once both are there (0x8004DD30). */
#define FN_MAKE_ACTOR 0x800418A0u   /* (actor, kind) */
#define FN_BOTH_MADE  0x8004DD30u
#define ACTOR_JERRY   0x8006CA28u
#define ACTOR_TOM     0x8006CE50u
#define VBLANK_COUNT  0x800332CCu
#define MAX_STARTS 32
typedef struct { int room, x, z; } Start;
static Start s_start[2][MAX_STARTS];
static int s_nstart[2], s_start_at[2] = {-1, -1};

static void starts_load(const char* level) {
    char path[1200], line[1024], who[8];
    s_nstart[0] = s_nstart[1] = 0;
    s_start_at[0] = s_start_at[1] = -1;
    snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/PIECES.txt", s_folder, level);
    FILE* f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        Start t;
        if (sscanf(line, " start %7s %d %d %d", who, &t.room, &t.x, &t.z) != 4) continue;
        const int i = !strcmp(who, "jerry") ? 0 : !strcmp(who, "tom") ? 1 : -1;
        if (i >= 0 && t.room >= 0 && t.room <= 14 && s_nstart[i] < MAX_STARTS) s_start[i][s_nstart[i]++] = t;
    }
    fclose(f);
}

/* the rooms (bits: their kinds) one door away from a room, from the level in
 * memory: u32 offsets of the rooms, then each room's grid */
static uint32_t next_rooms(int kind) {
    const uint32_t lv = psx_mod_read_word(0x8006B0FCu);
    if (lv < 0x80010000u || lv >= tj_ram_end()) return 0;
    const uint32_t n = psx_mod_read_word(lv) / 4u;
    uint32_t out = 0;
    for (uint32_t i = 0; i < n && i < 15u; ++i) {
        const uint32_t rm = lv + psx_mod_read_word(lv + 4u * i);
        if (rm >= tj_ram_end() || psx_mod_read_byte(rm + 5u) != (uint8_t)kind) continue;
        const uint32_t cells = (uint32_t)psx_mod_read_half(rm) * psx_mod_read_half(rm + 2u);
        for (uint32_t c = 0; c < cells && c < 4096u; ++c) {
            const uint32_t cell = rm + psx_mod_read_half(rm + 6u) + 8u * c;
            if ((psx_mod_read_half(cell) & 0x7Fu) != 1u) continue;
            const uint32_t to = psx_mod_read_half(cell + psx_mod_read_half(cell + 4u));
            if (to < n) out |= 1u << (psx_mod_read_byte(lv + psx_mod_read_word(lv + 4u * to) + 5u) & 31u);
        }
        break;
    }
    return out;
}

static int make_actor_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t actor = cpu->gpr[4];
    if (actor == ACTOR_JERRY) {
        /* both are drawn here, from the game's own clock: two machines playing
         * together draw the same */
        uint32_t r = psx_mod_read_word(VBLANK_COUNT) * 0x9E3779B1u;
        r ^= r >> 15;
        s_start_at[0] = s_nstart[0] ? (int)(r % (uint32_t)s_nstart[0]) : -1;
        r = (r * 0x85EBCA77u) ^ (r >> 13);
        s_start_at[1] = s_nstart[1] ? (int)(r % (uint32_t)s_nstart[1]) : -1;
        const Start* j = s_start_at[0] >= 0 ? &s_start[0][s_start_at[0]] : NULL;
        const uint32_t next = j ? next_rooms(j->room) : 0;
        /* Tom: in Jerry's room but not beside him, or in the next one; if the
         * level has none there, wherever the draw said */
        for (int k = 0; j && k < s_nstart[1]; ++k) {
            const int at = (s_start_at[1] + k) % s_nstart[1];
            const Start* t = &s_start[1][at];
            const int dx = t->x - j->x, dz = t->z - j->z;
            if (t->room == j->room ? dx * dx + dz * dz > 500 * 500 : (int)(next >> t->room & 1u)) { s_start_at[1] = at; break; }
        }
    }
    const int i = actor == ACTOR_JERRY ? 0 : actor == ACTOR_TOM ? 1 : -1;
    if (i >= 0 && s_start_at[i] >= 0)
        psx_mod_write_byte(actor + 692u, (uint8_t)s_start[i][s_start_at[i]].room);
    return 0;
}

static int both_made_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (tj_ready_wait(cpu)) return 1;
    for (int i = 0; i < 2; ++i) {
        if (s_start_at[i] < 0) continue;
        const uint32_t actor = i ? ACTOR_TOM : ACTOR_JERRY;
        const Start* t = &s_start[i][s_start_at[i]];
        psx_mod_write_half(actor, (uint16_t)(int16_t)t->x);
        psx_mod_write_half(actor + 4u, (uint16_t)(int16_t)t->z);
        fprintf(stdout, "TOMJERRY START: %s in room %d at %d %d\n", i ? "Tom" : "Jerry", t->room, t->x, t->z);
    }
    fflush(stdout);
    return 0;
}

static int select_level_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t level = cpu->gpr[4] & 0xFFFFu;
    tj_models_level();
    /* the level's free pieces (walls, floors...): drawn by the native renderer */
    if (s_folder[0] && level >= 1u && level <= LEVELS) {
        tj_pieces_load(s_folder, level_dir(level));
        starts_load(level_dir(level));
    }
    if (!s_levels_on || !s_folder[0] || level < 1u || level > LEVELS) return 0;
    const uint32_t pack = psx_mod_read_word(PACK_PTR);
    if (pack < 0x80010000u || pack >= tj_ram_end() ||
        psx_mod_read_half(LEVEL_TABLE) != RES_LEVEL1 || !load_originals())
        return 0;
    items_apply(level);
    uint32_t k, off, len, lo, hi;
    wec_region(&lo, &hi);
    const uint32_t res = psx_mod_read_half(LEVEL_TABLE + 2u * (level - 1u));
    if (!find_level(res, &k, &off, &len)) return 0;
    if (s_short && psx_mod_read_word(pack) == s_short_len - 8u) {
        /* the short pack: every level's entry at the one level it has */
        if (s_short_level != level)
            fprintf(stdout, "TOMJERRY LEVELS: pack built for level %u, level %u selected\n",
                    s_short_level, level);
        for (uint32_t l = 0; l < LEVELS; ++l) {
            uint32_t lk, loff, llen;
            if (find_level(RES_LEVEL1 + l, &lk, &loff, &llen)) ram_table_entry(lk, lo, s_short_wec);
        }
        s_dirty_lo = s_dirty_hi = 0;
        return 0;
    }
    /* the original pack (instant loading off): the level written over it in RAM */
    for (uint32_t l = 0; l < LEVELS; ++l) {
        uint32_t lk, loff, llen;
        if (find_level(RES_LEVEL1 + l, &lk, &loff, &llen)) ram_table_entry(lk, loff, llen);
    }
    if (s_dirty_hi > s_dirty_lo) {
        ram_write(pack + s_dirty_lo, s_pack_orig + s_dirty_lo, s_dirty_hi - s_dirty_lo);
        s_dirty_lo = s_dirty_hi = 0;
    }
    if (!s_texts_written) {
        write_texts();
        s_texts_written = 1;
    }
    char label[96];
    uint32_t size = 0;
    uint8_t* wec = level_bytes(level, &size, label, sizeof label);
    if (!wec) return 0;
    uint32_t at = off;
    if (size > len) {
        at = lo;   /* over the levels not played now */
        if (hi < lo || size > hi - lo) {
            fprintf(stdout, "TOMJERRY LEVELS: %s too large (%u bytes, room for %u)\n", label, size,
                    hi - lo);
            free(wec);
            return 0;
        }
    }
    ram_write(pack + at, wec, size);
    ram_table_entry(k, at, size);
    s_dirty_lo = at;
    s_dirty_hi = at + size;
    fprintf(stdout, "TOMJERRY LEVELS: level %u played from %s (%u bytes)\n", level, label, size);
    fflush(stdout);
    free(wec);
    return 0;   /* the selector runs and copies the level out of the pack */
}

static void levels_activate(void) {
    if (!s_levels_on) { tj_state_add_more(&s_dirty_lo, sizeof s_dirty_lo); tj_state_add_more(&s_dirty_hi, sizeof s_dirty_hi); }
    s_levels_on = 1;
}
static void random_items_activate(void) {
    if (!s_random_items_on) tj_state_add_more(&s_rng, sizeof s_rng);
    s_random_items_on = 1;
    fprintf(stdout, "TOMJERRY: random items\n");
}
static void open_house_activate(void) {
    s_open_on = 1;
    fprintf(stdout, "TOMJERRY: every door open\n");
}
static void allrooms_activate(void) {
    s_allrooms_on = 1;
    fprintf(stdout, "TOMJERRY: ALLROOMS is level 1\n");
}

static uint32_t bcd(uint8_t v) { return (uint32_t)(v >> 4) * 10u + (v & 15u); }

static int control_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t com = cpu->gpr[4] & 0xFFu, param = cpu->gpr[5];
    if (com == 0x02u && param) {
        const uint32_t msf = bcd(psx_mod_read_byte(param)) * 4500u +
                             bcd(psx_mod_read_byte(param + 1u)) * 75u +
                             bcd(psx_mod_read_byte(param + 2u));
        s_pos = msf >= 150u ? msf - 150u : 0u;
        s_pos_valid = msf >= 150u;
        if (s_pos_valid && s_ready) note_load(s_pos, 1u);
    } else if (com == 0x06u || com == 0x1Bu || com == 0x15u || com == 0x16u) {
        /* the drive reads or seeks itself: our position is no longer its */
        s_pos_valid = 0;
    }
    s_read_done = 0;
    return 0;   /* the library sends the command as usual */
}

static int read_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t n = cpu->gpr[4], buf = cpu->gpr[5], mode = cpu->gpr[6];
    s_read_done = 0;
    if (!s_pos_valid || !n || n > 1024u || (mode & 0x30u) || (buf & 3u) ||
        !data_range(s_pos, n))
        return 0;   /* the drive */
    const uint32_t bytes = n * RES_SECTOR;
    if (bytes > s_buf_cap) {
        uint8_t* b = (uint8_t*)realloc(s_buf, bytes);
        if (!b) return 0;
        s_buf = b;
        s_buf_cap = bytes;
    }
    if (!psx_mod_read_cd_sectors(s_pos, n, s_buf) ||
        (short_pack_overlay(s_pos, n, s_buf), sounds_overlay(s_pos, n, s_buf), 0) ||
        !psx_mod_dma_write_ram(buf, s_buf, bytes, (int)s_pos)) {
        fprintf(stdout, "TOMJERRY LOADING: read of %u sectors at LBA %u left to the drive\n",
                n, s_pos);
        s_pos_valid = 0;
        return 0;
    }
    note_load(s_pos, n);
    s_pos += n;
    s_read_done = 1;
    cpu->gpr[2] = 1u;
    return 1;
}

static int sync_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_read_done) return 0;
    if (cpu->gpr[5]) psx_mod_write_byte(cpu->gpr[5], STAT_IDLE);
    cpu->gpr[2] = 0u;
    return 1;
}

static void loading_activate(void) {
    if (!s_loading_on) { tj_state_add_more(&s_pos, sizeof s_pos); tj_state_add_more(&s_pos_valid, sizeof s_pos_valid); tj_state_add_more(&s_read_done, sizeof s_read_done); }
    s_ready = 0;
    s_pos_valid = 0;
    s_read_done = 0;
    s_loading_on = 1;
    fprintf(stdout, "TOMJERRY INSTANT LOADING ACTIVATED\n");
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_disc_files_plugin) {
    psx_mod_set_disc_split_hook(split_resource);
    psx_mod_set_disc_folder_hook(disc_folder);
    (void)psx_mod_register_activation_plugin("tomjerry.levels", levels_activate);
    (void)psx_mod_register_function_filter_plugin("tomjerry.levels", FN_SELECT_LEVEL, select_level_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.levels", FN_RESLOAD, resload_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.levels", FN_MAKE_ACTOR, make_actor_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.levels", FN_BOTH_MADE, both_made_filter);
    (void)psx_mod_register_activation_plugin("tomjerry.allrooms", allrooms_activate);
    (void)psx_mod_register_activation_plugin("tomjerry.openhouse", open_house_activate);
    (void)psx_mod_register_activation_plugin("tomjerry.randomitems", random_items_activate);
    (void)psx_mod_register_activation_plugin("tomjerry.files", loading_activate);
    (void)psx_mod_register_function_filter_plugin("tomjerry.files", FN_CONTROL, control_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.files", FN_READ, read_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.files", FN_SYNC, sync_filter);
}
