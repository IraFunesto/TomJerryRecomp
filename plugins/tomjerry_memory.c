/*
 * Tom and Jerry in House Trap -- no PS1 memory limit (feature big-memory).
 *
 * The game keeps every level's models, the level pack and its own buffers in
 * one heap: the Psy-Q start-up code (0x80013858) puts it right after the
 * program (0x8007C760) and ends it below the stack at the top of the 2 MB of
 * RAM, about 1.5 MB. Bigger levels (more furniture, more rooms, open-house)
 * ran out of it: malloc returned NULL and the copy that followed wrote over
 * the BIOS vectors.
 *
 * Here the emulated machine gets 8 MB of RAM, as the PS1 development kits
 * had (the framework's expanded map). The upper 6 MB:
 *
 *   0x80200000-0x806D0000  the game's heap (4.8 MB)
 *   0x80700000             the per-object model slot table, 4096 objects
 *   0x80708000             catalogue entries of models the game lacks
 *   0x80709000-0x807C0000  their model data
 *   0x807C0000-0x80800000  draw packets of the rooms seen through doorways
 *                          (tomjerry_native.c), a half for each frame buffer
 *
 *   0x806F8000-0x80700000  the vertices of the model being drawn, 4 + 2 bytes
 *                          each: the game's own room for them (0x80032820)
 *                          ends at 450, a big room of one's own has 600
 *                          (manifest patches, read only by the game's own
 *                          drawing: native renderer off)
 *
 * The stack and the program stay where they were; the old heap area is
 * simply left unused. Addresses up to 0x80800000 still fit the 24 bits of
 * the GPU's packet links, so display lists built in the heap keep working.
 *
 * Heap: set up once at boot: 0x800126c8 calls the allocator's init
 * 0x800142e8, which reads the start and size the start-up code stored at
 * 0x8002A8D4 / 0x8002A8D8. The filter writes the new ones just before.
 *
 * Objects: GAME.OVL's per-object model slot table (0x8006B890, 239 x 8 bytes,
 * right before another table) moves to SLOT_TABLE with room for 4096: the
 * manifest patches of feature big-memory (made by tools/res/slotpatch.py).
 *
 * Models: a level names its models; GAME.OVL 0x80040254 turns the name into
 * the index of "GRAPHICS\GAME\NAME.S3D" among the 239 resources, 0x80040378
 * finds that index in the model catalogue (0x800657C8, 12-byte entries
 * {s16 class, s16 resource, u32 offset in the level pack, u32 size}); a
 * missing name stops the game (break). Three models on the disc have no
 * entry (FIRE01, HEARTH, PIANO) and new ones have no resource. Here a name
 * the game cannot place but that has a file tj_data/RESOURCE/GRAPHICS/GAME/
 * NAME.S3D is loaded into the 8 MB RAM and given an entry of its own: an
 * index from CUSTOM_INDEX on, class CUSTOM_CLASS (unused by the game, with
 * the behaviour flags of ordinary furniture: 0x8004 in the per-class table
 * 0x80068200), offset = data - level pack.
 */
#include "cpu_state.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEAP_INIT    0x800142E8u
#define HEAP_BASE    0x8002A8D4u
#define HEAP_SIZE    0x8002A8D8u
#define BIG_BASE     0x80200000u
#define BIG_END      0x806D0000u     /* after it 128 KB of the costumes (tomjerry_cast.c), 64 of tomjerry_four.c */
#define SLOT_TABLE   0x80700000u
#define SLOTS        4096
#define CUSTOM_ENTRY 0x80708000u
#define CUSTOM_DATA  0x80709000u
#define CUSTOM_END   0x807B8000u     /* then 32 KB of the kennel's (tomjerry_kennel.c) */
#define CUSTOM_MAX   256
#define CUSTOM_INDEX 0x7000u
#define CUSTOM_CLASS 146
#define SHELL_CLASS  115    /* the hall's: a room (class flags 0x200). Models named VL_... or RM_... are rooms */

