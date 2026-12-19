#ifndef TOMJERRY_STATE_H
#define TOMJERRY_STATE_H
#include <stdint.h>

/* The game state this project's plugins keep on the host side (heights on
 * stairs, the CPU's way round a wall...): registered once, saved and put back
 * with the game's own memory (tomjerry_60fps.c, tomjerry_online.c). */
void tj_state_add(void* p, uint32_t size);
uint32_t tj_state_size(void);
void tj_state_save(uint8_t* out);
void tj_state_load(const uint8_t* in);
/* what only the online play needs besides (the book's page, the disc reads,
 * the 60 fps's own): same on both PCs at the start, put back by a rollback */
void tj_state_add_more(void* p, uint32_t size);
uint32_t tj_state_more_size(void);
void tj_state_more_save(uint8_t* out);
void tj_state_more_load(const uint8_t* in);
int tj_online_playing(void);
/* the closing circle (a3, 16(sp): where it closes): with only one view shown, on that one */
void tj_online_close_centre(struct CPUState* cpu);

/* tomjerry_60fps.c: 1 while the picture in between two steps is drawn, 2
 * while the second picture is (the step's logic already ran) */
extern int g_tj_half;
/* the pose between two steps: the animation frame to mix with, or -1 */
int tj_half_pose(uint32_t model, int frame);
/* tomjerry_native.c: characters' heights, halfway from `was` (2 floats) */
void tj_native_heights(float h[2]);
/* ... and the size of the packet buffer b (0, 1) */
uint32_t tj_packet_bytes(int b);
void tj_native_heights_mid(const float was[2]);
#endif
