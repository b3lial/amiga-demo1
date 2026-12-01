#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/scale.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>
#include <clib/exec_protos.h>

#include "plasma.h"
#include "fsmstates.h"
#include "utils/utils.h"
#include "gfx/graphicscontroller.h"
#include "gfx/chunkyconverter.h"
#include "gfx/doublebuffer.h"

struct PlasmaContext {
    enum PlasmaState state;
    struct DoubleBuffer db;
    ULONG colorTable32[COLORMAP32_LONG_SIZE(PLASMA_SCREEN_COLORS)];
    UBYTE *chunkyBuffer;          // half resolution plasma, fast RAM
    struct BitMap *smallBitmap;   // half resolution planar copy, chip RAM (blitter source)
    UWORD frame;
};

static struct PlasmaContext ctx = {
    .state = PLASMA_INIT,
    .colorTable32 = {0},
    .chunkyBuffer = NULL,
    .smallBitmap = NULL,
    .frame = 0
};

//----------------------------------------
// Fill the half resolution chunky buffer.
// TODO: replace this placeholder pattern with the real plasma
static void computePlasma(void) {
    UBYTE *pixel = ctx.chunkyBuffer;
    UWORD x;
    UWORD y;

    for (y = 0; y < PLASMA_CHUNKY_HEIGHT; y++) {
        for (x = 0; x < PLASMA_CHUNKY_WIDTH; x++) {
            *pixel++ = (UBYTE)(x + y + ctx.frame);
        }
    }
}

//----------------------------------------
// chunky (fast RAM) -> c2p -> small planar bitmap -> blitter 2x scale -> screen bitmap
static void renderFrame(struct BitMap *destination) {
    struct c2pStruct c2p;
    struct BitScaleArgs scale = {0};

    computePlasma();

    c2p.bmap = ctx.smallBitmap;
    c2p.startX = 0;
    c2p.startY = 0;
    c2p.width = PLASMA_CHUNKY_WIDTH;
    c2p.height = PLASMA_CHUNKY_HEIGHT;
    c2p.chunkybuffer = ctx.chunkyBuffer;
    ChunkyToPlanarAsm(&c2p);

    scale.bsa_SrcWidth = PLASMA_CHUNKY_WIDTH;
    scale.bsa_SrcHeight = PLASMA_CHUNKY_HEIGHT;
    scale.bsa_XSrcFactor = 1;
    scale.bsa_YSrcFactor = 1;
    scale.bsa_XDestFactor = 2;
    scale.bsa_YDestFactor = 2;
    scale.bsa_SrcBitMap = ctx.smallBitmap;
    scale.bsa_DestBitMap = destination;
    BitMapScale(&scale);
    WaitBlit();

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
            renderFrame(DB_BACK_BITMAP(&ctx.db));
            dbFlip(&ctx.db);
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

    // Half resolution planar bitmap in chip RAM, source for the blitter scaling
    ctx.smallBitmap = AllocBitMap(PLASMA_CHUNKY_WIDTH, PLASMA_CHUNKY_HEIGHT,
                                  PLASMA_SCREEN_DEPTH, BMF_CLEAR, NULL);
    if (!ctx.smallBitmap) {
        writeLog("Error: Could not allocate plasma small bitmap\n");
        goto __exit_init_plasma;
    }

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

    if (ctx.smallBitmap) {
        FreeBitMap(ctx.smallBitmap);
        ctx.smallBitmap = NULL;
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
