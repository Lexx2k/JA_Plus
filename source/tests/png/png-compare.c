/* Compares host-png.c with the Windows decoder (WIC) the host used before, on every PNG under
 * the folders given on the command line (recursively).
 *
 * Each file is decoded the two ways the host modules decoded PNGs:
 *   RGBA   as host-mods-pictures.c HostModsReadPng() did: WIC frame 0 of a PNG container,
 *          converted with a format converter to GUID_WICPixelFormat32bppRGBA (no dither, no
 *          palette), against host_png_decode(..., HOST_PNG_RGBA, ...)
 *   INDEX  as host-mods-faces.c / host-mods-micky.c / host-menu.c did: the frame's own pixel
 *          format must be GUID_WICPixelFormat8bppIndexed, then CopyPixels (colour numbers) and
 *          CopyPalette (colours as 0xAARRGGBB), against host_png_is_indexed8() and
 *          host_png_decode(..., HOST_PNG_INDEX8, ...) with the palette of HostPngInfo
 * and the results must be identical: the same files readable, the same size, the same bytes.
 *
 * Build and run: source\tests\png\run-png-compare.cmd (Visual Studio, as the host).
 * Output: one line per difference, then the counts. Exit code 0 when everything matched.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-png.h"
#include "host-sys.h"

static IWICImagingFactory *factory;
static int files, rgba_same, rgba_both_unreadable, index_same, index_both_not_indexed, differences;

/* WIC, as HostModsReadPng: 1 decoded, 0 unreadable. */
static int wic_rgba(const char *path, unsigned char **rgba, unsigned *width, unsigned *height)
{
    wchar_t wide[MAX_PATH];
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *converter = NULL;
    GUID container;
    UINT w = 0, h = 0;
    int result = 0;
    *rgba = NULL;
    *width = *height = 0;
    if (!MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, path, -1, wide, MAX_PATH) ||
        FAILED(IWICImagingFactory_CreateDecoderFromFilename(factory, wide, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)))
        return 0;
    if (SUCCEEDED(IWICBitmapDecoder_GetContainerFormat(decoder, &container)) && IsEqualGUID(&container, &GUID_ContainerFormatPng) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame))) {
        if (SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, &w, &h)) && w && h &&
            SUCCEEDED(IWICImagingFactory_CreateFormatConverter(factory, &converter))) {
            *rgba = malloc((size_t)w * h * 4);
            if (*rgba && SUCCEEDED(IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppRGBA,
                                                                 WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
                SUCCEEDED(IWICFormatConverter_CopyPixels(converter, NULL, w * 4, w * h * 4, *rgba))) {
                *width = w;
                *height = h;
                result = 1;
            }
            IWICFormatConverter_Release(converter);
        }
        IWICBitmapFrameDecode_Release(frame);
    }
    IWICBitmapDecoder_Release(decoder);
    if (!result) { free(*rgba); *rgba = NULL; }
    return result;
}

/* WIC, as read_indexed() of host-mods-faces.c: 1 indexed and read, 0 another format, -1 unreadable. */
static int wic_indexed(const char *path, unsigned char **pixels, unsigned argb_out[256], unsigned *count, unsigned *width, unsigned *height)
{
    wchar_t wide[MAX_PATH];
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICPalette *colours = NULL;
    WICPixelFormatGUID format;
    UINT w = 0, h = 0;
    int result = -1;
    *pixels = NULL;
    *count = 0;
    if (!MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, path, -1, wide, MAX_PATH)) return -1;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(factory, wide, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) &&
        SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, &w, &h)) &&
        SUCCEEDED(IWICBitmapFrameDecode_GetPixelFormat(frame, &format))) {
        *width = w;
        *height = h;
        if (!IsEqualGUID(&format, &GUID_WICPixelFormat8bppIndexed)) {
            result = 0;
        } else if ((*pixels = malloc((size_t)w * h)) != NULL &&
                   SUCCEEDED(IWICBitmapFrameDecode_CopyPixels(frame, NULL, w, w * h, *pixels)) &&
                   SUCCEEDED(IWICImagingFactory_CreatePalette(factory, &colours)) &&
                   SUCCEEDED(IWICBitmapFrameDecode_CopyPalette(frame, colours))) {
            WICColor argb[256];
            UINT n = 0;
            if (SUCCEEDED(IWICPalette_GetColors(colours, 256, argb, &n))) {
                for (UINT i = 0; i < n && i < 256; ++i) argb_out[i] = argb[i];
                *count = n;
                result = 1;
            }
        }
    }
    if (result != 1) { free(*pixels); *pixels = NULL; }
    if (colours) IWICPalette_Release(colours);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    return result;
}

static int expected;

/* The one intended difference: a PNG cut short (no IEND, data missing) is decoded by WIC as far
 * as it goes, the rest left black and see-through; host-png refuses it as damaged. The modules
 * then report "cannot be read as a PNG" instead of showing a partly empty picture. Only the
 * generated file bad-truncated.png is such a file. */
static void differ(const char *path, const char *what)
{
    if (strstr(path, "bad-truncated")) {
        printf("expected  %s: %s\n", path, what);
        ++expected;
        return;
    }
    printf("DIFFERENT %s: %s\n", path, what);
    ++differences;
}