#define FN_MODEL_INDEX 0x80040254u   /* a0 = name -> resource index */
#define FN_MODEL_ENTRY 0x80040378u   /* a0 = resource index -> catalogue entry */
#define RES_NAMES      0x8002A4FCu   /* 239 pointers to resource names */
#define RES_COUNT      239u
#define CATALOGUE      0x800657C8u
#define LEVEL_PACK     0x8006B0F4u   /* pointer to the level pack */

static int s_big;

int tj_big_memory(void) { return s_big; }
/* end of the guest RAM the game can use: other plugins check pointers with it */
uint32_t tj_ram_end(void) { return s_big ? 0x80800000u : 0x80200000u; }
const char* tj_data_folder(void); /* tomjerry_disc_files.c */
const char* tj_level_folder(void);

/* ---- models the game has no entry for ------------------------------------ */
static struct { char name[32]; uint32_t data, size; } s_custom[CUSTOM_MAX];
static int s_ncustom;
static uint32_t s_custom_top = CUSTOM_DATA;

/* a level starts: the models of the one before are no longer used (the game
 * copies them into its heap), and this one's may have the same names */
void tj_models_level(void) {
    s_ncustom = 0;
    s_custom_top = CUSTOM_DATA;
}

static void read_name(uint32_t at, char* out, size_t cap) {
    size_t k = 0;
    for (; k + 1 < cap; ++k) {
        const char c = (char)psx_mod_read_byte(at + (uint32_t)k);
        if (!c) break;
        out[k] = (char)toupper((unsigned char)c);
    }
    out[k] = 0;
}

/* the game's own lookup succeeds: a resource with this name and an entry */
static int game_has_model(const char* name) {
    char want[64], got[64];
    snprintf(want, sizeof want, "GRAPHICS\\GAME\\%s.S3D", name);
    for (uint32_t i = 0; i < RES_COUNT; ++i) {
        read_name(psx_mod_read_word(RES_NAMES + 4u * i), got, sizeof got);
        if (strcmp(got, want)) continue;
        for (uint32_t e = CATALOGUE; (int16_t)psx_mod_read_half(e) != -1; e += 12u)
            if (psx_mod_read_half(e + 2u) == i) return 1;
        return 0;
    }
    return 0;
}

/* The other game on this engine (Tiny Toon Adventures: Plucky's Big Adventure):
 * its models, brought in by the editor, carry bit 15 in their palettes and take
 * their textures from TINYTOON.RAW (video memory x 512-1023, y 0-511). */
static void load_bank(void) {
    static int s_done;
    if (s_done) return;
    s_done = 1;
    char path[1200];
    snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/TINYTOON.RAW", tj_data_folder());
    FILE* f = fopen(path, "rb");
    if (!f) return;
    uint16_t* px = (uint16_t*)calloc(1024u * 512u, 2);
    int ok = px != NULL;
    for (int y = 0; ok && y < 512; ++y) ok = fread(px + 1024 * y + 512, 2, 512, f) == 512;
    fclose(f);
    ok = ok && psx_mod_define_texture_bank(1, 1024, 512, px);
    free(px);
    fprintf(stdout, "TOMJERRY MODELS: second texture memory %s\n", ok ? "loaded" : "not valid");
}

/* The game's drawing routines (0x800776E0, 0x80077ED8) take a model's vertices
 * three at a time and stop when the count left is exactly 0: with a number of
 * them that is not a multiple of 3 (all of the disc's are) they never stop and
 * write over the memory, while the level loads. The native renderer replaces
 * them, so this only showed with it off. The last vertex is repeated. */
