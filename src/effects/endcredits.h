#ifndef __ENDCREDITS_H__
#define __ENDCREDITS_H__

#include <exec/types.h>

enum EndCreditsState {
    ENDCREDITS_INIT = 0,
    ENDCREDITS_DRAW = 1,
    ENDCREDITS_FADEIN = 2,
    ENDCREDITS_HOLD = 3,
    ENDCREDITS_FADEOUT = 4,
    ENDCREDITS_EXIT = 5
};

// Green level (0..255) ramped per frame while a page fades in/out.
// 5 levels/frame -> ~52 frames ~ 1 s at 50Hz.
#define ENDCREDITS_FADE_STEP 5

// Seconds each page stays at full brightness before fading out, measured with
// getSystemTime() (whole-second resolution, like plasma/cube).
#define ENDCREDITS_HOLD_SECONDS 5

#define ENDCREDITS_SCREEN_WIDTH  320
#define ENDCREDITS_SCREEN_HEIGHT 256
#define ENDCREDITS_SCREEN_DEPTH  8
#define ENDCREDITS_SCREEN_COLORS 8

UWORD fsmEndCredits(void);
UWORD initEndCredits(void);
void exitEndCredits(void);

#endif