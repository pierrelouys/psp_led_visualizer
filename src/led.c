/*
 * led.c - user-side client for the ledhelper kernel module (via kubridge).
 *
 * Flow:
 *   1. kuKernelLoadModule("<dir>ledhelper.prx")   (kernel module from user mode)
 *   2. sceKernelStartModule(.., &LedHelperStartArgs{ &g_shared, main thread id })
 *      The helper then reads g_shared (our own memory) from kernel mode.
 *   3. led_update() writes the wanted mask and a heartbeat into g_shared.
 *
 * kubridge is only used to load the module and to ask for the model / find a
 * module by name; kuKernelPeekw / kuKernelPokew are NOT used (unresolved on
 * every CFW).
 */
#include <pspkernel.h>
#include <pspwlan.h>
#include <stdio.h>
#include <string.h>

#include "kubridge.h"
#include "led.h"
#include "log.h"

#define MODEL_GO 4

const int led_map[3] = { LEDH_LED_MS, LEDH_LED_WLAN, LEDH_LED_POWER };

static SceUID g_modid = -1;
static int g_ready = 0;
static unsigned int g_last_mask = 0xFFFFFFFFu;
static unsigned int g_tick = 0;
static unsigned int g_owned = 0;         /* LEDs the helper may touch       */
static unsigned int g_rest = 0;
static int g_is_go = 0;
static int g_nlog = 0;
static char g_err[96] = "";

/* Shared with the kernel helper.  Words 0..3 are ours, the rest is the helper's. */
static volatile unsigned int g_shared[LEDH_CTRL_WORDS] __attribute__((aligned(64)));
/* kuKernelFindModuleByName fills a SceModule2-sized structure; be generous. */
static unsigned char g_modbuf[512] __attribute__((aligned(16)));

static void set_err(const char *what, int code)
{
    snprintf(g_err, sizeof(g_err), "%s (0x%08X)", what, (unsigned int)code);
    LOG("led: %s", g_err);
}

const char *led_name(int id)
{
    switch (id) {
    case LEDH_LED_MS:    return "MS";
    case LEDH_LED_WLAN:  return "WLAN";
    case LEDH_LED_POWER: return "POWER";
    case LEDH_LED_BT:    return "BT";
    default:             return "?";
    }
}

const char *led_model_name(void)
{
    switch (kuKernelGetModel()) {
    case 0:  return "PSP-1000";
    case 1:  return "PSP-2000";
    case 2:  return "PSP-3000";
    case 3:  return "PSP-3000 (04g)";
    case 4:  return "PSP Go";
    case 6:  return "PSP-3000 (07g)";
    case 8:  return "PSP-3000 (09g)";
    case 10: return "PSP Street";
    default: return "PSP";
    }
}

int led_available(void)
{
    return g_ready;
}

const char *led_last_error(void)
{
    return g_err;
}

int led_probe_count(void)
{
    return g_is_go ? 4 : 3;
}

unsigned int led_rest_mask(void)
{
    return g_rest;
}

static void unload_stale_instance(void)
{
    SceUID old;
    int status = 0;
    int r;

    memset(g_modbuf, 0, sizeof(g_modbuf));
    r = kuKernelFindModuleByName("ledhelper", (SceModule *)g_modbuf);
    if (r < 0) {
        LOG("led: kuKernelFindModuleByName -> 0x%08X (no leftover ledhelper, or call unavailable)",
            (unsigned int)r);
        return;
    }

    old = ((SceModule *)g_modbuf)->modid;
    if (old <= 0)
        return;

    LOG("led: removing a leftover ledhelper (modid 0x%08X)", (unsigned int)old);
    sceKernelStopModule(old, 0, NULL, &status, NULL);
    sceKernelUnloadModule(old);
}

