/*
 * plasma.c - AGA plasma effect.
 *
 * Algorithm:
 * 
 * a = 0.06   # Wellenlänge ~105 px
 * k = 0.03
 * b = 0.04   # Wellenlänge ~157 px
 * j = 0.021
 * c = 0.05
 * m = 0.017
 * d = 0.08   # feinere Ringe
 * n = 0.045
 * e = 0.06   # Ringe um das wandernde Zentrum
 * p = 0.025
 *
 * def render(framebuffer, t):
 *    """Render function called per frame. Modify the framebuffer here."""
 *    global palette
 *
 *    # Wanderndes Zentrum: langsame Lissajous-Bahn, nur einmal pro Frame berechnen
 *    cx = WIDTH / 2 + WIDTH / 2 * sine_table_lookup(t * 0.011)
 *    cy = HEIGHT / 2 + HEIGHT / 2 * sine_table_lookup(t * 0.007)

 *    for y in range(HEIGHT):
 *        for x in range(WIDTH):
 *           value = (
 *                sine_table_lookup(x * a + t * k)
 *                + sine_table_lookup(y * b + t * j)
 *                + sine_table_lookup((x + y) * c + t * m)
 *                + sine_table_lookup(math.sqrt(x * x + y * y) * d + t * n)
 *            )

 *            dist = math.sqrt((x - cx) ** 2 + (y - cy) ** 2)
 *            value += sine_table_lookup(dist * e + t * p)
 *
 *            # Map plasma value (-5...+5) to palette index (0...255):
 *            # +5 shifts range to 0...10, /10 normalizes to 0...1, *255 scales to palette range
 *            # max/min clamp to valid index bounds
 *            color_index = max(0, min(255, int((value + 5) / 10 * 255)))
 *            framebuffer[y][x] = palette[color_index]
 *           
 * Five summed sine terms with a wandering Lissajous center.
 * Rendered at half resolution (160x128), duplicated 2x in the chunky domain by the CPU, 
 * then converted chunky -> planar by the c2p asm straight into the full size screen bitmap
 * of the double buffer.
 *
 * (History, diagnostics 2026-12: BitMapScale X2/Y2 chip->chip cost ~80 ms/frame,
 * and a Y-only BitMapScale silently wrote only half the width - see renderFrame.
 * The CPU expansion plus full-size c2p is the known-good pipeline.)
 *
 * ============================================================================
 * HOW A PIXEL VALUE IS COMPUTED (the whole effect in one formula)
 * ============================================================================
 *
 * Each pixel is the sum of five sine terms:
 *
 *     High Level                                Amiga Code
 * ---------------------------------------------------------------------------
 *     value = sin(x*a   + t*k)               -> colTerm[x]    (per frame)
 *           + sin(y*b   + t*j)               -> rowTerm[y]    (per frame)
 *           + sin((x+y)*c + t*m)             -> diagTerm[x+y] (per frame)
 *           + sin(sqrt(x*x+y*y)*d + t*n)     -> radial[][]    (once at init)
 *           + sin(dist(x-cx,y-cy)*e + t*p)   -> bigDist[][]   (once at init)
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
 *      - used instead of radians (period would be 2*pi)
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
 * range dx in [-160,159], dy in [-128,127] (320 x 256 UWORDs = 160 KB,
 * fast RAM while available, chip otherwise), and per frame the moving
 * center only slides a window over it:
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
 *
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/videocontrol.h>
#include <utility/tagitem.h>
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
    // this palette is used by the screen to slowly fade in
    ULONG colorTable32[COLORMAP32_LONG_SIZE(PLASMA_SCREEN_COLORS)];
    // Base rainbow palette (full saturation, R/G/B per entry)
    UBYTE basePalette[PLASMA_SCREEN_COLORS * 3];
    UBYTE fadeLevel;              // 0..255 palette brightness
    UBYTE *chunkyBuffer;          // half resolution plasma (compute domain), MEMF_ANY
    UBYTE *chunkyFull;            // full size 2x chunky expansion, MEMF_ANY (c2p source)
    UWORD frame;
    // System time (seconds) captured when PLASMA_ANIMATE was entered
    ULONG animateStartTime;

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
    .basePalette = {0},
    .fadeLevel = 0,
    .chunkyBuffer = NULL,
    .chunkyFull = NULL,
    .frame = 0,
    .animateStartTime = 0,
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

    // Lissajous center: two table lookups with different speeds, so the center
    // wanders through slowly overlapping loops (~2 min until the combined path
    // repeats). The tables are at FULL pixel resolution (~1 px steps). The
    // first port derived cx/cy from the 0..51 sine table instead:
    //     cx = sinTable[idx] * W / 51
    // is algebraically right but quantizes the center to 52 positions, i.e.
    // ~3.1 px (~2.5 px for cy) jumps every few frames - the table value only
    // changes ~0.2 levels per frame. The term-5 rings jumped with it and the
    // motion read as stutter. See generate_center_tables() in the generator.
    // Values stay inside the bigDist window (cols 0..319, rows 0..255) by
    // construction, so the window indexing needs no changes.
    cx = centerXTable[(UWORD)(ctx.frame * PLASMA_CX_SPEED) >> 6];
    cy = centerYTable[(UWORD)(ctx.frame * PLASMA_CY_SPEED) >> 6];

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
// chunky (fast RAM or chip, half res) -> 2x expand -> c2p straight into the
// full size destination bitmap.
static void renderFrame(struct BitMap *destination) {
    struct c2pStruct c2p;
    UWORD y;
    UWORD x;

    computePlasma();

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

    // chunky -> planar straight into the (full size) destination bitmap
    c2p.bmap = destination;
    c2p.startX = 0;
    c2p.startY = 0;
    c2p.width = PLASMA_SCREEN_WIDTH;
    c2p.height = PLASMA_SCREEN_HEIGHT;
    c2p.chunkybuffer = ctx.chunkyFull;
    ChunkyToPlanarAsm(&c2p);

    ctx.frame++;
}

//----------------------------------------
/**
 * @brief Rebuild the LoadRGB32 working table from the base rainbow, dimmed
 *        by the current fade level. Used by BOTH fade directions: the fade
 *        DIRECTION is decided by the caller ramping ctx.fadeLevel up
 *        (PLASMA_FADEIN, 0 -> 255) or down (PLASMA_FADEOUT, 255 -> 0), not
 *        by this function - the table math is a symmetric linear dim of
 *        every base entry by level/255.
 * @param level  0..255 brightness scale applied to every base palette entry.
 */
