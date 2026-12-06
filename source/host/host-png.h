/* A small self-contained PNG reader for the host: no system decoder, no
 * other library. It reads every PNG the standard allows: bit depths 1 to 16, grey, RGB, palette,
 * grey with alpha, RGBA, transparency (tRNS) and interlacing. Colour profiles and gamma (iCCP,
 * gAMA, cHRM, sRGB) are not applied, as the Windows decoder the host used before did not apply
 * them either; source\tests\png\ compares the two on every PNG of the data folder.
 *
 * Decoding gives either
 *   HOST_PNG_RGBA    4 bytes per pixel, red, green, blue, alpha, not premultiplied (16-bit
 *                    samples are cut to their high byte, small grey depths are scaled to 0..255)
 *   HOST_PNG_INDEX8  1 byte per pixel, the colour numbers of an indexed (palette) PNG
 */
#ifndef HOST_PNG_H
#define HOST_PNG_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct HostPngInfo {
    unsigned width, height;
    unsigned char bit_depth;        /* 1, 2, 4, 8 or 16 */
    unsigned char colour_type;      /* 0 grey, 2 RGB, 3 palette, 4 grey + alpha, 6 RGBA */
    unsigned char interlace;        /* 0 none, 1 Adam7 */
    unsigned palette_count;         /* entries of PLTE */
    unsigned char palette[256][4];  /* red, green, blue, alpha (alpha from tRNS, else 255) */
    int has_key;                    /* tRNS of a grey or RGB picture: this sample value is see-through */
    unsigned short key[3];
} HostPngInfo;

enum { HOST_PNG_RGBA = 0, HOST_PNG_INDEX8 = 1 };

/* Size and pixel format, without decoding the pixels. 1 when the data is a PNG this reader can
 * decode, else 0. */
int host_png_info(const unsigned char *png, size_t size, HostPngInfo *info);

/* 1 for an 8-bit palette PNG, the only kind HOST_PNG_INDEX8 decodes. */
int host_png_is_indexed8(const HostPngInfo *info);

/* Decodes into out (room bytes: width * height * 4 for RGBA, width * height for INDEX8).
 * 1 when out holds the picture, 0 when the PNG is damaged, the format does not fit or out is too
 * small. info may be NULL. */
int host_png_decode(const unsigned char *png, size_t size, int format, unsigned char *out, size_t room, HostPngInfo *info);

/* The same for a file; info only is enough to look at a file before deciding. */
int host_png_file_info(const char *path, HostPngInfo *info);
int host_png_decode_file(const char *path, int format, unsigned char *out, size_t room, HostPngInfo *info);

/* Write a top-down RGB PNG from 0x00RRGGBB pixels. The caller owns the stream. */
int host_png_write_rgb(FILE *out, const uint32_t *pixels, unsigned width, unsigned height);

#endif