int led_init(const char *dir)
{
    char path[300];
    LedHelperStartArgs sa;
    int status = 0;
    int r;
    int i;

    g_err[0] = '\0';
    g_ready = 0;
    g_modid = -1;
    g_tick = 0;
    g_last_mask = 0xFFFFFFFFu;
    g_is_go = (kuKernelGetModel() == MODEL_GO);

    /* Rest state: Power LED on, WLAN LED follows the WLAN switch. */
    g_rest = (1u << LEDH_LED_POWER);
    if (sceWlanGetSwitchState())
        g_rest |= (1u << LEDH_LED_WLAN);

    snprintf(path, sizeof(path), "%sledhelper.prx", dir);
    LOG("led: model %s (kuKernelGetModel=%d), go=%d", led_model_name(), kuKernelGetModel(), g_is_go);
    LOG("led: wlan switch=%d, rest mask=0x%X", sceWlanGetSwitchState(), g_rest);
    LOG("led: loading \"%s\"", path);

    unload_stale_instance();

    g_modid = kuKernelLoadModule(path, 0, NULL);
    LOG("led: kuKernelLoadModule -> 0x%08X", (unsigned int)g_modid);
    if (g_modid < 0) {
        set_err("cannot load ledhelper.prx", g_modid);
        g_modid = -1;
        return -1;
    }

    for (i = 0; i < LEDH_CTRL_WORDS; i++)
        g_shared[i] = 0;
    sa.shared_addr = (unsigned int)&g_shared[0];
    sa.app_thid = (unsigned int)sceKernelGetThreadId();
    LOG("led: shared block at 0x%08X, app thread 0x%08X", sa.shared_addr, sa.app_thid);

    r = sceKernelStartModule(g_modid, sizeof(sa), &sa, &status, NULL);
    LOG("led: sceKernelStartModule -> 0x%08X, module status 0x%08X", (unsigned int)r, (unsigned int)status);
    if (r < 0) {
        set_err("cannot start ledhelper", r);
        sceKernelUnloadModule(g_modid);
        g_modid = -1;
        return -2;
    }

    LOG("led: helper magic=0x%08X abi=%u", g_shared[LEDH_CTRL_MAGIC], g_shared[LEDH_CTRL_ABI]);
    if (g_shared[LEDH_CTRL_MAGIC] != LEDH_MAGIC || g_shared[LEDH_CTRL_ABI] != LEDH_ABI) {
        set_err("ledhelper did not report in", (int)g_shared[LEDH_CTRL_MAGIC]);
        sceKernelStopModule(g_modid, 0, NULL, &status, NULL);
        sceKernelUnloadModule(g_modid);
        g_modid = -1;
        return -3;
    }

    g_owned = (1u << LEDH_LED_MS) | (1u << LEDH_LED_WLAN) | (1u << LEDH_LED_POWER);

    /* The helper only starts driving once OWNED is non-zero, so write it last. */
    g_shared[LEDH_CTRL_REST] = g_rest;
    g_shared[LEDH_CTRL_MASK] = g_rest;
    g_shared[LEDH_CTRL_TICK] = ++g_tick;
    g_shared[LEDH_CTRL_OWNED] = g_owned;
    g_last_mask = g_rest;
    g_ready = 1;
    LOG("led: helper ready, owned=0x%X", g_owned);
    return 0;
}

void led_update(unsigned int mask)
{
    if (!g_ready)
        return;

    mask &= g_is_go ? 0xFu : 0x7u;

    /* Bluetooth becomes ours the first time it is asked for, and stays ours so
     * that it is switched back off afterwards. */
    if ((mask & (1u << LEDH_LED_BT)) && !(g_owned & (1u << LEDH_LED_BT))) {
        g_owned |= (1u << LEDH_LED_BT);
        g_shared[LEDH_CTRL_OWNED] = g_owned;
    }

    if (mask != g_last_mask) {
        g_shared[LEDH_CTRL_MASK] = mask;
        if (g_nlog < 60) {
            g_nlog++;
            LOG("led: mask 0x%X -> 0x%X (change #%d)", g_last_mask, mask, g_nlog);
        }
        g_last_mask = mask;
    }
    g_shared[LEDH_CTRL_TICK] = ++g_tick;
}

int led_diag(LedDiag *d)
{
    if (!g_ready)
        return -1;
    d->calls = g_shared[LEDH_CTRL_CALLS];
    d->last_ret = g_shared[LEDH_CTRL_LASTRET];
    d->fails = g_shared[LEDH_CTRL_FAILS];
    d->loops = g_shared[LEDH_CTRL_LOOPS];
    d->last_call = g_shared[LEDH_CTRL_LASTCALL];
    d->first_err = g_shared[LEDH_CTRL_FIRSTERR];
    return 0;
}

void led_shutdown(void)
{
    int status = 0;

    LOG("led: shutdown");
    if (g_ready) {
        g_shared[LEDH_CTRL_MASK] = g_rest;
        g_shared[LEDH_CTRL_TICK] = ++g_tick;
        sceKernelDelayThread(30000);        /* let the helper apply it */
        g_ready = 0;
    }

    if (g_modid >= 0) {
        sceKernelStopModule(g_modid, 0, NULL, &status, NULL);
        sceKernelUnloadModule(g_modid);
        g_modid = -1;
    }
}
