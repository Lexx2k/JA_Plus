/* PNG reader: see host-png.h. Plain C, no library. The chunk layout, zlib/deflate and the
 * filters follow the PNG specification (ISO/IEC 15948) and RFC 1950/1951. */
#include "host-png.h"
#include "host-sys.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PNG_FILE_LIMIT (64u << 20)       /* far above any picture of the game */
#define PNG_PIXEL_LIMIT (16384u * 16384u)

/* ---- checksums ------------------------------------------------------------------------------- */

static uint32_t crc_table[256];
static int crc_ready;

static uint32_t crc32_update(uint32_t c, const unsigned char *bytes, size_t size)
{
    if (!crc_ready) {
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            crc_table[n] = c;
        }
        crc_ready = 1;
    }
    for (size_t i = 0; i < size; ++i) c = crc_table[(c ^ bytes[i]) & 0xFF] ^ (c >> 8);
    return c;
}

static uint32_t crc32_of(const unsigned char *bytes, size_t size)
{
    return crc32_update(0xffffffffu, bytes, size) ^ 0xffffffffu;
}

static uint32_t adler32_of(const unsigned char *bytes, size_t size)
{
    uint32_t a = 1, b = 0;
    while (size) {
        size_t block = size < 5552 ? size : 5552;
        size -= block;
        while (block--) { a += *bytes++; b += a; }
        a %= 65521u;
        b %= 65521u;
    }
    return (b << 16) | a;
}

static uint32_t be32(const unsigned char *at)
{
    return ((uint32_t)at[0] << 24) | ((uint32_t)at[1] << 16) | ((uint32_t)at[2] << 8) | at[3];
}

/* ---- PNG writer ----------------------------------------------------------------------------- */

static void write_be32(unsigned char *at, uint32_t value)
{
    for (int i = 0; i < 4; ++i) at[i] = (unsigned char)(value >> (24 - 8 * i));
}

static int write_chunk(FILE *out, const char type[4], const unsigned char *data, size_t size)
{
    unsigned char header[8], crc_bytes[4];
    write_be32(header, (uint32_t)size);
    memcpy(header + 4, type, 4);
    uint32_t crc = crc32_update(0xffffffffu, header + 4, 4);
    write_be32(crc_bytes, crc32_update(crc, data, size) ^ 0xffffffffu);
    return fwrite(header, 1, 8, out) == 8 &&
           (!size || fwrite(data, 1, size, out) == size) &&
           fwrite(crc_bytes, 1, 4, out) == 4;
}

int host_png_write_rgb(FILE *out, const uint32_t *pixels, unsigned width, unsigned height)
{
    enum { BlockSize = 65535 };
    static const unsigned char signature[] = { 137, 'P', 'N', 'G', 13, 10, 26, 10 };
    if (!width || !height || width > 16384 || height > 16384) return 0;
    size_t row_size = 1u + 3u * width;
    size_t raw_size = row_size * height;
    size_t zlib_size = raw_size + 5u * ((raw_size + BlockSize - 1u) / BlockSize) + 6u;
    unsigned char *raw = malloc(raw_size), *zlib = malloc(zlib_size);
    if (!raw || !zlib) {
        free(raw);
        free(zlib);
        return 0;
    }
    for (unsigned y = 0; y < height; ++y) {
        unsigned char *row = raw + y * row_size;
        *row++ = 0;
        for (unsigned x = 0; x < width; ++x) {
            uint32_t rgb = pixels[(size_t)y * width + x];
            *row++ = (unsigned char)(rgb >> 16);
            *row++ = (unsigned char)(rgb >> 8);
            *row++ = (unsigned char)rgb;
        }
    }

    /* A zlib stream with stored DEFLATE blocks keeps screenshots dependency-free. */
    unsigned char *next = zlib;
    *next++ = 0x78;
    *next++ = 0x01;
    for (size_t at = 0; at < raw_size;) {
        unsigned len = (unsigned)HOST_MIN(raw_size - at, BlockSize);
        *next++ = (unsigned char)(at + len == raw_size);
        *next++ = (unsigned char)len;
        *next++ = (unsigned char)(len >> 8);
        *next++ = (unsigned char)~len;
        *next++ = (unsigned char)(~len >> 8);
        memcpy(next, raw + at, len);
        next += len;
        at += len;
    }
    write_be32(next, adler32_of(raw, raw_size));
    free(raw);

    unsigned char ihdr[13] = { 0, 0, 0, 0, 0, 0, 0, 0, 8, 2, 0, 0, 0 };
    write_be32(ihdr, width);
    write_be32(ihdr + 4, height);
    int ok = fwrite(signature, 1, sizeof signature, out) == sizeof signature &&
             write_chunk(out, "IHDR", ihdr, sizeof ihdr) &&
             write_chunk(out, "IDAT", zlib, zlib_size) &&
             write_chunk(out, "IEND", NULL, 0);
    free(zlib);
    return ok;
}

