# PSP LED Visualizer

I saw *Cotton* light up the LEDs of an X68000 in [this video](https://www.youtube.com/live/dVGxQSos9WU?t=9630) and figured the good old PSP could do that too. It can.

It plays a WAV, draws a 16-band spectrum on the screen, and flashes the PSP's own lamps to the music: bass on the Memory Stick LED, mids on the WLAN LED, treble on the Power LED.

This is a proof of concept, not a music player, and I'm not planning to turn it into one. If you want to lift the code, go ahead.

Tested on a PSP-1000 and nothing else. The Bluetooth LED (PSP Go) has never been tested because I don't have a Go. Going by the firmware code the other models should behave the same, but that's a guess.

## Build

    make          # builds the helper module and the app
    make dist     # stages dist/psp_led_visualizer/

Copy that folder to the PSP's game folder. The app plays every `.wav` in its own folder (alphabetical, up to 64), so drop your own next to `EBOOT.PBP`. `cotton.wav` is included as a test track.

WAVs must be 16-bit PCM, mono or stereo, at one of the PSP's standard rates (8000 up to 48000 Hz). Each file is loaded fully into RAM before playing, so very large files are refused, and the Memory Stick stays idle so the OS doesn't flash its LED on its own.

## Controls

| Button | Action |
| --- | --- |
| Cross | pause / resume |
| L / R | previous / next track |
| Square | LEDs on / off |
| Triangle | beat mode / level mode |
| Up / Down | sensitivity |
| Select | LED probe: lights one LED id at a time |
| Home | quit |

## How the LEDs work

Only the Power LED goes through syscon (`sceSysconCtrlLED`). The Memory Stick, WLAN and Bluetooth lamps belong to `led.prx`, which rewrites their GPIO pins on every timer tick, so a raw syscon call does nothing visible to them. They have to go through `sceLedSetMode`, which is what the Memory Stick and WLAN drivers use too.

Both calls are kernel-only, so a small kernel module, `ledhelper.prx`, does the work. The app loads it with `kuKernelLoadModule` and shares a block of its own memory with it. (`kuKernelPeekw` / `kuKernelPokew` don't resolve on LME, which is why it isn't done that way.) If the app dies or stops updating, the helper puts the lamps back.

**The Hold lamp can't be driven.** Nothing in the PSP-1000 firmware sets it, and it stays lit with the PSP off. It looks like part of the slider, not a software lamp.

## Debugging with PSPLINK

    tools/psplink/run.sh

builds, stages, loads the app and opens pspsh. PSPLINK itself has to be installed on the PSP. The app logs everything with a `[ledvis]` prefix, including a `helper:` line once a second: `calls` rising with `fails=0` means the LED calls work, otherwise `first_err` has the error code.

If a crash leaves the helper loaded, run `modstop ledhelper` then `modunld ledhelper` in pspsh.

## Layout

    assets/   test WAV
    src/      the app, the helper (ledhelper.c) and the vendored kubridge
    tools/    PSPLINK scripts
    Makefile

## License

GPL v2, because kubridge is.