static void compare_file(const char *path)
{
    ++files;
    unsigned char *wic = NULL;
    unsigned w = 0, h = 0;
    int wic_ok = wic_rgba(path, &wic, &w, &h);
    HostPngInfo info;
    int own_info = host_png_file_info(path, &info);
    unsigned char *own = own_info && info.width <= 16384 && info.height <= 16384 ? malloc((size_t)info.width * info.height * 4) : NULL;
    int own_ok = own && host_png_decode_file(path, HOST_PNG_RGBA, own, (size_t)info.width * info.height * 4, &info);
    char text[200];
    if (wic_ok != own_ok) {
        snprintf(text, sizeof text, "RGBA readable: WIC %d, host-png %d", wic_ok, own_ok);
        differ(path, text);
    } else if (!wic_ok) {
        ++rgba_both_unreadable;
    } else if (w != info.width || h != info.height) {
        snprintf(text, sizeof text, "RGBA size: WIC %ux%u, host-png %ux%u", w, h, info.width, info.height);
        differ(path, text);
    } else {
        size_t n = (size_t)w * h * 4, first = n;
        for (size_t i = 0; i < n; ++i) if (wic[i] != own[i]) { first = i; break; }
        if (first == n) ++rgba_same;
        else {
            size_t p = first / 4 * 4;
            snprintf(text, sizeof text, "RGBA pixel %zu (x %zu, y %zu): WIC %u,%u,%u,%u host-png %u,%u,%u,%u", first / 4, first / 4 % w, first / 4 / w,
                     wic[p], wic[p + 1], wic[p + 2], wic[p + 3], own[p], own[p + 1], own[p + 2], own[p + 3]);
            differ(path, text);
        }
    }
    free(wic);
    free(own);

    unsigned char *wic_pixels = NULL, *own_pixels = NULL;
    unsigned argb[256], count = 0, iw = 0, ih = 0;
    int wic_kind = wic_indexed(path, &wic_pixels, argb, &count, &iw, &ih);
    int own_kind = !own_info ? -1 : host_png_is_indexed8(&info) ? 1 : 0;
    if (own_kind == 1) {
        own_pixels = malloc((size_t)info.width * info.height);
        if (!own_pixels || !host_png_decode_file(path, HOST_PNG_INDEX8, own_pixels, (size_t)info.width * info.height, &info)) own_kind = -1;
    }
    if (wic_kind != own_kind) {
        snprintf(text, sizeof text, "INDEX kind (1 indexed, 0 other format, -1 unreadable): WIC %d, host-png %d", wic_kind, own_kind);
        differ(path, text);
    } else if (wic_kind != 1) {
        ++index_both_not_indexed;
    } else if (iw != info.width || ih != info.height) {
        differ(path, "INDEX size");
    } else if (memcmp(wic_pixels, own_pixels, (size_t)iw * ih) != 0) {
        differ(path, "INDEX colour numbers");
    } else {
        int same = 1;
        if (count != info.palette_count) {
            snprintf(text, sizeof text, "INDEX palette size: WIC %u, host-png %u", count, info.palette_count);
            differ(path, text);
            same = 0;
        }
        for (unsigned i = 0; same && i < count; ++i) {
            unsigned mine = ((unsigned)info.palette[i][3] << 24) | ((unsigned)info.palette[i][0] << 16) |
                            ((unsigned)info.palette[i][1] << 8) | info.palette[i][2];
            if (mine != argb[i]) {
                snprintf(text, sizeof text, "INDEX palette entry %u: WIC %08X, host-png %08X", i, argb[i], mine);
                differ(path, text);
                same = 0;
            }
        }
        if (same) ++index_same;
    }
    free(wic_pixels);
    free(own_pixels);
}

static void walk(const char *folder);

static int each_entry(const char *name, int is_dir, void *context)
{
    const char *folder = context;
    char path[MAX_PATH * 2];
    if (!strcmp(name, ".") || !strcmp(name, "..")) return 0;
    if (host_snprintf(path, sizeof path, "%s\\%s", folder, name) < 0) return 0;
    if (is_dir) walk(path);
    else {
        size_t length = strlen(name);
        if (length > 4 && !host_stricmp(name + length - 4, ".png")) compare_file(path);
    }
    return 0;
}

static void walk(const char *folder)
{
    host_list_dir(folder, "*", each_entry, (void *)folder);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: png-compare <folder>...\n"); return 2; }
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)) ||
        FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory))) {
        fprintf(stderr, "WIC cannot be started\n");
        return 2;
    }
    if (argc == 4 && !strcmp(argv[1], "--dump")) {   /* --dump <png> <raw>: WIC's RGBA bytes, to look at a difference */
        unsigned char *rgba;
        unsigned w, h;
        if (!wic_rgba(argv[2], &rgba, &w, &h)) { printf("WIC cannot read %s\n", argv[2]); return 1; }
        FILE *file = fopen(argv[3], "wb");
        if (file) { fwrite(rgba, 4, (size_t)w * h, file); fclose(file); }
        printf("%u x %u\n", w, h);
        return 0;
    }
    for (int i = 1; i < argc; ++i) {
        int before = files;
        walk(argv[i]);
        printf("%s: %d PNG files\n", argv[i], files - before);
    }
    printf("files %d\n", files);
    printf("RGBA  identical %d, unreadable by both %d\n", rgba_same, rgba_both_unreadable);
    printf("INDEX identical %d (8-bit indexed), not indexed or unreadable by both %d\n", index_same, index_both_not_indexed);
    printf("differences %d (plus %d expected for the cut-short file)\n", differences, expected);
    IWICImagingFactory_Release(factory);
    CoUninitialize();
    return differences ? 1 : 0;
}
