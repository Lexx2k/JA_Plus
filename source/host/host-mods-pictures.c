/* Extra item pictures (picture numbers 118 and up) for added items, and the PNG reading that
 * the data folder's pictures and portraits share.
 *
 * The game's own picture file (DAT\INV.DAT on the disc) holds 118 pictures in a fixed-size
 * buffer, and the picture width follows from the picture number. patch-pictures.ps1 makes the
 * drawing code take the pointer, width and x offset of pictures 118..255 from the arrays below.
 *
 * pictures\<n>.png in the data folder (see host-mods-data.c), one ordinary PNG per picture
 * n = 118..254, 16 pixels high and 42, 30 or 16 wide: the drawing code only knows these three
 * widths, so any other size is refused. The game draws item pictures in the palette of
 * PANELS.PCC (an entry of the installed DAT\MAIN.DAT), so every pixel is converted to it:
 *     alpha below 64    colour 0, which the game does not draw (see-through)
 *     alpha 64 to 199   colour 23, which the game draws as a shadow (the editor writes shadow
 *                       pixels as black with alpha 110)
 *     otherwise         the nearest of the palette colours that the game's own 118 pictures use
 *                       (read from DAT\INV.DAT on the disc), never 0 or 23..26, so that an
 *                       opaque pixel cannot turn into a hole or a shadow by its colour alone
 * Only those colours look the same on every screen that shows items. Some screens load their own
 * palette: on the mission preparation screen colour 183 (dark grey 51,51,51 in PANELS.PCC) is
 * bright cyan, and 23..26 are not the PANELS.PCC colours either. The original pictures never use
 * 183, so an added picture must not either (most Deadly Games pictures had cyan dots there).
 * Without a readable INV.DAT every colour but 0 and 23..26 is allowed.
 *
 * The small map icons (an item on the ground) come from item-icons.bin in the data folder
 * (editor\tools\build-item-icons.js): the Deadly Games icon of each added Deadly Games picture,
 * a drawing program like those of DAT\SINV.DAT. They are kept in icon_code, which the x86 build
 * makes executable (the game calls the programs, loc_52DC8); patch-pictures.ps1 takes the
 * program from guest_pic_icon_ptr. A picture without one borrows the icon of an original
 * picture (SINV.DAT has no room for new ones): that of the original item which the first item
 * using the picture behaves like. That depends on the item table, so HostModsSettlePictures()
 * works it out after items.json is applied.
 *
 * HostModsApply() calls HostModsLoadPictures(), later HostModsSettlePictures(), and
 * HostModsClosePng() when nothing is left to decode.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-platform.h"
#include "host-png.h"
#include "host-sys.h"

#define FIRST_PICTURE 118
#define LAST_PICTURE  254   /* 255 is "no picture" in an item record */
#define MAX_WIDTH     42
#define HEIGHT        16
#define CLEAR_COLOUR  0
#define SHADOW_COLOUR 23

const char *HostModsDataDir(void);                                      /* host-mods-data.c */
unsigned char *HostModsInstalledEntry(const char *name, size_t *size);  /* host-mods-data.c */
extern unsigned char guest_items[256 * 12];
extern unsigned char guest_like[256];

unsigned char *guest_pic_ptr[256];
unsigned char guest_pic_width[256];
unsigned char guest_pic_xoff[256];
unsigned char guest_pic_icon[256];
unsigned char *guest_pic_icon_ptr[256];   /* own map icon program, or NULL: borrow guest_pic_icon */
static unsigned char icon_code[8192];
static unsigned char pixels[(256 - FIRST_PICTURE) * HEIGHT * MAX_WIDTH];
static unsigned char empty_picture[HEIGHT * 16];   /* all see-through */
static unsigned char loaded_picture[256];

/* ---- PNG ------------------------------------------------------------------------------------ */

/* host-png.c decodes them; it needs no start and nothing to close. HostModsClosePng() stays
 * for host-mods.c, which calls it when the loading is done (it started and stopped the Windows
 * decoder before). */
void HostModsClosePng(void)
{
}

/* Decodes a PNG of any pixel format to 4 bytes per pixel: red, green, blue, alpha (not
 * premultiplied: callers judge alpha and colour separately). Returns 1 when rgba holds the
 * picture, -1 when it has more than `room` pixels (nothing decoded, *width and *height say how
 * large it is), 0 when the file is not a readable PNG. */
int HostModsReadPng(const char *path, unsigned char *rgba, unsigned room, unsigned *width, unsigned *height)
{
    HostPngInfo info;
    *width = *height = 0;
    if (!host_png_file_info(path, &info)) return 0;
    const unsigned w = info.width, h = info.height;
    *width = w;
    *height = h;
    if (w > room || h > room / w) return -1;
    return host_png_decode_file(path, HOST_PNG_RGBA, rgba, (size_t)w * h * 4, &info) ? 1 : 0;
}

