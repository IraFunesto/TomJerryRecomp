/* Included before every plugin of this folder (CMakeLists.txt): the guest's
 * main memory read in place. The framework's accessors decode the address and
 * look at the debugging hooks at every call, and the room and character
 * drawing reads some hundred thousand values a second. Same values; whatever
 * is not main memory still goes through the accessor. */
#ifndef TOMJERRY_FAST_H
#define TOMJERRY_FAST_H
#include "mod_plugins.h"
#include <stdint.h>
#include <string.h>
extern uint8_t* g_psx_ram;
extern uint32_t g_psx_ram_mask;

static inline uint32_t tj_read_word(uint32_t a) {
    if ((a & 0x5F800003u) == 0u) { uint32_t v; memcpy(&v, g_psx_ram + (a & g_psx_ram_mask), 4); return v; }
    return psx_mod_read_word(a);
}
static inline uint16_t tj_read_half(uint32_t a) {
    if ((a & 0x5F800001u) == 0u) { uint16_t v; memcpy(&v, g_psx_ram + (a & g_psx_ram_mask), 2); return v; }
    return psx_mod_read_half(a);
}
static inline uint8_t tj_read_byte(uint32_t a) {
    if ((a & 0x5F800000u) == 0u) return g_psx_ram[a & g_psx_ram_mask];
    return psx_mod_read_byte(a);
}
#define psx_mod_read_word tj_read_word
#define psx_mod_read_half tj_read_half
#define psx_mod_read_byte tj_read_byte

#ifdef PSX_PORT   /* the port knows which pages hold no code: those are plain memory */
extern uint8_t g_port_slow_page[2048];
#define TJ_PLAIN(a, bits) (((a) & (0x5F800000u | (bits))) == 0u && !g_port_slow_page[((a) & g_psx_ram_mask) >> 12])
static inline void tj_write_word(uint32_t a, uint32_t v) {
    if (TJ_PLAIN(a, 3u)) memcpy(g_psx_ram + (a & g_psx_ram_mask), &v, 4); else psx_mod_write_word(a, v);
}
static inline void tj_write_half(uint32_t a, uint16_t v) {
    if (TJ_PLAIN(a, 1u)) memcpy(g_psx_ram + (a & g_psx_ram_mask), &v, 2); else psx_mod_write_half(a, v);
}
static inline void tj_write_byte(uint32_t a, uint8_t v) {
    if (TJ_PLAIN(a, 0u)) g_psx_ram[a & g_psx_ram_mask] = v; else psx_mod_write_byte(a, v);
}
#define psx_mod_write_word tj_write_word
#define psx_mod_write_half tj_write_half
#define psx_mod_write_byte tj_write_byte
#endif
#endif
