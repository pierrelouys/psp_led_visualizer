/*
 * audio.h - playback thread: loads WAV files into RAM, plays them through the
 * SRC audio channel, runs the analyzer and feeds the LEDs.
 */
#ifndef AUDIO_H
#define AUDIO_H

#include "analyzer.h"

enum {
    AU_IDLE = 0,       /* no track loaded                   */
    AU_LOADING,
    AU_PLAYING,
    AU_PAUSED,
    AU_ERROR           /* last load failed, see msg         */
};

#define AU_MSG_LEN 96
#define AU_NAME_LEN 64

typedef struct AudioView {
    int state;
    int track;                 /* 0-based index of the current track          */
    int track_count;
    char name[AU_NAME_LEN];
    char msg[AU_MSG_LEN];
    unsigned int rate;
    unsigned int channels;
    unsigned int frames;
    unsigned int pos;
    AnalyzerOut an;
    unsigned int led_mask;     /* what was last sent to the LEDs (syscon ids) */
} AudioView;

/* Scan <dir> for *.wav.  Returns the number of tracks found. */
int  audio_scan(const char *dir);

int  audio_start(void);        /* starts the thread; 0 on success             */
void audio_shutdown(void);     /* stops the thread, frees memory              */

void audio_toggle_pause(void);
void audio_skip(int delta);    /* +1 next, -1 previous (wraps)                */
void audio_set_mode(int mode);
void audio_set_sens(float sens);
void audio_set_leds(int on);
void audio_set_probe(int id);  /* -1 = off, otherwise syscon LED id to light  */

void audio_get_view(AudioView *v);

#endif /* AUDIO_H */
