/*
 * dbuftest.c - standalone diagnostic for intuition's AllocScreenBuffer()
 *
 * Round 2: probes WHICH AllocScreenBuffer pattern works depending on the
 * screen flavor, and verifies the full flip/message mechanism for the
 * pattern gfx/doublebuffer.c wants to use.
 *
 * Custom-bitmap screen (SA_BitMap, hidden) - same setup as doublebuffer.c:
 *   TEST A: (NULL, SB_SCREEN_BITMAP)   - handle for current bitmap
 *   TEST B: (own bitmap, 0)            - wrap a user allocated bitmap
 *   TEST C: (NULL, SB_COPY_BITMAP)     - let intuition allocate the bitmap
 *   TEST E: (screen's own bitmap, 0)   - wrap the CURRENT screen bitmap
 *   TEST D: flip A/E<->B round trip, verify safe/disp messages both ways
 *
 * Plain screens (no SA_BitMap, intuition allocates the bitmap):
 *   TEST F: hidden  + (NULL, SB_SCREEN_BITMAP)
 *   TEST G: visible + (NULL, SB_SCREEN_BITMAP)
 *
 * Build: make dbuftest
 * Run:   dbuftest   (from a shell)
 */
#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <graphics/gfx.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define TEST_W 320
#define TEST_H 256
#define TEST_D 8

/* max vertical blanks to wait for a message before declaring TIMEOUT */
#define FLIP_WAIT_TOF 250

/* max retries for a refused ChangeScreenBuffer request */
#define FLIP_RETRIES 20

static void tfmt(const char* format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsprintf(buffer, format, args);
    va_end(args);
    Write(Output(), buffer, strlen(buffer));
}

static void printMem(const char* stage) {
    tfmt("%-34s AvailMem chip=%ld fast=%ld any=%ld\n", stage,
         AvailMem(MEMF_CHIP), AvailMem(MEMF_FAST), AvailMem(MEMF_ANY));
}

/* poll both ports until one message was removed from each, max FLIP_WAIT_TOF blanks */
static void pollTwoMessages(struct MsgPort* p1, struct MsgPort* p2,
                            ULONG* got1, ULONG* got2) {
    UWORD i;
    for (i = 0; i < FLIP_WAIT_TOF && (!*got1 || !*got2); i++) {
        if (!*got1 && GetMsg(p1) != NULL) {
            *got1 = 1;
        }
        if (!*got2 && GetMsg(p2) != NULL) {
            *got2 = 1;
        }
        if (!*got1 || !*got2) {
            WaitTOF();
        }
    }
}

/* ChangeScreenBuffer with the same WaitTOF retry loop doublebuffer.c uses */
static ULONG flipWithRetry(struct Screen* screen, struct ScreenBuffer* buffer) {
    UWORD tries;
    ULONG ok = ChangeScreenBuffer(screen, buffer);
    for (tries = 0; !ok && tries < FLIP_RETRIES; tries++) {
        WaitTOF();
        ok = ChangeScreenBuffer(screen, buffer);
    }
    return ok;
}

/* open a screen WITHOUT SA_BitMap and try the orthodox SB_SCREEN_BITMAP handle */
static ULONG probePlainScreen(const char* label, ULONG hidden) {
    struct Screen* screen;
    struct ScreenBuffer* buffer;
    struct TagItem tags[10];
    LONG errCode = 0;
    ULONG result;

    tags[0].ti_Tag = SA_Left;           tags[0].ti_Data = 0;
    tags[1].ti_Tag = SA_Top;            tags[1].ti_Data = 0;
    tags[2].ti_Tag = SA_Width;          tags[2].ti_Data = TEST_W;
    tags[3].ti_Tag = SA_Height;         tags[3].ti_Data = TEST_H;
    tags[4].ti_Tag = SA_Depth;          tags[4].ti_Data = TEST_D;
    tags[5].ti_Tag = SA_Type;           tags[5].ti_Data = CUSTOMSCREEN;
    tags[6].ti_Tag = SA_Quiet;          tags[6].ti_Data = TRUE;
    tags[7].ti_Tag = SA_Behind;         tags[7].ti_Data = hidden;
    tags[8].ti_Tag = SA_ErrorCode;      tags[8].ti_Data = (ULONG)&errCode;
    tags[9].ti_Tag = TAG_DONE;          tags[9].ti_Data = 0;

    screen = OpenScreenTagList(NULL, tags);
    if (screen == NULL) {
        tfmt("TEST %s (plain bitmap, %s) : OpenScreen FAILED err=%ld\n",
             label, hidden ? "hidden" : "visible", errCode);
        return 0;
    }
    buffer = AllocScreenBuffer(screen, NULL, SB_SCREEN_BITMAP);
    tfmt("TEST %s (plain bitmap, %s) : SB_SCREEN_BITMAP %s\n",
         label, hidden ? "hidden" : "visible", buffer ? "OK" : "FAILED");
    result = (buffer != NULL);
    if (buffer != NULL) {
        FreeScreenBuffer(screen, buffer);
    }
    CloseScreen(screen);
    return result;
}

