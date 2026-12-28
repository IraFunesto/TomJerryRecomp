/* The drawn faces of who the game never drew (or not enough): Quackers, Spike
 * and Toodles, and what the costumes add to Jerry's and Tom's own.
 *
 * The game's faces are cartoon drawings: flat colours inside a dark line. By the
 * health bar each has eight, in pairs {calm, wincing}: unhurt, a plaster on the
 * cheek, an eye shut, a bump on the head. The TWO PLAYER page has a large one.
 * Here a face is a list of curves with a line and a colour, in the large
 * picture's 100 x 100; the frames it is in are bits. The small ones are the same
 * drawing with a stronger line.
 *
 * Nothing of the game's pictures is in here: the costumes are put on the ones
 * read from the player's own disc. Needs tomjerry_cast_build.h and
 * tomjerry_outfit_build.h. */
#ifndef TOMJERRY_ICON_BUILD_H
#define TOMJERRY_ICON_BUILD_H

#define IC_JERRY 89         /* the first of their eight in the sheet */
#define IC_TOM   97
#define IC_CALM   0x055     /* frames 0 2 4 6 */
#define IC_WINCE  0x0AA
#define IC_ALL    0x0FF
#define IC_HURT1  0x0FC     /* the plaster */
#define IC_HURT3  0x0C0     /* the bump */
#define IC_TWO    0x005     /* both eyes open */
#define IC_ONE    0x050     /* one shut */
#define IC_LARGE  0x100     /* only in the large picture */
#define IC_SMALL  0x200     /* only in the small ones */

/* fill, line: 0xRRGGBB or -1; w: the line's width; a point given twice is a corner */
typedef struct { int32_t fill, line; float w; uint16_t in; uint8_t open; uint8_t n; const int16_t* p; } IcShape;
#define IC_P(...) (uint8_t)(sizeof((const int16_t[]){__VA_ARGS__}) / 4), (const int16_t[]){__VA_ARGS__}
#define IC_INK 0x181410

static const IcShape k_ic_duck[] = {
    {0xF8DC20, IC_INK, 1.7f, IC_ALL, 0, IC_P(336,111, 419,67, 504,41, 504,41, 558,2, 558,2, 606,24, 606,24, 689,11, 689,11, 672,46, 754,67, 846,98, 846,98, 765,107, 728,115, 794,176, 846,266, 876,375, 881,477, 933,499, 977,538, 977,538, 933,560, 968,617, 968,617, 911,617, 846,669, 754,724, 606,752, 427,737, 270,682, 140,599, 140,599, 122,534, 66,521, 66,521, 96,464, 48,425, 48,425, 122,386, 166,346, 175,298, 236,198)},
    {0xF8DC20, -1, 0, IC_ALL, 0, IC_P(504,80, 554,41, 606,41, 689,50, 711,102, 602,124)},
    {-1, IC_INK, 1.4f, IC_ALL | IC_LARGE, 1, IC_P(689,46, 737,80, 787,98)},
    {0xF8F8F8, IC_INK, 1.4f, IC_TWO, 0, IC_P(674,401, 652,466, 618,507, 583,507, 561,466, 560,401, 582,336, 616,295, 652,295, 673,336)},
    {0x58A8E8, -1, 0, IC_TWO, 0, IC_P(669,442, 656,481, 632,504, 606,504, 589,481, 587,442, 600,404, 624,380, 649,380, 667,404)},
    {0x101010, -1, 0, IC_TWO, 0, IC_P(670,455, 660,490, 641,511, 621,511, 608,490, 607,455, 618,421, 637,399, 656,399, 669,421)},
    {0xF8F8F8, IC_INK, 1.4f, IC_CALM, 0, IC_P(850,447, 825,502, 793,536, 766,536, 755,502, 763,447, 788,392, 820,357, 847,357, 859,392)},
    {0x58A8E8, -1, 0, IC_CALM, 0, IC_P(848,464, 831,500, 808,522, 788,522, 778,500, 783,464, 800,428, 823,406, 843,406, 853,428)},
    {0x101010, -1, 0, IC_CALM, 0, IC_P(846,473, 833,502, 815,520, 800,520, 794,502, 798,473, 811,443, 829,425, 844,425, 850,443)},
    {-1, IC_INK, 1.4f, IC_CALM | IC_LARGE, 1, IC_P(502,255, 528,198, 584,168, 641,207)},
    {-1, IC_INK, 1.4f, IC_CALM | IC_LARGE, 1, IC_P(754,226, 794,211, 829,242, 837,294)},
    {-1, IC_INK, 2.8f, IC_ONE | IC_WINCE, 1, IC_P(549,338, 680,420, 680,420, 554,508)},
    {-1, IC_INK, 2.6f, IC_WINCE, 1, IC_P(872,355, 763,429, 763,429, 863,508)},
    {0xF8DC20, -1, 0, IC_ALL, 0, IC_P(362,386, 471,386, 541,434, 558,490, 519,543, 406,564)},
    {-1, IC_INK, 1.7f, IC_ALL, 1, IC_P(410,373, 480,386, 532,425, 554,482, 528,534, 454,560, 366,538)},       /* the cheek */
    {0xF07028, IC_INK, 1.4f, IC_CALM, 0, IC_P(480,560, 480,560, 523,652, 597,708, 685,726, 754,695, 785,617, 798,556, 798,556, 645,529)},
    {0xA01010, IC_INK, 1.0f, IC_CALM, 0, IC_P(519,577, 519,577, 567,652, 628,686, 693,689, 737,656, 761,569, 761,569, 645,547)},
    {0xE84038, -1, 0, IC_CALM, 0, IC_P(571,625, 619,599, 654,612, 698,604, 720,638, 689,678, 628,673)},
    {0xF07028, IC_INK, 1.4f, IC_CALM, 0, IC_P(467,551, 467,551, 549,543, 619,516, 685,464, 737,451, 781,495, 859,521, 855,560, 855,560, 785,560, 728,538, 663,551, 580,560, 506,591)},
    {0xF8F8F8, IC_INK, 1.4f, IC_WINCE, 0, IC_P(488,560, 602,538, 754,529, 850,560, 815,652, 693,686, 558,660)},
    {-1, IC_INK, 1.0f, IC_WINCE, 1, IC_P(497,604, 667,617, 837,599)},
    {-1, IC_INK, 1.0f, IC_WINCE, 1, IC_P(606,543, 611,669)},
    {-1, IC_INK, 1.0f, IC_WINCE, 1, IC_P(715,538, 715,682)},
    {0xF07028, IC_INK, 1.4f, IC_WINCE, 0, IC_P(458,560, 458,560, 554,521, 628,486, 685,451, 737,442, 789,482, 890,547, 890,547, 776,538, 624,551)}};

