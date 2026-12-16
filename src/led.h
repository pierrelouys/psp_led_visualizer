/*
 * led.h - user-side client for the ledhelper kernel module (via kubridge).
 */
#ifndef LED_H
#define LED_H

#include "ledhelper_proto.h"

/* Which physical LED (syscon id) each analysis group drives:
 * group 0 = bass, 1 = mid, 2 = treble.  Edit in led.c to remap. */
extern const int led_map[3];

/* Load and start <dir>ledhelper.prx.  0 on success, negative on failure
 * (see led_last_error()).  The app keeps working without LEDs on failure. */
int led_init(const char *dir);

int         led_available(void);
const char *led_last_error(void);
const char *led_name(int id);          /* "MS", "WLAN", "POWER", "BT" */
const char *led_model_name(void);
int         led_probe_count(void);     /* ids the probe may cycle: 3, or 4 on a Go */

/* State the LEDs have when we are not driving them (power on, WLAN switch). */
unsigned int led_rest_mask(void);

/*
 * Wanted state, one bit per syscon LED id (bit n = LED n).  Cheap: two
 * memory writes.  Call it regularly (at least every second) - it doubles as the
 * heartbeat the helper uses to notice a dead app.  Bit 3 (Bluetooth) is only
 * honoured on a PSP Go.
 */
void led_update(unsigned int mask);

/* Helper-side counters (the helper writes them into the shared block). */
typedef struct LedDiag {
    unsigned int calls;       /* sceSysconCtrlLED calls made by the helper   */
    unsigned int last_ret;    /* return value of the latest call             */
    unsigned int fails;       /* calls that returned < 0                     */
    unsigned int loops;       /* helper thread loop count (alive check)      */
    unsigned int last_call;   /* (id << 8) | on                              */
    unsigned int first_err;   /* return value of the first failing call      */
} LedDiag;

/* Returns 0 and fills *d, or -1 when the helper is not running. */
int led_diag(LedDiag *d);

/* Restore LEDs, stop and unload the helper. */
void led_shutdown(void);

#endif /* LED_H */
