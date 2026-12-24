#include <exec/types.h>
#include <graphics/gfx.h>
#include <clib/graphics_protos.h>
#include <clib/intuition_protos.h>

#include "endcredits.h"
#include "fsmstates.h"
#include "utils/utils.h"
#include "gfx/doublebuffer.h"

// 4-bit per channel, green ramp dark (2) to bright (15); index 0 stays black
static const UWORD creditsPalette[ENDCREDITS_SCREEN_COLORS] = {
    0x0000, 0x0020, 0x0040, 0x0060, 0x0080, 0x00A0, 0x00D0, 0x00F0
};

struct EndCreditsContext {
    enum EndCreditsState state;
    struct DoubleBuffer db;
};

static struct EndCreditsContext ctx = {
    .state = ENDCREDITS_INIT,
    .db = {0}
};

//----------------------------------------
UWORD fsmEndCredits(void) {
    if (mouseClick()) {
        ctx.state = ENDCREDITS_EXIT;
    }

    switch (ctx.state) {
        case ENDCREDITS_INIT:
            ctx.state = ENDCREDITS_RUN;
            break;
        case ENDCREDITS_RUN:
            // TODO: credits display
            break;
        case ENDCREDITS_EXIT:
            return FSM_ENDCREDITS_FINISHED;
    }

    return FSM_ENDCREDITS;
}

//----------------------------------------
UWORD initEndCredits(void) {
    struct DoubleBufferConfig cfg;
    writeLog("\n\n== initEndCredits() ==\n");

    cfg.bitmapWidth = ENDCREDITS_SCREEN_WIDTH;
    cfg.bitmapHeight = ENDCREDITS_SCREEN_HEIGHT;
    cfg.depth = ENDCREDITS_SCREEN_DEPTH;
    cfg.screenX = 0;
    cfg.screenY = 0;
    cfg.screenWidth = ENDCREDITS_SCREEN_WIDTH;
    cfg.screenHeight = ENDCREDITS_SCREEN_HEIGHT;
    cfg.clip = NULL;
    if (!openDoubleBuffer(&ctx.db, &cfg)) {
        writeLog("Error: Could not open end credits double buffer\n");
        goto __exit_init_endcredits;
    }

    LoadRGB4(DB_VIEWPORT(&ctx.db), creditsPalette, ENDCREDITS_SCREEN_COLORS);

    // bitmaps are BMF_CLEAR, so the first frame is already index 0 = black
    ScreenToFront(ctx.db.screen);

    writeLog("End credits effect initialized\n");
    return FSM_ENDCREDITS;

__exit_init_endcredits:
    exitEndCredits();
    return FSM_ERROR;
}

//----------------------------------------
void exitEndCredits(void) {
    writeLog("\n== exitEndCredits() ==\n");

    closeDoubleBuffer(&ctx.db);

    ctx.state = ENDCREDITS_INIT;

    writeLog("End credits effect cleaned up\n");
}