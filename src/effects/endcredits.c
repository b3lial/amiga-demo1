/*
 * endcredits.c - final credits effect.
 *
 * Each page is drawn once with the text pen set to black (invisible), then
 * faded in/out by ramping that pen's green level via SetRGB32 - the pixels
 * never change per frame, so no buffer flip is used. Pages cycle in order.
 */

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
#include "utils/timecontroller.h"
#include "gfx/doublebuffer.h"

// 4-bit per channel, green ramp dark (2) to bright (15); index 0 stays black
static const UWORD creditsPalette[ENDCREDITS_SCREEN_COLORS] = {
    0x0000, 0x0020, 0x0040, 0x0060, 0x0080, 0x00A0, 0x00D0, 0x00F0
};

struct EndCreditsContext {
    enum EndCreditsState state;
    struct DoubleBuffer db;
    struct TextFont *font;
    UWORD currentPage;    // index into creditsPages[]
    ULONG greenLevel;     // current green intensity of the text pen, 0..255
    ULONG holdStart;      // getSystemTime() when the page reached full brightness
};

static struct EndCreditsContext ctx = {
    .state = ENDCREDITS_INIT,
    .db = {0},
    .font = NULL,
    .currentPage = 0,
    .greenLevel = 0,
    .holdStart = 0
};

//----------------------------------------
#define TEXT_PEN 1

static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, FS_NORMAL, FPF_ROMFONT };

// Credit pages cycled in order; the effect ends after the last one fades out.
struct CreditsPage {
    char **lines;
    UWORD count;
    UBYTE holdSeconds;    // time at full brightness
};

static char *page1[] = {
    "YOU HAVE REACHED THE END",
    "OF THIS DEMO.",
    "THANK YOU FOR WATCHING.",
    "",
    "EVER SINCE I WAS A KID,",
    "I WANTED TO BUILD MY OWN",
    "AMIGA PROD. NOW THIS DREAM",
    "HAS FINALLY COME TRUE."
};
static char *page2[] = {
    "SOURCE CODE AVAILABLE AT",
    "",
    "HTTPS://GITHUB.COM/B3LIAL/AMIGA-DEMO1"
};
static char *page3[] = {
    "THIS DEMO DOES NOT ACCESS",
    "THE HARDWARE DIRECTLY.",
    "INSTEAD, IT USES THE AMIGAOS APIS.",
    "",
    "FURTHERMORE, I DESIGNED",
    "CPU-HEAVY EFFECTS LIKE THE CUBE",
    "TO MAKE USE OF MY 060 CARD."
};
static char *page4[] = {
    "BECAUSE AMIGAOS STAYS ACTIVE,",
    "EFFECTS ARE PRECALCULATED",
    "IN LOW-PRIORITY BACKGROUND TASKS,",
    "STARTED WITH CREATETASK()",
    "AND SYNCED VIA EXEC SIGNALS."
};
static char *page5[] = {
    "SCREEN FLIPS USE THE OFFICIAL",
    "CHANGESCREENBUFFER() API,",
    "SYNCED VIA EXEC MESSAGE PORTS."
};
static char *page6[] = {
    "ALL TIMING COMES FROM THE",
    "TIMER.DEVICE, SO THE DEMO RUNS",
    "AT THE SAME SPEED ON PAL AND NTSC."
};
static char *page7[] = {
    "GREETINGS TO",
    "",
    "SCOTCH",
    "AND MALFUNCTION",
    "",
    "VX RULES ;)"
};

#define CREDITS_PAGE(lines, seconds) { lines, sizeof(lines) / sizeof(lines[0]), seconds }

static const struct CreditsPage creditsPages[] = {
    CREDITS_PAGE(page1, 8),
    CREDITS_PAGE(page2, 6),
    CREDITS_PAGE(page3, 8),
    CREDITS_PAGE(page4, 7),
    CREDITS_PAGE(page5, 6),
    CREDITS_PAGE(page6, 6),
    CREDITS_PAGE(page7, 5)
};

#define CREDITS_PAGE_COUNT ((UWORD)(sizeof(creditsPages) / sizeof(creditsPages[0])))

//----------------------------------------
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

//----------------------------------------
// Draw the current page with the text pen at black, so it stays invisible
// until the fade-in reveals it.
static void drawCreditsPage(void) {
    struct RastPort rp;
    struct BitMap *bm = DB_FRONT_BITMAP(&ctx.db);
    struct ViewPort *vp = DB_VIEWPORT(&ctx.db);
    const struct CreditsPage *page = &creditsPages[ctx.currentPage];
    WORD i, lh, y;

    InitRastPort(&rp);
    rp.BitMap = bm;
    SetFont(&rp, ctx.font);
    SetAPen(&rp, TEXT_PEN);
    SetDrMd(&rp, JAM1);

    SetRGB32(vp, 0, 0, 0, 0);
    setGreen(vp, 0);
    SetRast(&rp, 0);

    lh = ctx.font->tf_YSize + 4;
    y = (ENDCREDITS_SCREEN_HEIGHT - page->count * lh) / 2;
    for (i = 0; i < page->count; i++, y += lh) {
        centerText(&rp, (CONST_STRPTR)page->lines[i], ENDCREDITS_SCREEN_WIDTH, y);
    }
}

//----------------------------------------
UWORD fsmEndCredits(void) {
    struct ViewPort *vp = DB_VIEWPORT(&ctx.db);

    if (mouseClick()) {
        ctx.state = ENDCREDITS_EXIT;
    }

    switch (ctx.state) {
        case ENDCREDITS_INIT:
            ctx.state = ENDCREDITS_DRAW;
            break;

        case ENDCREDITS_DRAW:
            WaitTOF();
            drawCreditsPage();
            ctx.greenLevel = 0;
            ctx.state = ENDCREDITS_FADEIN;
            break;

        case ENDCREDITS_FADEIN:
            WaitTOF();
            if (ctx.greenLevel + ENDCREDITS_FADE_STEP >= 255)
            {
                ctx.greenLevel = 255;
                ctx.holdStart = getSystemTime();
                ctx.state = ENDCREDITS_HOLD;
            } 
            else
            {
                ctx.greenLevel += ENDCREDITS_FADE_STEP;
            }
            setGreen(vp, ctx.greenLevel);
            break;

        case ENDCREDITS_HOLD:
            WaitTOF();
            if ((getSystemTime() - ctx.holdStart) >= creditsPages[ctx.currentPage].holdSeconds)
            {
                ctx.state = ENDCREDITS_FADEOUT;
            }
            break;

        case ENDCREDITS_FADEOUT:
            WaitTOF();
            if (ctx.greenLevel <= ENDCREDITS_FADE_STEP)
            {
                ctx.greenLevel = 0;
            } 
            else
            {
                ctx.greenLevel -= ENDCREDITS_FADE_STEP;
            }
            setGreen(vp, ctx.greenLevel);

            if (ctx.greenLevel == 0) {
                if (ctx.currentPage + 1 < CREDITS_PAGE_COUNT) 
                {
                    ctx.currentPage++;
                    ctx.state = ENDCREDITS_DRAW;
                } 
                else 
                {
                    ctx.state = ENDCREDITS_EXIT;
                }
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

    ctx.font = OpenFont(&topaz8);
    if (!ctx.font) {
        writeLog("Error: Could not open topaz.font\n");
        goto __exit_init_endcredits;
    }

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

    if (ctx.font) {
        CloseFont(ctx.font);
        ctx.font = NULL;
    }

    ctx.state = ENDCREDITS_INIT;
    ctx.currentPage = 0;
    ctx.greenLevel = 0;

    writeLog("End credits effect cleaned up\n");
}