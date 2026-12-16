/*
 * psp_led_visualizer - plays WAV files and drives the PSP LEDs from the music.
 *
 * A normal user-mode app.  Kernel access (the LED driver) lives in
 * ledhelper.prx, loaded through kubridge; see led.c.  Needs custom firmware.
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <string.h>
#include <stdio.h>

#include "analyzer.h"
#include "audio.h"
#include "gfx.h"
#include "led.h"
#include "log.h"
#include "ui.h"

PSP_MODULE_INFO("psp_led_visualizer", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(512);

static volatile int g_quit = 0;

static int exit_callback(int arg1, int arg2, void *common)
{
    (void)arg1;
    (void)arg2;
    (void)common;
    g_quit = 1;
    return 0;
}

static int callback_thread(SceSize args, void *argp)
{
    int cb;

    (void)args;
    (void)argp;
    cb = sceKernelCreateCallback("exit_callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cb);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void)
{
    int thid = sceKernelCreateThread("cb_thread", callback_thread, 0x11, 0x1000,
                                     PSP_THREAD_ATTR_USER, NULL);
    if (thid >= 0)
        sceKernelStartThread(thid, 0, NULL);
}

/* "<launch dir>/EBOOT.PBP" -> "<launch dir>/"; nothing is hardcoded.
 * With no directory part in argv[0], the prefix is empty (relative paths). */
static void dir_from_argv0(const char *argv0, char *dst, size_t n)
{
    const char *slash = NULL;
    const char *p;
    size_t len;

    if (argv0 != NULL) {
        for (p = argv0; *p; p++) {
            if (*p == '/')
                slash = p;
        }
    }
    if (slash == NULL) {
        dst[0] = '\0';
        return;
    }
    len = (size_t)(slash - argv0) + 1;
    if (len >= n)
        len = n - 1;
    memcpy(dst, argv0, len);
    dst[len] = '\0';
}

/* Repeat helper for held Up/Down: fires on press, then after a delay. */
static int repeat(int held, int *counter)
{
    if (!held) {
        *counter = 0;
        return 0;
    }
    (*counter)++;
    if (*counter == 1)
        return 1;
    return (*counter > 15 && ((*counter - 15) % 4) == 0);
}

int main(int argc, char **argv)
{
    char dir[300];
    UiState us;
    AudioView view;
    SceCtrlData pad;
    unsigned int prev = 0;
    int up_cnt = 0, down_cnt = 0;
    int mode = AN_MODE_BEAT;
    int sens_pct = 60;
    int leds_on = 1;
    int probe = -1;
    int probe_n;
    unsigned int frame = 0;

    dir_from_argv0(argc > 0 ? argv[0] : NULL, dir, sizeof(dir));
    LOG("start: argc=%d argv0=\"%s\" dir=\"%s\"", argc, (argc > 0 && argv[0]) ? argv[0] : "(none)", dir);

    setup_callbacks();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    ui_init();
    gfx_text(1, COL_WHITE, " Starting...");

    LOG("led_init -> %d", led_init(dir));   /* failure is fine: no LEDs */
    probe_n = led_probe_count();

    audio_scan(dir);
    audio_set_mode(mode);
    audio_set_sens((float)sens_pct / 100.0f);
    audio_set_leds(leds_on);
    audio_set_probe(probe);
    LOG("audio_start -> 0x%08X", (unsigned int)audio_start());

    memset(&us, 0, sizeof(us));
    us.model = led_model_name();

    while (!g_quit) {
        unsigned int cur, press;

        sceCtrlPeekBufferPositive(&pad, 1);
        cur = pad.Buttons;
        press = cur & ~prev;
        prev = cur;

        if (press & PSP_CTRL_CROSS) {
            audio_toggle_pause();
            LOG("button: pause toggled");
        }
        if (press & PSP_CTRL_LTRIGGER) {
            audio_skip(-1);
            LOG("button: previous track");
        }
        if (press & PSP_CTRL_RTRIGGER) {
            audio_skip(+1);
            LOG("button: next track");
        }
        if (press & PSP_CTRL_SQUARE) {
            leds_on = !leds_on;
            audio_set_leds(leds_on);
            LOG("button: LEDs %s", leds_on ? "on" : "off");
        }
        if (press & PSP_CTRL_TRIANGLE) {
            mode = (mode == AN_MODE_BEAT) ? AN_MODE_LEVEL : AN_MODE_BEAT;
            audio_set_mode(mode);
            LOG("button: mode %s", mode == AN_MODE_BEAT ? "beat" : "level");
        }
        if (press & PSP_CTRL_SELECT) {
            probe++;
            if (probe >= probe_n)
                probe = -1;
            audio_set_probe(probe);
            LOG("button: probe id %d", probe);
            if (probe >= 0 && !leds_on) {
                leds_on = 1;
                audio_set_leds(leds_on);
            }
        }
        if (repeat((cur & PSP_CTRL_UP) != 0, &up_cnt) && sens_pct < 100) {
            sens_pct += 5;
            audio_set_sens((float)sens_pct / 100.0f);
        }
        if (repeat((cur & PSP_CTRL_DOWN) != 0, &down_cnt) && sens_pct > 20) {
            sens_pct -= 5;
            audio_set_sens((float)sens_pct / 100.0f);
        }

        audio_get_view(&view);
        us.mode = mode;
        us.sens_pct = sens_pct;
        us.leds_on = leds_on;
        us.probe = probe;
        us.led_ok = led_available();
        us.led_error = led_last_error();
        {
            LedDiag dg;

            us.diag_ok = (led_diag(&dg) == 0);
            if (us.diag_ok) {
                us.d_calls = dg.calls;
                us.d_last_ret = dg.last_ret;
                us.d_fails = dg.fails;
                us.d_loops = dg.loops;
            }
            if (++frame % 60 == 0) {
                LOG("status: state=%d pos=%u/%u mask=0x%X bits=0x%X levels b%.2f m%.2f t%.2f",
                    view.state, view.pos, view.frames, view.led_mask, view.an.led_bits,
                    (double)view.an.group[0], (double)view.an.group[1], (double)view.an.group[2]);
                if (us.diag_ok)
                    LOG("helper: calls=%u last_ret=0x%08X last_call=0x%X fails=%u first_err=0x%08X loops=%u",
                        dg.calls, dg.last_ret, dg.last_call, dg.fails, dg.first_err, dg.loops);
                else
                    LOG("helper: not running (%s)", led_last_error());
            }
        }
        ui_draw(&view, &us);

        gfx_vsync();
    }

    LOG("quit requested");
    audio_shutdown();
    led_shutdown();
    sceKernelExitGame();
    return 0;
}