/* ---- inflate (RFC 1951) ---------------------------------------------------------------------- */

typedef struct {
    const unsigned char *in;
    size_t in_size, in_at;
    uint32_t bit_buffer;
    int bit_count;
    unsigned char *out;
    size_t out_size, out_at;    /* out_at counts on past out_size; the excess is dropped */
} Inflate;

typedef struct {
    short count[16];
    short symbol[288];
} Huffman;

static int get_bits(Inflate *s, int need)
{
    uint32_t value = s->bit_buffer;
    while (s->bit_count < need) {
        if (s->in_at >= s->in_size) return -1;
        value |= (uint32_t)s->in[s->in_at++] << s->bit_count;
        s->bit_count += 8;
    }
    s->bit_buffer = value >> need;
    s->bit_count -= need;
    return (int)(value & ((1u << need) - 1u));
}

static void put_byte(Inflate *s, unsigned char byte)
{
    if (s->out_at < s->out_size) s->out[s->out_at] = byte;
    ++s->out_at;
}

/* Canonical code from code lengths. 0 when the lengths do not form a usable code. */
static int build_huffman(Huffman *h, const unsigned char *lengths, int n)
{
    short offsets[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; ++i) h->count[lengths[i]]++;
    if (h->count[0] == n) return 1;   /* no codes: only an error when one is used */
    int left = 1;
    for (int len = 1; len < 16; ++len) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return 0;      /* over-subscribed */
    }
    offsets[1] = 0;
    for (int len = 1; len < 15; ++len) offsets[len + 1] = (short)(offsets[len] + h->count[len]);
    for (int i = 0; i < n; ++i)
        if (lengths[i]) h->symbol[offsets[lengths[i]]++] = (short)i;
    return 1;
}

static int decode_symbol(Inflate *s, const Huffman *h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
        int bit = get_bits(s, 1);
        if (bit < 0) return -1;
        code |= bit;
        int count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static const short length_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short length_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short distance_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                         257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                         8193, 12289, 16385, 24577 };
static const short distance_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                          7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int inflate_codes(Inflate *s, const Huffman *lengths, const Huffman *distances)
{
    for (;;) {
        int symbol = decode_symbol(s, lengths);
        if (symbol < 0) return 0;
        if (symbol < 256) { put_byte(s, (unsigned char)symbol); continue; }
        if (symbol == 256) return 1;
        symbol -= 257;
        if (symbol >= 29) return 0;
        int extra = get_bits(s, length_extra[symbol]);
        if (extra < 0) return 0;
        int length = length_base[symbol] + extra;
        symbol = decode_symbol(s, distances);
        if (symbol < 0 || symbol >= 30) return 0;
        extra = get_bits(s, distance_extra[symbol]);
        if (extra < 0) return 0;
        size_t distance = (size_t)(distance_base[symbol] + extra);
        if (distance > s->out_at) return 0;
        while (length--) {
            size_t from = s->out_at - distance;
            put_byte(s, from < s->out_size ? s->out[from] : 0);
        }
    }
}

