/*
 * plasma.c - AGA plasma effect.
 *
 * Port of the Python PoC (five summed sine terms with a wandering Lissajous
 * center) to integer-only arithmetic for the 68k. Rendered at half resolution
 * (160x128), duplicated 2x in the chunky domain by the CPU, then converted
 * chunky -> planar by the c2p asm straight into the full size screen bitmap
 * of the double buffer.
 *
 * (The original plan scaled planar 160x128 -> 320x256 with BitMapScale(); on
 * real hardware that chip->chip 2x blit measured ~80 ms/frame - diagnostics
 * of 2026-12 - and throttled the effect to 10 fps. The CPU-side chunky
 * duplication costs ~1 ms, so the blitter is gone entirely.)
 *
 * ============================================================================
 * HOW A PIXEL VALUE IS COMPUTED (the whole effect in one formula)
 * ============================================================================
 *
 * Each pixel is the sum of five sine terms, matching the Python PoC:
 *
 *     value = sin(x*a   + t*k)               -> colTerm[x]    (per frame)
 *           + sin(y*b   + t*j)               -> rowTerm[y]    (per frame)
 *           + sin((x+y)*c + t*m)             -> diagTerm[x+y] (per frame)
 *           + sin(sqrt(x*x+y*y)*d + t*n)     -> radial[][]    (once at init)
 *           + sin(dist(x-cx,y-cy)*e + t*p)   -> bigDist[][]    (once at init)
 *
 * The per-frame term tables depend on fewer variables than they look like:
 * term 1 only on x, term 2 only on y, term 3 only on x+y - so each is rebuilt
 * as a small table once per frame (160 + 128 + 287 = 575 sine lookups total).
 * The two distance terms depend on the position in a *static* way (see the
 * translation-invariance note below), so their tables are built once at init.
 *
 * The pixel value is then a palette index 0..255 directly: the sine table is
 * pre-scaled to 0..51 per term (see plasma_tables.h), so five lookups sum to
 * exactly 0..255 - no offset, no division, no clamp, and no palette[] array
 * here (the colors live in the AGA registers, built cyclically in initPlasma).
 *
 * ============================================================================
 * THE TWO NUMBER FORMATS USED HERE (and why not fixedpoint.h / libm)
 * ============================================================================
 *
 * 1) PHASE FORMAT - 10.6 fixed point in a UWORD, used for every angle:
 *      - one full sine period = 65536 phase units
 *      - table index = phase >> 6 (top 10 bits -> 0..1023)
 *      - low 6 bits  = fraction of a table step (>> 1/64 step resolution,
 *        far finer than anything visible)
 *      - UWORD OVERFLOW *IS* THE MODULO-ONE-PERIOD WRAP. Phase sums are
 *        therefore formed in 32-bit int arithmetic and only then truncated
 *        to UWORD - the truncation is the reduction mod 65536, replacing the
 *        Python PoC's  int((angle/2pi)*1024) % 1024. Never mask, never
 *        clamp a phase; the wrap is the feature.
 *      The radian constants of the PoC (a, b, ..., p) are converted offline
 *      by tools/generate_plasma.py via  round(rad * 65536 / (2*pi)), which
 *      absorbs the /2*pi division into the constants (plasma_tables.h).
 *
 * 2) 8.8 DISTANCE FORMAT - used ONLY at init time, inside the sqrt trick:
 *      isqrt32((x*x + y*y) << 16) computes floor(sqrt(x^2+y^2) * 256), i.e.
 *      the distance with 8 fractional bits. The <<16 is what buys those bits:
 *      sqrt(v * 2^16) = sqrt(v) * 2^8. Without it, a truncated whole-pixel
 *      distance would cost up to ~6.5 table steps of phase error in the
 *      corners (visible banding); with it, < 0.05 steps.
 *      Type care (m68k int is 32-bit SIGNED):
 *        - (x*x+y*y) << 16 reaches 2,751,467,520 > INT_MAX -> must be ULONG
 *        - isqrt32 result <= 52,454 -> fits UWORD (8.8 needs distance < 256 px;
 *          the 160x128 plasma has diagonal ~205 px, so this holds. DO NOT
 *          enlarge PLASMA_CHUNKY_WIDTH/HEIGHT beyond diagonal 256 px without
 *          reworking the scaling!)
 *        - dist88 * D reaches ~43.7M -> must be computed in LONG
 *      The result is stored as a wrapped UWORD phase (max ~169,700 > 65535 -
 *      the UWORD truncation is again the intended mod-one-period wrap).
 *
 * fixedpoint.h (8.8 signed WORD / 24.8 LONG with saturating helpers) is NOT
 * used here: its formats wrap at the wrong bounds for phases and its
 * safe_fixmult() SATURATES, while plasma phases must WRAP. libm sqrt() is
 * not used either: the build is -m68020 -noixemul with no FPU code, so it
 * would mean soft-float calls (and libm is not linked in by default).
 *
 * ============================================================================
 * THE MOVING CENTER: PRECOMPUTED DISTANCES + SLIDING WINDOW
 * ============================================================================
 *
 * Term 5 measures distances to a center (cx, cy) that wanders every frame.
 * Computing sqrt() per pixel per frame is out of the question, but the
 * distance function is TRANSLATION-INVARIANT:
 *
 *     sqrt((x-cx)^2 + (y-cy)^2)
 *
 * is just "the distance-from-origin table, evaluated at offset (-cx, -cy)".
 * So bigDist[][] is built ONCE at init for every offset in the reachable
 * range dx in [-160,159], dy in [-128,127] (320 x 256 UWORDs = 160 KB fast
 * RAM), and per frame the moving center only slides a window over it:
 *
 *     dist(x-cx, y-cy)  ==  bigDist[(y-cy)+128][(x-cx)+160]
 *
 * The +160/+128 OFFSET BIAS is essential: x-cx is negative for half the
 * screen, and C cannot index with a negative number (that would read memory
 * before the array). Row 128 / column 160 of bigDist is distance 0; negative
 * offsets land in the upper/left half. The reachable ranges map exactly onto
 * [0,255] rows and [0,319] columns - no padding, no bounds checks.
 *
 * The center itself follows a LISSAJOUS path: cx and cy are two perpendicular
 * oscillations with different speeds (0.011 vs 0.007 rad/frame -> periods of
 * ~570 vs ~897 frames; the combined pattern only repeats after ~6283 frames,
 * ~2 minutes at 50fps), so the ring source drifts through slowly overlapping
 * loops and the plasma looks organic instead of mechanical.
 *
 * Per-pixel render work is then: 2 array loads, 2 sine lookups, 4 additions.
 * No multiply, no sqrt, no float, no clamp.
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/exec_protos.h>

#include "plasma.h"
#include "plasma_tables.h"
#include "fsmstates.h"
#include "utils/utils.h"
#include "utils/timecontroller.h"
#include "gfx/graphicscontroller.h"
#include "gfx/chunkyconverter.h"
#include "gfx/doublebuffer.h"

struct PlasmaContext {
    enum PlasmaState state;
    struct DoubleBuffer db;
    ULONG colorTable32[COLORMAP32_LONG_SIZE(PLASMA_SCREEN_COLORS)];
    UBYTE *chunkyBuffer;          // half resolution plasma (compute domain), fast RAM
    UBYTE *chunkyFull;            // full size 2x chunky expansion, fast RAM (c2p source)
    UWORD frame;

    // Per-frame sine term tables, rebuilt in computePlasma() (UBYTE 0..51 each,
    // so any three of them plus the two distance lookups sum to 0..255):
    UBYTE colTerm[PLASMA_CHUNKY_WIDTH];                    // sin(x*a + t*k), per column
    UBYTE rowTerm[PLASMA_CHUNKY_HEIGHT];                   // sin(y*b + t*j), per row
    UBYTE diagTerm[PLASMA_CHUNKY_WIDTH + PLASMA_CHUNKY_HEIGHT - 1]; // sin((x+y)*c + t*m), x+y <= 286

    // Distance tables in 10.6 phase units (UWORD, wrap intentional), built once
    // by buildDistanceTables():
    UWORD *radial;   // [H][W], flat:   sqrt(x^2+y^2) * D, rings around (0,0)
    UWORD *bigDist;  // [2H][2W], flat: sqrt(dx^2+dy^2) * E centered on (0,0);
                     // per frame a window over it gives dist(x-cx, y-cy)
};

static struct PlasmaContext ctx = {
    .state = PLASMA_INIT,
    .colorTable32 = {0},
    .chunkyBuffer = NULL,
    .chunkyFull = NULL,
    .frame = 0,
    .radial = NULL,
    .bigDist = NULL
};

//----------------------------------------
/**
 * @brief Integer square root (floor) for unsigned 32-bit values.
 *
 * Classic shift-and-subtract ("restoring") algorithm: at most 16 iterations
 * of shift/compare/subtract per call. No multiply, no divide, no float -
 * the build is -m68020 -noixemul with no FPU code enabled, where libm's
 * sqrt() would mean soft-float library calls (and is not linked in anyway).
 * Only used at init time (~100k calls for both distance tables, a few
 * milliseconds total), so its speed is irrelevant.
 *
 * @param value  Input in 0 .. 2^32-1. The plasma shifts distances by 16
 *               bits first (see buildDistanceTables), so inputs reach
 *               2,751,467,520 - beyond signed int, hence ULONG.
 * @return       floor(sqrt(value)). For the plasma's maximum input the
 *               result is <= 52,454, which fits a UWORD.
 */
