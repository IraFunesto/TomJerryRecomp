#ifndef TOMJERRY_STATE_H
#define TOMJERRY_STATE_H
#include <stddef.h>
#include <stdint.h>
#include "mod_plugins.h"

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
/* "a function of the game's called from here is running": a rollback asked for in
 * the middle of one leaves by a longjmp, so what marks it goes back to rest with
 * every state put back (none is ever taken inside a hook). Mark with tj_busy. */
void tj_busy(int* mark, int value, int rest);
int tj_busy_any(void);
int tj_busy_none(void);             /* how many were not */
/* this PC's own state that a rollback puts back but the other PC never gets
 * (before/after: called around a put back) */
void tj_state_add_local(void* p, uint32_t size, void (*before)(void), void (*after)(void));
uint32_t tj_state_local_size(void);
void tj_state_local_save(uint8_t* out);
void tj_state_local_load(const uint8_t* in);
extern int g_tj_word_view;           /* the view whose WIN or LOSE is about to be drawn, -1: by its height */
int tj_online_session(void);           /* the game here is the shared one, no more this PC's */
int tj_online_slot(void);            /* this PC's player, in the game's order */
int tj_online_view(void);            /* the only view shown here; -1: all */
void tj_online_name(int player, char* out, size_t cap);   /* in the game's letters */
int tj_online_pad(int player, PSXModPad* out);   /* the third's and fourth's; 0: not online */
int tj_online_lost(int player);      /* its PC is gone */
/* tomjerry_settings.c: text in the letters of the pause, drawn at once (colours: at the top, at the foot) */
void tj_letters(const char* text, int x, int y, int w, int h, uint32_t top, uint32_t foot);
void tj_game_letters(char* out, size_t cap, const char* in);
/* mod_tomjerry_widescreen.c: a HUD place at the size chosen */
int tj_hud_x(int x);
int tj_hud_y(int y);
/* ... the match is on the screen, and it is paused */
int tj_match_shown(void);
int tj_match_loaded(void);           /* its code is there: also while it closes */
int tj_match_paused(void);
/* tomjerry_outside.c: the HUD is out of the picture, in the window's black bands */
int tj_out_on(void);
void tj_out_sprite(int x, int y, uint32_t pic, uint32_t colour, uint32_t flags);
/* tomjerry_emote.c: a player's wheel; 0 closed, else 1 up, 2 right, 3 down, 4 left, +8 the click */
int tj_wheel(int player);
/* tomjerry_over.c */
int tj_names_shown(void);            /* online, this PC's choice */
void tj_over_activate(void);
/* mod_tomjerry_widescreen.c: the message about a power-up, when it stands still;
 * *room: where its second part starts (0: none). outside(1): shown in the black */