static int inflate_stored(Inflate *s)
{
    s->bit_buffer = 0;   /* to the next byte */
    s->bit_count = 0;
    if (s->in_size - s->in_at < 4) return 0;
    unsigned length = s->in[s->in_at] | ((unsigned)s->in[s->in_at + 1] << 8);
    unsigned check = s->in[s->in_at + 2] | ((unsigned)s->in[s->in_at + 3] << 8);
    s->in_at += 4;
    if (length != (~check & 0xFFFFu) || s->in_size - s->in_at < length) return 0;
    while (length--) put_byte(s, s->in[s->in_at++]);
    return 1;
}

static int inflate_fixed(Inflate *s)
{
    static Huffman lengths, distances;
    static int ready;
    if (!ready) {
        unsigned char bits[288];
        int i = 0;
        for (; i < 144; ++i) bits[i] = 8;
        for (; i < 256; ++i) bits[i] = 9;
        for (; i < 280; ++i) bits[i] = 7;
        for (; i < 288; ++i) bits[i] = 8;
        build_huffman(&lengths, bits, 288);
        for (i = 0; i < 30; ++i) bits[i] = 5;
        build_huffman(&distances, bits, 30);
        ready = 1;
    }
    return inflate_codes(s, &lengths, &distances);
}

static int inflate_dynamic(Inflate *s)
{
    static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    unsigned char bits[320];
    Huffman lengths, distances;
    int nlen = get_bits(s, 5), ndist = get_bits(s, 5), ncode = get_bits(s, 4);
    if (nlen < 0 || ndist < 0 || ncode < 0) return 0;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > 30) return 0;
    memset(bits, 0, sizeof bits);
    for (int i = 0; i < ncode; ++i) {
        int v = get_bits(s, 3);
        if (v < 0) return 0;
        bits[order[i]] = (unsigned char)v;
    }
    if (!build_huffman(&lengths, bits, 19)) return 0;
    int at = 0;
    while (at < nlen + ndist) {
        int symbol = decode_symbol(s, &lengths);
        if (symbol < 0) return 0;
        if (symbol < 16) { bits[at++] = (unsigned char)symbol; continue; }
        int value = 0, repeat;
        if (symbol == 16) {
            if (at == 0) return 0;
            value = bits[at - 1];
            repeat = get_bits(s, 2);
            if (repeat < 0) return 0;
            repeat += 3;
        } else if (symbol == 17) {
            repeat = get_bits(s, 3);
            if (repeat < 0) return 0;
            repeat += 3;
        } else {
            repeat = get_bits(s, 7);
            if (repeat < 0) return 0;
            repeat += 11;
        }
        if (at + repeat > nlen + ndist) return 0;
        while (repeat--) bits[at++] = (unsigned char)value;
    }
    if (bits[256] == 0) return 0;   /* no end-of-block code */
    if (!build_huffman(&lengths, bits, nlen) || !build_huffman(&distances, bits + nlen, ndist)) return 0;
    return inflate_codes(s, &lengths, &distances);
}

/* zlib stream (RFC 1950) into out. Returns the number of bytes it holds (counting on past
 * out_size when the stream is longer), or (size_t)-1 when the stream is damaged. */
static size_t zlib_inflate(const unsigned char *in, size_t in_size, unsigned char *out, size_t out_size)
{
    if (in_size < 6) return (size_t)-1;
    unsigned cmf = in[0], flg = in[1];
    if ((cmf & 15) != 8 || (cmf >> 4) > 7 || (cmf * 256 + flg) % 31 != 0 || (flg & 32)) return (size_t)-1;
    Inflate s = { in, in_size, 2, 0, 0, out, out_size, 0 };
    int last;
    do {
        last = get_bits(&s, 1);
        int type = get_bits(&s, 2);
        int good = 0;
        if (last < 0 || type < 0) return (size_t)-1;
        if (type == 0) good = inflate_stored(&s);
        else if (type == 1) good = inflate_fixed(&s);
        else if (type == 2) good = inflate_dynamic(&s);
        if (!good) return (size_t)-1;
    } while (!last);
    if (s.out_at == out_size) {
        if (in_size - s.in_at < 4 || be32(in + s.in_at) != adler32_of(out, out_size)) return (size_t)-1;
    }
    return s.out_at;
}

/* ---- chunks ---------------------------------------------------------------------------------- */

static const unsigned char signature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };

