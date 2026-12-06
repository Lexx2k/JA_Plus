#include "host-wav.h"

#include <string.h>

int HostParsePcmWav(unsigned char *file, size_t length, HostPcmWav *wav)
{
    *wav = (HostPcmWav){0};
    if (length < 12 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "WAVE", 4)) return 0;

    for (size_t at = 12; length - at >= 8;) {
        const unsigned char *header = file + at;
        unsigned char *data = file + at + 8;
        size_t remaining = length - at - 8;
        size_t size = HostReadLe32(header + 4);
        if (size > remaining) size = remaining;
        if (!memcmp(header, "fmt ", 4) && size >= 16) {
            wav->bits = data[0] == 1 && data[1] == 0 && data[2] == 1 && data[3] == 0 ?
                (unsigned int)(data[14] | (data[15] << 8)) : 0;
            wav->rate = HostReadLe32(data + 4);
        } else if (!memcmp(header, "data", 4)) {
            wav->data = data;
            wav->size = size;
            break;
        }
        if (size == remaining) break;
        at += 8 + size + (size & 1);
    }
    return 1;
}
