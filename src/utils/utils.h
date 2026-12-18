#ifndef __UTILS_H__
#define __UTILS_H__

#include <exec/types.h>

// Forward declaration: struct BitMap is only used as a pointer parameter here,
// so this header does not need to pull in <graphics/gfx.h>.
struct BitMap;

#define DEMO_STR_MAX 120

BOOL mouseClick(void);
BOOL mouseCiaStatus(void);

/**
 * @brief Write format string into logfile
 */
BOOL writeLogFS(const char* formatString, ...);

/**
 * @brief Writes msg and a character array into log file. Maybe not the most performant implementation but who cares.
 */
BOOL writeArrayLog(char*, unsigned char*, UWORD);

BOOL initLog(void);

/**
 * @brief Write string into logfile
 */
BOOL writeLog(char*);

/**
 * @brief Convert an 8-bit chunky pixel buffer into a planar Amiga bitmap.
 *
 * Shared wrapper around the hand-written ChunkyToPlanarAsm() routine
 * (src/gfx/c2p.s). Width and height are parameters because the effects
 * that use it convert differently sized buffers (e.g. the 224x224 dawn
 * logo in showlogo vs. the 160x170 cube inner region in rotatingcube).
 *
 * The former #ifdef NATIVE_CONVERTER branch (WritePixelArray8-based) was
 * removed: the macro was never enabled anywhere and the branch referenced
 * an undefined 'tempBitmap', so it could never compile.
 *
 * @param sourceChunky Source buffer, width*height bytes, row-major order
 * @param width        Width of the converted region in pixels
 * @param height       Height of the converted region in pixels
 * @param destPlanar   Destination bitmap; must be at least width x height
 *                     pixels and deep enough for 8-bit chunky pixels
 */
void convertChunkyToBitmap(UBYTE *sourceChunky, UWORD width, UWORD height,
                           struct BitMap *destPlanar);

/**
 * @brief Convert fixed-point WORD to string representation
 * @param fixedVal The fixed-point value (8.8 format)
 * @param buffer Output buffer (must be at least 12 bytes)
 * @return Pointer to the buffer
 */
char* fixToStr(WORD fixedVal, char* buffer);

#endif