static void fadeInOrOutColorTable(UBYTE level) {
    UWORD i;

    ctx.colorTable32[0] = ((ULONG)PLASMA_SCREEN_COLORS << 16) | 0;
    for (i = 0; i < PLASMA_SCREEN_COLORS; i++) {
        // r * level reaches 255*255 = 65025, inside int; the /255 (not >>8)
        // makes level 255 reproduce the base values exactly
        ctx.colorTable32[1 + i * 3 + 0] = SPREAD((ctx.basePalette[i * 3 + 0] * level) / 255);
        ctx.colorTable32[1 + i * 3 + 1] = SPREAD((ctx.basePalette[i * 3 + 1] * level) / 255);
        ctx.colorTable32[1 + i * 3 + 2] = SPREAD((ctx.basePalette[i * 3 + 2] * level) / 255);
    }
    ctx.colorTable32[COLORMAP32_LONG_SIZE(PLASMA_SCREEN_COLORS) - 1] = 0;
}

//----------------------------------------
UWORD fsmPlasma(void) {
    if (mouseClick()) {
        ctx.state = PLASMA_EXIT;
    }

    switch (ctx.state) {
        case PLASMA_INIT:
            ctx.state = PLASMA_FADEIN;
            break;
        case PLASMA_FADEIN:
        {
            // Ramp the palette from black (level 0, loaded by initPlasma) to the full rainbow. 
            if (ctx.fadeLevel + PLASMA_FADE_SPEED >= 255)
            {
                ctx.fadeLevel = 255;
            } 
            else
            {
                ctx.fadeLevel += PLASMA_FADE_SPEED;
            }
            fadeInOrOutColorTable(ctx.fadeLevel);

            dbWaitBackBuffer(&ctx.db);
            LoadRGB32(DB_VIEWPORT(&ctx.db), ctx.colorTable32);
            renderFrame(DB_BACK_BITMAP(&ctx.db));
            dbFlip(&ctx.db);

            if (ctx.fadeLevel == 255) {
                ctx.state = PLASMA_ANIMATE;
            }
            break;
        }
        case PLASMA_ANIMATE:
            // Time-limit
            if (ctx.animateStartTime == 0)
            {
                ctx.animateStartTime = getSystemTime();
            }
            dbWaitBackBuffer(&ctx.db);
            renderFrame(DB_BACK_BITMAP(&ctx.db));
            dbFlip(&ctx.db);
            if ((getSystemTime() - ctx.animateStartTime) >= PLASMA_ANIMATE_SECONDS)
            {
                ctx.animateStartTime = 0;
                ctx.state = PLASMA_FADEOUT;
            }
            break;
        case PLASMA_FADEOUT:
        {
            // Ramp the palette from the full rainbow back down to black
            if (ctx.fadeLevel <= PLASMA_FADE_SPEED)
            {
                ctx.fadeLevel = 0;
            } 
            else
            {
                ctx.fadeLevel -= PLASMA_FADE_SPEED;
            }
            fadeInOrOutColorTable(ctx.fadeLevel);

            dbWaitBackBuffer(&ctx.db);
            LoadRGB32(DB_VIEWPORT(&ctx.db), ctx.colorTable32);
            renderFrame(DB_BACK_BITMAP(&ctx.db));
            dbFlip(&ctx.db);

            if (ctx.fadeLevel == 0)
            {
                ctx.state = PLASMA_EXIT;
            }
            break;
        }
        case PLASMA_EXIT:
            return FSM_PLASMA_FINISHED;
    }

    return FSM_PLASMA;
}

