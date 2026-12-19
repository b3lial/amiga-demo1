# Notes for AI agents working on this repo

## Building

- **Always build with `./linux-docker-build.sh`**, not the host toolchain. It
  runs `make` inside the `amiga-gcc-builder` Docker image (mounting the repo
  at `/build`) and produces `demo-1-gcc`. The host's native
  `m68k-amigaos-gcc` has a mismatched/older SDK and fails on files like
  `src/utils/timecontroller.c` (`tv_sec`/`tv_usec`) even though the Docker
  build is clean - do not "fix" code to satisfy the host compiler.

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

Performance findings (2026-12, emulated 030 at high frequency):
- The effect first ran at ~10 fps. Vsyc-tick instrumentation (CIA A TOD, 50 Hz)
  attributed ~80 ms/frame to `BitMapScale()` X2/Y2 (chip->chip planar scale);
  c2p'ing at full 320x256 instead cost ~20 ms/frame of CPU chip writes.
  Current pipeline: c2p at half resolution + `BitMapScale` with Y factor only
  (row duplication), measured per phase by the diag ticks. Lesson: never
  assume graphics.library's BitMapScale is fast for planar scaling - measure.
- Stutter bug (diagnosed jointly with Claude Code): deriving the Lissajous
  center from the 0..51 sine table (`cx = sinTable[idx] * W / 51`) quantized
  it to 52 positions, i.e. ~3.1 px jumps every few frames; the term-5 rings
  jumped with it and the motion read as stutter while the display cadence was
  even. Fixed with dedicated full-resolution `centerXTable`/`centerYTable`
  (0..160 / 0..128) in plasma_tables.h. Lesson: check the RESOLUTION of every
  derived quantity, not only its range - a 51-level source table cannot
  produce 160-level motion.
- Overscan/border lesson (2026-12): the palette fade-in first showed red
  borders on the left/right, initially misdiagnosed as a
  LoadRGB32/ChangeScreenBuffer copper race. Actual cause: the emulator shows
  the overscan area around the 320x256 screen, and that border outputs
  COLOR00 - the plasma's rainbow palette has index 0 = pure red, so the
  border turned red as soon as the fade lifted COLOR00 above black (the cube
  never showed this: its COLOR00 is black). Fixed in initPlasma() with
  VideoControl(vp->ColorMap, VTAG_BORDERBLANK_SET=TRUE) + MakeScreen().
  Lesson: on overscan-showing setups, any effect whose palette has a colored
  index 0 gets colored borders - blank the border (AGA-only tag) or keep
  index 0 black.

Diagnostics removed again (2026-12) after the investigation concluded:
no diag block, no tick clock, no dbDiag counters. 25 fps on the emulated
030 was accepted; further fps cuts would need inner-loop/c2p rework that
was deemed not worth it. Note: writeLogFS() had an unbounded vsprintf into
a 120-byte buffer (latent crash); now uses vsnprintf - keep that fix.

Memory policy: the demo must also run without fast RAM. plasma.c (all table
buffers) and gfx/rotation.c (all engine buffers) allocate with
MEMF_ANY | MEMF_CLEAR: per the exec docs, Exec allocates fast RAM while
available and falls back to chip otherwise - no allocTable()/MEMF_FAST
helper needed (that was redundant with MEMF_ANY's documented preference).
On chip-only machines the buffers compete with the screen memory, so very
small configurations may still fail init gracefully.
zoom.c and rotatingcube.c were converted the same way (2026-12): the only
MEMF_FAST left in src/ is the AvailMem(MEMF_FAST) query in doublebuffer.c,
which is a legitimate memory-availability log, not an allocation.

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
