/*
 * audio.c - WAV playback thread, analysis and LED output.
 *
 * The whole file is read into RAM before playback starts.  Reading the Memory
 * Stick while playing would make the OS drive the MS LED itself and fight the
 * visualizer.
 *
 * Per block of AN_N frames:   analyse -> sceAudioSRCOutputBlocking -> LEDs.
 * The blocking call returns when the previous block has finished playing, so
 * updating the LEDs right after it lines them up with the block just queued.
 */
#include <pspkernel.h>
#include <pspaudio.h>
#include <string.h>
#include <stdio.h>

#include "audio.h"
#include "analyzer.h"
#include "led.h"
#include "log.h"
#include "wav.h"

#define MAX_TRACKS   64
#define PATH_LEN     300
#define READ_CHUNK   (128 * 1024)

/* ---- track list -------------------------------------------------------- */
static char g_dir[PATH_LEN];
static char g_names[MAX_TRACKS][AU_NAME_LEN];
static int  g_count = 0;

/* ---- shared state (written by one side, read by the other) ------------- */
static volatile int          g_quit = 0;
static volatile int          g_req = -1;        /* track to load, -1 = none */
static volatile int          g_paused = 0;
static volatile int          g_mode = AN_MODE_BEAT;
static volatile float        g_sens = 0.6f;
static volatile int          g_leds_on = 1;
static volatile int          g_probe = -1;

static volatile int          g_state = AU_IDLE;
static volatile int          g_cur = 0;
static volatile unsigned int g_rate = 0;
static volatile unsigned int g_channels = 0;
static volatile unsigned int g_frames = 0;
static volatile unsigned int g_pos = 0;
static volatile unsigned int g_led_mask = 0;
static AnalyzerOut           g_an;
static char                  g_msg[AU_MSG_LEN] = "";

/* ---- audio-thread private ---------------------------------------------- */
static SceUID  g_thid = -1;
static SceUID  g_blk = -1;                      /* memory block of the WAV   */
static const unsigned char *g_pcm = NULL;       /* first sample              */
static int     g_src_open = 0;
static short   g_out[2][AN_N * 2] __attribute__((aligned(64)));

static void set_msg(const char *s)
{
    strncpy(g_msg, s ? s : "", AU_MSG_LEN - 1);
    g_msg[AU_MSG_LEN - 1] = '\0';
}

static int ends_with_wav(const char *n)
{
    size_t l = strlen(n);
    const char *e;

    if (l < 5)
        return 0;
    e = n + l - 4;
    return e[0] == '.' &&
           (e[1] == 'w' || e[1] == 'W') &&
           (e[2] == 'a' || e[2] == 'A') &&
           (e[3] == 'v' || e[3] == 'V');
}

static int name_cmp_ci(const char *a, const char *b)
{
    for (;; a++, b++) {
        int ca = (unsigned char)*a;
        int cb = (unsigned char)*b;

        if (ca >= 'A' && ca <= 'Z')
            ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z')
            cb += 'a' - 'A';
        if (ca != cb)
            return ca - cb;
        if (ca == 0)
            return 0;
    }
}

int audio_scan(const char *dir)
{
    SceIoDirent ent;
    SceUID d;
    int i, j;

    g_count = 0;
    strncpy(g_dir, dir, sizeof(g_dir) - 1);
    g_dir[sizeof(g_dir) - 1] = '\0';

    d = sceIoDopen(g_dir[0] ? g_dir : "./");   /* empty prefix = relative */
    LOG("audio: scan \"%s\" -> dopen 0x%08X", g_dir, (unsigned int)d);
    if (d < 0)
        return 0;

    memset(&ent, 0, sizeof(ent));
    while (g_count < MAX_TRACKS && sceIoDread(d, &ent) > 0) {
        if (ends_with_wav(ent.d_name) && strlen(ent.d_name) < AU_NAME_LEN) {
            strcpy(g_names[g_count], ent.d_name);
            g_count++;
        }
        memset(&ent, 0, sizeof(ent));
    }
    sceIoDclose(d);

    /* insertion sort, case-insensitive */
    for (i = 1; i < g_count; i++) {
        char tmp[AU_NAME_LEN];

        strcpy(tmp, g_names[i]);
        for (j = i - 1; j >= 0 && name_cmp_ci(g_names[j], tmp) > 0; j--)
            strcpy(g_names[j + 1], g_names[j]);
        strcpy(g_names[j + 1], tmp);
    }
    LOG("audio: %d track(s)", g_count);
    for (i = 0; i < g_count; i++)
        LOG("audio:   %d: %s", i + 1, g_names[i]);
    return g_count;
}