/* The allowed palette colour nearest to an RGB value. Green counts most and red least, the
 * same weights as the editor's own import (quantize in editor\pictures.js), so that a picture
 * looks in the game as it did in the editor. Among equally near colours the lowest wins. */
unsigned char HostModsNearestColour(const unsigned char *palette, const unsigned char *allowed, const unsigned char *rgb)
{
    int best = 0;
    long best_distance = -1;
    for (int colour = 0; colour < 256; ++colour) {
        if (!allowed[colour]) continue;
        long r = palette[colour * 3] - rgb[0], g = palette[colour * 3 + 1] - rgb[1], b = palette[colour * 3 + 2] - rgb[2];
        long distance = r * r * 2 + g * g * 4 + b * b * 3;
        if (best_distance < 0 || distance < best_distance) {
            best_distance = distance;
            best = colour;
        }
    }
    return (unsigned char)best;
}

/* ---- item pictures -------------------------------------------------------------------------- */

/* Marks in used[] every colour that the game's own item pictures contain (DAT\INV.DAT on the
 * disc: a 32-bit count, count 32-bit offsets, then the raw 8-bit pictures). Returns how many
 * colours that is, 0 when the file cannot be read. */
static int original_colours(unsigned char used[256])
{
    const char *disc = getenv("JA_CD_ROOT");
    char path[HOST_MAX_PATH];
    FILE *file = NULL;
    static unsigned char data[0x10000];
    size_t size = 0;
    memset(used, 0, 256);
    if (!disc || host_snprintf(path, HOST_MAX_PATH, "%s" HOST_SEP "DAT" HOST_SEP "INV.DAT", disc) < 0 ||
        (file = host_fopen(path, "rb")) == NULL) return 0;
    size = fread(data, 1, sizeof data, file);
    fclose(file);
    if (size < 4) return 0;
    unsigned long count = data[0] | data[1] << 8 | data[2] << 16 | (unsigned long)data[3] << 24;
    if (count == 0 || count > 1000 || 4 + count * 4 >= size) return 0;
    int colours = 0;
    for (size_t i = 4 + count * 4; i < size; ++i)
        if (!used[data[i]]) { used[data[i]] = 1; ++colours; }
    return colours;
}

static int picture_file(char path[HOST_MAX_PATH], int number)
{
    const char *folder = HostModsDataDir();
    return folder && host_snprintf(path, HOST_MAX_PATH, "%s" HOST_SEP "pictures" HOST_SEP "%d.png", folder, number) >= 0 &&
           host_path_exists(path);
}

static unsigned long icon_dword(const unsigned char *at)
{
    return at[0] | ((unsigned long)at[1] << 8) | ((unsigned long)at[2] << 16) | ((unsigned long)at[3] << 24);
}

/* Checks that a map icon program only does what the tile programs do (stores at [edi+d8], next
 * row, ret) and ends with its ret. */
static int icon_program_valid(const unsigned char *p, unsigned long length)
{
    const unsigned char *end = p + length;
    while (p < end) {
        if (p[0] == 0xc3) return p + 1 == end;
        if (p + 1 < end && p[0] == 0x03 && p[1] == 0xfb) p += 2;
        else if (p + 3 < end && p[0] == 0xc6 && p[1] == 0x47) p += 4;
        else if (p + 5 < end && p[0] == 0x66 && p[1] == 0xc7 && p[2] == 0x47) p += 6;
        else if (p + 6 < end && p[0] == 0xc7 && p[1] == 0x47) p += 7;
        else return 0;
    }
    return 0;
}

static void load_icons(void)
{
    memset(guest_pic_icon_ptr, 0, sizeof guest_pic_icon_ptr);
    char path[HOST_MAX_PATH];
    const char *folder = HostModsDataDir();
    if (!folder || host_snprintf(path, sizeof path, "%s" HOST_SEP "item-icons.bin", folder) < 0) return;
    FILE *file = fopen(path, "rb");
    if (!file) return;
    static unsigned char data[12 + 256 * 12 + sizeof icon_code];
    size_t size = fread(data, 1, sizeof data, file);
    fclose(file);
    unsigned long count = size >= 12 ? icon_dword(data + 8) : 0;
    if (size < 12 || size == sizeof data || memcmp(data, "JA1ICN01", 8) || count > 256 - FIRST_PICTURE ||
        12 + count * 12 > size) {
        fprintf(stderr, "Map icons: %s is not an icon file of this version\n", path);
        return;
    }
    size_t used = 0;
    int loaded = 0;
    for (unsigned long i = 0; i < count; ++i) {
        const unsigned char *entry = data + 12 + i * 12;
        unsigned long number = icon_dword(entry), at = icon_dword(entry + 4), length = icon_dword(entry + 8);
        if (number < FIRST_PICTURE || number > LAST_PICTURE || at > size || length > size - at ||
            length > sizeof icon_code - used || !icon_program_valid(data + at, length)) {
            fprintf(stderr, "Map icons: entry %lu of %s refused\n", i, path);
            continue;
        }
        memcpy(icon_code + used, data + at, length);
        guest_pic_icon_ptr[number] = icon_code + used;
        used += length;
        ++loaded;
    }
    if (loaded && !HostOsMakeExecutable(icon_code, sizeof icon_code)) {
        memset(guest_pic_icon_ptr, 0, sizeof guest_pic_icon_ptr);
        fprintf(stderr, "Map icons: the icon buffer cannot be made executable, borrowed icons\n");
        return;
    }
    fprintf(stderr, "Map icons: %d Deadly Games icons (%s)\n", loaded, path);
}