static const IcShape k_ic_spike[] = {
    {0xE83038, IC_INK, 1.7f, IC_ALL, 0, IC_P(699,793, 627,841, 492,886, 347,897, 219,858, 190,779, 389,752)},
    {0xF8D828, IC_INK, 1.0f, IC_ALL, 0, IC_P(496,791, 459,787, 451,833, 476,878, 476,878, 500,833)},
    {0xF8D828, IC_INK, 1.0f, IC_ALL, 0, IC_P(327,812, 298,820, 273,866, 273,866, 314,862)},
    {0x988880, IC_INK, 1.7f, IC_ALL, 0, IC_P(296,158, 254,100, 182,67, 107,69, 57,112, 12,183, 12,183, 74,166, 120,154, 128,187, 157,257)},
    {0xF8B0A8, IC_INK, 1.0f, IC_ALL, 0, IC_P(202,162, 173,125, 128,133, 136,170, 169,224)},
    {0x988880, IC_INK, 1.7f, IC_ALL, 0, IC_P(778,400, 728,328, 707,228, 637,154, 534,116, 389,133, 285,141, 198,187, 140,245, 95,270, 99,340, 115,400, 128,497, 327,501, 409,545, 554,530, 678,485)},
    {0x988880, -1, 0, IC_ALL, 0, IC_P(699,245, 749,145, 757,129, 823,145, 898,125, 898,125, 844,58, 741,13, 658,7, 592,54, 538,121, 521,162, 616,224)},
    {-1, IC_INK, 1.7f, IC_ALL, 1, IC_P(707,245, 741,170, 757,131, 823,145, 898,125, 898,125, 844,58, 741,13, 658,7, 592,54, 542,119)},
    {0xF8B0A8, IC_INK, 1.1f, IC_ALL, 0, IC_P(749,125, 707,75, 645,83, 616,133, 658,174, 707,224, 707,224)},
    {0xF8DCB0, IC_INK, 1.7f, IC_ALL, 0, IC_P(103,576, 103,576, 74,638, 111,733, 178,771, 223,721)},
    {0xF8DCB0, IC_INK, 1.7f, IC_ALL, 0, IC_P(770,394, 770,394, 861,477, 919,576, 906,646, 836,680, 761,733, 687,806, 687,806, 575,808, 492,766, 389,789, 264,775, 169,729, 115,667, 95,576, 107,501, 182,472, 322,497, 409,545, 554,530, 678,485)},
    {-1, IC_INK, 1.7f, IC_CALM, 1, IC_P(314,510, 385,613, 447,708, 500,762)},
    {-1, IC_INK, 1.4f, IC_ALL, 1, IC_P(496,580, 430,535, 322,497)},
    {0xF8F8F8, IC_INK, 1.0f, IC_TWO, 0, IC_P(351,344, 351,344, 327,419, 273,477, 206,481, 206,481, 206,394, 206,394)},
    {0x101010, -1, 0, IC_TWO, 0, IC_P(260,377, 260,377, 202,394, 202,394, 202,477, 202,477, 248,472, 248,472)},
    {0xF8F8F8, IC_INK, 1.0f, IC_CALM, 0, IC_P(186,398, 186,398, 132,381, 132,381, 136,444, 178,460, 178,460)},
    {0x101010, -1, 0, IC_CALM, 0, IC_P(186,394, 186,394, 159,390, 159,390, 159,456, 159,456, 182,460, 182,460)},
    {-1, IC_INK, 2.6f, IC_TWO, 1, IC_P(360,336, 285,369, 194,396)},
    {-1, IC_INK, 2.6f, IC_CALM, 1, IC_P(194,396, 136,383, 99,328)},
    {-1, IC_INK, 1.7f, IC_CALM | IC_LARGE, 1, IC_P(467,282, 422,245, 368,257, 293,319, 198,390)},
    {-1, IC_INK, 1.2f, IC_ALL | IC_LARGE, 1, IC_P(351,154, 318,174, 298,208)},
    {-1, IC_INK, 2.8f, IC_ONE | IC_WINCE, 1, IC_P(356,344, 219,415, 219,415, 343,481)},
    {-1, IC_INK, 2.6f, IC_WINCE, 1, IC_P(86,357, 173,415, 173,415, 99,464)},
    {0xF8F8F8, IC_INK, 1.7f, IC_WINCE, 0, IC_P(405,622, 306,601, 182,609, 99,580, 107,667, 215,717, 347,713, 430,684)},
    {-1, IC_INK, 1.0f, IC_WINCE, 1, IC_P(418,655, 306,659, 202,659, 103,622)},
    {-1, IC_INK, 1.0f, IC_WINCE, 1, IC_P(335,605, 351,713)},
    {-1, IC_INK, 1.0f, IC_WINCE, 1, IC_P(260,605, 269,717)},
    {-1, IC_INK, 1.0f, IC_WINCE, 1, IC_P(182,609, 186,704)},
    {0xF8DCB0, IC_INK, 1.4f, IC_ALL, 0, IC_P(314,501, 327,551, 285,593, 202,603, 128,580, 91,543, 86,497, 140,472, 244,472)},
    {0xA07850, -1, 0, IC_ALL | IC_LARGE, 0, IC_P(274,535, 276,538, 279,541, 283,541, 286,538, 288,535, 286,531, 283,528, 279,528, 276,531)},
    {0xA07850, -1, 0, IC_ALL | IC_LARGE, 0, IC_P(245,555, 247,559, 250,562, 254,562, 257,559, 259,555, 257,551, 254,549, 250,549, 247,551)},
    {0xA07850, -1, 0, IC_ALL | IC_LARGE, 0, IC_P(250,522, 251,526, 254,528, 258,528, 262,526, 263,522, 262,518, 258,516, 254,516, 251,518)},
    {0xA07850, -1, 0, IC_ALL | IC_LARGE, 0, IC_P(216,572, 218,576, 221,578, 225,578, 228,576, 230,572, 228,568, 225,566, 221,566, 218,568)},
    {0x101010, IC_INK, 0.8f, IC_ALL, 0, IC_P(219,497, 186,464, 132,452, 95,472, 115,514, 165,547, 165,547, 186,518)},
    {0xF8F8F8, -1, 0, IC_ALL, 0, IC_P(186,489, 140,472, 132,483, 178,501)}};

