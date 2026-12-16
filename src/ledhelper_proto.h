/*
 * ledhelper_proto.h - shared between the user-mode app and the kernel helper.
 *
 * The app owns a small block of 32-bit words in its own (user) memory and hands
 * its address to ledhelper.prx when it starts the module.  The helper's kernel
 * thread reads the wanted LED state from that block and drives the LEDs (Power
 * with sceSysconCtrlLED, Memory Stick / WLAN / Bluetooth with sceLedSetMode); it
 * writes some diagnostic counters back into the same block.
 * No kubridge peek/poke is involved (those imports are missing on some CFW).
 *
 * Because the helper reads app memory, it checks on every pass that the app's
 * main thread still exists; once it is gone the helper stops touching the block,
 * restores the LEDs from values it cached earlier and exits its thread.
 *
 * LED ids for sceSysconCtrlLED (uOFW "PspSysconLeds"):
 *   0 = Memory Stick   1 = WLAN   2 = Power   3 = Bluetooth (PSP Go)
 * Note: the PSPSDK header only documents id 1 as "power"; that is wrong.  SYSCON.PRX
 * caches id 1 as the WLAN LED state (psplibdoc: sceSysconGetWlanLedCtrl).
 */
#ifndef LEDHELPER_PROTO_H
#define LEDHELPER_PROTO_H

#define LEDH_MAGIC        0x4C454448u   /* 'LEDH' */
#define LEDH_ABI          2u

#define LEDH_LED_MS       0
#define LEDH_LED_WLAN     1
#define LEDH_LED_POWER    2
#define LEDH_LED_BT       3
#define LEDH_LED_COUNT    4

/* Word indexes inside the shared block.  Words 0..3 are written by the app. */
#define LEDH_CTRL_MASK    0   /* bits 0..3: wanted state per LED id          */
#define LEDH_CTRL_TICK    1   /* app increments this; stale => LEDs go rest  */
#define LEDH_CTRL_REST    2   /* bits 0..3: state to restore when stale/stop */
#define LEDH_CTRL_OWNED   3   /* bits 0..3: LEDs the helper may touch        */

/* Written only by the helper. */
#define LEDH_CTRL_CALLS    4  /* sceSysconCtrlLED calls made so far          */
#define LEDH_CTRL_LASTRET  5  /* return value of the most recent call        */
#define LEDH_CTRL_FAILS    6  /* calls that returned a negative value        */
#define LEDH_CTRL_LOOPS    7  /* helper thread loop counter (alive check)    */
#define LEDH_CTRL_LASTCALL 8  /* (id << 8) | on of the most recent call      */
#define LEDH_CTRL_FIRSTERR 9  /* return value of the first failing call      */
#define LEDH_CTRL_ABI      10 /* LEDH_ABI, written by module_start           */
#define LEDH_CTRL_MAGIC    11 /* LEDH_MAGIC, written last: the helper is up  */
#define LEDH_CTRL_WORDS    12

#define LEDH_POLL_US      1000u      /* helper polling period                */
#define LEDH_REFRESH_US   100000u    /* re-send MS/WLAN/BT state this often   */
#define LEDH_STALE_US     1500000u   /* no tick for this long => restore     */

/* What the app passes to sceKernelStartModule() as argp. */
typedef struct LedHelperStartArgs {
    unsigned int shared_addr;  /* user address of u32[LEDH_CTRL_WORDS], 4-aligned */
    unsigned int app_thid;     /* thread id of the app's main thread              */
} LedHelperStartArgs;

#endif /* LEDHELPER_PROTO_H */
