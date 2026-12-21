#ifndef __PLASMA_H__
#define __PLASMA_H__

#include <exec/types.h>

enum PlasmaState {
    PLASMA_INIT = 0,
    PLASMA_ANIMATE = 1,
    PLASMA_EXIT = 2,
    PLASMA_FADEIN = 3,
    PLASMA_FADEOUT = 4
};

// Palette fade speed: palette levels (0..255) ramped per frame. Ramped UP
// while PLASMA_FADEIN renders the (already animating) plasma in the dark,
// and back DOWN to black in PLASMA_FADEOUT.
// 4 levels/frame -> 64 frames ~ 1.3 s at 50Hz, matching the rotating cube
// fade duration.
#define PLASMA_FADE_SPEED 4

// Duration of the PLASMA_ANIMATE phase in seconds, measured with
// getSystemTime() (whole-second resolution, same approach as the
// ROTATINGCUBE_RUNNING phase of the rotating cube). Afterwards the effect
// switches to PLASMA_FADEOUT and leaves once the palette is black again.
#define PLASMA_ANIMATE_SECONDS 12

#define PLASMA_SCREEN_WIDTH  320
#define PLASMA_SCREEN_HEIGHT 256
#define PLASMA_SCREEN_DEPTH  8
#define PLASMA_SCREEN_COLORS 256

// Plasma is computed at half resolution and scaled up 2x by the blitter.
// Width must be a multiple of 32 so the c2p takes its fast longword path.
#define PLASMA_CHUNKY_WIDTH  (PLASMA_SCREEN_WIDTH / 2)
#define PLASMA_CHUNKY_HEIGHT (PLASMA_SCREEN_HEIGHT / 2)

UWORD fsmPlasma(void);
UWORD initPlasma(void);
void exitPlasma(void);

#endif
