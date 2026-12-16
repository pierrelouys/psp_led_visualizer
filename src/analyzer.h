/*
 * analyzer.h - 16-band spectrum (Goertzel) and LED beat gating.
 */
#ifndef ANALYZER_H
#define ANALYZER_H

#define AN_N        1024      /* frames analysed per block (= audio block)  */
#define AN_BANDS    16        /* log-spaced bands, ~40 Hz .. 16 kHz         */
#define AN_GROUPS   3         /* 0 = bass, 1 = mid, 2 = treble              */

enum {
    AN_MODE_BEAT  = 0,        /* LED on when a band jumps above its average */
    AN_MODE_LEVEL = 1         /* LED on when a band is above a fixed level  */
};

typedef struct AnalyzerOut {
    float band[AN_BANDS];     /* smoothed display level 0..1                */
    float group[AN_GROUPS];   /* raw group level 0..1 (max of its bands)    */
    unsigned int led_bits;    /* bit g set => group g is "on"               */
} AnalyzerOut;

/* bands 0-3 = bass, 4-10 = mid, 11-15 = treble */
static inline int an_band_group(int b)
{
    return (b < 4) ? 0 : ((b < 11) ? 1 : 2);
}

void an_init(unsigned int rate);
void an_reset(void);

/*
 * lr: interleaved stereo s16, at least `frames` frames (frames <= AN_N).
 * sens: 0.2 .. 1.0, higher = more LED activity.
 */
void an_process(const short *lr, int frames, int mode, float sens, AnalyzerOut *out);

#endif /* ANALYZER_H */