static int channels_of(int colour_type)
{
    switch (colour_type) {
    case 0: return 1;
    case 2: return 3;
    case 3: return 1;
    case 4: return 2;
    case 6: return 4;
    }
    return 0;
}

static int valid_depth(int colour_type, int depth)
{
    switch (colour_type) {
    case 0: return depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
    case 3: return depth == 1 || depth == 2 || depth == 4 || depth == 8;
    case 2: case 4: case 6: return depth == 8 || depth == 16;
    }
    return 0;
}

/* Walks the chunks. With idat set, also gathers the image data into one malloc'd block. */
static int read_chunks(const unsigned char *png, size_t size, HostPngInfo *info, unsigned char **idat, size_t *idat_size)
{
    memset(info, 0, sizeof *info);
    if (idat) { *idat = NULL; *idat_size = 0; }
    if (size < 8 + 25 || memcmp(png, signature, 8) != 0) return 0;
    size_t at = 8, gathered = 0, room = 0;
    unsigned char *data = NULL;
    int have_header = 0, have_palette = 0, have_data = 0, data_ended = 0, ended = 0;
    while (!ended) {
        if (size - at < 12) goto fail;
        uint32_t length = be32(png + at);
        const unsigned char *type = png + at + 4, *body = png + at + 8;
        if (length > 0x7FFFFFFFu || size - at - 12 < length) goto fail;
        int critical = !(type[0] & 32);
        if (critical && be32(body + length) != crc32_of(type, length + 4)) goto fail;
        if (!have_header && memcmp(type, "IHDR", 4) != 0) goto fail;
        if (have_data && memcmp(type, "IDAT", 4) != 0) data_ended = 1;
        if (!memcmp(type, "IHDR", 4)) {
            if (have_header || length != 13) goto fail;
            info->width = be32(body);
            info->height = be32(body + 4);
            info->bit_depth = body[8];
            info->colour_type = body[9];
            info->interlace = body[12];
            if (!info->width || !info->height || info->width > 0x7FFFFFFFu || info->height > 0x7FFFFFFFu ||
                !valid_depth(info->colour_type, info->bit_depth) || body[10] != 0 || body[11] != 0 || body[12] > 1)
                goto fail;
            have_header = 1;
        } else if (!memcmp(type, "PLTE", 4)) {
            if (have_palette || have_data || length % 3 || length / 3 > 256 || !length) goto fail;
            info->palette_count = length / 3;
            for (unsigned i = 0; i < info->palette_count; ++i) {
                info->palette[i][0] = body[i * 3];
                info->palette[i][1] = body[i * 3 + 1];
                info->palette[i][2] = body[i * 3 + 2];
                info->palette[i][3] = 255;
            }
            have_palette = 1;
        } else if (!memcmp(type, "tRNS", 4)) {
            if (info->colour_type == 3) {
                for (unsigned i = 0; i < length && i < 256; ++i) info->palette[i][3] = body[i];
            } else if (info->colour_type == 0 && length >= 2) {
                info->has_key = 1;
                info->key[0] = (unsigned short)((body[0] << 8) | body[1]);
            } else if (info->colour_type == 2 && length >= 6) {
                info->has_key = 1;
                for (int i = 0; i < 3; ++i) info->key[i] = (unsigned short)((body[i * 2] << 8) | body[i * 2 + 1]);
            }
        } else if (!memcmp(type, "IDAT", 4)) {
            if (data_ended) goto fail;   /* IDAT chunks must follow one another */
            have_data = 1;
            if (idat && length) {
                if (gathered + length > room) {
                    size_t more = HOST_MAX(room * 2, gathered + length);
                    unsigned char *grown = realloc(data, more);
                    if (!grown) goto fail;
                    data = grown;
                    room = more;
                }
                memcpy(data + gathered, body, length);
                gathered += length;
            }
        } else if (!memcmp(type, "IEND", 4)) {
            ended = 1;
        } else if (critical) {
            goto fail;                  /* an unknown critical chunk */
        }
        at += 12 + (size_t)length;
    }
    if (!have_header || !have_data || (info->colour_type == 3 && !have_palette)) goto fail;
    if (info->colour_type == 0 && info->bit_depth == 8 && info->has_key) {
        /* The Windows decoder gives an 8-bit grey picture with a see-through grey as an indexed
         * one: 256 greys, the see-through one 0, 0, 0, 0. So does this reader. */
        for (unsigned i = 0; i < 256; ++i) {
            info->palette[i][0] = info->palette[i][1] = info->palette[i][2] = (unsigned char)i;
            info->palette[i][3] = 255;
        }
        if (info->key[0] < 256) memset(info->palette[info->key[0]], 0, 4);
        info->palette_count = 256;
    }
    if (idat) { *idat = data; *idat_size = gathered; }
    return 1;
fail:
    free(data);
    return 0;
}

