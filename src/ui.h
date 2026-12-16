/*
 * ui.h - screen layout: header, progress bar, 16 spectrum bars, LED lamps.
 */
#ifndef UI_H
#define UI_H

#include "audio.h"

typedef struct UiState {
    int          mode;          /* AN_MODE_BEAT / AN_MODE_LEVEL          */
    int          sens_pct;      /* 20 .. 100                             */
    int          leds_on;
    int          probe;         /* -1 = off, else syscon LED id          */
    int          led_ok;        /* helper running                        */
    const char  *model;
    const char  *led_error;
    int          diag_ok;       /* diag below is valid                   */
    unsigned int d_calls, d_last_ret, d_fails, d_loops;
} UiState;

void ui_init(void);
void ui_draw(const AudioView *v, const UiState *s);

#endif /* UI_H */