static const IcShape k_ic_toodles[] = {
    {0xC080D0, IC_INK, 1.7f, IC_ALL, 0, IC_P(911,528, 851,676, 823,755, 851,871, 851,871, 776,885, 776,885, 707,829, 544,788, 308,783, 308,709, 609,616, 818,546)},
    {0x9858A8, IC_INK, 1.0f, IC_ALL, 0, IC_P(466,774, 396,834, 299,829, 243,778, 331,792)},
    {0xA060B0, -1, 0, IC_ALL | IC_LARGE, 0, IC_P(832,658, 725,737, 609,769, 749,802, 790,755)},
    {0xF8F8F8, IC_INK, 1.7f, IC_ALL, 0, IC_P(535,231, 535,231, 475,115, 415,13, 363,64, 317,236, 317,236)},
    {0xF8D8B0, IC_INK, 0.8f, IC_ALL, 0, IC_P(433,217, 433,217, 424,87, 387,55, 359,129, 350,222, 350,222)},
    {0xF8F8F8, IC_INK, 1.7f, IC_ALL, 0, IC_P(674,305, 814,212, 930,184, 985,236, 971,384, 892,542, 790,653, 619,704, 540,616, 563,384)},
    {0xF8D8B0, IC_INK, 1.0f, IC_ALL, 0, IC_P(943,236, 869,226, 786,287, 730,384, 735,468, 735,468, 781,449, 749,528, 725,616, 804,597, 902,458)},
    {0xF8F8F8, IC_INK, 1.7f, IC_ALL, 0, IC_P(670,296, 600,240, 470,210, 331,224, 220,291, 164,384, 145,468, 94,560, 104,653, 164,713, 247,760, 363,783, 493,767, 609,709, 702,616, 742,500, 725,384)},
    {0xE4E4EC, IC_INK, 1.2f, IC_TWO | IC_LARGE, 0, IC_P(452,500, 452,500, 387,486, 336,500, 303,579, 317,635, 387,597)},
    {0x101010, -1, 0, IC_TWO | IC_LARGE, 0, IC_P(354,491, 317,514, 296,579, 315,630, 345,579)},
    {-1, IC_INK, 2.8f, IC_TWO | IC_LARGE, 1, IC_P(507,472, 433,477, 359,495, 322,532)},
    {0xF8F8F8, IC_INK, 1.4f, IC_TWO | IC_SMALL, 0, IC_P(466,500, 466,500, 387,444, 317,486, 294,574, 326,639, 405,625)},
    {0x101010, -1, 0, IC_TWO | IC_SMALL, 0, IC_P(377,486, 326,500, 303,574, 336,625, 368,593)},
    {-1, IC_INK, 3.4f, IC_TWO | IC_SMALL, 1, IC_P(517,412, 466,491, 387,458, 317,491)},
    {-1, IC_INK, 2.4f, IC_TWO | IC_SMALL, 1, IC_P(456,361, 415,454)},
    {-1, IC_INK, 2.0f, IC_TWO | IC_LARGE, 1, IC_P(493,477, 544,477)},
    {-1, IC_INK, 2.0f, IC_TWO | IC_LARGE, 1, IC_P(466,472, 526,426)},
    {-1, IC_INK, 2.0f, IC_TWO | IC_LARGE, 1, IC_P(433,477, 489,393)},
    {-1, IC_INK, 2.0f, IC_TWO | IC_LARGE, 1, IC_P(401,484, 442,389)},
    {-1, IC_INK, 2.0f, IC_TWO | IC_LARGE, 1, IC_P(373,491, 391,412)},
    {-1, IC_INK, 2.0f, IC_TWO | IC_LARGE, 1, IC_P(466,486, 540,528)},
    {-1, IC_INK, 1.4f, IC_TWO | IC_LARGE, 1, IC_P(503,416, 528,375, 512,338, 470,347)},
    {0x101010, -1, 0, IC_CALM, 0, IC_P(192,449, 159,472, 155,523, 183,528)},
    {-1, IC_INK, 2.2f, IC_CALM, 1, IC_P(183,416, 196,300)},
    {-1, IC_INK, 2.2f, IC_CALM, 1, IC_P(173,412, 150,273)},
    {-1, IC_INK, 2.2f, IC_CALM, 1, IC_P(164,412, 108,291)},
    {-1, IC_INK, 2.2f, IC_CALM, 1, IC_P(155,416, 71,333)},
    {-1, IC_INK, 2.4f, IC_CALM, 1, IC_P(201,435, 173,416, 145,426)},
    {-1, IC_INK, 1.4f, IC_CALM | IC_LARGE, 1, IC_P(252,352, 252,310, 234,287)},
    {-1, IC_INK, 2.8f, IC_ONE, 1, IC_P(484,500, 415,542, 322,532)},
    {-1, IC_INK, 2.0f, IC_ONE, 1, IC_P(466,514, 531,528)},
    {-1, IC_INK, 2.0f, IC_ONE, 1, IC_P(438,532, 493,579)},
    {-1, IC_INK, 2.0f, IC_ONE, 1, IC_P(405,542, 442,602)},
    {-1, IC_INK, 2.8f, IC_WINCE, 1, IC_P(479,444, 317,528, 317,528, 466,597)},
    {-1, IC_INK, 2.4f, IC_WINCE, 1, IC_P(113,412, 201,477, 201,477, 127,528)},
    {0x181010, -1, 0, IC_ALL, 0, IC_P(238,597, 210,577, 173,588, 178,614, 210,625)},
    {0xA83048, 0x501020, 1.0f, IC_CALM, 0, IC_P(234,653, 206,639, 169,648, 169,681, 201,704, 229,686)},
    {0xF8F8F8, 0xA83048, 2.0f, IC_WINCE, 0, IC_P(308,658, 224,639, 155,648, 164,695, 234,718, 303,700)},
    {-1, IC_INK, 0.9f, IC_WINCE, 1, IC_P(308,679, 155,672)},
    {-1, IC_INK, 0.9f, IC_WINCE, 1, IC_P(257,648, 257,711)},
    {-1, IC_INK, 0.9f, IC_WINCE, 1, IC_P(206,644, 206,711)},
    {-1, IC_INK, 0.9f, IC_ALL | IC_LARGE, 1, IC_P(122,509, 43,454, -17,384)},
    {-1, IC_INK, 0.9f, IC_ALL | IC_LARGE, 1, IC_P(113,593, 29,597, -45,625)},
    {-1, IC_INK, 0.9f, IC_ALL | IC_LARGE, 1, IC_P(266,621, 377,644, 489,700)},
    {-1, IC_INK, 0.9f, IC_ALL | IC_LARGE, 1, IC_P(261,639, 317,695, 359,760)}};

/* the plaster and the bump, about (0, 0) */
static const IcShape k_ic_plaster[] = {
    {-1, 0x787878, 7.6f, IC_HURT1, 1, IC_P(-70,-50, 70,50)}, {-1, 0x787878, 7.6f, IC_HURT1, 1, IC_P(60,-70, -60,70)},
    {-1, 0xF8F8F8, 5.0f, IC_HURT1, 1, IC_P(-70,-50, 70,50)}, {-1, 0xF8F8F8, 5.0f, IC_HURT1, 1, IC_P(60,-70, -60,70)}};
static const IcShape k_ic_plaster_pink[] = {      /* on white fur */
    {-1, 0x905838, 7.6f, IC_HURT1, 1, IC_P(-70,-50, 70,50)}, {-1, 0x905838, 7.6f, IC_HURT1, 1, IC_P(60,-70, -60,70)},
    {-1, 0xF0B080, 5.0f, IC_HURT1, 1, IC_P(-70,-50, 70,50)}, {-1, 0xF0B080, 5.0f, IC_HURT1, 1, IC_P(60,-70, -60,70)}};
static const IcShape k_ic_bump[] = {
    {0xF05050, 0x801818, 1.8f, IC_HURT3, 0, IC_P(-60,110, -70,-20, -40,-100, 0,-120, 40,-100, 70,-20, 60,110, 0,130)},
    {0xF8C0C0, -1, 0, IC_HURT3, 0, IC_P(-30,-60, 0,-90, 10,-40, 0,20, -30,20)}};