int host_png_info(const unsigned char *png, size_t size, HostPngInfo *info)
{
    HostPngInfo own;
    return read_chunks(png, size, info ? info : &own, NULL, NULL);
}

int host_png_is_indexed8(const HostPngInfo *info)
{
    return info->bit_depth == 8 && (info->colour_type == 3 || (info->colour_type == 0 && info->has_key));
}

/* ---- pixels ---------------------------------------------------------------------------------- */

static const unsigned char adam7[7][4] = {   /* x0, y0, dx, dy */
    { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 }
};

static size_t row_bytes(const HostPngInfo *info, size_t width)
{
    return (width * (size_t)channels_of(info->colour_type) * info->bit_depth + 7) / 8;
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* Undoes the filters of one pass in place: rows of 1 + bytes. */
static int unfilter(unsigned char *rows, size_t height, size_t bytes, size_t step)
{
    const unsigned char *previous = NULL;
    for (size_t y = 0; y < height; ++y) {
        unsigned char *row = rows + y * (bytes + 1);
        unsigned type = row[0];
        unsigned char *line = row + 1;
        switch (type) {
        case 0: break;
        case 1: for (size_t i = step; i < bytes; ++i) line[i] = (unsigned char)(line[i] + line[i - step]); break;
        case 2: if (previous) for (size_t i = 0; i < bytes; ++i) line[i] = (unsigned char)(line[i] + previous[i]); break;
        case 3:
            for (size_t i = 0; i < bytes; ++i) {
                int left = i >= step ? line[i - step] : 0, up = previous ? previous[i] : 0;
                line[i] = (unsigned char)(line[i] + ((left + up) >> 1));
            }
            break;
        case 4:
            for (size_t i = 0; i < bytes; ++i) {
                int left = i >= step ? line[i - step] : 0, up = previous ? previous[i] : 0;
                int corner = previous && i >= step ? previous[i - step] : 0;
                line[i] = (unsigned char)(line[i] + paeth(left, up, corner));
            }
            break;
        default: return 0;
        }
        previous = line;
    }
    return 1;
}

/* Sample number `index` of a row (full value, 16 bits at most). */
static unsigned sample(const unsigned char *line, size_t index, int depth)
{
    if (depth == 8) return line[index];
    if (depth == 16) return ((unsigned)line[index * 2] << 8) | line[index * 2 + 1];
    size_t bit = index * (size_t)depth;
    unsigned shift = 8u - (unsigned)depth - (unsigned)(bit & 7);
    return (line[bit >> 3] >> shift) & ((1u << depth) - 1u);
}

static unsigned char to8(unsigned value, int depth)
{
    switch (depth) {
    case 1: return (unsigned char)(value * 255u);
    case 2: return (unsigned char)(value * 85u);
    case 4: return (unsigned char)(value * 17u);
    case 16: return (unsigned char)(value >> 8);
    }
    return (unsigned char)value;
}

/* 16-bit grey without transparency: the Windows decoder does not cut these to the high byte
 * but maps them through its own conversion, whose result is not a simple formula. The value
 * becomes the number of entries below that are <= it; the table was measured from WIC with a
 * picture of all 65536 greys (source\tests\png\). */
static const unsigned short grey16_steps[255] = {
    127, 379, 632, 884, 1137, 1389, 1641, 1894, 2146, 2399, 2649, 2892,
    3122, 3551, 3752, 3946, 4315, 4490, 4827, 4988, 5298, 5595, 5737, 6015,
    6281, 6538, 6786, 7026, 7373, 7596, 7812, 8127, 8330, 8626, 8913, 9099,
    9371, 9635, 9893, 10143, 10387, 10704, 10935, 11161, 11456, 11671, 11952, 12226,
    12493, 12690, 12947, 13261, 13506, 13746, 13982, 14270, 14497, 14774, 15046, 15312,
    15573, 15829, 16081, 16328, 16571, 16810, 17091, 17368, 17594, 17862, 18124, 18383,
    18637, 18887, 19133, 19416, 19655, 19929, 20160, 20426, 20688, 20946, 21201, 21452,
    21734, 21977, 22218, 22489, 22755, 22986, 23246, 23503, 23787, 24037, 24283, 24557,
    24797, 25064, 25328, 25559, 25816, 26098, 26349, 26597, 26869, 27111, 27377, 27640,
    27874, 28131, 28410, 28661, 28909, 29179, 29422, 29687, 29948, 30207, 30462, 30716,
    30966, 31237, 31482, 31747, 31988, 32248, 32505, 32759, 33032, 33282, 33529, 33795,
    34057, 34317, 34575, 34830, 35083, 35334, 35601, 35847, 36110, 36370, 36627, 36883,
    37136, 37387, 37654, 37901, 38163, 38422, 38680, 38935, 39189, 39456, 39705, 39969,
    40214, 40473, 40730, 40985, 41254, 41505, 41769, 42016, 42276, 42534, 42791, 43045,
    43312, 43562, 43825, 44072, 44331, 44588, 44844, 45097, 45363, 45612, 45874, 46134,
    46392, 46648, 46902, 47154, 47418, 47680, 47927, 48185, 48442, 48697, 48962, 49214,
    49476, 49724, 49982, 50239, 50506, 50760, 51011, 51273, 51534, 51781, 52037, 52304,
    52558, 52810, 53072, 53332, 53590, 53847, 54102, 54356, 54608, 54870, 55129, 55388,
    55644, 55899, 56153, 56416, 56666, 56926, 57183, 57440, 57695, 57958, 58210, 58471,
    58729, 58977, 59243, 59497, 59751, 60012, 60262, 60520, 60777, 61042, 61297, 61549,
    61810, 62069, 62327, 62583, 62838, 63092, 63353, 63604, 63862, 64119, 64375, 64638,
    64891, 65152, 65411,
};

static unsigned char grey16(unsigned value)
{
    unsigned low = 0, high = 255;   /* the number of steps <= value */
    while (low < high) {
        unsigned middle = (low + high) / 2;
        if (grey16_steps[middle] <= value) low = middle + 1;
        else high = middle;
    }
    return (unsigned char)low;
}

static void put_pixel(const HostPngInfo *info, int format, const unsigned char *line, size_t x, unsigned char *out)
{
    const int depth = info->bit_depth;
    if (format == HOST_PNG_INDEX8) { *out = line[x]; return; }
    switch (info->colour_type) {
    case 0: {
        /* As the Windows decoder: 16-bit grey without transparency goes through grey16() (it
         * is the only 16-bit format it does not cut to the high byte), and a see-through grey
         * pixel of 8 bits or less comes out as 0, 0, 0, 0 (it makes such a picture an indexed one). */
        unsigned v = sample(line, x, depth);
        int clear = info->has_key && v == info->key[0];
        out[0] = out[1] = out[2] = depth == 16 && !info->has_key ? grey16(v) : to8(v, depth);
        out[3] = clear ? 0 : 255;
        if (clear && depth <= 8) out[0] = out[1] = out[2] = 0;
        break;
    }
    case 2: {
        unsigned r = sample(line, x * 3, depth), g = sample(line, x * 3 + 1, depth), b = sample(line, x * 3 + 2, depth);
        out[0] = to8(r, depth);
        out[1] = to8(g, depth);
        out[2] = to8(b, depth);
        out[3] = info->has_key && r == info->key[0] && g == info->key[1] && b == info->key[2] ? 0 : 255;
        break;
    }
    case 3: {
        unsigned v = sample(line, x, depth);
        if (v < info->palette_count) memcpy(out, info->palette[v], 4);
        else { out[0] = out[1] = out[2] = 0; out[3] = 255; }
        break;
    }
    case 4:
        out[0] = out[1] = out[2] = to8(sample(line, x * 2, depth), depth);
        out[3] = to8(sample(line, x * 2 + 1, depth), depth);
        break;
    case 6:
        for (int c = 0; c < 4; ++c) out[c] = to8(sample(line, x * 4 + (size_t)c, depth), depth);
        break;
    }
}

int host_png_decode(const unsigned char *png, size_t size, int format, unsigned char *out, size_t room, HostPngInfo *info)
{
    HostPngInfo own;
    if (!info) info = &own;
    unsigned char *idat = NULL;
    size_t idat_size = 0;
    if (!read_chunks(png, size, info, &idat, &idat_size)) return 0;
    const size_t width = info->width, height = info->height, per_pixel = format == HOST_PNG_INDEX8 ? 1 : 4;
    int good = 0;
    unsigned char *raw = NULL;
    if ((format == HOST_PNG_INDEX8 && !host_png_is_indexed8(info)) || (format != HOST_PNG_INDEX8 && format != HOST_PNG_RGBA) ||
        width > PNG_PIXEL_LIMIT / height || width * height > room / per_pixel) goto done;

    const int passes = info->interlace ? 7 : 1;
    size_t total = 0;
    for (int p = 0; p < passes; ++p) {
        size_t x0 = info->interlace ? adam7[p][0] : 0, y0 = info->interlace ? adam7[p][1] : 0;
        size_t dx = info->interlace ? adam7[p][2] : 1, dy = info->interlace ? adam7[p][3] : 1;
        size_t pw = width > x0 ? (width - x0 + dx - 1) / dx : 0, ph = height > y0 ? (height - y0 + dy - 1) / dy : 0;
        if (pw && ph) total += ph * (row_bytes(info, pw) + 1);
    }
    raw = malloc(total ? total : 1);
    if (!raw) goto done;
    size_t produced = zlib_inflate(idat, idat_size, raw, total);
    if (produced == (size_t)-1 || produced < total) goto done;

    const size_t step = HOST_MAX(1u, (size_t)channels_of(info->colour_type) * info->bit_depth / 8);
    unsigned char *rows = raw;
    for (int p = 0; p < passes; ++p) {
        size_t x0 = info->interlace ? adam7[p][0] : 0, y0 = info->interlace ? adam7[p][1] : 0;
        size_t dx = info->interlace ? adam7[p][2] : 1, dy = info->interlace ? adam7[p][3] : 1;
        size_t pw = width > x0 ? (width - x0 + dx - 1) / dx : 0, ph = height > y0 ? (height - y0 + dy - 1) / dy : 0;
        if (!pw || !ph) continue;
        size_t bytes = row_bytes(info, pw);
        if (!unfilter(rows, ph, bytes, step)) goto done;
        for (size_t y = 0; y < ph; ++y) {
            const unsigned char *line = rows + y * (bytes + 1) + 1;
            unsigned char *target = out + ((y0 + y * dy) * width) * per_pixel;
            for (size_t x = 0; x < pw; ++x) put_pixel(info, format, line, x, target + (x0 + x * dx) * per_pixel);
        }
        rows += ph * (bytes + 1);
    }
    good = 1;
done:
    free(raw);
    free(idat);
    return good;
}

int host_png_file_info(const char *path, HostPngInfo *info)
{
    unsigned char *data = NULL;
    size_t size = 0;
    int good = host_read_file(path, PNG_FILE_LIMIT, &data, &size) == 1 && host_png_info(data, size, info);
    free(data);
    return good;
}

int host_png_decode_file(const char *path, int format, unsigned char *out, size_t room, HostPngInfo *info)
{
    unsigned char *data = NULL;
    size_t size = 0;
    int good = host_read_file(path, PNG_FILE_LIMIT, &data, &size) == 1 && host_png_decode(data, size, format, out, room, info);
    free(data);
    return good;
}
