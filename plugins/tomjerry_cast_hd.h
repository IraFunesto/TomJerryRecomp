/* A character's whole model, drawn by the native 3D instead of the reduced one: 338 points
 * is the limit of the game's own table, not of this drawing. It moves with Tom's (or
 * Jerry's) animation but on its own bones. The points after the posed ones lie halfway
 * between two others: they let a triangle have a pattern. */
#ifndef TOMJERRY_CAST_HD_H
#define TOMJERRY_CAST_HD_H
#include <stdint.h>
#define HD_BONES  33
#define HD_POINTS 12000              /* the halfway ones too */
#define HD_LOOKS  2
typedef struct { float p[3], n[3], w; uint8_t b0, b1; } HdPoint;
typedef struct { uint16_t i[3]; uint8_t kind, pad; } HdTri;      /* kind 1: fur, 2: eyes */
typedef struct {
    int bones, nv, nm, nf, nlow, looks, tom;
    float joint[HD_BONES][3], neck;  /* neck: where the head ends */
    HdPoint* v;
    uint16_t (*mid)[2];
    HdTri* f;                      /* nf, then nlow: the same without the patterns */
    uint8_t (*rgb[HD_LOOKS])[3];
    uint8_t tone[HD_LOOKS][4][3];    /* body, head, hands, feet */
} HdBody;
/* what to draw in place of the game model at `model`: NULL, the model itself;
 * otherwise a white texel (uv, clut, tpage), the colours, and whether this is
 * the burnt model or the concertina (spring: only the head is drawn, on top of
 * the game model) */
typedef struct { uint16_t uv, clut, tpage; int burnt, spring; const uint8_t (*rgb)[3]; } HdTexel;
const HdBody* tj_hd_body(uint32_t model, HdTexel* t);
#endif
