/* the opening in high definition and its words (tomjerry_show.c), for tomjerry_wide.c */
#ifndef TOMJERRY_SHOW_H
#define TOMJERRY_SHOW_H
#include <stdint.h>
#include "gpu.h"
#include "mod_plugins.h"
enum { TJ_NEWKIDCO, TJ_CARTOON, TJ_WB, TJ_HOUSETRAP, TJ_TITLE, TJ_COPYRIGHT, TJ_LOGOS };
uint64_t tj_show_id(int logo);          /* its middle row in the high-definition pack */
/* rect: the picture in the window; off: its rows above the window's first */
void tj_show_ready(int logo, int menus, const int rect[4]);
int  tj_show_logo(PSXModWindowPicture* out, int logo, const int rect[4], int off);
int  tj_show_film(PSXModWindowPicture* out, int room, const GpuDisplayInfo* di, const int rect[4]);
int  tj_show_loading(PSXModWindowPicture* out, const GpuDisplayInfo* di, const int rect[4]);
int  tj_show_presents(PSXModWindowPicture* out, const int rect[4], int off, uint32_t ground);
#endif
