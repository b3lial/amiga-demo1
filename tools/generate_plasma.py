#!/usr/bin/env python3
"""
Generate the plasma lookup tables and phase constants for src/effects/plasma.c.

Outputs a single C header (src/effects/plasma_tables.h) containing:

  1. sinTable[1024] - a UBYTE sine table covering one full period (2*pi).
     Each entry is  round((sin(2*pi*i/1024) + 1) * 25.5)  -> range 0..51.
     Scaling rationale: the plasma pixel value is the sum of FIVE sine terms,
     and each chunky pixel is one byte (a palette index 0..255). With entries
     in 0..51, five of them sum to exactly 0..255 - no offset, no division,
     no clamping needed at runtime.

  2. Phase constants in the 10.6 fixed-point "phase format" used by the C port
     of the plasma PoC:
        - a UWORD phase holds one sine period as 65536 units
        - the table index is the top 10 bits:  index = phase >> 6  (0..1023)
        - the lower 6 bits are the fraction of a table step
        - UWORD overflow (mod 65536) IS the modulo-one-period wrap, so no
          masking or % is ever needed in the C code

     The original PoC constants are in RADIANS (per pixel or per frame).
     The conversion bakes the 1/(2*pi) factor into every constant once, offline:

        phase_constant = round(v * 65536 / (2*pi))      (nearest rounding)

     so that at runtime only integer multiply / add / shift remain:

        Python:  index = int((x*a + t*k) / (2*pi) * 1024) % 1024
        C:       index = (UWORD)(x*A + phaseK) >> 6

     (x*a becomes x*A, t*k becomes phaseK = frame*K, and both the /2*pi and
     the %1024 are absorbed by the pre-converted constants and the free UWORD
     wrap.)

Usage (same conventions as tools/generate_circle.py):
    python3 tools/generate_plasma.py                 # print header to stdout
    python3 tools/generate_plasma.py -o src/effects/plasma_tables.h

The generated header is committed to the repo; re-run this script whenever the
PoC constants below change.
"""

import math
import sys
import argparse

# ----------------------------------------------------------------------------
# Constants of the Python PoC (radians). Changing a value here and re-running
# the script regenerates plasma_tables.h.
# ----------------------------------------------------------------------------

SINE_TABLE_SIZE = 1024

# Spatial frequencies: radians per pixel
RAD_A = 0.06    # sin(x*a + t*k)  - vertical wave stripes
RAD_B = 0.04    # sin(y*b + t*j)  - horizontal wave stripes
RAD_C = 0.05    # sin((x+y)*c + t*m) - diagonal stripes
RAD_D = 0.08    # sin(sqrt(x^2+y^2)*d + t*n) - static rings (corner 0,0)
RAD_E = 0.06    # sin(dist(x-cx,y-cy)*e + t*p) - rings around moving center

# Temporal speeds: radians per frame
RAD_K = 0.03
RAD_J = 0.021
RAD_M = 0.017
RAD_N = 0.045
RAD_P = 0.025

# Lissajous center speeds: radians per frame (cx, cy wander the screen)
RAD_CX = 0.011
RAD_CY = 0.007

# Table scaling: five terms of 0..PLASMA_SINE_TABLE_MAX must sum to 0..255
SINE_TABLE_MAX = 51  # round((1 + 1) * 25.5); entries = round((sin+1) * 25.5)

# Half resolution render size; MUST match PLASMA_CHUNKY_WIDTH/HEIGHT in
# src/effects/plasma.h (the center tables below are sized from it)
CHUNKY_WIDTH = 160
CHUNKY_HEIGHT = 128


def nearest_round(v):
    """Round to nearest integer (away from zero on .5), deterministic.

    Python's built-in round() uses banker's rounding, which would make the
    generated constants depend on the accidental parity of the value; this
    always rounds .5 up, matching the 'nearest rounding' design decision.
    """
    return int(math.floor(v + 0.5))


def rad_to_phase(rad):
    """Convert a radian constant to 10.6 phase units (65536 = one period)."""
    return nearest_round(rad * 65536.0 / (2.0 * math.pi))


def generate_sine_table():
    """1024 entries in 0..51 covering exactly one full sine period."""
    values = []
    for i in range(SINE_TABLE_SIZE):
        angle = 2.0 * math.pi * i / SINE_TABLE_SIZE
        values.append(nearest_round((math.sin(angle) + 1.0) * 25.5))
    return values


