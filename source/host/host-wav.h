#ifndef JA_HOST_WAV_H
#define JA_HOST_WAV_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    unsigned char *data;
    size_t size;
    uint32_t rate;
    unsigned int bits;  /* zero for a format other than mono PCM */
} HostPcmWav;

/* Returns zero for a missing RIFF/WAVE header. A valid header may have no data chunk.
 * The sample view borrows the caller's buffer. Each loader applies its own PCM limits. */
int HostParsePcmWav(unsigned char *file, size_t length, HostPcmWav *wav);

static inline uint32_t HostReadLe32(const unsigned char *at)
{
    return at[0] | ((uint32_t)at[1] << 8) | ((uint32_t)at[2] << 16) | ((uint32_t)at[3] << 24);
}

static inline void HostWriteLe32(unsigned char *at, uint32_t value)
{
    at[0] = (unsigned char)value;
    at[1] = (unsigned char)(value >> 8);
    at[2] = (unsigned char)(value >> 16);
    at[3] = (unsigned char)(value >> 24);
}

#endif
