/*
 * ledhelper.c - tiny kernel PRX that owns the PSP LEDs for the visualizer.
 *
 * Loaded from user mode with kuKernelLoadModule() (kubridge).  It exposes no
 * functions.  module_start() receives the user-memory address of a small shared
 * block (see ledhelper_proto.h); a kernel thread polls that block every
 * LEDH_POLL_US and drives the LEDs when a wanted state changes.
 *
 * How each lamp is driven (read from the decrypted LED.PRX, SYSCON.PRX,
 * MSSTOR.PRX and WLAN.PRX):
 *   Power          sceSysconCtrlLED(2, on)  - syscon only.
 *   Memory Stick   sceLedSetMode(0, 0/1, 0) - led.prx owns the GPIO and rewrites
 *   WLAN           sceLedSetMode(1, 0/1, 0)   it on every timer tick, so a raw
 *   Bluetooth (Go) sceLedSetMode(2, 0/1, 0)   syscon call cannot light them.
 * For those three, sceSysconCtrlLED(id, 1) is only an enable (led.prx itself
 * does that at start-up), so it is done once and never switched off.
 *
 * Safety: the block lives in app memory, so every pass first checks that the
 * app's main thread still exists.  When it is gone, or the app stops ticking for
 * LEDH_STALE_US, the LEDs are put back to the "rest" state that was cached from
 * the last good read.
 */
#include <pspkernel.h>
#include <pspkdebug.h>
#include <pspsyscon.h>
#include <psptypes.h>

#include "ledhelper_proto.h"

PSP_MODULE_INFO("ledhelper", PSP_MODULE_KERNEL, 1, 0);

#define USER_MEM_START 0x08800000u
#define USER_MEM_END   0x0C000000u   /* up to 64 MB models */

static volatile u32 *g_ctrl = NULL;     /* shared block in app memory       */
static SceUID        g_app_thid = -1;
static int           g_alive = 0;       /* app thread seen alive this pass  */
static volatile int  g_run = 0;
static SceUID        g_thid = -1;

static int app_alive(void)
{
    SceKernelThreadInfo ti;

    ti.size = sizeof(ti);
    return sceKernelReferThreadStatus(g_app_thid, &ti) >= 0;
}

extern int sceLedSetMode(int led, int mode, void *arg);   /* sceled_import.S */

#define LED_MODE_OFF 0
#define LED_MODE_ON  1

static u32 g_enabled = 0;   /* ids whose syscon enable we have already set */

static int led_apply(int id, int on)
{
    int r;

    if (id == LEDH_LED_POWER) {
        r = sceSysconCtrlLED(id, on ? 1 : 0);
    } else {
        /* led.prx index: MS 0, WLAN 1, Bluetooth 2 (our id 3). */
        int idx = (id == LEDH_LED_BT) ? 2 : id;

        if (!(g_enabled & (1u << id))) {
            int e = sceSysconCtrlLED(id, 1);

            if (e < 0)
                Kprintf("[ledhelper] enable of LED %d failed: 0x%08X\n", id, (unsigned int)e);
            g_enabled |= 1u << id;
        }
        r = sceLedSetMode(idx, on ? LED_MODE_ON : LED_MODE_OFF, NULL);
    }

    if (g_alive) {
        g_ctrl[LEDH_CTRL_CALLS]++;
        g_ctrl[LEDH_CTRL_LASTRET] = (u32)r;
        g_ctrl[LEDH_CTRL_LASTCALL] = ((u32)id << 8) | (on ? 1u : 0u);
        if (r < 0) {
            if (g_ctrl[LEDH_CTRL_FAILS] == 0)
                g_ctrl[LEDH_CTRL_FIRSTERR] = (u32)r;
            g_ctrl[LEDH_CTRL_FAILS]++;
        }
    }
    if (r < 0)
        Kprintf("[ledhelper] set LED %d to %d failed: 0x%08X\n", id, on ? 1 : 0, (unsigned int)r);
    return r;
}