static uint8_t* whole_threes(uint8_t* b, long* n) {
    uint32_t off[7];
    if (*n < 40) return b;
    memcpy(off, b + 4, sizeof off);
    const uint32_t v = off[0];
    if (v < 32u || v + 8u > (uint32_t)*n || memcmp(b + v, "VERT", 4)) return b;
    uint16_t count;
    memcpy(&count, b + v + 4, 2);
    const uint32_t more = (3u - count % 3u) % 3u, end = v + 8u + 8u * count;
    if (!more || !count || end > (uint32_t)*n) return b;
    uint8_t* w = (uint8_t*)malloc((size_t)*n + 8u * more + 4u);
    if (!w) return b;
    memcpy(w, b, end);
    for (uint32_t i = 0; i < more; ++i) memcpy(w + end + 8u * i, b + end - 8u, 8);
    memcpy(w + end + 8u * more, b + end, (size_t)*n - end);
    for (int i = 1; i < 7; ++i) if (off[i] >= end) off[i] += 8u * more;
    memcpy(w + 4, off, sizeof off);
    count = (uint16_t)(count + more);
    memcpy(w + v + 4, &count, 2);
    *n += (long)(8u * more);
    free(b);
    return w;
}

/* A polygon's drawing command is the high byte of its texture page. A triangle
 * marked as a four-sided one (or the reverse) sends a packet of the wrong
 * length: the video chip then takes coordinates for commands and the game
 * stops. The native renderer counts the corners itself. */
static void right_commands(uint8_t* b, long n) {
    uint32_t off[7];
    if (n < 40) return;
    memcpy(off, b + 4, sizeof off);
    for (int k = 1; k < 7; ++k) {
        if (off[k] < 32u || off[k] + 8u > (uint32_t)n) continue;
        const uint8_t* tag = b + off[k];
        const int tri = !memcmp(tag, "FT3", 3) || !memcmp(tag, "GT3", 3);
        if (!tri && memcmp(tag, "FT4", 3) && memcmp(tag, "GT4", 3)) continue;
        const uint32_t size = tri ? 16u : 20u;
        uint16_t count;
        memcpy(&count, tag + 4, 2);
        for (uint32_t i = 0, p = off[k] + 8u; i < count && p + size <= (uint32_t)n; ++i, p += size)
            b[p + 15u] = (uint8_t)(tri ? b[p + 15u] & ~8u : b[p + 15u] | 8u);
    }
}

static int load_custom(const char* name) {
    if (s_ncustom == CUSTOM_MAX || !tj_data_folder()[0]) return -1;
    char path[1200];
    FILE* f = NULL;
    if (tj_level_folder()[0]) {          /* the level's own, in its folder */
        snprintf(path, sizeof path, "%s/RESOURCE/LEVELS/%s/%s.S3D", tj_data_folder(), tj_level_folder(), name);
        f = fopen(path, "rb");
    }
    if (!f) {
        snprintf(path, sizeof path, "%s/RESOURCE/GRAPHICS/GAME/%s.S3D", tj_data_folder(), name);
        f = fopen(path, "rb");
    }
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* b = n > 0 ? (uint8_t*)malloc((size_t)n + 4) : NULL;
    const int ok = b && fread(b, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    if (ok) {
        b = whole_threes(b, &n);
        right_commands(b, n);
    }
    if (!ok || s_custom_top + (uint32_t)n > CUSTOM_END) {
        free(b);
        fprintf(stdout, "TOMJERRY MODELS: %s does not fit (%ld bytes)\n", name, n);
        return -1;
    }
    memset(b + n, 0, 4);
    for (long i = 0; i < n; i += 4) {
        uint32_t w;
        memcpy(&w, b + i, 4);
        psx_mod_write_word(s_custom_top + (uint32_t)i, w);
    }
    free(b);
    load_bank();
    const int k = s_ncustom++;
    snprintf(s_custom[k].name, sizeof s_custom[k].name, "%s", name);
    s_custom[k].data = s_custom_top;
    s_custom[k].size = (uint32_t)n;
    s_custom_top += ((uint32_t)n + 3u) & ~3u;
    fprintf(stdout, "TOMJERRY MODELS: %s loaded from the folder (%ld bytes)\n", name, n);
    return k;
}

static int model_index_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (!s_big) return 0;
    char name[32];
    read_name(cpu->gpr[4], name, sizeof name);
    int k = -1;
    for (int i = 0; i < s_ncustom && k < 0; ++i)
        if (!strcmp(s_custom[i].name, name)) k = i;
    if (k < 0) {
        if (game_has_model(name)) return 0;
        k = load_custom(name);
        if (k < 0) return 0; /* the game's own message and stop */
    }
    cpu->gpr[2] = CUSTOM_INDEX + (uint32_t)k;
    return 1;
}