static ULONG isqrt32(ULONG value) {
    ULONG num = value;
    ULONG res = 0;
    ULONG bit = 1UL << 30;

    // Shift 'bit' down to the largest power of four <= value
    while (bit > num) {
        bit >>= 2;
    }

    // Digit-by-digit: try to subtract (res + bit) at each bit position
    while (bit != 0) {
        if (num >= res + bit) {
            num -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }

    return res;
}

//----------------------------------------
/**
 * @brief Build the two init-time distance tables (once, from initPlasma).
 *
 * Both tables store 10.6 PHASE units per entry, not raw distances: the
 * per-pixel multiply by the spatial frequency (d resp. e) is baked in here,
 * so the render loop only adds and looks up.
 *
 * Construction per entry (the 8.8 sqrt trick, see file header):
 *   1. squared = (x*x + y*y) << 16          in ULONG - the shift exceeds
 *      signed 32-bit int (max 2,751,467,520 > INT_MAX) and must not
 *   2. dist88  = isqrt32(squared)           = floor(sqrt(x^2+y^2) * 256),
 *      i.e. the distance in 8.8 fixed point (8 fractional bits). The <<16
 *      inside the sqrt is what produces those bits: sqrt(v*2^16) = sqrt(v)*256.
 *      Sub-pixel distance matters because a 1 px error times D=834 would be
 *      13 table steps of phase error (banding); 8.8 keeps it under 0.05 steps.
 *      Requires distance < 256 px (diagonal of 160x128 is ~205) - see header.
 *   3. phase   = (dist88 * SCALE) >> 8      in LONG - the product reaches
 *      ~43.7M (radial) / ~32.8M (bigDist), beyond UWORD but inside LONG;
 *      the >>8 divides the 8.8 distance back down to pixels, cancelling the
 *      *256 from step 2.
 *   4. stored as UWORD - values above 65535 WRAP on purpose: the phase format
 *      treats mod 65536 as mod one full sine period (Python does the same
 *      with its % 1024 on the table index).
 */
static void buildDistanceTables(void) {
    int dx;
    int dy;
    ULONG squared;

    // radial[H][W]: static rings around the top-left corner (0,0), scale D
    for (dy = 0; dy < PLASMA_CHUNKY_HEIGHT; dy++) {
        for (dx = 0; dx < PLASMA_CHUNKY_WIDTH; dx++) {
            squared = (ULONG)(dx * dx + dy * dy) << 16;
            ctx.radial[dy * PLASMA_CHUNKY_WIDTH + dx] =
                (UWORD)(((LONG)isqrt32(squared) * PLASMA_PHASE_D) >> 8);
        }
    }

    // bigDist[2H][2W]: distances from the ORIGIN for every offset the moving
    // center can produce, offset-biased so that index 0 is never negative:
    // entry (dy + H, dx + W) = distance from (0,0) to (dx, dy).
    // dx in [-160, 159] -> columns [0, 319];  dy in [-128, 127] -> rows [0, 255].
    for (dy = -PLASMA_CHUNKY_HEIGHT; dy < PLASMA_CHUNKY_HEIGHT; dy++) {
        for (dx = -PLASMA_CHUNKY_WIDTH; dx < PLASMA_CHUNKY_WIDTH; dx++) {
            squared = (ULONG)(dx * dx + dy * dy) << 16;
            ctx.bigDist[(dy + PLASMA_CHUNKY_HEIGHT) * (2 * PLASMA_CHUNKY_WIDTH)
                        + (dx + PLASMA_CHUNKY_WIDTH)] =
                (UWORD)(((LONG)isqrt32(squared) * PLASMA_PHASE_E) >> 8);
        }
    }
}

//----------------------------------------
// Fill the half resolution chunky buffer: one palette index 0..255 per pixel,
// the sum of the five sine terms (see file header for the full derivation).
static void computePlasma(void) {
    UWORD x;
    UWORD y;
    UWORD phaseK;                  // t*k for this frame, frozen while tables build
    UWORD phaseJ;                  // t*j
    UWORD phaseM;                  // t*m
    UWORD phaseN;                  // t*n (added per pixel against radial[])
    UWORD phaseP;                  // t*p (added per pixel against bigDist window)
    UWORD cx;                      // Lissajous center, integer pixels 0..160
    UWORD cy;                      // Lissajous center, integer pixels 0..128
    UBYTE *pixel;

    // Per-frame phase bases. (UWORD)(frame * SPEED) truncates mod 65536, which
    // is exactly the mod-one-period wrap; every product fits 32-bit int (worst
    // case 65535 * 469 = 30,735,915). frame is t from the Python PoC (frame 0
    // == t 0), and the wrap of frame itself at 65536 is step-continuous for
    // every speed here (e.g. 65535*313 mod 65536 = 65223, then 0 = +313 step).
    phaseK = (UWORD)(ctx.frame * PLASMA_PHASE_K);
    phaseJ = (UWORD)(ctx.frame * PLASMA_PHASE_J);
    phaseM = (UWORD)(ctx.frame * PLASMA_PHASE_M);
    phaseN = (UWORD)(ctx.frame * PLASMA_PHASE_N);
    phaseP = (UWORD)(ctx.frame * PLASMA_PHASE_P);

    // Rebuild the three position-only term tables (575 sine lookups per frame).
    // x*A + phaseK peaks at 159*626 + 65535 = 165,069 - fits int, and the
    // UWORD truncation is the deliberate phase wrap (no % 1024 needed).
    for (x = 0; x < PLASMA_CHUNKY_WIDTH; x++) {
        ctx.colTerm[x] = PLASMA_SIN((UWORD)(x * PLASMA_PHASE_A + phaseK));
    }
    for (y = 0; y < PLASMA_CHUNKY_HEIGHT; y++) {
        ctx.rowTerm[y] = PLASMA_SIN((UWORD)(y * PLASMA_PHASE_B + phaseJ));
    }
    for (x = 0; x < PLASMA_CHUNKY_WIDTH + PLASMA_CHUNKY_HEIGHT - 1; x++) {
        ctx.diagTerm[x] = PLASMA_SIN((UWORD)(x * PLASMA_PHASE_C + phaseM));
    }

    // Lissajous center: two sine lookups with different speeds, so the center
    // wanders through slowly overlapping loops (~2 min until the combined path
    // repeats). The table stores (sin+1)*25.5 in 0..51, so
    //     table * W / 51  ==  W/2 + W/2*sin(...)   (Python's formula)
    // spans exactly 0..W resp. 0..H. Deliberate deviation from the PoC: the
    // center is quantized to whole pixels (invisible, and it keeps the
    // bigDist window indexing exact). One division per frame - negligible.
    cx = (UWORD)(PLASMA_SIN((UWORD)(ctx.frame * PLASMA_CX_SPEED))
                 * PLASMA_CHUNKY_WIDTH / PLASMA_SINE_TABLE_MAX);
    cy = (UWORD)(PLASMA_SIN((UWORD)(ctx.frame * PLASMA_CY_SPEED))
                 * PLASMA_CHUNKY_HEIGHT / PLASMA_SINE_TABLE_MAX);

    // Inner loop: 2 array loads, 2 sine lookups, 4 additions per pixel.
    // The five UBYTE terms sum to exactly 0..255 = the palette index.
    pixel = ctx.chunkyBuffer;
    for (y = 0; y < PLASMA_CHUNKY_HEIGHT; y++) {
        // Static radial term: flat row pointer into radial[y][0..159]
        const UWORD *rad = &ctx.radial[y * PLASMA_CHUNKY_WIDTH];

        // Moving-center term: SLIDING WINDOW into bigDist. The offset bias
        // (+128 rows, +160 cols) turns the possibly negative (y-cy, x-cx)
        // into valid indices [0,255] x [0,319]; y-cy and 160-cx are computed
        // once per row, then the pointer just advances per pixel.
        const UWORD *dist = &ctx.bigDist[(y - cy + PLASMA_CHUNKY_HEIGHT)
                                         * (2 * PLASMA_CHUNKY_WIDTH)
                                         + (PLASMA_CHUNKY_WIDTH - cx)];
        UWORD row = ctx.rowTerm[y];

        for (x = 0; x < PLASMA_CHUNKY_WIDTH; x++) {
            // (*rad + phaseN) and (*dist + phaseP) reach ~131k: formed in
            // int, truncated to UWORD (the wrap), then >>6 makes the index.
            *pixel++ = (UBYTE)(ctx.colTerm[x] + row + ctx.diagTerm[x + y]
                     + PLASMA_SIN((UWORD)(*rad++ + phaseN))
                     + PLASMA_SIN((UWORD)(*dist++ + phaseP)));
        }
    }
}

//----------------------------------------
// TEMPORARY DIAGNOSTIC (flicker/slowdown investigation, remove afterwards).
// Millisecond-scale clock: the CIA A time-of-day counter is a 24-bit binary
// counter clocked with the 50 Hz PAL vsync tick (Amiga Hardware Reference,
// CIA appendix: todlo=$BFE801, todmid=$BFE901, todhi=$BFEA01; CIA A lives on
// the odd byte lane, hence UBYTE reads; read order hi->mid->lo latches the
// value). One tick = 20 ms; the 24-bit counter wraps after ~3.9 days.
static ULONG getVblankTicks(void) {
    volatile UBYTE *todhi  = (volatile UBYTE *)0xBFEA01;
    volatile UBYTE *todmid = (volatile UBYTE *)0xBFE901;
    volatile UBYTE *todlo  = (volatile UBYTE *)0xBFE801;
    ULONG hi  = *todhi;   // reading hi latches mid and lo
    ULONG mid = *todmid;
    ULONG lo  = *todlo;
    return (hi << 16) | (mid << 8) | lo;
}

// TEMPORARY DIAGNOSTIC accumulators: vsync ticks spent per renderFrame phase
// in the current 50-frame window (summed per-call deltas; a call spanning n
// ticks contributes n, so the sums attribute the window's ticks to phases).
static ULONG diagTickCompute = 0;
static ULONG diagTickExpand  = 0;
static ULONG diagTickC2p     = 0;

//----------------------------------------
// chunky (fast RAM, half res) -> 2x expand (fast RAM, CPU) -> c2p into the
// full size destination bitmap.
//
// The original plan scaled planar 160x128 -> 320x256 with BitMapScale(); on
// real hardware that chip->chip 2x blit measured ~80 ms/frame (diagnostics,
// 2026-12) and throttled the whole effect to 10 fps. Duplicating pixels in
// the chunky domain instead costs ~1 ms of CPU, and the c2p then converts
// straight into the full size destination - one less chip RAM round trip and
// no blitter at all.
static void renderFrame(struct BitMap *destination) {
    struct c2pStruct c2p;
    UWORD y;
    UWORD x;
    ULONG t0;   // TEMPORARY DIAGNOSTIC
    ULONG t1;
    ULONG t2;
    ULONG t3;

    t0 = getVblankTicks();
    computePlasma();
    t1 = getVblankTicks();
    diagTickCompute += (t1 - t0) & 0xFFFFFF;

    // 2x nearest neighbour expansion, row pairs duplicated byte-wise
    for (y = 0; y < PLASMA_CHUNKY_HEIGHT; y++) {
        const UBYTE *src = &ctx.chunkyBuffer[y * PLASMA_CHUNKY_WIDTH];
        UBYTE *dst0 = &ctx.chunkyFull[(2 * y) * PLASMA_SCREEN_WIDTH];
        UBYTE *dst1 = dst0 + PLASMA_SCREEN_WIDTH;
        for (x = 0; x < PLASMA_CHUNKY_WIDTH; x++) {
            UBYTE v = src[x];
            dst0[2 * x]     = v;
            dst0[2 * x + 1] = v;
            dst1[2 * x]     = v;
            dst1[2 * x + 1] = v;
        }
    }
    t2 = getVblankTicks();
    diagTickExpand += (t2 - t1) & 0xFFFFFF;

    // chunky -> planar straight into the (full size) destination bitmap
    c2p.bmap = destination;
    c2p.startX = 0;
    c2p.startY = 0;
    c2p.width = PLASMA_SCREEN_WIDTH;
    c2p.height = PLASMA_SCREEN_HEIGHT;
    c2p.chunkybuffer = ctx.chunkyFull;
    ChunkyToPlanarAsm(&c2p);
    t3 = getVblankTicks();
    diagTickC2p += (t3 - t2) & 0xFFFFFF;

    ctx.frame++;
}

//----------------------------------------
UWORD fsmPlasma(void) {
    if (mouseClick()) {
        ctx.state = PLASMA_EXIT;
    }

    switch (ctx.state) {
        case PLASMA_INIT:
            ctx.state = PLASMA_ANIMATE;
            break;
        case PLASMA_ANIMATE:
            // draw into the buffer that is no longer displayed, then page flip
            dbWaitBackBuffer(&ctx.db);

            // TEMPORARY DIAGNOSTIC (remove after the flicker investigation):
            // logs the real on-machine update rate. The video analysis claimed
            // ~10 distinct frames/s; PAL vblank pacing should give 50. The two
            // timestamps per line differ by the seconds spent for 50 rendered
            // frames: ~1 s => 50 fps (video/recorder artifact), ~5 s => 10 fps
            // (the demo itself is slow, and then we split wait vs render time
            // next). Read it with:  type ram:starlight-demo.log
            //
            // Second window (confirmed 10 fps): attribute the ~80 ms/frame.
            //  - renderSecs: seconds spent inside renderFrame() in this window
            //    (sum of per-frame getSystemTime() deltas; ~1 s resolution, so
            //    over a 50-frame window it approximates the render total).
            //    renderSecs ~= window seconds  => renderFrame is the eater.
            //    renderSecs ~= 0               => the waits/flip are the eater.
            //  - dbDiag.*: blocking waits and ChangeScreenBuffer retries.
            //    csbRetries ~ 200 per 50 flips => the retry loop burns the time.
            //    safeWaitBlocked/dispWaitBlocked ~ 50 per window => one blocking
            //    vblank wait per phase per frame (normal); ~150+ => extra vblanks.
            {
                static UWORD diagFrames = 0;
                static ULONG diagRenderSecs = 0;
                static ULONG diagWindowStart = 0;
                ULONG tA;
                ULONG tB;
                ULONG tNow;

                tA = getSystemTime();
                renderFrame(DB_BACK_BITMAP(&ctx.db));
                tB = getSystemTime();
                diagRenderSecs += tB - tA;
                dbFlip(&ctx.db);

                tNow = getSystemTime();
                if (diagFrames == 0) {
                    diagWindowStart = tNow;
                }
                if (diagFrames > 0 && (diagFrames % 50) == 0) {
                    // Split over two lines: writeLogFS() formats into a fixed
                    // 120-byte buffer (DEMO_STR_MAX), one long line used to
                    // overflow it and crash the demo.
                    writeLogFS("plasma diag: frame %lu window %lu s renderSecs %lu flips %lu\n",
                               (ULONG)ctx.frame, tNow - diagWindowStart, diagRenderSecs,
                               dbDiag.flipCalls);
                    writeLogFS("plasma diag: safeBlocked %lu dispBlocked %lu csbRetries %lu "
                               "compute %lums expand %lums c2p %lums\n",
                               dbDiag.safeWaitBlocked, dbDiag.dispWaitBlocked,
                               dbDiag.csbRetries, diagTickCompute * 20,
                               diagTickExpand * 20, diagTickC2p * 20);
                    diagWindowStart = tNow;
                    diagRenderSecs = 0;
                    diagTickCompute = 0;   // TEMPORARY DIAGNOSTIC
                    diagTickExpand = 0;
                    diagTickC2p = 0;
                }
                diagFrames++;
            }
            break;
        case PLASMA_EXIT:
            return FSM_PLASMA_FINISHED;
    }

    return FSM_PLASMA;
}

UWORD initPlasma(void) {
    struct DoubleBufferConfig cfg;
    UWORD i;
    UWORD pos;
    UBYTE sector;
    UBYTE rise;
    UBYTE fall;
    UBYTE r;
    UBYTE g;
    UBYTE b;
    writeLog("\n\n== initPlasma() ==\n");

    // Half resolution chunky buffer in fast RAM (CPU renders here)
    ctx.chunkyBuffer = AllocVec(PLASMA_CHUNKY_WIDTH * PLASMA_CHUNKY_HEIGHT, MEMF_ANY | MEMF_CLEAR);
    if (!ctx.chunkyBuffer) {
        writeLog("Error: Could not allocate plasma chunky buffer\n");
        goto __exit_init_plasma;
    }

    // Full size chunky buffer in fast RAM: 2x expansion target that the c2p
    // converts straight into the full size destination bitmap (no blitter
    // scaling - see renderFrame)
    ctx.chunkyFull = AllocVec(PLASMA_SCREEN_WIDTH * PLASMA_SCREEN_HEIGHT, MEMF_FAST | MEMF_CLEAR);
    if (!ctx.chunkyFull) {
        writeLog("Error: Could not allocate plasma full chunky buffer\n");
        goto __exit_init_plasma;
    }

    // Distance tables (~201 KB total) in fast RAM: built once here, read every
    // frame by the render loop. radial = 160*128 UWORDs (40 KB), bigDist =
    // 320*256 UWORDs (160 KB, twice the screen in each dimension so the
    // moving-center window can slide over it).
    ctx.radial = AllocVec(PLASMA_CHUNKY_WIDTH * PLASMA_CHUNKY_HEIGHT * sizeof(UWORD),
                          MEMF_FAST | MEMF_CLEAR);
    if (!ctx.radial) {
        writeLog("Error: Could not allocate plasma radial table\n");
        goto __exit_init_plasma;
    }

    ctx.bigDist = AllocVec(4 * PLASMA_CHUNKY_WIDTH * PLASMA_CHUNKY_HEIGHT * sizeof(UWORD),
                           MEMF_FAST | MEMF_CLEAR);
    if (!ctx.bigDist) {
        writeLog("Error: Could not allocate plasma bigDist table\n");
        goto __exit_init_plasma;
    }

    // Fill both distance tables (isqrt-based, a few milliseconds, once)
    buildDistanceTables();

    // Build cyclic rainbow palette in LoadRGB32 format (AGA 8-bit per channel)
    // Format: header=(count<<16)|start_reg, RGB triplets, 0 terminator
    ctx.colorTable32[0] = ((ULONG)PLASMA_SCREEN_COLORS << 16) | 0;

    // Walk the hue circle as 6 sectors of 256 steps each (full saturation/value).
    // Last entry wraps seamlessly back to entry 0, so the palette can be cycled.
    for (i = 0; i < PLASMA_SCREEN_COLORS; i++) {
        pos = (UWORD)((ULONG)i * 6 * 256 / PLASMA_SCREEN_COLORS);
        sector = (UBYTE)(pos >> 8);
        rise = (UBYTE)(pos & 0xFF);
        fall = (UBYTE)(255 - rise);

        switch (sector) {
            case 0:  r = 255;  g = rise; b = 0;    break; // red -> yellow
            case 1:  r = fall; g = 255;  b = 0;    break; // yellow -> green
            case 2:  r = 0;    g = 255;  b = rise; break; // green -> cyan
            case 3:  r = 0;    g = fall; b = 255;  break; // cyan -> blue
            case 4:  r = rise; g = 0;    b = 255;  break; // blue -> magenta
            default: r = 255;  g = 0;    b = fall; break; // magenta -> red
        }

        ctx.colorTable32[1 + i * 3 + 0] = SPREAD(r);
        ctx.colorTable32[1 + i * 3 + 1] = SPREAD(g);
        ctx.colorTable32[1 + i * 3 + 2] = SPREAD(b);
    }
    ctx.colorTable32[COLORMAP32_LONG_SIZE(PLASMA_SCREEN_COLORS) - 1] = 0;

    // Open the double buffer: allocates both screen bitmaps and a single hidden screen
    cfg.bitmapWidth = PLASMA_SCREEN_WIDTH;
    cfg.bitmapHeight = PLASMA_SCREEN_HEIGHT;
    cfg.depth = PLASMA_SCREEN_DEPTH;
    cfg.screenX = 0;
    cfg.screenY = 0;
    cfg.screenWidth = PLASMA_SCREEN_WIDTH;
    cfg.screenHeight = PLASMA_SCREEN_HEIGHT;
    cfg.clip = NULL;
    if (!openDoubleBuffer(&ctx.db, &cfg)) {
        writeLog("Error: Could not open plasma double buffer\n");
        goto __exit_init_plasma;
    }

    // Single ViewPort, so one LoadRGB32 for AGA colors
    LoadRGB32(DB_VIEWPORT(&ctx.db), ctx.colorTable32);

    // Render the first frame into the visible buffer before showing the screen,
    // otherwise the cleared bitmap would flash in palette color 0 (red)
    renderFrame(DB_FRONT_BITMAP(&ctx.db));

    // Make screen visible
    ScreenToFront(ctx.db.screen);

    writeLog("Plasma effect initialized with rainbow palette\n");
    return FSM_PLASMA;

__exit_init_plasma:
    exitPlasma();
    return FSM_ERROR;
}

void exitPlasma(void) {
    writeLog("\n== exitPlasma() ==\n");

    // Waits out any outstanding blit and flip, then frees screen buffers,
    // closes the screen and frees both screen bitmaps
    closeDoubleBuffer(&ctx.db);

    if (ctx.chunkyFull) {
        FreeVec(ctx.chunkyFull);
        ctx.chunkyFull = NULL;
    }

    // Distance tables (see initPlasma for sizes and purpose)
    if (ctx.bigDist) {
        FreeVec(ctx.bigDist);
        ctx.bigDist = NULL;
    }

    if (ctx.radial) {
        FreeVec(ctx.radial);
        ctx.radial = NULL;
    }

    if (ctx.chunkyBuffer) {
        FreeVec(ctx.chunkyBuffer);
        ctx.chunkyBuffer = NULL;
    }

    // Reset state and animation
    ctx.state = PLASMA_INIT;
    ctx.frame = 0;

    writeLog("Plasma effect cleaned up\n");
}
