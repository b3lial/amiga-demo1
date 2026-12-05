#ifndef __SHOW_LOGO_H__
#define __SHOW_LOGO_H__

#include <exec/types.h>

enum ShowLogoState {
    SHOWLOGO_INIT = 0,
    SHOWLOGO_STATIC = 1,
    SHOWLOGO_PREPARE_ROTATION_AND_ZOOM = 2,
    SHOWLOGO_DELAY = 3,
    SHOWLOGO_ROTATE = 4,
    SHOWLOGO_ZOOM = 5,
    SHOWLOGO_FADEOUT = 6,
    SHOWLOGO_SHUTDOWN = 7
};

#define SHOWLOGO_ROTATION_STEPS 36

#define SHOWLOGO_SCREEN_BORDER 30
#define SHOWLOGO_SCREEN_DEPTH 8
#define SHOWLOGO_SCREEN_COLORS 256
#define SHOWLOGO_SCREEN_WIDTH 320
#define SHOWLOGO_SCREEN_HEIGHT 256

#define SHOWLOGO_DAWN_DEPTH 8
#define SHOWLOGO_DAWN_COLORS 256
#define SHOWLOGO_DAWN_WIDTH 224
#define SHOWLOGO_DAWN_HEIGHT 224

#define SHOWLOGO_DAWN_X_POS \
    (((SHOWLOGO_SCREEN_WIDTH - SHOWLOGO_DAWN_WIDTH) / 2) + SHOWLOGO_SCREEN_BORDER)
#define SHOWLOGO_DAWN_Y_POS \
    (((SHOWLOGO_SCREEN_HEIGHT - SHOWLOGO_DAWN_HEIGHT) / 2) + SHOWLOGO_SCREEN_BORDER)

#define AMOUNT_OF_STARS 70

// Pacing for the paint-driven steps (static/delay, rotation and zoom
// sequences): minimum time per step in microseconds, applied inside paint()
// after the flip. dbFlip() already paces at vblank, this stretches the step
// rate to ~16 steps/s, matching the old WaitTOF()x3 throttle. Tune to taste.
#define SHOWLOGO_STEP_DELAY_US 60000

UWORD fsmShowLogo(void);
UWORD initShowLogo(void);
void exitShowLogo(void);

#endif
