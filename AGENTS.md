# Notes for AI agents working on this repo

## Standing requirements

- **Documentation is a first-class deliverable.** Every new or modified source
  file needs good documentation: file-level comments explaining purpose and
  approach, function/block comments explaining *why* (algorithms, fixed-point
  formats, hardware constraints), and doxygen-style `@brief`/`@param` comments
  for public functions in headers (see `src/gfx/doublebuffer.h` as the style
  reference). The user has explicitly asked for this so the reasoning survives
  beyond a few weeks. Do not treat comments as optional polish.

- **Plasma-specific documentation requirements** (these exact points confused
  the user during design and MUST be explained in the code, at the place where
  they apply):
  - The 10.6 phase format: `UWORD`, 65536 = one full sine period, table index
    = `phase >> 6`, and `UWORD` overflow *is* the modulo-one-period wrap
    (deliberate, never "fix" it).
  - Why phase sums are formed in 32-bit `int` and only then truncated to
    `UWORD` (the wrap must happen at the right moment).
  - The 8.8 distance format in the init-time sqrt: why the input is shifted
    `<< 16` (sqrt(v·2^16) = sqrt(v)·256 buys 8 fractional bits), why the
    shifted value needs `ULONG` (max 2.75e9 overflows *signed* 32-bit int),
    and why the `dist88 · D >> 8` multiply needs `LONG`.
  - The 8.8 scheme only works while the screen diagonal < 256 px (plasma runs
    at 160×128, diagonal ≈ 205) — warn against enlarging the chunky dimensions.
  - `bigDist` is offset-biased (centered on [0,0], row 128/col 160 = distance
    0) because `x − cx` is negative for half the screen; direct negative
    indexing would read out of bounds. The window pointer per row encodes this.
  - The translation-invariance idea: distances to a moving center are precomputed
    once from the origin; per frame only a sliding window moves (no per-pixel
    sqrt/pow/multiply anywhere in the render loop).
  - The Lissajous center: two sines with different speeds → slowly wandering,
    effectively non-repeating path; `sinTable[...] · W / 51` reproduces Python's
    `W/2 + W/2·sin(...)` because the table stores `(sin+1)·25.5` (0..51).
  - Why `fixedpoint.h` (8.8/24.8, saturation semantics) and libm `sqrt()` are
    NOT used here (wrong format, wrong wrap semantics, soft-float/noixemul).

## Plasma effect (src/effects/plasma.c) - IMPLEMENTED Dec 2026

Status: implemented and verified on the host (stub-header unit tests:
isqrt32 exhaustive + distance-table invariants PASS; frame dumps match the
Python PoC within <= 6 palette levels for the first ~600 frames, <= 10 at
t=2000 due to accumulated rounding of the phase constants - inherent to the
integer port, not a bug).

Performance finding (2026-12, on the TF060): the effect ran at ~10 fps.
Instrumentation (vsync-tick clock from CIA A TOD, 50 Hz) attributed ~80 ms
per frame to `BitMapScale()` + `WaitBlit()` (chip->chip 2x planar scale),
while computePlasma was ~10 ms and c2p ~0. Fix: drop the blitter scaling
entirely - duplicate pixels 2x in the chunky domain on the CPU (~1 ms) and
run the c2p straight into the full size destination bitmap. `smallBitmap`,
`BitMapScale` and `WaitBlit` are gone from plasma.c. Lesson: never assume
graphics.library's BitMapScale is fast for planar 2x - measure first.

Temporary diagnostics still in the tree (remove once 50 fps is confirmed):
plasma.c diag block + getVblankTicks(), dbDiag counters in doublebuffer.c/h.
Note: writeLogFS() had an unbounded vsprintf into a 120-byte buffer (latent
crash); now uses vsnprintf - keep that fix.

Design that was implemented:

1. New `tools/generate_plasma.py` (style of `tools/generate_circle.py`) that
   emits `src/effects/plasma_tables.h` containing:
   - `sinTable[1024]` as `static const UBYTE`, entries
     `round((sin(2*pi*i/1024) + 1) * 25.5)` -> 0..51, five terms sum to 0..255.
   - Phase constants in 10.6 format (`UWORD`, 65536 = one full period,
     index = `phase >> 6`, `UWORD` overflow = free modulo wrap), converted from
     the Python PoC's radian constants with `round(v * 65536 / (2*pi))`
     (nearest rounding): A=626 (a=0.06), B=417 (b=0.04), C=522 (c=0.05),
     D=834 (d=0.08), E=626 (e=0.06), K=313, J=219, M=177, N=469, P=261,
     CX_SPEED=115 (0.011), CY_SPEED=73 (0.007).
   - Header comment documenting the radian -> 10.6 derivation.
2. Rework `src/effects/plasma.c`:
   - New context data (~201 KB fast RAM, `MEMF_FAST | MEMF_CLEAR`):
     per-frame `colTerm[160]`, `rowTerm[128]`, `diagTerm[287]` (UBYTE);
     init-once `radial[128][160]` and `bigDist[256][320]` (UWORD phase units).
   - Distance tables built at init with the 8.8 sqrt trick: integer sqrt of
     `(x*x + y*y) << 16`, then `(dist88 * D) >> 8` in a LONG, truncated to
     UWORD (overflow wrap is intentional = mod one period). Avoids banding
     from naive truncated sqrt (~6.5 table steps of error).
   - `computePlasma()`: per frame compute `phaseK/J/M/N/P = (UWORD)(frame * K)`
     etc., rebuild the three term tables (575 lookups), Lissajous center
     `cx = sinTable[(frame*CX_SPEED) >> 6] * 160 / 51` (integer center, known
     deliberate deviation from Python's float center), then inner loop per
     pixel: `colTerm[x] + rowTerm[y] + diagTerm[x+y]
     + sinTable[(rad[x] + phaseN) >> 6] + sinTable[(dist[x] + phaseP) >> 6]`
     with `dist` a moving window `&bigDist[y - cy + 128][160 - cx]`.
     No multiply/sqrt/float/clamp in the loop; sum is exactly 0..255 = palette
     index (Python's `palette[]`/clamp disappear; palette lives in AGA
     registers, already built cyclically by `initPlasma()`).
   - frame 0 == Python's t=0; everything else (c2p -> BitMapScale 2x ->
     double buffer, palette) stays untouched.
3. `src/gfx/fixedpoint.h` (8.8/24.8) is NOT used by the plasma: wrong format
   (8.8 wraps at 256 indices) and wrong semantics (saturation vs. the wrapping
   phases need). Phase format stays local/documented in `plasma_tables.h`.
