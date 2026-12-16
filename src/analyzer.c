/*
 * analyzer.c - 16-band spectrum (Hann-windowed Goertzel) and LED gating.
 *
 * Every block of AN_N frames is mixed to mono, windowed, and run through one
 * Goertzel filter per band.  A full-scale sine inside a band reads ~1.0, and
 * the level is mapped from -60 dB .. -6 dB to 0 .. 1 for display and gating.
 * Low bands are coarse at AN_N = 1024 (about 47 Hz per bin at 48 kHz); they
 * are meant for "is there bass" decisions, not for pitch.
 */
#include <math.h>
#include <string.h>

#include "analyzer.h"

#define PI_F          3.14159265358979f
#define DB_FLOOR      (-60.0f)
#define DB_SPAN       54.0f           /* -60 dB .. -6 dB                    */
#define FALL_PER_BLK  0.05f           /* display bars fall this much / block */
#define AVG_RATE      0.06f           /* beat baseline smoothing per block   */
#define BEAT_FLOOR    0.25f           /* below this a group never "beats"    */
#define HOLD_BLOCKS   3               /* minimum on-time of a beat, blocks   */

static float g_win[AN_N];
static float g_coef[AN_BANDS];
static float g_smooth[AN_BANDS];
static float g_avg[AN_GROUPS];
static unsigned char g_on[AN_GROUPS];
static unsigned char g_hold[AN_GROUPS];

void an_reset(void)
{
    memset(g_smooth, 0, sizeof(g_smooth));
    memset(g_avg, 0, sizeof(g_avg));
    memset(g_on, 0, sizeof(g_on));
    memset(g_hold, 0, sizeof(g_hold));
}

void an_init(unsigned int rate)
{
    float fmin = 40.0f;
    float fmax = 16000.0f;
    float ratio, f;
    int i;

    if (rate == 0)
        rate = 44100;
    if (fmax > 0.45f * (float)rate)
        fmax = 0.45f * (float)rate;

    for (i = 0; i < AN_N; i++)
        g_win[i] = 0.5f - 0.5f * cosf(2.0f * PI_F * (float)i / (float)(AN_N - 1));

    ratio = powf(fmax / fmin, 1.0f / (float)(AN_BANDS - 1));
    f = fmin;
    for (i = 0; i < AN_BANDS; i++) {
        g_coef[i] = 2.0f * cosf(2.0f * PI_F * f / (float)rate);
        f *= ratio;
    }

    an_reset();
}

static float level_map(float mag)
{
    /* 20 / ln(10) = 8.685889 */
    float db = 8.685889f * logf(mag + 1.0e-6f);
    float v = (db - DB_FLOOR) / DB_SPAN;

    if (v < 0.0f)
        v = 0.0f;
    if (v > 1.0f)
        v = 1.0f;
    return v;
}

void an_process(const short *lr, int frames, int mode, float sens, AnalyzerOut *out)
{
    float s1[AN_BANDS];
    float s2[AN_BANDS];
    float grp[AN_GROUPS];
    unsigned int bits = 0;
    int i, b, g;

    if (frames > AN_N)
        frames = AN_N;
    if (sens < 0.2f)
        sens = 0.2f;
    if (sens > 1.0f)
        sens = 1.0f;

    for (b = 0; b < AN_BANDS; b++) {
        s1[b] = 0.0f;
        s2[b] = 0.0f;
    }

    for (i = 0; i < frames; i++) {
        float x = ((float)lr[2 * i] + (float)lr[2 * i + 1]) * (0.5f / 32768.0f) * g_win[i];

        for (b = 0; b < AN_BANDS; b++) {
            float s0 = x + g_coef[b] * s1[b] - s2[b];
            s2[b] = s1[b];
            s1[b] = s0;
        }
    }

    for (g = 0; g < AN_GROUPS; g++)
        grp[g] = 0.0f;

    for (b = 0; b < AN_BANDS; b++) {
        float p = s1[b] * s1[b] + s2[b] * s2[b] - g_coef[b] * s1[b] * s2[b];
        float v;

        if (p < 0.0f)
            p = 0.0f;
        /* Hann window: a sine of amplitude A gives |X| = A * N / 4. */
        v = level_map(sqrtf(p) * (4.0f / (float)AN_N));

        if (v > g_smooth[b])
            g_smooth[b] = v;
        else {
            g_smooth[b] -= FALL_PER_BLK;
            if (g_smooth[b] < 0.0f)
                g_smooth[b] = 0.0f;
        }
        out->band[b] = g_smooth[b];

        g = an_band_group(b);
        if (v > grp[g])
            grp[g] = v;
    }

    for (g = 0; g < AN_GROUPS; g++) {
        float lv = grp[g];
        int on;

        out->group[g] = lv;

        if (mode == AN_MODE_LEVEL) {
            float thr = 1.0f - 0.8f * sens;
            on = g_on[g] ? (lv > thr - 0.05f) : (lv > thr);
            g_hold[g] = 0;
        } else {
            float margin = 0.02f + (1.0f - sens) * 0.12f;

            if (lv > g_avg[g] + margin && lv > BEAT_FLOOR) {
                g_hold[g] = HOLD_BLOCKS;
                on = 1;
            } else if (g_hold[g] > 0) {
                g_hold[g]--;
                on = 1;
            } else {
                on = 0;
            }
        }

        g_avg[g] += (lv - g_avg[g]) * AVG_RATE;
        g_on[g] = (unsigned char)on;
        if (on)
            bits |= 1u << g;
    }

    out->led_bits = bits;
}
