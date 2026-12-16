/*
 * plasma_tables.h - GENERATED FILE, DO NOT EDIT BY HAND.
 *
 * Regenerate with:
 *     python3 tools/generate_plasma.py -o src/effects/plasma_tables.h
 *
 * Sine table and 10.6 phase constants for the plasma effect
 * (src/effects/plasma.c), ported from the Python PoC.
 *
 * PHASE FORMAT (10.6 fixed point in a UWORD):
 *   - one full sine period = 65536 phase units
 *   - table index = phase >> 6   (top 10 bits, 0..1023)
 *   - low 6 bits  = fraction of a table step
 *   - UWORD overflow IS the modulo-one-period wrap: phase sums
 *     are formed in 32-bit int, truncated to UWORD, then shifted.
 *     Never mask, never clamp - the wrap is the feature.
 *
 * Sine table values are (sin + 1) * 25.5 in 0..51, so the sum
 * of five lookups is exactly 0..255 = the palette index.
 * The Python PoC's palette[] lookup and clamp are not needed here.
 *
 * Phase constants were converted from the PoC's radian values with
 *     phase = round(rad * 65536 / (2*pi))
 * which absorbs the /2*pi of  int((angle/2pi)*1024) into the
 * constant, leaving only integer multiply/add/shift at runtime.
 */

#ifndef __PLASMA_TABLES_H__
#define __PLASMA_TABLES_H__

#include <exec/types.h>

/* Spatial frequencies: phase units per pixel */
#define PLASMA_PHASE_A 626  /* a = 0.060 rad/px, vertical stripes */
#define PLASMA_PHASE_B 417  /* b = 0.040 rad/px, horizontal stripes */
#define PLASMA_PHASE_C 522  /* c = 0.050 rad/px, diagonal stripes */
#define PLASMA_PHASE_D 834  /* d = 0.080 rad/px, static rings */
#define PLASMA_PHASE_E 626  /* e = 0.060 rad/px, rings around moving center */

/* Temporal speeds: phase units per frame (t = frame counter) */
#define PLASMA_PHASE_K 313  /* k = 0.030 rad/frame */
#define PLASMA_PHASE_J 219  /* j = 0.021 rad/frame */
#define PLASMA_PHASE_M 177  /* m = 0.017 rad/frame */
#define PLASMA_PHASE_N 469  /* n = 0.045 rad/frame */
#define PLASMA_PHASE_P 261  /* p = 0.025 rad/frame */

/* Lissajous center speeds: phase units per frame */
#define PLASMA_CX_SPEED 115  /* 0.011 rad/frame, one oscillation per ~569 frames */
#define PLASMA_CY_SPEED 73  /* 0.007 rad/frame, one oscillation per ~897 frames */

#define PLASMA_SINE_TABLE_SIZE 1024
#define PLASMA_SINE_TABLE_MAX 51  /* five terms sum to exactly 0..255 */

/**
 * @brief One full sine period (2*pi) in 1024 UBYTE entries, 0..51.
 *
 * Entry i = round((sin(2*pi*i/1024) + 1) * 25.5). The +1 shift and
 * the 25.5 scale are baked in so the plasma needs no runtime
 * range conversion: table/PLASMA_SINE_TABLE_MAX == (sin+1)/2.
 */
