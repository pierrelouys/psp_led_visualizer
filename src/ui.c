/*
 * ui.c - screen layout.  Spectrum bars and lamps are drawn by delta (only the
 * changed pixels), text rows are cached by gfx_text().
 */
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "led.h"
#include "ui.h"

#define BAR_SLOT    30
#define BAR_W       24
#define BAR_BASE    190          /* y of the bar baseline            */
#define BAR_MAXH    128
#define PROG_Y      44
#define PROG_H      5
#define LAMP_Y      198
#define LAMP_H      14
#define LAMP_W      154

#define COL_BASS    0xFF3030FFu  /* ABGR: red    */
#define COL_MID     0xFF40E040u  /* green        */
#define COL_TREBLE  0xFFFF8030u  /* blue         */
#define COL_PROG    0xFFE0E0E0u
#define COL_LAMPOFF 0xFF303030u

static int g_prev_h[AN_BANDS];
static int g_prev_pw = 0;
static unsigned int g_prev_lamp = 0xFFFFFFFFu;

static u32 group_color(int g)
{
    return (g == 0) ? COL_BASS : ((g == 1) ? COL_MID : COL_TREBLE);
}

void ui_init(void)
{
    int i;

    gfx_init();
    gfx_fill(0, 0, GFX_W, GFX_H, COL_BLACK);
    gfx_fill(0, PROG_Y, GFX_W, PROG_H, COL_DARK);
    for (i = 0; i < AN_BANDS; i++)
        g_prev_h[i] = 0;
    g_prev_pw = 0;
    g_prev_lamp = 0xFFFFFFFFu;
}

static void draw_bars(const AudioView *v)
{
    int b;

    for (b = 0; b < AN_BANDS; b++) {
        int h = (int)(v->an.band[b] * (float)BAR_MAXH);
        int x = b * BAR_SLOT + (BAR_SLOT - BAR_W) / 2;

        if (h < 0)
            h = 0;
        if (h > BAR_MAXH)
            h = BAR_MAXH;

        if (h > g_prev_h[b])
            gfx_fill(x, BAR_BASE - h, BAR_W, h - g_prev_h[b], group_color(an_band_group(b)));
        else if (h < g_prev_h[b])
            gfx_fill(x, BAR_BASE - g_prev_h[b], BAR_W, g_prev_h[b] - h, COL_BLACK);
        g_prev_h[b] = h;
    }
}

static void draw_progress(const AudioView *v)
{
    int pw = 0;

    if (v->frames > 0)
        pw = (int)(((unsigned long long)v->pos * GFX_W) / v->frames);
    if (pw < 0)
        pw = 0;
    if (pw > GFX_W)
        pw = GFX_W;

    if (pw > g_prev_pw)
        gfx_fill(g_prev_pw, PROG_Y, pw - g_prev_pw, PROG_H, COL_PROG);
    else if (pw < g_prev_pw)
        gfx_fill(pw, PROG_Y, g_prev_pw - pw, PROG_H, COL_DARK);
    g_prev_pw = pw;
}

static void draw_lamps(const AudioView *v)
{
    unsigned int lit = 0;
    int g;

    for (g = 0; g < 3; g++) {
        if (v->led_mask & (1u << led_map[g]))
            lit |= 1u << g;
    }
    if (lit == g_prev_lamp)
        return;
    g_prev_lamp = lit;

    for (g = 0; g < 3; g++)
        gfx_fill(7 + g * 161, LAMP_Y, LAMP_W, LAMP_H,
                 (lit & (1u << g)) ? group_color(g) : COL_LAMPOFF);
}

static void fmt_time(char *dst, size_t n, unsigned int secs)
{
    snprintf(dst, n, "%02u:%02u", secs / 60u, secs % 60u);
}

void ui_draw(const AudioView *v, const UiState *s)
{
    char line[96];
    char t0[16], t1[16];
    char l0[32], l1[32], l2[32];
    const char *st;

    draw_bars(v);
    draw_progress(v);
    draw_lamps(v);

    /* row 0: title */
    snprintf(line, sizeof(line), " PSP LED VISUALIZER   %s   LEDs: %s",
             s->model, s->led_ok ? "ready" : "unavailable");
    gfx_text(0, COL_WHITE, line);

    /* row 1: track */
    if (v->track_count > 0)
        snprintf(line, sizeof(line), " [%d/%d] %s", v->track + 1, v->track_count, v->name);
    else
        snprintf(line, sizeof(line), " no tracks");
    gfx_text(1, COL_WHITE, line);

    /* row 2: time and format */
    switch (v->state) {
    case AU_PLAYING: st = "PLAYING"; break;
    case AU_PAUSED:  st = "PAUSED";  break;
    case AU_LOADING: st = "LOADING"; break;
    case AU_ERROR:   st = "ERROR";   break;
    default:         st = "IDLE";    break;
    }
    if (v->rate > 0) {
        fmt_time(t0, sizeof(t0), v->pos / v->rate);
        fmt_time(t1, sizeof(t1), v->frames / v->rate);
        snprintf(line, sizeof(line), " %s / %s   %u Hz %s   %s", t0, t1, v->rate,
                 v->channels == 1 ? "mono" : "stereo", st);
    } else {
        snprintf(line, sizeof(line), " --:-- / --:--   %s", st);
    }
    gfx_text(2, COL_GREY, line);

    /* row 3: message / probe hint / LED error */
    if (s->probe >= 0)
        snprintf(line, sizeof(line), " PROBE: LED id %d (%s) is ON - which lamp is it?",
                 s->probe, led_name(s->probe));
    else if (v->msg[0] != '\0')
        snprintf(line, sizeof(line), " %s", v->msg);
    else if (!s->led_ok && s->led_error[0] != '\0')
        snprintf(line, sizeof(line), " LED helper: %s", s->led_error);
    else
        line[0] = '\0';
    gfx_text(3, (s->probe >= 0) ? COL_WHITE : COL_GREY, line);

    /* row 4: helper diagnostics */
    if (s->diag_ok)
        snprintf(line, sizeof(line), " helper: calls %u  last ret 0x%08X  fails %u  loops %u",
                 s->d_calls, s->d_last_ret, s->d_fails, s->d_loops);
    else
        snprintf(line, sizeof(line), " helper: not running");
    gfx_text(4, COL_GREY, line);

    /* row 27: lamp labels, aligned under the three lamps (cols 1, 24, 47) */
    snprintf(l0, sizeof(l0), "BASS -> %s", led_name(led_map[0]));
    snprintf(l1, sizeof(l1), "MID -> %s", led_name(led_map[1]));
    snprintf(l2, sizeof(l2), "TREBLE -> %s", led_name(led_map[2]));
    snprintf(line, sizeof(line), " %-22s %-22s %s", l0, l1, l2);
    gfx_text(27, COL_GREY, line);

    /* row 28: settings */
    snprintf(line, sizeof(line), " Mode: %-5s   Sensitivity: %3d%%   LEDs: %s",
             s->mode == AN_MODE_BEAT ? "BEAT" : "LEVEL", s->sens_pct,
             s->leds_on ? "ON" : "OFF");
    gfx_text(28, COL_WHITE, line);

    /* rows 30-31: controls */
    gfx_text(30, COL_GREY, " X pause   L/R track   Square LEDs on/off   Triangle mode");
    gfx_text(31, COL_GREY, " Up/Down sensitivity   Select LED probe   Home quit");
}