int main(void) {
    struct Library* intuitionBase = NULL;
    struct Screen* screen = NULL;
    struct BitMap* bmpScreen = NULL;
    struct BitMap* bmpOwn = NULL;
    struct ScreenBuffer* bufDefault = NULL;
    struct ScreenBuffer* bufOwn = NULL;
    struct ScreenBuffer* bufCopy = NULL;
    struct ScreenBuffer* bufScreenWrap = NULL;
    struct MsgPort* safePort = NULL;
    struct MsgPort* dispPort = NULL;
    struct TagItem screenTags[] = {
        {SA_BitMap, 0},          /* filled in after bitmap allocation */
        {SA_Left, 0},
        {SA_Top, 0},
        {SA_Width, TEST_W},
        {SA_Height, TEST_H},
        {SA_Depth, TEST_D},
        {SA_Type, CUSTOMSCREEN},
        {SA_Quiet, TRUE},
        {SA_Behind, TRUE},
        {SA_ErrorCode, 0},       /* filled in below */
        {TAG_DONE, 0}
    };
    LONG errCode = 0;
    ULONG flipOkFwd = 0, flipOkBack = 0;
    ULONG gotSafe = 0, gotDisp = 0, gotBackSafe = 0, gotBackDisp = 0;
    ULONG plainHiddenOk = 0, plainVisibleOk = 0;
    ULONG messagesClean = 1;

    tfmt("--- dbuftest round 2: intuition double buffering probe ---\n");
    intuitionBase = OpenLibrary("intuition.library", 39);
    if (intuitionBase == NULL) {
        tfmt("FAIL: intuition.library V39+ not available\n");
        return 5;
    }
    tfmt("intuition.library V%ld.%ld\n", intuitionBase->lib_Version,
         intuitionBase->lib_Revision);

    /* plain screen probes first, they leave nothing behind */
    plainHiddenOk = probePlainScreen("F", TRUE);
    plainVisibleOk = probePlainScreen("G", FALSE);
    printMem("after plain probes");

    /* --- custom bitmap screen section --- */
    bmpScreen = AllocBitMap(TEST_W, TEST_H, TEST_D, BMF_DISPLAYABLE | BMF_CLEAR, NULL);
    bmpOwn = AllocBitMap(TEST_W, TEST_H, TEST_D, BMF_DISPLAYABLE | BMF_CLEAR, NULL);
    if (bmpScreen == NULL || bmpOwn == NULL) {
        tfmt("FAIL: could not allocate test bitmaps\n");
        return 5;
    }
    printMem("after 2x AllocBitMap");

    screenTags[0].ti_Data = (ULONG)bmpScreen;
    screenTags[9].ti_Data = (ULONG)&errCode;
    screen = OpenScreenTagList(NULL, screenTags);
    if (screen == NULL) {
        tfmt("FAIL: OpenScreenTagList, SA_ErrorCode=%ld\n", errCode);
        return 5;
    }
    tfmt("OpenScreenTagList (custom bitmap, hidden): OK\n");
    printMem("after OpenScreen");

    bufDefault = AllocScreenBuffer(screen, NULL, SB_SCREEN_BITMAP);
    tfmt("TEST A (NULL, SB_SCREEN_BITMAP)      : %s\n", bufDefault ? "OK" : "FAILED");

    bufOwn = AllocScreenBuffer(screen, bmpOwn, 0);
    tfmt("TEST B (own bitmap, flags 0)         : %s\n", bufOwn ? "OK" : "FAILED");

    bufCopy = AllocScreenBuffer(screen, NULL, SB_COPY_BITMAP);
    tfmt("TEST C (NULL, SB_COPY_BITMAP)        : %s\n", bufCopy ? "OK" : "FAILED");

    bufScreenWrap = AllocScreenBuffer(screen, bmpScreen, 0);
    tfmt("TEST E (current screen bmp, flags 0) : %s\n", bufScreenWrap ? "OK" : "FAILED");
    printMem("after A B C E");

    /* TEST D: ping-pong between the screen bitmap wrapper and the own bitmap */
    if (bufOwn != NULL && bufScreenWrap != NULL) {
        safePort = CreateMsgPort();
        dispPort = CreateMsgPort();
        bufScreenWrap->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = safePort;
        bufScreenWrap->sb_DBufInfo->dbi_DispMessage.mn_ReplyPort = dispPort;
        bufOwn->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = safePort;
        bufOwn->sb_DBufInfo->dbi_DispMessage.mn_ReplyPort = dispPort;

        ScreenToFront(screen);
        WaitTOF();

        flipOkFwd = flipWithRetry(screen, bufOwn);
        tfmt("TEST D1 flip to bufOwn             : %s\n", flipOkFwd ? "OK" : "FAILED");
        if (flipOkFwd) {
            pollTwoMessages(safePort, dispPort, &gotSafe, &gotDisp);
            tfmt("TEST D1 messages (fwd)             : safe=%s disp=%s\n",
                 gotSafe ? "OK" : "TIMEOUT", gotDisp ? "OK" : "TIMEOUT");

            flipOkBack = flipWithRetry(screen, bufScreenWrap);
            tfmt("TEST D2 flip back to screen bitmap : %s\n", flipOkBack ? "OK" : "FAILED");
            if (flipOkBack) {
                pollTwoMessages(safePort, dispPort, &gotBackSafe, &gotBackDisp);
                tfmt("TEST D2 messages (back)            : safe=%s disp=%s\n",
                     gotBackSafe ? "OK" : "TIMEOUT", gotBackDisp ? "OK" : "TIMEOUT");
            }
        }

        /* outstanding messages would be replied into deleted ports -> skip teardown */
        messagesClean = 1;
        if (flipOkFwd && !(gotSafe && gotDisp)) messagesClean = 0;
        if (flipOkBack && !(gotBackSafe && gotBackDisp)) messagesClean = 0;
        if (flipOkFwd && !flipOkBack) messagesClean = 0;
    }

    if (!messagesClean) {
        tfmt("SKIPPING CLEANUP (outstanding messages), exiting\n");
        return 4;
    }
    if (safePort != NULL) DeleteMsgPort(safePort);
    if (dispPort != NULL) DeleteMsgPort(dispPort);
    if (bufCopy != NULL) FreeScreenBuffer(screen, bufCopy);
    if (bufOwn != NULL) FreeScreenBuffer(screen, bufOwn);
    if (bufScreenWrap != NULL) FreeScreenBuffer(screen, bufScreenWrap);
    if (bufDefault != NULL) FreeScreenBuffer(screen, bufDefault);
    CloseScreen(screen);
    FreeBitMap(bmpScreen);
    FreeBitMap(bmpOwn);
    CloseLibrary(intuitionBase);

    /* --- verdict --- */
    tfmt("\n--- verdict ---\n");
    if (bufDefault != NULL) {
        tfmt("A works on this machine - previous failures were environment specific.\n");
    } else if (bufScreenWrap != NULL && flipOkFwd && flipOkBack
               && gotSafe && gotDisp && gotBackSafe && gotBackDisp) {
        tfmt("SB_SCREEN_BITMAP is rejected, but wrapping the screen's own bitmap\n");
        tfmt("with flags 0 works and full ping-pong + messages work as well.\n");
        tfmt("=> FIX: doublebuffer.c buffer #0 must use (own bitmap, flags 0).\n");
    } else if (plainHiddenOk || plainVisibleOk) {
        tfmt("Screen bitmap wrapping via flags 0 does not fully work\n");
        tfmt("(E=%d flipFwd=%d flipBack=%d), but plain screens accept\n",
             bufScreenWrap != NULL, flipOkFwd, flipOkBack);
        tfmt("SB_SCREEN_BITMAP (F=%d G=%d).\n", plainHiddenOk, plainVisibleOk);
        tfmt("=> FIX: doublebuffer.c must open the screen WITHOUT SA_BitMap and\n");
        tfmt("   use SB_SCREEN_BITMAP + SB_COPY_BITMAP (intuition owns the bitmaps).\n");
    } else {
        tfmt("Unexpected combination, see test lines above.\n");
    }
    return 0;
}
