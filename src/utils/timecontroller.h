#ifndef __TIMECONTROLLER_H__
#define __TIMECONTROLLER_H__

#include <exec/types.h>

/**
 * @brief Initialize and open the timer device
 */
BOOL openTimer(void);

/**
 * @brief Close the timer device and free resources
 */
void closeTimer(void);

/**
 * @brief Get the current system time in seconds
 * @return Current system time in seconds since system boot
 */
ULONG getSystemTime(void);

/**
 * @brief Sleep for the given amount of microseconds using the timer device (TR_START).
 * Blocks the calling task; other tasks (including lower priority ones) keep running.
 * @return TRUE on success, FALSE if the timer device is not open or the request failed
 */
BOOL sleepMicroseconds(ULONG microseconds);

#endif