def generate_center_tables():
    """Full pixel resolution Lissajous center paths, 0..W / 0..H.

    The first port derived cx/cy from the 0..51 sine table:
        cx = sinTable[idx] * W / 51
    which is algebraically right but quantizes the center to 52 positions,
    i.e. ~3 px jumps every few frames (the table value changes only ~0.2
    levels per frame). The rings of term 5 jumped with it and the motion
    read as stutter. These tables map the phase index directly to whole
    pixel coordinates (~1 px steps), like the PoC's continuous sine.
    """
    cx = [nearest_round(CHUNKY_WIDTH / 2 + CHUNKY_WIDTH / 2 *
                        math.sin(2 * math.pi * i / SINE_TABLE_SIZE))
          for i in range(SINE_TABLE_SIZE)]
    cy = [nearest_round(CHUNKY_HEIGHT / 2 + CHUNKY_HEIGHT / 2 *
                        math.sin(2 * math.pi * i / SINE_TABLE_SIZE))
          for i in range(SINE_TABLE_SIZE)]
    return cx, cy


def format_table(values, per_line=16):
    """Format the table as a C initialiser list, `per_line` values per row."""
    lines = []
    for start in range(0, len(values), per_line):
        chunk = values[start:start + per_line]
        row = ", ".join("%2d" % v for v in chunk)
        if start + per_line < len(values):
            row += ","
        lines.append("    " + row)
    return "\n".join(lines)


