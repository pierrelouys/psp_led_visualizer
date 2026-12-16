/*
 * wav.c - minimal RIFF/WAVE (PCM16) parser working on a buffer in RAM.
 *
 * Accepts plain PCM (format 1) and WAVE_FORMAT_EXTENSIBLE carrying PCM,
 * 16 bit, mono or stereo, at one of the sample rates the PSP's SRC audio
 * channel supports.
 */
#include <string.h>

#include "wav.h"

static unsigned int rd16(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int rd32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static int rate_supported(unsigned int r)
{
    static const unsigned int ok[] = {
        8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000
    };
    unsigned int i;

    for (i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
        if (ok[i] == r)
            return 1;
    }
    return 0;
}

const char *wav_parse(const unsigned char *buf, unsigned int size, WavInfo *out)
{
    unsigned int pos = 12;
    unsigned int tag = 0, ch = 0, rate = 0, bits = 0;
    unsigned int data_size = 0;
    const unsigned char *data = NULL;
    int have_fmt = 0;

    if (buf == NULL || out == NULL)
        return "internal error";
    if (size < 12 || memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0)
        return "not a RIFF/WAVE file";

    while (pos + 8 <= size) {
        const unsigned char *c = buf + pos;
        unsigned int csz = rd32(c + 4);
        unsigned int body = pos + 8;
        unsigned int avail = size - body;

        if (memcmp(c, "fmt ", 4) == 0) {
            if (csz < 16 || avail < 16)
                return "bad fmt chunk";
            tag = rd16(c + 8);
            ch = rd16(c + 10);
            rate = rd32(c + 12);
            bits = rd16(c + 22);
            if (tag == 0xFFFEu) {
                if (csz < 40 || avail < 40)
                    return "bad extensible fmt chunk";
                tag = rd16(c + 32);          /* first two bytes of SubFormat */
            }
            have_fmt = 1;
        } else if (memcmp(c, "data", 4) == 0) {
            data = buf + body;
            data_size = (csz > avail) ? avail : csz;
            break;
        }

        if (csz > avail)
            break;
        pos = body + csz + (csz & 1u);
    }

    if (!have_fmt)
        return "missing fmt chunk";
    if (data == NULL)
        return "missing data chunk";
    if (tag != 1)
        return "only PCM WAV is supported";
    if (bits != 16)
        return "only 16-bit WAV is supported";
    if (ch != 1 && ch != 2)
        return "only mono or stereo WAV is supported";
    if (!rate_supported(rate))
        return "unsupported sample rate";

    out->rate = rate;
    out->channels = ch;
    out->frames = data_size / (2u * ch);
    out->data = data;

    if (out->frames == 0)
        return "WAV contains no audio";
    return NULL;
}
