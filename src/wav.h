/*
 * wav.h - minimal RIFF/WAVE (PCM16) parser working on a buffer in RAM.
 */
#ifndef WAV_H
#define WAV_H

typedef struct WavInfo {
    unsigned int rate;                 /* samples per second per channel   */
    unsigned int channels;             /* 1 or 2                           */
    unsigned int frames;               /* number of sample frames          */
    const unsigned char *data;         /* first sample byte (little endian) */
} WavInfo;

/* Returns NULL on success, otherwise a short static error string. */
const char *wav_parse(const unsigned char *buf, unsigned int size, WavInfo *out);

#endif /* WAV_H */
