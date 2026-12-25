#include <string.h>
#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <graphics/view.h>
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
    BOOL demoShown;
};

static struct EndCreditsContext ctx = {
    .state = ENDCREDITS_INIT,
    .db = {0},
    .demoShown = FALSE
};

//----------------------------------------
#define TEXT_PEN 1

static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, FS_NORMAL, FPF_ROMFONT };

/**
 * @brief Set green color value with proper dim level
 */
static void setGreen(struct ViewPort *vp, ULONG g) {
    SetRGB32(vp, TEXT_PEN, 0, g * 0x01010101UL, 0);
}

/**
 * @brief Write text in the middle of screen and specified y position 
 */
static void centerText(struct RastPort *rp, CONST_STRPTR s, WORD width, WORD y) {
    WORD len = (WORD)strlen((char *)s);
    WORD x = (width - TextLength(rp, s, len)) / 2;
    Move(rp, x, y + rp->TxBaseline);   // y is the top edge
    Text(rp, s, len);
}

static void showPage(struct BitMap *bm, struct ViewPort *vp, struct TextFont *font,
                     CONST_STRPTR *lines, WORD count, WORD width, WORD height) {
    struct RastPort rp;
    WORD i, lh, y;

    InitRastPort(&rp);
    rp.BitMap = bm;
    SetFont(&rp, font);
    SetAPen(&rp, TEXT_PEN);
    SetDrMd(&rp, JAM1);

    SetRGB32(vp, 0, 0, 0, 0); // set background pen to black
    setGreen(vp, 0); // set pen 1 to green
    WaitTOF(); // we dont yet use the double buffer flip mechanics
    SetRast(&rp, 0); // clear screen to black

    lh = font->tf_YSize + 4; // add spacing to every line of text
    y  = (height - count * lh) / 2; // calculate y position to align text block in the middle of screen
    for (i = 0; i < count; i++, y += lh)
    {
        centerText(&rp, lines[i], width, y);
    }

    for (i = 0; i <= 255; i += 5) 
    { 
        WaitTOF(); 
        setGreen(vp, i);
    }
    for (i = 0; i < 150; i++)
    {
        WaitTOF();    // hold ~3 s at PAL
    }
    for (i = 255; i >= 0; i -= 5)
    { 
        WaitTOF(); 
        setGreen(vp, i);
    }
}

//----------------------------------------
static void showDemoCredits(void) {
    // SDK CHAR is unsigned char, so literals need the cast (see main.c)
    char *page1[] = { "GREETINGS TO", "", "MALFUNCTION", "SCOTCH" };
    struct TextFont *font = OpenFont(&topaz8);

    if (!font) {
        writeLog("Error: Could not open topaz.font\n");
        return;
    }

    // front buffer: the SetRGB32 fade only shows on the displayed bitmap
    showPage(DB_FRONT_BITMAP(&ctx.db), DB_VIEWPORT(&ctx.db), font,
             (CONST_STRPTR *)page1, 4,
             ENDCREDITS_SCREEN_WIDTH, ENDCREDITS_SCREEN_HEIGHT);

    CloseFont(font);
}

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
            if (!ctx.demoShown) {
                ctx.demoShown = TRUE;
                showDemoCredits();
            }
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
    ctx.demoShown = FALSE;

    writeLog("End credits effect cleaned up\n");
}