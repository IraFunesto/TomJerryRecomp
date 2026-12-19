#pragma once
#include <stddef.h>
#include <stdint.h>
/* Level files (.WEC) <-> readable text (plugins/tomjerry_levels.c).
 * Both return 1 on success; the result is malloc'ed (free it). */
int tj_wec_to_text(const uint8_t* wec, uint32_t size, const char* title, char** text);
int tj_wec_from_text(const char* text, uint8_t** wec, uint32_t* size, char* err, size_t errcap);
/* ALLROOMS.WEC (the unused pre-release test level: older format, 10-byte
 * objects, pre-release model names) in the final format, loadable by the
 * game. `finals` are the 15 final levels: each room shell is mapped to the
 * final shell of the same kind and size whose doors match best, and that
 * room's item spots are copied where the cell is free. `exists(name)` says
 * whether the game has a model (lowercase name). Returns 1 on success. */
int tj_allrooms_upgrade(const uint8_t* old, uint32_t old_size, const uint8_t* const* finals,
                        const uint32_t* final_sizes, int count, int (*exists)(const char* name),
                        uint8_t** wec, uint32_t* size, char* err, size_t errcap);
/* Level `base` (final format) with every door open: the whole house on the
 * plan of ALLROOMS (`old`, older format). The rooms `base` has keep their
 * furniture and grid, with the shell and door cells of the full plan; the
 * other rooms come from `finals` (the 15 levels). Returns 1 on success. */
int tj_open_house(const uint8_t* old, uint32_t old_size, const uint8_t* base, uint32_t base_size,
                  const uint8_t* const* finals, const uint32_t* final_sizes, int count,
                  uint8_t** wec, uint32_t* size, char* err, size_t errcap);

/* object (model slot) limit of a level: 239, 4096 with big-memory */
extern int tj_level_slots;