//----------------------------------------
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

    // Half resolution chunky buffer (CPU renders here), MEMF_ANY
    ctx.chunkyBuffer = AllocVec(PLASMA_CHUNKY_WIDTH * PLASMA_CHUNKY_HEIGHT, MEMF_ANY | MEMF_CLEAR);
    if (!ctx.chunkyBuffer) {
        writeLog("Error: Could not allocate plasma chunky buffer\n");
        goto __exit_init_plasma;
    }

    // Full size chunky buffer: 2x expansion target
    ctx.chunkyFull = AllocVec(PLASMA_SCREEN_WIDTH * PLASMA_SCREEN_HEIGHT, MEMF_ANY | MEMF_CLEAR);
    if (!ctx.chunkyFull) {
        writeLog("Error: Could not allocate plasma full chunky buffer\n");
        goto __exit_init_plasma;
    }

    // Distance tables: built once here, read every frame by the render loop.
    ctx.radial = AllocVec(PLASMA_CHUNKY_WIDTH * PLASMA_CHUNKY_HEIGHT * sizeof(UWORD),
                          MEMF_ANY | MEMF_CLEAR);
    if (!ctx.radial) {
        writeLog("Error: Could not allocate plasma radial table\n");
        goto __exit_init_plasma;
    }

    ctx.bigDist = AllocVec(4 * PLASMA_CHUNKY_WIDTH * PLASMA_CHUNKY_HEIGHT * sizeof(UWORD),
                           MEMF_ANY | MEMF_CLEAR);
    if (!ctx.bigDist) {
        writeLog("Error: Could not allocate plasma bigDist table\n");
        goto __exit_init_plasma;
    }

    // Fill both distance tables (isqrt-based, a few milliseconds, once)
    buildDistanceTables();

    // Build the base rainbow palette (full saturation) into basePalette:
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

        ctx.basePalette[i * 3 + 0] = r;
        ctx.basePalette[i * 3 + 1] = g;
        ctx.basePalette[i * 3 + 2] = b;
    }

    // Fade-in starts completely black: every palette entry is (0,0,0)
    fadeInOrOutColorTable(0);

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

    // Blank the overscan border. Emulators (and some real displays) also show
    // the area around the 320x256 screen, and that border outputs COLOR00 -
    // which in this palette is pure red (rainbow index 0). Without blanking,
    // red edges appear as soon as the palette fade-in lifts COLOR00 above black
    {
        struct TagItem vcTags[] = {
            {VTAG_BORDERBLANK_SET, TRUE},
            {TAG_DONE, 0}
        };
        if (VideoControl(DB_VIEWPORT(&ctx.db)->ColorMap, vcTags) != 0) {
            writeLog("Warning: VideoControl(BORDERBLANK) failed, border shows COLOR00\n");
        }
        MakeScreen(ctx.db.screen);
    }

    LoadRGB32(DB_VIEWPORT(&ctx.db), ctx.colorTable32);

    // Render the first frame into the visible buffer before showing the screen.
    renderFrame(DB_FRONT_BITMAP(&ctx.db));

    // Make screen visible
    ScreenToFront(ctx.db.screen);

    writeLog("Plasma effect initialized, fading in from black\n");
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

    // Reset state and animation (fadeLevel back to black so a re-run of the
    // effect starts the fade-in over, like the cube does via its own resets)
    ctx.state = PLASMA_INIT;
    ctx.frame = 0;
    ctx.fadeLevel = 0;
    ctx.animateStartTime = 0;

    writeLog("Plasma effect cleaned up\n");
}
