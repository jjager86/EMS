#ifndef DEBUG_LEVEL_H
#define DEBUG_LEVEL_H

/**
 * Runtime API debug level (change via serial: press 'd' or 'v' in monitor).
 * 0 = minimal (errors only)
 * 1 = normal (operation + timing, no request/response bodies)
 * 2 = verbose (includes request and response bodies)
 */
extern int g_api_debug_level;

/** Call from loop() to handle serial keystroke: 'd' or 'v' cycles level 0->1->2->0 */
void processSerialDebugCommand(void);

#endif