/* The costumes, over the large faces of the game's own Jerry and Tom */
static const IcShape k_ic_thief[] = {
    {0x706030, IC_INK, 1.8f, IC_ALL, 0, IC_P(250,300, 230,200, 310,90, 470,40, 650,60, 770,140, 800,250, 700,290, 480,310)},
    {0x504420, -1, 0, IC_ALL, 0, IC_P(260,290, 240,220, 340,250, 520,260, 700,240, 790,220, 780,260, 660,290, 460,300)},
    {-1, 0x504420, 1.2f, IC_ALL | IC_LARGE, 1, IC_P(470,50, 420,140, 410,250)},
    {-1, 0x504420, 1.2f, IC_ALL | IC_LARGE, 1, IC_P(620,60, 630,150, 610,250)},
    {0x504420, IC_INK, 1.8f, IC_ALL, 0, IC_P(540,280, 680,230, 820,240, 920,310, 920,310, 820,320, 680,320)}};
static const IcShape k_ic_french[] = {
    {-1, IC_INK, 3.4f, IC_ALL, 1, IC_P(500,70, 520,10)},
    {0x282830, IC_INK, 1.8f, IC_ALL, 0, IC_P(220,270, 170,180, 260,90, 440,50, 640,50, 800,110, 850,200, 770,280, 600,300, 400,310)},
    {0x585868, -1, 0, IC_ALL, 0, IC_P(270,160, 380,100, 520,90, 400,130, 300,190)},
    {-1, 0x101010, 2.4f, IC_ALL, 1, IC_P(290,300, 480,320, 740,290)}};
static const IcShape k_ic_police[] = {
    {0x3850A0, IC_INK, 1.8f, IC_ALL, 0, IC_P(170,220, 60,140, 90,70, 260,20, 460,10, 640,60, 720,140, 600,220, 380,250)},
    {0x5870C8, -1, 0, IC_ALL, 0, IC_P(120,110, 260,50, 440,40, 580,70, 420,80, 240,100)},
    {0x182040, IC_INK, 1.4f, IC_ALL, 0, IC_P(160,200, 160,200, 360,230, 600,200, 600,200, 600,270, 600,270, 360,300, 170,270, 170,270)},
    {0x181820, IC_INK, 1.4f, IC_ALL, 0, IC_P(170,260, 360,280, 450,290, 320,340, 160,350, 50,330, 50,330, 90,280)},
    {0x606070, -1, 0, IC_ALL, 0, IC_P(100,310, 220,290, 340,300, 200,330)},
    {0xF8D030, 0x604808, 1.2f, IC_ALL, 0, IC_P(250,60, 300,90, 300,150, 250,200, 200,150, 200,90)}};
static const IcShape k_ic_tyrol[] = {
    {0xF8D848, IC_INK, 1.4f, IC_ALL, 0, IC_P(500,220, 540,100, 660,10, 660,10, 660,100, 570,210)},
    {-1, 0x907010, 1.1f, IC_ALL | IC_LARGE, 1, IC_P(530,200, 580,110, 640,40)},
    {0x208038, IC_INK, 1.8f, IC_ALL, 0, IC_P(170,270, 200,120, 290,40, 360,70, 450,40, 520,120, 560,260)},
    {0x40A858, -1, 0, IC_ALL, 0, IC_P(230,180, 260,90, 310,70, 300,140, 270,190)},
    {0xD02828, IC_INK, 1.2f, IC_ALL, 0, IC_P(180,200, 180,200, 360,220, 540,180, 540,180, 560,250, 560,250, 360,290, 170,270, 170,270)},
    {0x208038, IC_INK, 1.8f, IC_ALL, 0, IC_P(40,290, 40,290, 180,260, 360,280, 560,250, 700,190, 700,190, 660,270, 520,320, 340,340, 160,330)}};
static const IcShape k_ic_musket_j[] = {
    {0x601018, IC_INK, 1.8f, IC_ALL, 0, IC_P(120,270, 200,210, 400,200, 640,180, 850,160, 950,190, 900,260, 740,310, 520,330, 290,330, 160,310)},
    {0x801C28, IC_INK, 1.8f, IC_ALL, 0, IC_P(310,250, 310,130, 370,50, 520,30, 660,40, 730,110, 750,220, 740,240, 540,280)},
    {0xA83848, -1, 0, IC_ALL, 0, IC_P(350,170, 370,90, 450,60, 420,130, 390,190)},
    {0x2C1014, -1, 0, IC_ALL, 0, IC_P(310,200, 310,200, 530,230, 745,180, 745,180, 755,235, 755,235, 540,282, 310,255, 310,255)},
    {0xB8B4B0, IC_INK, 1.4f, IC_ALL, 0, IC_P(690,210, 700,100, 780,20, 900,10, 970,70, 960,150, 960,150, 900,110, 830,120, 760,180)},
    {-1, 0x686460, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(700,200, 760,110, 850,60, 930,70)}};
static const IcShape k_ic_winter[] = {
    {0x908070, IC_INK, 1.8f, IC_ALL, 0, IC_P(455,75, 465,30, 530,10, 595,30, 605,80, 540,110)},
    {0x207C96, IC_INK, 1.8f, IC_ALL, 0, IC_P(260,270, 285,175, 385,105, 530,85, 675,110, 765,180, 790,250, 540,290)},
    {0x48A8C0, -1, 0, IC_ALL, 0, IC_P(330,205, 370,145, 470,110, 430,160, 380,215)},
    {0x807060, IC_INK, 1.8f, IC_ALL, 0, IC_P(230,240, 330,230, 520,240, 710,215, 810,210, 830,260, 810,310, 700,320, 520,340, 330,335, 240,320, 215,280)},
    {-1, 0x584C40, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(330,240, 325,325)}, {-1, 0x584C40, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(460,245, 460,332)},
    {-1, 0x584C40, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(600,240, 610,325)}, {-1, 0x584C40, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(720,222, 735,312)}};
static const IcShape k_ic_sailor[] = {
    {0x243C88, IC_INK, 1.4f, IC_ALL, 0, IC_P(290,190, 290,190, 520,220, 760,170, 760,170, 760,240, 760,240, 520,290, 290,260, 290,260)},
    {0xF8F8F4, IC_INK, 1.8f, IC_ALL, 0, IC_P(230,170, 220,90, 330,50, 520,40, 720,40, 820,70, 820,140, 740,180, 520,215, 320,205)},
    {0xC8CCD8, -1, 0, IC_ALL, 0, IC_P(250,160, 330,180, 520,190, 720,155, 800,130, 740,170, 520,205, 330,195)}};
static const IcShape k_ic_musket_t[] = {
    {0x201C24, IC_INK, 1.8f, IC_ALL, 0, IC_P(20,240, 60,180, 200,190, 380,190, 580,160, 730,110, 780,140, 740,220, 600,290, 380,320, 160,310, 50,290)},
    {-1, 0x585464, 1.4f, IC_ALL, 1, IC_P(50,230, 200,215, 380,215, 580,185, 740,135)},
    {0x282430, IC_INK, 1.8f, IC_ALL, 0, IC_P(190,220, 200,90, 270,30, 390,20, 500,40, 550,190, 380,240)},
    {0x801820, -1, 0, IC_ALL, 0, IC_P(192,170, 192,170, 370,190, 540,145, 540,145, 552,190, 552,190, 380,240, 190,220, 190,220)},
    {0xF4ECD8, IC_INK, 1.4f, IC_ALL, 0, IC_P(500,190, 500,90, 570,20, 700,-10, 830,30, 870,110, 840,180, 840,180, 780,120, 690,110, 580,160)},
    {-1, 0xA89878, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(515,180, 580,90, 690,50, 800,70)}};