static const UBYTE sinTable[PLASMA_SINE_TABLE_SIZE] = {
    26, 26, 26, 26, 26, 26, 26, 27, 27, 27, 27, 27, 27, 28, 28, 28,
    28, 28, 28, 28, 29, 29, 29, 29, 29, 29, 30, 30, 30, 30, 30, 30,
    30, 31, 31, 31, 31, 31, 31, 32, 32, 32, 32, 32, 32, 32, 33, 33,
    33, 33, 33, 33, 33, 34, 34, 34, 34, 34, 34, 35, 35, 35, 35, 35,
    35, 35, 36, 36, 36, 36, 36, 36, 36, 37, 37, 37, 37, 37, 37, 37,
    38, 38, 38, 38, 38, 38, 38, 38, 39, 39, 39, 39, 39, 39, 39, 40,
    40, 40, 40, 40, 40, 40, 40, 41, 41, 41, 41, 41, 41, 41, 41, 42,
    42, 42, 42, 42, 42, 42, 42, 43, 43, 43, 43, 43, 43, 43, 43, 43,
    44, 44, 44, 44, 44, 44, 44, 44, 44, 44, 45, 45, 45, 45, 45, 45,
    45, 45, 45, 46, 46, 46, 46, 46, 46, 46, 46, 46, 46, 46, 47, 47,
    47, 47, 47, 47, 47, 47, 47, 47, 47, 47, 48, 48, 48, 48, 48, 48,
    48, 48, 48, 48, 48, 48, 48, 48, 49, 49, 49, 49, 49, 49, 49, 49,
    49, 49, 49, 49, 49, 49, 49, 49, 50, 50, 50, 50, 50, 50, 50, 50,
    50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50,
    51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51,
    51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51,
    51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51,
    51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51, 51,
    51, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50,
    50, 50, 50, 50, 50, 50, 50, 50, 50, 49, 49, 49, 49, 49, 49, 49,
    49, 49, 49, 49, 49, 49, 49, 49, 49, 48, 48, 48, 48, 48, 48, 48,
    48, 48, 48, 48, 48, 48, 48, 47, 47, 47, 47, 47, 47, 47, 47, 47,
    47, 47, 47, 46, 46, 46, 46, 46, 46, 46, 46, 46, 46, 46, 45, 45,
    45, 45, 45, 45, 45, 45, 45, 44, 44, 44, 44, 44, 44, 44, 44, 44,
    44, 43, 43, 43, 43, 43, 43, 43, 43, 43, 42, 42, 42, 42, 42, 42,
    42, 42, 41, 41, 41, 41, 41, 41, 41, 41, 40, 40, 40, 40, 40, 40,
    40, 40, 39, 39, 39, 39, 39, 39, 39, 38, 38, 38, 38, 38, 38, 38,
    38, 37, 37, 37, 37, 37, 37, 37, 36, 36, 36, 36, 36, 36, 36, 35,
    35, 35, 35, 35, 35, 35, 34, 34, 34, 34, 34, 34, 33, 33, 33, 33,
    33, 33, 33, 32, 32, 32, 32, 32, 32, 32, 31, 31, 31, 31, 31, 31,
    30, 30, 30, 30, 30, 30, 30, 29, 29, 29, 29, 29, 29, 28, 28, 28,
    28, 28, 28, 28, 27, 27, 27, 27, 27, 27, 26, 26, 26, 26, 26, 26,
    26, 25, 25, 25, 25, 25, 25, 24, 24, 24, 24, 24, 24, 23, 23, 23,
    23, 23, 23, 23, 22, 22, 22, 22, 22, 22, 21, 21, 21, 21, 21, 21,
    21, 20, 20, 20, 20, 20, 20, 19, 19, 19, 19, 19, 19, 19, 18, 18,
    18, 18, 18, 18, 18, 17, 17, 17, 17, 17, 17, 16, 16, 16, 16, 16,
    16, 16, 15, 15, 15, 15, 15, 15, 15, 14, 14, 14, 14, 14, 14, 14,
    13, 13, 13, 13, 13, 13, 13, 13, 12, 12, 12, 12, 12, 12, 12, 11,
    11, 11, 11, 11, 11, 11, 11, 10, 10, 10, 10, 10, 10, 10, 10,  9,
     9,  9,  9,  9,  9,  9,  9,  8,  8,  8,  8,  8,  8,  8,  8,  8,
     7,  7,  7,  7,  7,  7,  7,  7,  7,  7,  6,  6,  6,  6,  6,  6,
     6,  6,  6,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  4,  4,
     4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  3,  3,  3,  3,  3,  3,
     3,  3,  3,  3,  3,  3,  3,  3,  2,  2,  2,  2,  2,  2,  2,  2,
     2,  2,  2,  2,  2,  2,  2,  2,  1,  1,  1,  1,  1,  1,  1,  1,
     1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,
     0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
     0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
     0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
     0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
     0,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,  1,
     1,  1,  1,  1,  1,  1,  1,  1,  1,  2,  2,  2,  2,  2,  2,  2,
     2,  2,  2,  2,  2,  2,  2,  2,  2,  3,  3,  3,  3,  3,  3,  3,
     3,  3,  3,  3,  3,  3,  3,  4,  4,  4,  4,  4,  4,  4,  4,  4,
     4,  4,  4,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  5,  6,  6,
     6,  6,  6,  6,  6,  6,  6,  7,  7,  7,  7,  7,  7,  7,  7,  7,
     7,  8,  8,  8,  8,  8,  8,  8,  8,  8,  9,  9,  9,  9,  9,  9,
     9,  9, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11,
    11, 11, 12, 12, 12, 12, 12, 12, 12, 13, 13, 13, 13, 13, 13, 13,
    13, 14, 14, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15, 16,
    16, 16, 16, 16, 16, 16, 17, 17, 17, 17, 17, 17, 18, 18, 18, 18,
    18, 18, 18, 19, 19, 19, 19, 19, 19, 19, 20, 20, 20, 20, 20, 20,
    21, 21, 21, 21, 21, 21, 21, 22, 22, 22, 22, 22, 22, 23, 23, 23,
    23, 23, 23, 23, 24, 24, 24, 24, 24, 24, 25, 25, 25, 25, 25, 25
};

/**
 * @brief Sine lookup in the 10.6 phase format.
 *
 * @param phase  Phase in 10.6 units (65536 = one period). Must be
 *               passed as a value already truncated to UWORD -
 *               the UWORD truncation is the mod-one-period wrap.
 * @return       Sine value scaled to 0..PLASMA_SINE_TABLE_MAX.
 */
#define PLASMA_SIN(phase) (sinTable[(UWORD)(phase) >> 6])

#endif /* __PLASMA_TABLES_H__ */