const char* tj_ticker(int* room);
void tj_ticker_outside(int on);
uint32_t tj_letter_picture(int c);   /* tomjerry_settings.c: a letter of the menus */
void tj_free_places(int n);          /* tomjerry_native.c: the characters start clear of the furniture */
int tj_over_head(struct CPUState* cpu, uint32_t actor, int up, int* x, int* y);
void tj_over_lines(uint32_t last);
int tj_view_unshown(void);          /* the view being drawn is not shown on this PC */
int tj_unseen(uint32_t actor);       /* made invisible */
int tj_health(int player);           /* the true one: while the bars are drawn who is out has 1 in the game */
int tj_out(int player);              /* out of this match, the body still there or not (tomjerry_four.c) */
/* tomjerry_watch.c: who is out of an online match watches the others, or the level from above */
void tj_watch_pad(int own, PSXModPad* pad);
int tj_watch_view(int own);
int tj_watch_top(void);              /* the picture being made is from above */
void tj_watch_picture(void);         /* one begins */
void tj_online_picture(void);
void tj_watch_draw(void);
/* tomjerry_top.h */
int tj_top_possible(void);
void tj_top_begin(void);
void tj_top_aim(int player);          /* its camera goes there, and with them; -1: all of the level */
void tj_top_move(float x, float z, float turn, float tilt, float away);
int tj_top_draw(int buf, int base, void (*tile)(int, int, int, int, uint32_t), int x[4], int y[4]);
void tj_online_list_view(int view);   /* the list being drawn is made for this one alone; -1: all */
int tj_top_shown(void);              /* the picture drawn last is the level from above */
int tj_online_split(void);           /* all the views are shown here */
int tj_online_own(void);             /* this PC's player; -1: not online */
void tj_online_whole_picture(int on); /* what is drawn now goes where it says, not where the only view is shown */
int tj_gone(int player);             /* out, and its body gone (tomjerry_four.c) */
int tj_blow_near(uint32_t a, uint32_t b);  /* a swing strikes who stands closer than its end, too (tomjerry_four.c) */
int tj_shadow_hidden(uint32_t shadow);   /* ... and not the one whose view is drawn */
int tj_online_page(void);            /* the menu shows ONLINE, MUSIC.. */
int tj_settings_page(void);          /* ... or a page of the options added */
/* mod_tomjerry_widescreen.c: one of the HUD's sprites, turned left to right */
void tj_hud_face(int x, int y, uint32_t picture, uint32_t colour, int mirrored);
/* the small pictures' table (16 bytes each: x, y, colours' x, y, width / 4, height,
 * depth) goes on past its 256: the faces of tomjerry_cast.c, eight a player */
#define TJ_FACES 0x806F7E00u
static inline uint32_t tj_picture(uint32_t n) { return n >= 256u && n < 288u ? TJ_FACES + 16u * (n - 256u) : psx_mod_read_word(0x8006B0F0u) + 16u * n; }
int tj_online_playing(void);
/* the closing circle (a3, 16(sp): where it closes): with only one view shown, on that one */
void tj_online_close_centre(struct CPUState* cpu);

/* tomjerry_60fps.c: 1 while the picture in between two steps is drawn, 2
 * while the second picture is (the step's logic already ran) */
extern int g_tj_half;
/* the pose between two steps: the animation frame to mix with, or -1 */
int tj_half_pose(uint32_t model, int frame);
/* tomjerry_native.c: characters' heights, halfway from `was` (2 floats) */
void tj_native_heights(float h[4]);
/* ... and the size of the packet buffer b (0, 1) */
uint32_t tj_packet_bytes(int b);
void tj_native_heights_mid(const float was[4]);
/* the camera as the game has it (what was drawn may be another) */
void tj_native_cam_back(void);

/* tomjerry_memory.c: the game has the 8 MB heap */
int tj_big_memory(void);
/* tomjerry_cast.c: a function of the game's; 0: it did not return (a rollback).
 * Its result is in g_tj_ret. */
extern uint32_t g_tj_ret;
int tj_call(struct CPUState* cpu, uint32_t fn, const uint32_t* args, int n);
int tj_two_players(void);            /* a match of the TWO PLAYER mode (3 and 4 too), not of the demo */

/* tomjerry_four.c: 3 and 4 players. A player's number is that of its actor's
 * struct: 0 Jerry's, 1 Tom's, 2 and 3 their own; each with any character */
