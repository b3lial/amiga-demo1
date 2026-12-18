#include <exec/types.h>
#include <graphics/rastport.h>
#include <clib/graphics_protos.h>
#include <clib/dos_protos.h>
#include <clib/alib_protos.h>
#include <dos/dos.h>
#include <hardware/cia.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "utils.h"
#include "gfx/chunkyconverter.h"

static BOOL mousePressed = FALSE;
extern struct CIA ciaa;

BOOL mouseClick(void) {
    if (!mousePressed && mouseCiaStatus()) {
        mousePressed = TRUE;
        return FALSE;
    } else if (mousePressed && !mouseCiaStatus()) {
        writeLog("Mouse click detected\n");
        mousePressed = FALSE;
        return TRUE;
    } else {
        return FALSE;
    }
}

BOOL mouseCiaStatus(void) {
    if (ciaa.ciapra & CIAF_GAMEPORT0) {
        return FALSE;
    } else {
        return TRUE;
    }
}

#ifdef DEMO_DEBUG
BOOL initLog(void) {
    const char* logMessage = "Starlight Demo Logfile\n";
    BPTR logHandle = Open((CONST_STRPTR)"ram:starlight-demo.log", MODE_NEWFILE);
    if (logHandle == ((BPTR) NULL)) {
        return FALSE;
    }

    Write(logHandle, logMessage, strlen(logMessage));

    Close(logHandle);
    return TRUE;
}

//----------------------------------------
BOOL writeLogFS(const char* formatString, ...) {
    char str[DEMO_STR_MAX];
    va_list args;
    va_start(args, formatString);
    // vsnprintf, not vsprintf: DEMO_STR_MAX is small and callers cannot keep
    // every message short forever - an overlong format used to overflow the
    // stack buffer and crash the demo (seen during the plasma diagnostics).
    vsnprintf(str, sizeof(str), formatString, args);
    va_end(args);
    return writeLog(str);
}

//----------------------------------------
BOOL writeLog(char* msg) {
    BPTR logHandle = Open((CONST_STRPTR)"ram:starlight-demo.log", MODE_OLDFILE);
    if (logHandle == ((BPTR) NULL)) {
        return FALSE;
    }

    Seek(logHandle, 0, OFFSET_END);
    Write(logHandle, msg, strlen(msg));

    Close(logHandle);
    return TRUE;
}

//----------------------------------------
BOOL writeArrayLog(char* msg, unsigned char* array, UWORD array_length) {
    UWORD i;

    if (array_length < 2) {
        return FALSE;
    }
    if (!writeLog(msg)) {
        return FALSE;
    }

    for (i = 0; i < array_length - 1; i++) {
        if (i % 5 != 0) {
            writeLogFS("0x%x, ", array[i]);
        } else {
            writeLogFS("0x%x\n", array[i]);
        }
    }
    writeLogFS("0x%x\n", array[array_length - 1]);
    return TRUE;
}

#else
BOOL initLog(void) {
    return TRUE;
}

BOOL writeLogFS(const char* formatString, ...) {
    return TRUE;
}

BOOL writeLog(char* msg) {
    return TRUE;
}

BOOL writeArrayLog(char* msg, unsigned char* array, UWORD array_length) {
    return TRUE;
}
#endif

//----------------------------------------
// Convert a chunky (8-bit per pixel) buffer into a planar Amiga bitmap using
// the hand-written assembly converter. Kept as a thin wrapper so every effect
// shares one definition of the c2pStruct setup instead of duplicating it.
void convertChunkyToBitmap(UBYTE *sourceChunky, UWORD width, UWORD height,
                           struct BitMap *destPlanar) {
    struct c2pStruct c2p;
    c2p.bmap = destPlanar;
    c2p.startX = 0;
    c2p.startY = 0;
    c2p.width = width;
    c2p.height = height;
    c2p.chunkybuffer = sourceChunky;
    ChunkyToPlanarAsm(&c2p);
}

//----------------------------------------
char* fixToStr(WORD fixedVal, char* buffer) {
    LONG intPart;
    ULONG fracPart;
    BOOL negative = FALSE;

    // Handle negative values
    if (fixedVal < 0) {
        negative = TRUE;
        fixedVal = -fixedVal;
    }

    // Extract integer and fractional parts (8.8 fixed-point)
    intPart = fixedVal >> 8;  // Upper 8 bits = integer part
    fracPart = fixedVal & 0xFF;  // Lower 8 bits = fractional part

    // Convert fractional part to 3 decimal places
    // 0xFF = 255/256 ≈ 0.996, so scale by 1000/256 ≈ 3.906
    fracPart = (fracPart * 1000) >> 8;

    // Format as string
    if (negative) {
        sprintf(buffer, "-%ld.%03lu", (long)intPart, (unsigned long)fracPart);
    } else {
        sprintf(buffer, "%ld.%03lu", (long)intPart, (unsigned long)fracPart);
    }

    return buffer;
}