static const IcShape k_ic_holiday[] = {
    {0xE0C890, IC_INK, 1.8f, IC_ALL, 0, IC_P(90,220, 160,170, 360,180, 560,140, 650,140, 660,180, 570,240, 360,275, 170,275, 100,255)},
    {0xF0DCA8, IC_INK, 1.8f, IC_ALL, 0, IC_P(190,200, 190,200, 190,60, 190,60, 350,30, 510,40, 510,40, 540,165, 540,165, 370,215)},
    {0x1C3870, IC_INK, 1.0f, IC_ALL, 0, IC_P(190,140, 190,140, 360,150, 526,105, 526,105, 540,165, 540,165, 370,215, 190,200, 190,200)},
    {-1, 0xB89850, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(200,85, 360,75, 510,60)}, {-1, 0xB89850, 1.0f, IC_ALL | IC_LARGE, 1, IC_P(200,112, 360,112, 515,82)}};
static const IcShape k_ic_cowboy[] = {
    {0xC0A880, IC_INK, 1.8f, IC_ALL, 0, IC_P(-10,150, 60,170, 180,230, 380,240, 580,190, 700,90, 770,60, 760,170, 640,270, 400,320, 170,310, 40,240)},
    {0xD8C498, IC_INK, 1.8f, IC_ALL, 0, IC_P(180,250, 200,110, 260,20, 340,20, 380,50, 430,10, 510,20, 560,100, 590,210, 390,270)},
    {-1, 0x907850, 1.2f, IC_ALL | IC_LARGE, 1, IC_P(380,55, 370,110, 375,150)},
    {0xD02424, IC_INK, 1.2f, IC_ALL, 0, IC_P(188,190, 188,190, 380,210, 572,155, 572,155, 592,210, 592,210, 390,270, 180,250, 180,250)}};
static const IcShape k_ic_sheriff[] = {
    {0x201A1C, IC_INK, 1.8f, IC_ALL, 0, IC_P(-10,190, 60,190, 200,240, 420,250, 640,220, 800,130, 890,90, 900,170, 800,270, 640,320, 420,345, 200,330, 60,270)},
    {-1, 0x605458, 1.4f, IC_ALL, 1, IC_P(20,205, 200,262, 420,275, 650,242, 860,130)},
    {0x2C2428, IC_INK, 1.8f, IC_ALL, 0, IC_P(190,260, 200,120, 270,20, 370,15, 440,50, 510,10, 610,20, 670,110, 690,230, 440,290)},
    {0xB01C1C, IC_INK, 1.0f, IC_ALL, 0, IC_P(195,200, 195,200, 430,225, 680,175, 680,175, 692,232, 692,232, 440,290, 190,262, 190,262)},
    {0xF8D860, IC_INK, 1.0f, IC_ALL, 0, IC_P(400,120, 440,80, 480,120, 490,180, 440,220, 390,180)}};
static const IcShape k_ic_devil[] = {
    {0x282024, IC_INK, 1.7f, IC_ALL, 0, IC_P(230,190, 220,90, 250,0, 250,0, 300,80, 370,150)},
    {0x282024, IC_INK, 1.7f, IC_ALL, 0, IC_P(500,140, 540,70, 600,-10, 600,-10, 610,90, 620,170)}};
static const IcShape k_ic_skier[] = {
    {0xC02028, IC_INK, 1.8f, IC_ALL, 0, IC_P(150,280, 180,150, 300,50, 470,0, 650,10, 790,90, 860,230, 520,280)},
    {0xE05058, -1, 0, IC_ALL, 0, IC_P(260,190, 310,110, 420,60, 380,130, 320,210)},
    {0x909094, IC_INK, 1.8f, IC_ALL, 0, IC_P(120,280, 220,240, 420,220, 640,210, 830,210, 910,240, 960,340, 940,450, 890,440, 850,330, 640,290, 420,300, 230,330, 140,350)}};
static const IcShape k_ic_pilot[] = {
    {0x846040, IC_INK, 1.8f, IC_ALL, 0, IC_P(150,280, 180,150, 300,50, 470,0, 650,10, 790,90, 860,230, 520,280)},
    {0x503020, IC_INK, 1.8f, IC_ALL, 0, IC_P(120,280, 220,240, 420,220, 640,210, 830,210, 910,240, 960,340, 940,450, 890,440, 850,330, 640,290, 420,300, 230,330, 140,350)},
    {0xA8D4E8, 0x382818, 2.4f, IC_ALL, 0, IC_P(330,200, 350,110, 450,70, 550,110, 550,200, 450,230)},
    {0xA8D4E8, 0x382818, 2.4f, IC_ALL, 0, IC_P(600,190, 610,100, 700,80, 780,130, 780,200, 690,220)},
    {0xF0F8F8, -1, 0, IC_ALL, 0, IC_P(380,170, 420,110, 470,105, 420,170)}, {0xF0F8F8, -1, 0, IC_ALL, 0, IC_P(640,165, 670,110, 710,110, 675,165)}};
static const IcShape k_ic_beach[] = {
    {-1, 0xD82030, 3.2f, IC_ALL, 1, IC_P(520,500, 640,470, 745,455)},
    {0xD82030, IC_INK, 1.6f, IC_ALL, 0, IC_P(270,530, 270,530, 380,480, 540,410, 540,410, 555,520, 510,640, 400,685, 310,650, 275,590)},
    {0x20181C, IC_INK, 1.0f, IC_ALL, 0, IC_P(310,555, 400,515, 510,470, 515,530, 480,610, 400,645, 335,620)},
    {0x706878, -1, 0, IC_ALL, 0, IC_P(400,535, 440,515, 400,610, 365,615)},
    {0xD82030, IC_INK, 1.6f, IC_ALL, 0, IC_P(215,530, 215,530, 160,480, 85,430, 85,430, 85,530, 110,620, 160,640, 200,610)},
    {0x20181C, IC_INK, 1.0f, IC_ALL, 0, IC_P(195,545, 150,515, 110,490, 115,550, 135,600, 165,605, 188,585)},
    {-1, 0xD82030, 3.0f, IC_ALL, 1, IC_P(212,540, 240,525, 275,540)}};
static const IcShape k_ic_explorer[] = {
    {0x90B850, IC_INK, 1.7f, IC_ALL, 0, IC_P(20,390, 120,290, 300,250, 520,235, 740,270, 900,350, 960,470, 830,440, 640,370, 430,345, 220,365, 90,420)},
    {0xB4DC64, IC_INK, 1.7f, IC_ALL, 0, IC_P(200,300, 230,150, 330,60, 470,40, 610,90, 690,190, 720,300, 460,330)},
    {0xD4F090, -1, 0, IC_ALL, 0, IC_P(270,220, 310,130, 400,80, 370,150, 330,240)},
    {0x90B850, IC_INK, 1.0f, IC_ALL, 0, IC_P(204,250, 204,250, 450,275, 706,245, 706,245, 720,300, 720,300, 460,330, 200,300, 200,300)}};