typedef struct { int32_t n, teams, pick[4], skin[4]; } TjFour;   /* pick: Jerry, Quackers, Tom, Spike, Toodles; skin: a costume of the pick's, from 1 (0: none) */
int tj_cast_wear(int pick, int skin);        /* who it makes: tomjerry_outfit_build.h, 0: none */
extern TjFour g_tj_four;
int tj_cast_health(int player);              /* at the start, of 100: chosen on the page of the characters */
void tj_kennel_forget(void);                /* the rooms and their traps are gone */
int tj_trap_spares(uint32_t a, uint32_t b); /* one has just put the other down: it is not caught yet */
int tj_trap_unseen(uint32_t object, int viewer);    /* blinking for who put it down, and gone in this step */
int tj_trap_part(uint32_t object);          /* a trap of the room, or something that comes with one */
int tj_trap_slot(uint32_t slot);            /* the same for the level's own furniture */
uint32_t tj_quick(int player, uint32_t held);  /* tomjerry_quick.c: its buttons, once a frame; X by itself */
/* tomjerry_ready.c: the match waits until every PC has the level ready and its player pressed X */
int tj_ready_wait(struct CPUState* cpu);     /* first in every filter of the players' set-up; 1: not yet */
int tj_ready_holding(void);
int tj_ready_players(void);
typedef struct { int all, percent[4]; uint32_t pressed; } TjReady;
int tj_ready_shown(TjReady* o);
int tj_start_still(void);                    /* the menu stands still for it: by the frames played, the same on every PC */
int tj_start_shown(TjReady* o);              /* online: the same for the start of the session, in the menu (tomjerry_online.c) */
int tj_online_players(void);                 /* of the session */
int tj_online_own_pressed(uint32_t mask);
typedef struct { char title[96], label[10][96], value[10][96]; int rows, sel; } TjLocalPage;
int tj_local_page(TjLocalPage* o);           /* a page of options open on this PC alone, in the menu */
uint32_t tj_ready_pad(uint32_t held);        /* this PC's player: no X before the PC is ready */
int tj_rooms_prepare(int restart, int* done, int* all);      /* tomjerry_native.c: a little of the level; 1: all of it */
int tj_kennel_step(struct CPUState* cpu);   /* before the actors move; 1: it did not return */
int tj_dog_rung_by(void);            /* the player who picked the dog bell up last, or -1 (tomjerry_kennel.c) */
int tj_health_text(int health, char out[8]);   /* "85%": 0 when the option is off or the level has no health */
extern int g_tj_pass;                /* 1 while the views of players 3 and 4 are drawn */
int tj_players(void);                /* in this match */
uint32_t tj_actor(int i);
int tj_actor_slot(uint32_t actor);   /* -1: not a player */
uint32_t tj_room_slot(int k);        /* the rooms in use; 0: no more */
int tj_four_wanted(void);            /* the match being set up is tomjerry_four.c's */
extern int g_tj_making;              /* the struct a character is being made in */
int tj_four_kind(int slot);
int tj_four_cast(int slot);
int tj_cast_wide(int actor);                 /* tomjerry_cast.c: half of how wide his body is, where the game's box is too small for it; else 0 */
int tj_four_on(void);                /* this match is tomjerry_four.c's */
int tj_four_page_shown(void);        /* the page where 3 or 4 choose their characters */
int tj_cast_swapped(void);           /* the game's own pair, the first pad moving Tom */
void tj_cast_paused(int pad, int slot);   /* whose name PAUSED BY has for a pad */
extern int32_t g_tj_pauser;          /* the third or fourth (2, 3) has paused; else 0 */
void tj_pauser_pad(PSXModPad* p);     /* that player's, in the second's place */
int tj_four_teams(void);             /* teams, and somebody on each side */
/* tomjerry_online.c: the music, by the tracks of the main menu's page */
int tj_music_count(void);
int tj_music_now(struct CPUState* cpu);
void tj_music_name(int i, char* out, size_t cap);
void tj_music_set(struct CPUState* cpu, int i);
uint32_t tj_four_buttons(int player); /* held now, active high */
extern const uint8_t g_tj_colour[2][3];   /* Jerry's side, Tom's */
extern int g_tj_hud_slot;            /* whose health is being drawn; -1: nobody's */
float tj_view_share(void);           /* the part of the picture's width a view has */
void tj_view_columns(float* lo, float* hi);   /* the columns the view drawn now can show */
/* tomjerry_buttons.c: the letter on the pad for cross 0, circle 1, triangle 2, square 3; 0: PlayStation's own signs */
char tj_button_letter(int button);
int tj_button_pictures(void);         /* counts the times the pictures of the buttons changed in video memory */
const char* tj_shoulder_name(int right);   /* "L1", "LB", "L" */
int tj_book_hint(struct CPUState* cpu, int own, int x, int y);     /* tomjerry_settings.c; 0: stopped */
#endif