static int led_thread(SceSize args, void *argp)
{
    u32 cur_valid = 0;   /* bit set => we have driven this LED at least once */
    u32 cur_state = 0;   /* last state we wrote for each LED                 */
    u32 c_rest = 0;      /* cached copies of values read from app memory     */
    u32 c_owned = 0;
    u32 last_tick = 0;
    u32 last_change = sceKernelGetSystemTimeLow();
    u32 last_refresh = last_change;
    int first = 1;
    int id;

    (void)args;
    (void)argp;

    while (g_run) {
        u32 now = sceKernelGetSystemTimeLow();
        u32 mask;
        int stale;
        u32 want;
        u32 force;

        g_alive = app_alive();

        if (g_alive) {
            u32 tick = g_ctrl[LEDH_CTRL_TICK];

            if (first || tick != last_tick) {
                last_tick = tick;
                last_change = now;
                first = 0;
            }
            c_rest = g_ctrl[LEDH_CTRL_REST] & 0xF;
            c_owned = g_ctrl[LEDH_CTRL_OWNED] & 0xF;
            mask = g_ctrl[LEDH_CTRL_MASK] & 0xF;
            g_ctrl[LEDH_CTRL_LOOPS]++;
            stale = (u32)(now - last_change) > LEDH_STALE_US;
        } else {
            mask = c_rest;
            stale = 1;
        }

        want = stale ? c_rest : mask;

        /* The Memory Stick and WLAN drivers also call sceLedSetMode; put our
         * state back from time to time in case one of them overwrote it. */
        force = 0;
        if ((u32)(now - last_refresh) >= LEDH_REFRESH_US) {
            last_refresh = now;
            force = (1u << LEDH_LED_MS) | (1u << LEDH_LED_WLAN) | (1u << LEDH_LED_BT);
        }

        for (id = 0; id < LEDH_LED_COUNT; id++) {
            u32 bit = 1u << id;
            u32 w = (want & bit) ? 1u : 0u;

            if (!(c_owned & bit))
                continue;
            /* While stale only restore LEDs we actually drove before. */
            if (stale && !(cur_valid & bit))
                continue;
            if ((cur_valid & bit) && !(force & bit) &&
                ((cur_state & bit) ? 1u : 0u) == w)
                continue;

            led_apply(id, (int)w);
            cur_valid |= bit;
            if (w)
                cur_state |= bit;
            else
                cur_state &= ~bit;
        }

        if (!g_alive)
            break;                      /* app gone: LEDs restored, done */

        sceKernelDelayThread(LEDH_POLL_US);
    }

    /* Leaving: put every LED we ever drove into its rest state. */
    g_alive = 0;
    for (id = 0; id < LEDH_LED_COUNT; id++) {
        u32 bit = 1u << id;

        if (!(c_owned & bit) || !(cur_valid & bit))
            continue;
        led_apply(id, (c_rest & bit) ? 1 : 0);
    }

    return 0;
}

int module_start(SceSize args, void *argp)
{
    LedHelperStartArgs *sa = (LedHelperStartArgs *)argp;

    if (args < sizeof(LedHelperStartArgs) || sa == NULL)
        return 1;                          /* nothing to report to: unload */

    if (sa->shared_addr < USER_MEM_START ||
        sa->shared_addr + 4u * LEDH_CTRL_WORDS > USER_MEM_END ||
        (sa->shared_addr & 3) != 0)
        return 1;

    Kprintf("[ledhelper] module_start, shared block at 0x%08X, app thread 0x%08X\n",
            sa->shared_addr, sa->app_thid);

    g_ctrl = (volatile u32 *)sa->shared_addr;
    g_app_thid = (SceUID)sa->app_thid;
    g_alive = 0;

    g_run = 1;
    g_thid = sceKernelCreateThread("ledhelper", led_thread, 0x30, 0x2000, 0, NULL);
    if (g_thid < 0) {
        g_run = 0;
        return 1;
    }

    g_ctrl[LEDH_CTRL_ABI] = LEDH_ABI;
    g_ctrl[LEDH_CTRL_MAGIC] = LEDH_MAGIC;  /* written last: app checks this */

    sceKernelStartThread(g_thid, 0, NULL);
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    SceUInt timeout = 500000;

    (void)args;
    (void)argp;

    g_run = 0;
    if (g_thid >= 0) {
        sceKernelWaitThreadEnd(g_thid, &timeout);
        sceKernelDeleteThread(g_thid);
        g_thid = -1;
    }
    g_ctrl = NULL;
    return 0;
}