void HostModsLoadPictures(void)
{
    load_icons();
    /* Unused numbers draw as an empty 16-pixel picture instead of reading stray memory. It has
     * a buffer of its own: the start of `pixels` is where picture 118 goes. */
    for (int i = 0; i < 256; ++i) {
        guest_pic_ptr[i] = empty_picture;
        guest_pic_width[i] = 16;
        guest_pic_xoff[i] = 13;
        guest_pic_icon[i] = 0;
    }
    /* Most installations have no extra pictures: look first, and read the palette only when
     * there is something to convert. */
    char path[HOST_MAX_PATH];
    int present = 0;
    for (int number = FIRST_PICTURE; number <= LAST_PICTURE && !present; ++number) present = picture_file(path, number);
    if (!present) return;

    size_t size = 0;
    unsigned char *panels = HostModsInstalledEntry("PANELS.PCC", &size);
    if (!panels || size < 128 + 769) {
        fprintf(stderr, "Data pictures: not loaded, the palette (PANELS.PCC in the installed DAT\\MAIN.DAT) cannot be read\n");
        free(panels);
        return;
    }
    const unsigned char *palette = panels + size - 768;
    unsigned char allowed[256];
    int colours = original_colours(allowed);
    if (!colours) {
        memset(allowed, 1, sizeof allowed);
        fprintf(stderr, "Data pictures: DAT\\INV.DAT of the disc is not readable; added pictures may use colours that some screens show differently\n");
    }
    allowed[CLEAR_COLOUR] = 0;
    for (int colour = SHADOW_COLOUR; colour <= SHADOW_COLOUR + 3; ++colour) allowed[colour] = 0;

    int loaded = 0, refused = 0;
    for (int number = FIRST_PICTURE; number <= LAST_PICTURE; ++number) {
        static unsigned char rgba[HEIGHT * MAX_WIDTH * 4];
        unsigned width, height;
        if (!picture_file(path, number)) continue;
        int result = HostModsReadPng(path, rgba, HEIGHT * MAX_WIDTH, &width, &height);
        if (result <= 0 || height != HEIGHT || (width != 42 && width != 30 && width != 16)) {
            if (result) fprintf(stderr, "Data pictures: %d.png refused, it is %u x %u; an item picture is 42, 30 or 16 wide and 16 high\n", number, width, height);
            else fprintf(stderr, "Data pictures: %d.png refused, it cannot be read as a PNG\n", number);
            ++refused;
            continue;
        }
        unsigned char *target = pixels + (size_t)(number - FIRST_PICTURE) * HEIGHT * MAX_WIDTH;
        for (unsigned i = 0; i < width * HEIGHT; ++i) {
            const unsigned char *pixel = rgba + i * 4;
            target[i] = pixel[3] < 64 ? CLEAR_COLOUR : pixel[3] < 200 ? SHADOW_COLOUR
                                                     : HostModsNearestColour(palette, allowed, pixel);
        }
        guest_pic_ptr[number] = target;
        guest_pic_width[number] = (unsigned char)width;
        guest_pic_xoff[number] = (unsigned char)((MAX_WIDTH - width) / 2);
        loaded_picture[number] = 1;
        ++loaded;
    }
    free(panels);
    fprintf(stderr, "Data pictures: %d item pictures, %d files refused, %d colours of the original pictures (%s)\n",
            loaded, refused, colours, HostModsDataDir());
}

/* Map icon of every added picture; needs the final item table and guest_like (host-mods.c). */
void HostModsSettlePictures(void)
{
    for (int number = FIRST_PICTURE; number <= LAST_PICTURE; ++number) {
        if (!loaded_picture[number]) continue;
        unsigned char icon = 0;
        for (int item = 0; item < 255; ++item) {
            if (guest_items[item * 12 + 2] != number) continue;
            icon = guest_items[guest_like[item] * 12 + 2];
            break;
        }
        /* An icon exists only for an original picture; anything else falls back to icon 0. */
        guest_pic_icon[number] = (unsigned char)(icon < FIRST_PICTURE ? icon : 0);
    }
}