def generate_header():
    table = generate_sine_table()
    out = []

    out.append("/*")
    out.append(" * plasma_tables.h - GENERATED FILE, DO NOT EDIT BY HAND.")
    out.append(" *")
    out.append(" * Regenerate with:")
    out.append(" *     python3 tools/generate_plasma.py -o src/effects/plasma_tables.h")
    out.append(" *")
    out.append(" * Sine table and 10.6 phase constants for the plasma effect")
    out.append(" * (src/effects/plasma.c), ported from the Python PoC.")
    out.append(" *")
    out.append(" * PHASE FORMAT (10.6 fixed point in a UWORD):")
    out.append(" *   - one full sine period = 65536 phase units")
    out.append(" *   - table index = phase >> 6   (top 10 bits, 0..1023)")
    out.append(" *   - low 6 bits  = fraction of a table step")
    out.append(" *   - UWORD overflow IS the modulo-one-period wrap: phase sums")
    out.append(" *     are formed in 32-bit int, truncated to UWORD, then shifted.")
    out.append(" *     Never mask, never clamp - the wrap is the feature.")
    out.append(" *")
    out.append(" * Sine table values are (sin + 1) * 25.5 in 0..51, so the sum")
    out.append(" * of five lookups is exactly 0..255 = the palette index.")
    out.append(" * The Python PoC's palette[] lookup and clamp are not needed here.")
    out.append(" *")
    out.append(" * Phase constants were converted from the PoC's radian values with")
    out.append(" *     phase = round(rad * 65536 / (2*pi))")
    out.append(" * which absorbs the /2*pi of  int((angle/2pi)*1024) into the")
    out.append(" * constant, leaving only integer multiply/add/shift at runtime.")
    out.append(" */")
    out.append("")
    out.append("#ifndef __PLASMA_TABLES_H__")
    out.append("#define __PLASMA_TABLES_H__")
    out.append("")
    out.append("#include <exec/types.h>")
    out.append("")

    # --- phase constants ---
    out.append("/* Spatial frequencies: phase units per pixel */")
    out.append("#define PLASMA_PHASE_A %d  /* a = %.3f rad/px, vertical stripes */" % (rad_to_phase(RAD_A), RAD_A))
    out.append("#define PLASMA_PHASE_B %d  /* b = %.3f rad/px, horizontal stripes */" % (rad_to_phase(RAD_B), RAD_B))
    out.append("#define PLASMA_PHASE_C %d  /* c = %.3f rad/px, diagonal stripes */" % (rad_to_phase(RAD_C), RAD_C))
    out.append("#define PLASMA_PHASE_D %d  /* d = %.3f rad/px, static rings */" % (rad_to_phase(RAD_D), RAD_D))
    out.append("#define PLASMA_PHASE_E %d  /* e = %.3f rad/px, rings around moving center */" % (rad_to_phase(RAD_E), RAD_E))
    out.append("")
    out.append("/* Temporal speeds: phase units per frame (t = frame counter) */")
    out.append("#define PLASMA_PHASE_K %d  /* k = %.3f rad/frame */" % (rad_to_phase(RAD_K), RAD_K))
    out.append("#define PLASMA_PHASE_J %d  /* j = %.3f rad/frame */" % (rad_to_phase(RAD_J), RAD_J))
    out.append("#define PLASMA_PHASE_M %d  /* m = %.3f rad/frame */" % (rad_to_phase(RAD_M), RAD_M))
    out.append("#define PLASMA_PHASE_N %d  /* n = %.3f rad/frame */" % (rad_to_phase(RAD_N), RAD_N))
    out.append("#define PLASMA_PHASE_P %d  /* p = %.3f rad/frame */" % (rad_to_phase(RAD_P), RAD_P))
    out.append("")
    out.append("/* Lissajous center speeds: phase units per frame */")
    out.append("#define PLASMA_CX_SPEED %d  /* 0.011 rad/frame, one oscillation per ~%d frames */" % (rad_to_phase(RAD_CX), int(65536 / rad_to_phase(RAD_CX))))
    out.append("#define PLASMA_CY_SPEED %d  /* 0.007 rad/frame, one oscillation per ~%d frames */" % (rad_to_phase(RAD_CY), int(65536 / rad_to_phase(RAD_CY))))
    out.append("")

    # --- sine table ---
    out.append("#define PLASMA_SINE_TABLE_SIZE %d" % SINE_TABLE_SIZE)
    out.append("#define PLASMA_SINE_TABLE_MAX %d  /* five terms sum to exactly 0..255 */" % SINE_TABLE_MAX)
    out.append("")
    out.append("/**")
    out.append(" * @brief One full sine period (2*pi) in %d UBYTE entries, 0..%d." % (SINE_TABLE_SIZE, SINE_TABLE_MAX))
    out.append(" *")
    out.append(" * Entry i = round((sin(2*pi*i/%d) + 1) * 25.5). The +1 shift and" % SINE_TABLE_SIZE)
    out.append(" * the 25.5 scale are baked in so the plasma needs no runtime")
    out.append(" * range conversion: table/PLASMA_SINE_TABLE_MAX == (sin+1)/2.")
    out.append(" */")
    out.append("static const UBYTE sinTable[PLASMA_SINE_TABLE_SIZE] = {")
    out.append(format_table(table))
    out.append("};")
    out.append("")

    # --- Lissajous center tables (full pixel resolution) ---
    cx_tab, cy_tab = generate_center_tables()
    out.append("/**")
    out.append(" * @brief Lissajous center path x, 0..%d in %d UBYTE entries."
               % (CHUNKY_WIDTH, SINE_TABLE_SIZE))
    out.append(" *")
    out.append(" * Entry i = round(W/2 + W/2*sin(2*pi*i/%d)), i.e. the PoC's" % SINE_TABLE_SIZE)
    out.append(" * cx = W/2 + W/2*sin(...) at whole pixel resolution (~1 px steps).")
    out.append(" * Deriving cx from sinTable instead quantized it to 52 positions")
    out.append(" * (~3 px jumps every few frames) - see generate_center_tables().")
    out.append(" */")
    out.append("static const UBYTE centerXTable[PLASMA_SINE_TABLE_SIZE] = {")
    out.append(format_table(cx_tab))
    out.append("};")
    out.append("")
    out.append("/** @brief Lissajous center path y, 0..%d, same scheme as centerXTable. */"
               % CHUNKY_HEIGHT)
    out.append("static const UBYTE centerYTable[PLASMA_SINE_TABLE_SIZE] = {")
    out.append(format_table(cy_tab))
    out.append("};")
    out.append("")
    out.append("/**")
    out.append(" * @brief Sine lookup in the 10.6 phase format.")
    out.append(" *")
    out.append(" * @param phase  Phase in 10.6 units (65536 = one period). Must be")
    out.append(" *               passed as a value already truncated to UWORD -")
    out.append(" *               the UWORD truncation is the mod-one-period wrap.")
    out.append(" * @return       Sine value scaled to 0..PLASMA_SINE_TABLE_MAX.")
    out.append(" */")
    out.append("#define PLASMA_SIN(phase) (sinTable[(UWORD)(phase) >> 6])")
    out.append("")
    out.append("#endif /* __PLASMA_TABLES_H__ */")
    out.append("")

    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(
        description="Generate the plasma sine table and 10.6 phase constants header"
    )
    parser.add_argument(
        "-o", "--output",
        type=str,
        help="Output file (default: stdout)"
    )

    args = parser.parse_args()

    header = generate_header()

    if args.output:
        with open(args.output, 'w') as f:
            f.write(header)
        print(f"Generated plasma tables written to {args.output}", file=sys.stderr)
    else:
        print(header)


if __name__ == "__main__":
    main()