static const IcShape k_ic_gala[] = {
    {0xB060F0, IC_INK, 1.2f, IC_ALL, 0, IC_P(300,790, 300,790, 470,790, 640,730, 640,730, 690,800, 690,800, 500,860, 320,850, 320,850)}};
/* the hat (nothing: no hat), and where the bump comes through it */
static const struct { const IcShape* s; int n; float top[2]; } k_ic_hat[OUT_END - OUT_THIEF] = {
    {k_ic_thief, (int)CB_N(k_ic_thief), {50, 6}}, {k_ic_french, (int)CB_N(k_ic_french), {48, 6}}, {k_ic_police, (int)CB_N(k_ic_police), {50, 4}}, {k_ic_tyrol, (int)CB_N(k_ic_tyrol), {38, 6}},
    {k_ic_musket_j, (int)CB_N(k_ic_musket_j), {50, 6}}, {NULL, 0, {0, 0}}, {k_ic_winter, (int)CB_N(k_ic_winter), {40, 8}}, {k_ic_sailor, (int)CB_N(k_ic_sailor), {50, 6}},
    {k_ic_musket_t, (int)CB_N(k_ic_musket_t), {38, 6}}, {NULL, 0, {0, 0}}, {k_ic_holiday, (int)CB_N(k_ic_holiday), {38, 6}}, {k_ic_cowboy, (int)CB_N(k_ic_cowboy), {38, 6}},
    {k_ic_sheriff, (int)CB_N(k_ic_sheriff), {0, 0}}, {k_ic_devil, (int)CB_N(k_ic_devil), {0, 0}}, {k_ic_skier, (int)CB_N(k_ic_skier), {0, 0}}, {k_ic_pilot, (int)CB_N(k_ic_pilot), {0, 0}},
    {k_ic_beach, (int)CB_N(k_ic_beach), {0, 0}}, {k_ic_explorer, (int)CB_N(k_ic_explorer), {0, 0}}, {k_ic_gala, (int)CB_N(k_ic_gala), {0, 0}}};
#ifdef TOMJERRY_MORE_H
#ifdef WO_PERSONAL
#include "tomjerry_wotw_icons.h"
#else
#include "tomjerry_more_icons.h"
#endif
#endif
/* all the shapes of Quackers', Spike's or Toodles' face, dressed or not */
static const IcShape* ic_parts(int who, int* n) {
    static const struct { const IcShape* s; int n; } k[4] = {
        {NULL, 0}, {k_ic_duck, (int)CB_N(k_ic_duck)}, {k_ic_spike, (int)CB_N(k_ic_spike)}, {k_ic_toodles, (int)CB_N(k_ic_toodles)}};
    static IcShape all[96];
#ifdef TOMJERRY_MORE_H
    if (wo_is(who)) {
        const int c = wo_face(who);
        *n = k_ic_more[c].n;
        memcpy(all, k_ic_more[c].s, sizeof *all * (size_t)*n);
        for (int i = 0; (who - CAST_MORE) & 1 && i < *n; ++i) for (int k = 0; k < 5 && k_ic_second[c][k][0]; ++k) {
            const int32_t from = k_ic_second[c][k][0], to = k_ic_second[c][k][1];
            if (k_ic_more[c].s[i].fill == from) all[i].fill = to;
            if (k_ic_more[c].s[i].line == from) all[i].line = to;
        }
        return all;
    }
#endif
    const int b = cb_base(who);
    *n = k[b].n;
    if (!cb_outfit(who)) return k[b].s;
    int m = 0;
    for (int i = who == OUT_BEACH ? 3 : 0; i < k[b].n; ++i, ++m) {       /* (the first three: her scarf) */
        all[m] = k[b].s[i];
        int32_t* f = &all[m].fill;
        if (b == CAST_TOODLES) *f = *f == 0xC080D0 ? 0x9048D8 : *f == 0x9858A8 || *f == 0xA060B0 ? 0x6C30B0 : *f;
        if (who != OUT_DEVIL) continue;
        *f = *f == 0x988880 ? 0xCC1A18 : *f == 0xF8DCB0 ? 0xE84838 : *f == 0xF8B0A8 ? 0x8C1010 : *f == 0xE83038 ? 0x282024 : *f;
    }
    memcpy(all + m, k_ic_hat[who - OUT_THIEF].s, sizeof *all * (size_t)k_ic_hat[who - OUT_THIEF].n);
    *n = m + k_ic_hat[who - OUT_THIEF].n;
    return all;
}
/* where the thief's mask goes: Jerry's fur in it changes colour */
static const int16_t k_ic_mask[] = {300,420, 460,340, 620,330, 760,310, 820,420, 800,530, 710,550, 600,600, 460,600, 340,540};

/* What shapes cover, CB_SS x CB_SS points a pixel: r, g, b sums and how many
 * (as cb_head_draw's). (x, y) of the drawing goes to (ox + sx x, oy + sy y). */