static void close_track(void)
{
    if (g_src_open) {
        sceAudioSRCChRelease();
        g_src_open = 0;
    }
    g_state = AU_IDLE;
    g_pcm = NULL;
    g_frames = 0;
    g_pos = 0;
    if (g_blk >= 0) {
        sceKernelFreePartitionMemory(g_blk);
        g_blk = -1;
    }
}

static void fail_track(const char *why)
{
    close_track();
    set_msg(why);
    g_state = AU_ERROR;
    LOG("audio: load failed: %s", why);
}

static int load_track(int idx)
{
    char path[PATH_LEN + AU_NAME_LEN];
    WavInfo wi;
    const char *err;
    SceUID fd;
    int size;
    unsigned char *buf;
    int got = 0;

    close_track();
    an_reset();
    memset(&g_an, 0, sizeof(g_an));
    g_cur = idx;
    g_state = AU_LOADING;
    set_msg("Loading...");

    snprintf(path, sizeof(path), "%s%s", g_dir, g_names[idx]);
    LOG("audio: loading \"%s\"", path);

    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0) {
        fail_track("cannot open file");
        return -1;
    }
    size = sceIoLseek32(fd, 0, PSP_SEEK_END);
    sceIoLseek32(fd, 0, PSP_SEEK_SET);
    if (size < 44) {
        sceIoClose(fd);
        fail_track("file too small");
        return -1;
    }

    g_blk = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "wav",
                                          PSP_SMEM_Low, (SceSize)size, NULL);
    if (g_blk < 0) {
        g_blk = -1;
        sceIoClose(fd);
        fail_track("file too big for memory");
        return -1;
    }
    buf = (unsigned char *)sceKernelGetBlockHeadAddr(g_blk);

    while (got < size && !g_quit) {
        int want = size - got;
        int r;

        if (want > READ_CHUNK)
            want = READ_CHUNK;
        r = sceIoRead(fd, buf + got, (SceSize)want);
        if (r <= 0)
            break;
        got += r;
    }
    sceIoClose(fd);

    if (g_quit) {
        close_track();
        return -1;
    }
    if (got != size) {
        fail_track("read error");
        return -1;
    }

    err = wav_parse(buf, (unsigned int)size, &wi);
    if (err != NULL) {
        fail_track(err);
        return -1;
    }

    if (sceAudioSRCChReserve(AN_N, (int)wi.rate, 2) < 0) {
        fail_track("audio channel busy");
        return -1;
    }
    g_src_open = 1;

    LOG("audio: %u Hz, %u ch, %u frames, %d bytes", wi.rate, wi.channels, wi.frames, size);
    an_init(wi.rate);
    g_pcm = wi.data;
    g_rate = wi.rate;
    g_channels = wi.channels;
    g_frames = wi.frames;
    g_pos = 0;
    set_msg("");
    g_state = g_paused ? AU_PAUSED : AU_PLAYING;
    return 0;
}

/* Fill one stereo block starting at frame `pos`; returns frames copied. */
static int fill_block(short *dst, unsigned int pos)
{
    unsigned int left = g_frames - pos;
    unsigned int n = (left < AN_N) ? left : AN_N;
    unsigned int i;

    if (g_channels == 2) {
        memcpy(dst, g_pcm + (size_t)pos * 4u, (size_t)n * 4u);
    } else {
        const unsigned char *p = g_pcm + (size_t)pos * 2u;

        for (i = 0; i < n; i++) {
            short s = (short)((unsigned int)p[2 * i] | ((unsigned int)p[2 * i + 1] << 8));
            dst[2 * i] = s;
            dst[2 * i + 1] = s;
        }
    }
    if (n < AN_N)
        memset(dst + 2 * n, 0, (size_t)(AN_N - n) * 4u);
    return (int)n;
}