/* things one walks past or over: a class no model of the game has, with the
 * flags of its drainpipes (0x4: not in the way of sight) and no contact (contact_filter in
 * tomjerry_native.c). Models named NB_..., and these of Tiny Toon */
#define PASS_CLASS 148
static int custom_class(const char* nm) {
    static const char* const k_pass[] = {"LADDER", "POSTER", "NTICEBD", "DOOR", "LASER", "COURT", "TOWEL", "LABCOAT", "BLKBRD02",
                                         "TOFHAM", "EYE", "WHIZ", "STEAM", "MSHOLE", "RIG", "BKDROP", "MIRROR2", "MENU1", "FIREEX2", "BELL1"};
    if (!strncmp(nm, "VL_", 3) || !strncmp(nm, "RM_", 3)) return SHELL_CLASS;
    if (!strncmp(nm, "NB_", 3)) return PASS_CLASS;
    if (!strncmp(nm, "TT_", 3))
        for (size_t i = 0; i < sizeof k_pass / sizeof *k_pass; ++i)
            if (!strncmp(nm + 3, k_pass[i], strlen(k_pass[i]))) return PASS_CLASS;
    return CUSTOM_CLASS;
}

static int model_entry_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t idx = cpu->gpr[4] & 0xFFFFu;
    if (!s_big || idx < CUSTOM_INDEX || idx >= CUSTOM_INDEX + (uint32_t)s_ncustom) return 0;
    const int k = (int)(idx - CUSTOM_INDEX);
    const uint32_t e = CUSTOM_ENTRY + 12u * (uint32_t)k;
    psx_mod_write_half(e, (uint16_t)custom_class(s_custom[k].name));
    psx_mod_write_half(e + 2u, (uint16_t)idx);
    psx_mod_write_word(e + 4u, s_custom[k].data - psx_mod_read_word(LEVEL_PACK));
    psx_mod_write_word(e + 8u, s_custom[k].size);
    cpu->gpr[2] = e;
    return 1;
}

/* ---- heap ------------------------------------------------------------------ */
static int heap_filter(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    if (!s_big) return 0;
    psx_mod_write_word(HEAP_BASE, BIG_BASE);
    psx_mod_write_word(HEAP_SIZE, BIG_END - BIG_BASE);
    s_ncustom = 0; /* a new boot: the RAM above is empty again */
    s_custom_top = CUSTOM_DATA;
    fprintf(stdout, "TOMJERRY: game heap moved to 8 MB RAM, %u KB, %d object slots\n", (BIG_END - BIG_BASE) / 1024u, SLOTS);
    return 0;
}

extern int tj_level_slots; /* tomjerry_levels.c */

void tj_four_activate(void);        /* tomjerry_four.c, on the same id */
static void big_memory_activate(void) {
    tj_four_activate();
    s_big = psx_mod_set_main_ram_8mb(1);
    if (s_big) tj_level_slots = SLOTS;
    tj_state_add_more(&s_ncustom, sizeof s_ncustom);
    tj_state_add_more(&s_custom_top, sizeof s_custom_top);
    tj_state_add_more(s_custom, sizeof s_custom);
}

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_memory_plugin) {
    (void)psx_mod_register_activation_plugin("tomjerry.bigmemory", big_memory_activate);
    (void)psx_mod_register_function_filter_plugin("tomjerry.bigmemory", HEAP_INIT, heap_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.bigmemory", FN_MODEL_INDEX, model_index_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.bigmemory", FN_MODEL_ENTRY, model_entry_filter);
}