typedef struct { float ox, oy, sx, sy; } IcPlace;
#define IC_CURVE 10
static int ic_curve(float (*o)[2], const IcShape* s, const IcPlace* at) {
    const int n = s->n, last = s->open ? n - 1 : n;
    int m = 0;
    for (int i = 0; i < last; ++i) {
        float q[4][2];
        for (int k = 0; k < 4; ++k) {
            int j = i - 1 + k;
            j = s->open ? (j < 0 ? 0 : j >= n ? n - 1 : j) : (j + n) % n;
            q[k][0] = at->ox + at->sx * 0.1f * s->p[2 * j]; q[k][1] = at->oy + at->sy * 0.1f * s->p[2 * j + 1];
        }
        for (int t = 0; t < IC_CURVE; ++t) {
            const float f = (float)t / IC_CURVE, g = f * f, h = g * f;
            for (int a = 0; a < 2; ++a)
                o[m][a] = 0.5f * (2 * q[1][a] + (q[2][a] - q[0][a]) * f + (2 * q[0][a] - 5 * q[1][a] + 4 * q[2][a] - q[3][a]) * g + (3 * q[1][a] - q[0][a] - 3 * q[2][a] + q[3][a]) * h);
            ++m;
        }
    }
    if (s->open) { o[m][0] = at->ox + at->sx * 0.1f * s->p[2 * n - 2]; o[m][1] = at->oy + at->sy * 0.1f * s->p[2 * n - 1]; ++m; }
    return m;
}
static int ic_inside(const float (*c)[2], int m, float x, float y) {
    int in = 0;
    for (int i = 0, j = m - 1; i < m; j = i++)
        if ((c[i][1] > y) != (c[j][1] > y) && x < (c[j][0] - c[i][0]) * (y - c[i][1]) / (c[j][1] - c[i][1]) + c[i][0]) in ^= 1;
    return in;
}
static int ic_most(int a, int b) { return a > b ? a : b; }
static int ic_least(int a, int b) { return a < b ? a : b; }
/* px: w CB_SS x h CB_SS points, 0xFFRRGGBB or 0 */
static void ic_shapes(uint32_t* px, int w, int h, const IcShape* s, int n, int frame, int large, IcPlace at) {
    static float c[48 * IC_CURVE + 1][2];
    const float scale = (fabsf(at.sx) + fabsf(at.sy)) / 2.0f;
    for (; n--; ++s) {
        if (!(s->in >> frame & 1) || (s->in & IC_LARGE && !large) || (s->in & IC_SMALL && large)) continue;
        const int m = ic_curve(c, s, &at);
        float r = s->w * scale / 2.0f;
        if (!large && s->line >= 0) r = r * 1.15f > 0.48f ? r * 1.15f : 0.48f;
        float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
        for (int i = 0; i < m; ++i) for (int k = 0; k < 2; ++k) { if (c[i][k] < lo[k]) lo[k] = c[i][k]; if (c[i][k] > hi[k]) hi[k] = c[i][k]; }
        /* a row at a time, each piece of the outline only where it can reach */
        const int i0 = ic_most((int)((lo[0] - r) * CB_SS) - 1, 0), i1 = ic_least((int)((hi[0] + r) * CB_SS) + 1, w * CB_SS - 1);
        const int j0 = ic_most((int)((lo[1] - r) * CB_SS) - 1, 0), j1 = ic_least((int)((hi[1] + r) * CB_SS) + 1, h * CB_SS - 1);
        for (int j = j0; j <= j1; ++j) {
            const float y = ((float)j + 0.5f) / CB_SS;
            uint32_t* row = px + j * w * CB_SS;
            float cross[48 * IC_CURVE + 1];
            int nc = 0;
            if (s->fill >= 0) {
                for (int a = 0, b = m - 1; a < m; b = a++)
                    if ((c[a][1] > y) != (c[b][1] > y)) cross[nc++] = (c[b][0] - c[a][0]) * (y - c[a][1]) / (c[b][1] - c[a][1]) + c[a][0];
                if (nc) for (int i = i0; i <= i1; ++i) {
                    const float x = ((float)i + 0.5f) / CB_SS;
                    int in = 0;
                    for (int k = 0; k < nc; ++k) in ^= x < cross[k];
                    if (in) row[i] = 0xFF000000u | (uint32_t)s->fill;
                }
            }
            if (s->line >= 0) for (int k = 0; k < (s->open ? m - 1 : m); ++k) {
                const float *a = c[k], *b = c[(k + 1) % m], dx = b[0] - a[0], dy = b[1] - a[1], l = dx * dx + dy * dy;
                if (y < fminf(a[1], b[1]) - r - 0.01f || y > fmaxf(a[1], b[1]) + r + 0.01f) continue;
                const int e = ic_least((int)((fmaxf(a[0], b[0]) + r) * CB_SS) + 1, i1);
                for (int i = ic_most((int)((fminf(a[0], b[0]) - r) * CB_SS) - 1, i0); i <= e; ++i) {
                    const float x = ((float)i + 0.5f) / CB_SS;
                    float t = l > 0 ? ((x - a[0]) * dx + (y - a[1]) * dy) / l : 0;
                    t = t < 0 ? 0 : t > 1 ? 1 : t;
                    const float ex = a[0] + t * dx - x, ey = a[1] + t * dy - y;
                    if (ex * ex + ey * ey <= r * r) row[i] = 0xFF000000u | (uint32_t)s->line;
                }
            }
        }
    }
}
static void ic_sum(float* out, const uint32_t* px, int w, int h) {
    memset(out, 0, sizeof(float) * 4u * (size_t)(w * h));
    for (int j = 0; j < h * CB_SS; ++j) for (int i = 0; i < w * CB_SS; ++i) {
        const uint32_t p = px[j * w * CB_SS + i];
        if (!p) continue;
        float* o = out + 4 * (j / CB_SS * w + i / CB_SS);
        o[0] += (float)(p >> 16 & 255); o[1] += (float)(p >> 8 & 255); o[2] += (float)(p & 255); o[3] += 1.0f;
    }
}
static uint32_t s_ic_px[CB_PIC * CB_PIC * CB_SS * CB_SS];

/* where a face goes in its picture (CB_PIC square, or a small one), and its plaster and bump */
static IcPlace ic_place(int who, int frame, int large, float plaster[2], float bump[2]) {
    static const struct { float plaster[2], bump[2], box[4]; } k[4] = {
        {{0, 0}, {0, 0}, {0, 0, 0, 0}},
        {{29.7f, 48.4f}, {47.1f, 11.3f}, {4.0f, 0.0f, 98.0f, 76.0f}},
        {{65.8f, 61.7f}, {45.1f, 17.2f}, {1.0f, 0.0f, 92.0f, 86.0f}},
        {{54.0f, 65.1f}, {55.1f, 28.0f}, {7.0f, 1.0f, 99.0f, 84.0f}}};
    IcPlace at = {0, 0, 1, 1};
    who = cb_base(who);
    const float *b = who < 4 ? k[who].box : NULL, *pl = who < 4 ? k[who].plaster : NULL, *bu = who < 4 ? k[who].bump : NULL;
#ifdef TOMJERRY_MORE_H
    const int turned = wo_is(who) && !wo_tom(who);
    if (wo_is(who)) {
        const int c = wo_face(who);
        const float* l = k_ic_more[c].large;
        b = k_ic_more[c].box; pl = k_ic_more[c].plaster; bu = k_ic_more[c].bump;
        at = (IcPlace){l[0], l[1], l[2], l[3]};
    }
#endif
    if (!large) {
        at.sy = (float)CB_FACE_H / (b[3] - b[1]);
        at.sx = at.sy * 1.18f;                      /* (the game's small ones are a little wider too) */
        if (at.sx * (b[2] - b[0]) > (float)CB_FACE_W) at.sx = (float)CB_FACE_W / (b[2] - b[0]);
        at.ox = ((float)CB_FACE_W - at.sx * (b[0] + b[2])) / 2.0f; at.oy = -at.sy * b[1];
        if (frame & 1) { at.oy += (float)CB_FACE_H * 0.05f; at.sy *= 0.95f; }      /* a wince draws the head in */
    }
#ifdef TOMJERRY_MORE_H
    if (turned) { at.ox = (float)(large ? CB_PIC : CB_FACE_W) - at.ox; at.sx = -at.sx; }      /* Jerry's side looks to the right */
#endif
    memcpy(plaster, pl, sizeof(float) * 2); memcpy(bump, bu, sizeof(float) * 2);
    return at;
}
/* a whole face of Quackers, Spike or Toodles */
static void ic_face(float* out, int who, int frame, int large) {
    const int w = large ? CB_PIC : CB_FACE_W, h = large ? CB_PIC : CB_FACE_H;
    float plaster[2], bump[2];
    const IcPlace at = ic_place(who, frame, large, plaster, bump);
    memset(s_ic_px, 0, sizeof(uint32_t) * (size_t)(w * h * CB_SS * CB_SS));
    int n;
    const IcShape* all = ic_parts(who, &n);
    ic_shapes(s_ic_px, w, h, all, n, frame, large, at);
    IcPlace p = at;
    p.ox += at.sx * plaster[0]; p.oy += at.sy * plaster[1];
    ic_shapes(s_ic_px, w, h, who == CAST_TOODLES ? k_ic_plaster_pink : k_ic_plaster, (int)CB_N(k_ic_plaster), frame, large, p);
    p.ox = at.ox + at.sx * bump[0]; p.oy = at.oy + at.sy * bump[1];
    ic_shapes(s_ic_px, w, h, k_ic_bump, (int)CB_N(k_ic_bump), frame, large, p);
    ic_sum(out, s_ic_px, w, h);
}