static unsigned int mask_from_groups(unsigned int bits)
{
    unsigned int m = 0;
    int g;

    for (g = 0; g < AN_GROUPS; g++) {
        if (bits & (1u << g))
            m |= 1u << led_map[g];
    }
    return m;
}

static unsigned int wanted_leds(unsigned int bits)
{
    int probe = g_probe;

    if (!g_leds_on)
        return led_rest_mask();
    if (probe >= 0)
        return 1u << probe;
    return mask_from_groups(bits);
}

static int audio_thread(SceSize args, void *argp)
{
    int flip = 0;

    (void)args;
    (void)argp;

    while (!g_quit) {
        if (g_req >= 0) {
            int t = g_req;

            g_req = -1;
            led_update(led_rest_mask());
            load_track(t);
            continue;
        }

        if (g_state != AU_PLAYING && g_state != AU_PAUSED) {
            /* nothing to play: keep the LED heartbeat alive and wait */
            led_update(wanted_leds(0));
            sceKernelDelayThread(20000);
            continue;
        }

        {
            short *blk = g_out[flip];
            AnalyzerOut ao;
            unsigned int mask;

            flip ^= 1;
            g_state = g_paused ? AU_PAUSED : AU_PLAYING;

            if (g_paused) {
                memset(blk, 0, sizeof(g_out[0]));
            } else {
                fill_block(blk, g_pos);
            }

            memset(&ao, 0, sizeof(ao));
            an_process(blk, AN_N, g_mode, g_sens, &ao);
            g_an = ao;

            sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, blk);

            mask = wanted_leds(ao.led_bits);
            led_update(mask);
            g_led_mask = mask;

            if (!g_paused) {
                unsigned int np = g_pos + AN_N;

                if (np >= g_frames) {
                    /* end of track: next one, or restart when alone */
                    g_pos = 0;
                    LOG("audio: end of track");
                    if (g_count > 1)
                        g_req = (g_cur + 1) % g_count;
                } else {
                    g_pos = np;
                }
            }
        }
    }

    close_track();
    led_update(led_rest_mask());
    return 0;
}

int audio_start(void)
{
    g_quit = 0;
    g_req = (g_count > 0) ? 0 : -1;
    if (g_count == 0) {
        set_msg("no .wav files found");
        g_state = AU_ERROR;
    }

    g_thid = sceKernelCreateThread("audio", audio_thread, 0x18, 0x8000,
                                   PSP_THREAD_ATTR_USER, NULL);
    if (g_thid < 0)
        return g_thid;
    return sceKernelStartThread(g_thid, 0, NULL);
}

void audio_shutdown(void)
{
    SceUInt timeout = 3000000;

    g_quit = 1;
    if (g_thid >= 0) {
        sceKernelWaitThreadEnd(g_thid, &timeout);
        sceKernelDeleteThread(g_thid);
        g_thid = -1;
    }
}

void audio_toggle_pause(void)
{
    g_paused = !g_paused;
}

void audio_skip(int delta)
{
    int t;

    if (g_count <= 0)
        return;
    t = (g_cur + delta) % g_count;
    if (t < 0)
        t += g_count;
    g_req = t;
}

void audio_set_mode(int mode)
{
    g_mode = mode;
}

void audio_set_sens(float sens)
{
    g_sens = sens;
}

void audio_set_leds(int on)
{
    g_leds_on = on ? 1 : 0;
}

void audio_set_probe(int id)
{
    g_probe = id;
}

void audio_get_view(AudioView *v)
{
    int cur = g_cur;

    v->state = g_state;
    v->track = cur;
    v->track_count = g_count;
    v->rate = g_rate;
    v->channels = g_channels;
    v->frames = g_frames;
    v->pos = g_pos;
    v->an = g_an;
    v->led_mask = g_led_mask;
    strncpy(v->msg, g_msg, AU_MSG_LEN - 1);
    v->msg[AU_MSG_LEN - 1] = '\0';
    if (cur >= 0 && cur < g_count) {
        strncpy(v->name, g_names[cur], AU_NAME_LEN - 1);
        v->name[AU_NAME_LEN - 1] = '\0';
    } else {
        v->name[0] = '\0';
    }
}