/* a costume over a picture of the game's (r, g, b, 1 or 0 a pixel, 0..255) */
static void ic_dress(float* pic, int w, int h, int out, int frame, int large) {
    /* the small faces' heads, calm and wincing, against the large ones */
    static const IcPlace k_small[2][2] = {{{-1.5f, -1.2f, 0.47f, 0.40f}, {-1.0f, -0.4f, 0.47f, 0.40f}}, {{-1.0f, 0.2f, 0.45f, 0.40f}, {-0.6f, 1.0f, 0.45f, 0.40f}}};
    static float sum[CB_PIC * CB_PIC * 4];
    const int tom = cb_outfit_tom(out), n = out - OUT_THIEF;
    if (!k_ic_hat[n].s) return;
    const float* top = k_ic_hat[n].top;
    const IcPlace at = large ? (IcPlace){0, 0, 1, 1} : k_small[tom][frame & 1];
    /* Tom's far ear is under the hat */
    if (tom) for (int j = 0; j < (large ? 9 : 7 + (frame & 1)); ++j) for (int i = large ? 18 : 2; i < (large ? 52 : 26); ++i) pic[4 * (j * w + i) + 3] = 0;
    if (out == OUT_THIEF) {
        static float c[48 * IC_CURVE + 1][2];
        const IcShape mask = {-1, -1, 0, IC_ALL, 0, (uint8_t)(sizeof k_ic_mask / 4), k_ic_mask};
        const int m = ic_curve(c, &mask, &at);
        for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) {
            float* p = pic + 4 * (j * w + i);
            if (p[3] <= 0 || p[0] < 70.0f || p[0] - p[2] < 28.0f || p[0] > 205.0f || p[1] > p[0] - 12.0f || p[2] > p[1]) continue;
            if (!ic_inside((const float (*)[2])c, m, (float)i + 0.5f, (float)j + 0.5f)) continue;
            const float l = p[0] / 168.0f;
            p[0] = 48.0f * l; p[1] = 60.0f * l; p[2] = 140.0f * l;
        }
    }
    memset(s_ic_px, 0, sizeof(uint32_t) * (size_t)(w * h * CB_SS * CB_SS));
    ic_shapes(s_ic_px, w, h, k_ic_hat[n].s, k_ic_hat[n].n, frame, large, at);
    IcPlace p2 = at;
    p2.ox += at.sx * top[0]; p2.oy += at.sy * (top[1] + 8);
    ic_shapes(s_ic_px, w, h, k_ic_bump, (int)CB_N(k_ic_bump), frame, large, p2);
    ic_sum(sum, s_ic_px, w, h);
    for (int i = 0; i < w * h; ++i) {
        const float a = sum[4 * i + 3] / (CB_SS * CB_SS);
        float* p = pic + 4 * i;
        if (a <= 0 || (p[3] <= 0 && a < 0.5f)) continue;
        for (int c = 0; c < 3; ++c) p[c] = p[3] > 0 ? p[c] * (1 - a) + sum[4 * i + c] / (CB_SS * CB_SS) : sum[4 * i + c] / sum[4 * i + 3];
        p[3] = 1.0f;
    }
}

/* the TWO PLAYER page's picture of one: the frame and the ring of its side, the drawing over them */
static void ic_portrait(CbPortrait* o, const uint8_t* sheet, int who) {
    static CbPortrait was;
    static uint16_t pic[CB_PIC][CB_PIC];
    static float a[CB_PIC * CB_PIC * 4];
    static const uint16_t k_ring[2] = {0x02FF, 0x7E00}, k_in[2] = {0x7E00, 0x03BE}, k_navy = 0x2080, k_line = 0x8421;
    int role = cb_outfit(who) ? cb_outfit_tom(who) : who != CAST_QUACKERS;
#ifdef TOMJERRY_MORE_H
    if (wo_is(who)) role = wo_tom(who);
#endif
    const int over = cb_base(who) == CAST_OWN;      /* over the game's picture */
    cb_portrait_read(&was, sheet, role);
    if (over) {
        for (int i = 0; i < CB_PIC * CB_PIC; ++i) {
            const uint16_t c = was.pal[was.px[i / CB_PIC][i % CB_PIC]];
            for (int k = 0; k < 3; ++k) a[4 * i + k] = (float)((c >> 5 * k & 31) << 3);
            a[4 * i + 3] = c ? 1.0f : 0.0f;
        }
        ic_dress(a, CB_PIC, CB_PIC, who, 0, 1);
    } else ic_face(a, who, 0, 1);
    for (int j = 0; j < CB_PIC; ++j) for (int i = 0; i < CB_PIC; ++i) {
        const float* p = a + 4 * (j * CB_PIC + i);
        uint16_t c = 0;
        if (!over) {
            const float d = hypotf((float)i - 49.5f, (float)j - 52.5f);
            if (j < 71) c = d > 41.0f ? 0 : d > 40.0f ? k_line : d > 35.0f ? k_ring[role] : d > 34.0f ? k_line : k_in[role];
            else if (role && j < 93 && i > 9 && i < 88) c = j < 75 || j > 90 || i < 13 || i > 85 ? k_navy : 0;      /* Tom's chin is there */
            else c = was.pal[was.px[j][i]];
        }
        const float full = over ? 1.0f : CB_SS * CB_SS;
        if (p[3] > 0 && (c || p[3] >= full / 2)) {      /* its edge fades into the ring */
            const float f = c ? p[3] / full : 1.0f;
            uint16_t v = 0x8000;
            for (int k = 0; k < 3; ++k) { const int t = (int)(p[k] / p[3] * f + (float)((c >> 5 * k & 31) << 3) * (1 - f)) >> 3; v |= (uint16_t)((t > 31 ? 31 : t) << 5 * k); }
            c = v;
        }
        pic[j][i] = c;
    }
    cb_portrait_colours(o, pic);
}
/* one of the eight by the health bar */
static int ic_small(CbFace* o, const uint8_t* sheet, const uint8_t* inf, int who, int frame) {
    static float a[CB_FACE_W * CB_FACE_H * 4];
    if (cb_base(who) == CAST_OWN) {
        CbFace own;
        if (!cb_face_read(&own, sheet, inf, (cb_outfit_tom(who) ? IC_TOM : IC_JERRY) + frame)) return 0;
        for (int i = 0; i < CB_FACE_W * CB_FACE_H; ++i) {
            const uint16_t c = own.pal[own.px[i / CB_FACE_W][i % CB_FACE_W]];
            for (int k = 0; k < 3; ++k) a[4 * i + k] = (float)((c >> 5 * k & 31) << 3);
            a[4 * i + 3] = c ? 1.0f : 0.0f;
        }
        ic_dress(a, CB_FACE_W, CB_FACE_H, who, frame, 0);
        for (int i = 0; i < CB_FACE_W * CB_FACE_H; ++i) for (int k = 0; k < 4; ++k) a[4 * i + k] *= CB_SS * CB_SS;
    } else ic_face(a, who, frame, 0);
    return cb_face_make(o, a, 0);
}
#endif
