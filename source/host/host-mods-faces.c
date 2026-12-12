/* Own face animation for added mercs (patch-faces.ps1).
 *
 * On the tactical screen the face of a merc who is down and dying turns into a skull, and the
 * same frames are shown when the merc dies: ten frames of 28 x 25 pixels side by side in one
 * 280 x 25 picture, MORF<merc>.PCC in the archive DAT\MF1.DAT (mercs below 30) or DAT\MF2.DAT
 * (the others). Two routines load it: loc_3A4A4 (a merc dies) and loc_65FB0.
 * patch-roster.ps1 made both use the merc named in profile byte 78 ("speaks as") for
 * added mercs (67-98), because the archives have no pictures for them, and MF2.DAT cannot take
 * them: the game reads exactly 44 places of its directory (header included) and 37 are in use.
 *
 * With patch-faces.ps1 an added merc whose guest_face_own byte is set loads MORF<merc>.PCC under
 * its own number from the archive named in guest_face_archive instead. The pictures are ordinary
 * PNG files in the data folder (see host-mods-data.c):
 *
 *     <data>\portraits\<merc>-talk.png    280 x 25, ten frames of 28 x 25
 *
 * (editor\tools\extract-dg-faces.mjs fills them from a Deadly Games installation). The game
 * draws these frames with the colours of the tactical screen and ignores the colours stored in
 * the picture, so what matters are the colour numbers:
 *   - an 8-bit indexed PNG (what the tool writes) keeps its colour numbers exactly;
 *   - any other PNG is converted to the nearest colour of FACES.PCX (installed DAT\MAIN.DAT; the
 *     small faces of the same screen), which is close to, but not exactly, what the screen shows.
 * When campaign slots are assigned, pack the pictures into DAT\MFX.DAT and overflow archives
 * in the write folder (JA_ASSET_CACHE),
 * where the game's own loader finds it; the file is only rewritten when its content changes and
 * is deleted when no merc has a -talk.png any more. A merc without one keeps the "speaks as"
 * frames, so custom mercs without own pictures work as before.
 *
 * HostModsApply() calls HostModsLoadFaces() (before HostModsClosePng()). build-host.cmd has to
 * compile and link this file (PNG files are read with host-png.c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-custom-merc.h"
#include "host-merc-packs.h"
#include "host-mods-fields.h"
#include "host-png.h"
#include "host-sys.h"

#define FIRST_ADDED_MERC 67u
#define ARCHIVE_PLACES   44u      /* the game reads 44 places of 32 bytes, header included */
#define PLACE_BYTES      32u
#define STRIP_WIDTH      280u
#define STRIP_HEIGHT     25u
#define STRIP_PIXELS     (STRIP_WIDTH * STRIP_HEIGHT)
#define ARCHIVE_NAME     "MFX.DAT"
#define CUSTOM_ARCHIVE   "MFC.DAT"

const char *HostModsDataDir(void);                                                         /* host-mods-data.c */
unsigned char *HostModsInstalledEntry(const char *name, size_t *size);                     /* host-mods-data.c */
int HostModsReadPng(const char *path, unsigned char *rgba, unsigned room, unsigned *width, unsigned *height);
unsigned char HostModsNearestColour(const unsigned char *palette, const unsigned char *allowed, const unsigned char *rgb);

static unsigned char custom_face_own[CustomPortraitCount];
unsigned char guest_face_own[256];                 /* 1: merc has its own MORF<merc>.PCC in guest_face_archive */
char guest_face_archive[16] = "dat\\" ARCHIVE_NAME; /* opened by the game like dat\mf2.dat (a DOS path) */

struct strip { unsigned char *pcx; unsigned long size; char name[16]; unsigned int merc; };

static void put_word(unsigned char *at, unsigned int value) { at[0] = (unsigned char)value; at[1] = (unsigned char)(value >> 8); }
static void put_dword(unsigned char *at, unsigned long value)
{
    at[0] = (unsigned char)value; at[1] = (unsigned char)(value >> 8);
    at[2] = (unsigned char)(value >> 16); at[3] = (unsigned char)(value >> 24);
}

/* Colour numbers and palette of an 8-bit indexed PNG of exactly 280 x 25. Returns 1 when read,
 * 0 when the file is a PNG of another pixel format (the caller converts it), -1 on a wrong size
 * or a file that cannot be read. */
static int read_indexed(const char *path, unsigned char *pixels, unsigned char palette[768])
{
    HostPngInfo info;
    int result = -1;
    if (host_png_file_info(path, &info)) {
        const unsigned w = info.width, h = info.height;
        if (w != STRIP_WIDTH || h != STRIP_HEIGHT) {
            fprintf(stderr, "Faces: %s is %u x %u, must be %u x %u (ten frames of 28 x 25)\n", path, w, h, STRIP_WIDTH, STRIP_HEIGHT);
        } else if (!host_png_is_indexed8(&info)) {
            result = 0;
        } else if (host_png_decode_file(path, HOST_PNG_INDEX8, pixels, STRIP_PIXELS, &info)) {
            memset(palette, 0, 768);
            for (unsigned i = 0; i < info.palette_count && i < 256; ++i) {
                palette[i * 3] = info.palette[i][0];
                palette[i * 3 + 1] = info.palette[i][1];
                palette[i * 3 + 2] = info.palette[i][2];
            }
            result = 1;
        }
    }
    return result;
}

/* Any other PNG: nearest colour of the FACES.PCX palette. */
static int read_converted(const char *path, unsigned char *pixels, unsigned char palette[768])
{
    static unsigned char faces_palette[768], allowed[256];
    static int have_palette = -1;
    if (have_palette < 0) {
        size_t size = 0;
        unsigned char *faces = HostModsInstalledEntry("FACES.PCX", &size);
        have_palette = faces && size > 769 && faces[size - 769] == 12;
        if (have_palette) memcpy(faces_palette, faces + size - 768, 768);
        free(faces);
        memset(allowed, 1, sizeof allowed);
    }
    if (!have_palette) { fprintf(stderr, "Faces: %s left out, not an indexed PNG and no FACES.PCX palette to convert it to\n", path); return 0; }
    unsigned char *rgba = malloc(STRIP_PIXELS * 4u);
    unsigned width = 0, height = 0;
    int read = rgba ? HostModsReadPng(path, rgba, STRIP_PIXELS, &width, &height) : 0;
    if (read == 1 && (width != STRIP_WIDTH || height != STRIP_HEIGHT)) read = 0;
    if (read == 1) {
        for (unsigned int i = 0; i < STRIP_PIXELS; ++i) pixels[i] = HostModsNearestColour(faces_palette, allowed, rgba + i * 4u);
        memcpy(palette, faces_palette, 768);
        fprintf(stderr, "Faces: %s is not an indexed PNG; each colour taken as the nearest colour of FACES.PCX\n", path);
    } else {
        fprintf(stderr, "Faces: %s left out, not a readable PNG of %u x %u\n", path, STRIP_WIDTH, STRIP_HEIGHT);
    }
    free(rgba);
    return read == 1;
}

/* The picture as the game's PCX: version 5, run-length coded per row, 256 colours at the end. */
static unsigned char *make_pcx(const unsigned char *pixels, const unsigned char palette[768], unsigned long *size)
{
    unsigned char *pcx = malloc(128u + STRIP_PIXELS * 2u + 769u);
    if (!pcx) return NULL;
    memset(pcx, 0, 128);
    pcx[0] = 10; pcx[1] = 5; pcx[2] = 1; pcx[3] = 8;
    put_word(pcx + 8, STRIP_WIDTH - 1u);
    put_word(pcx + 10, STRIP_HEIGHT - 1u);
    put_word(pcx + 12, 72); put_word(pcx + 14, 72);
    pcx[65] = 1;
    put_word(pcx + 66, STRIP_WIDTH);
    put_word(pcx + 68, 1);
    unsigned long at = 128;
    for (unsigned int y = 0; y < STRIP_HEIGHT; ++y) {
        const unsigned char *row = pixels + y * STRIP_WIDTH;
        for (unsigned int x = 0; x < STRIP_WIDTH;) {
            unsigned int run = 1;
            while (x + run < STRIP_WIDTH && run < 63u && row[x + run] == row[x]) ++run;
            if (run > 1 || (row[x] & 0xC0) == 0xC0) pcx[at++] = (unsigned char)(0xC0 | run);
            pcx[at++] = row[x];
            x += run;
        }
    }
    pcx[at++] = 12;
    memcpy(pcx + at, palette, 768);
    *size = at + 768;
    return pcx;
}

static unsigned char *read_whole(const char *path, unsigned long *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    unsigned char *data = NULL;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (length > 0 && length < 0x1000000L && fseek(file, 0, SEEK_SET) == 0 && (data = malloc((size_t)length)) != NULL &&
        fread(data, 1, (size_t)length, file) != (size_t)length) { free(data); data = NULL; }
    fclose(file);
    if (data) *size = (unsigned long)length;
    return data;
}

static int write_archive(const char *path, const char *name, const struct strip *strips, unsigned int count)
{
    unsigned long total = ARCHIVE_PLACES * PLACE_BYTES;
    for (unsigned int i = 0; i < count; ++i) total += strips[i].size;
    unsigned char *image = calloc(1, total);
    if (!image) return 0;
    host_strcpy((char *)image, 16, name);
    put_dword(image + 16, ARCHIVE_PLACES);
    put_dword(image + 20, count + 1u);
    unsigned long offset = ARCHIVE_PLACES * PLACE_BYTES;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned char *place = image + (i + 1u) * PLACE_BYTES;
        host_strcpy((char *)place, 16, strips[i].name);
        put_dword(place + 16, offset);
        put_dword(place + 20, strips[i].size);
        memcpy(image + offset, strips[i].pcx, strips[i].size);
        offset += strips[i].size;
    }
    unsigned long old_size = 0;
    unsigned char *old = read_whole(path, &old_size);
    int good = old && old_size == total && memcmp(old, image, total) == 0;
    free(old);
    if (!good) {
        FILE *file = fopen(path, "wb");
        if (file) {
            good = fwrite(image, 1, total, file) == total;
            if (fclose(file) != 0) good = 0;
        }
        if (!good) fprintf(stderr, "Faces: could not write %s\n", path);
    }
    free(image);
    return good;
}

static void load_face_archive(const char *archive_name, const char *subdir, int custom,
                              unsigned first, unsigned end)
{
    const char *data = HostModsDataDir();
    const char *root = getenv("JA_ASSET_CACHE");
    char folder[HOST_MAX_PATH + 32], archive[HOST_MAX_PATH + 32];
    if (!root || !*root) { fprintf(stderr, "Faces: off, JA_ASSET_CACHE is not set (the archive is built there)\n"); return; }
    if (host_snprintf(archive, sizeof archive, "%s" HOST_SEP "DAT" HOST_SEP "%s", root, archive_name) < 0) return;
    int have = data && host_snprintf(folder, sizeof folder, "%s" HOST_SEP "portraits%s", data, subdir) >= 0 &&
               host_path_exists(folder);

    static struct strip strips[ARCHIVE_PLACES - 1u];
    static unsigned char pixels[STRIP_PIXELS];
    unsigned char palette[768];
    unsigned int count = 0, converted = 0;
    for (unsigned int slot = first; slot < end && count < ARCHIVE_PLACES - 1u; ++slot) {
        unsigned int merc = custom ? HostCustomPortraitId(slot) : slot;
        char path[HOST_MAX_PATH + 64];
        const char *pack = custom ? NULL : HostMercPackFolder(merc);
        if (pack) {
            if (host_snprintf(path, sizeof path, "%s" HOST_SEP "portrait-talk.png", pack) < 0) continue;
        } else if (custom) {
            if (!HostCustomPortraitPath(path, sizeof path, merc, "-talk")) continue;
        } else if (merc >= CustomMercId || HostMercPackBound(merc) || !have ||
                   host_snprintf(path, sizeof path, "%s" HOST_SEP "%u-talk.png", folder, merc) < 0) continue;
        if (!host_path_exists(path)) continue;
        int read = read_indexed(path, pixels, palette);
        if (read == 0) { read = read_converted(path, pixels, palette); converted += read == 1; }
        if (read != 1) continue;
        struct strip *s = &strips[count];
        s->pcx = make_pcx(pixels, palette, &s->size);
        if (!s->pcx) continue;
        s->merc = merc;
        host_snprintf(s->name, sizeof s->name, "MORF%u.PCC", merc);
        ++count;
    }

    if (!count) {
        if (host_delete_file(archive)) fprintf(stderr, "Faces: removed %s, no merc has a -talk.png\n", archive);
        fprintf(stderr, "Faces: none, no %s\\<merc>-talk.png\n", have ? folder : "portraits folder");
        return;
    }
    char dat[HOST_MAX_PATH + 32];
    host_mkdir(root);
    if (host_snprintf(dat, sizeof dat, "%s" HOST_SEP "DAT", root) >= 0) host_mkdir(dat);
    int written = write_archive(archive, archive_name, strips, count);
    for (unsigned int i = 0; i < count; ++i) {
        if (written && custom) custom_face_own[HostCustomPortraitIndex(strips[i].merc)] = 1;
        if (written && !custom) guest_face_own[strips[i].merc] = 1;
        free(strips[i].pcx);
    }
    if (written) fprintf(stderr, "Faces: own face animation for %u added mercs (%u converted from colour) in %s (from %s)\n",
                         count, converted, archive, folder);
}

/* Each native directory holds 43 entries. Keep MFX for the original added slots.
 * A saved campaign can assign the same pack a different number from a new game. */
static unsigned extended_group(unsigned id)
{
    return (id - DATA_MERC_FIRST_EXTENDED) / (ARCHIVE_PLACES - 1u);
}

void HostModsMountRosterFaces(void)
{
    memset(guest_face_own, 0, sizeof guest_face_own);
    load_face_archive(ARCHIVE_NAME, "", 0, FIRST_ADDED_MERC, CustomMercId);
    for (unsigned first = DATA_MERC_FIRST_EXTENDED; first <= DATA_MERC_LAST; first += ARCHIVE_PLACES - 1u) {
        unsigned end = first + ARCHIVE_PLACES - 1u;
        if (end > DATA_MERC_LAST + 1u) end = DATA_MERC_LAST + 1u;
        unsigned id = first;
        while (id < end && !HostMercPackInstalled(id)) ++id;
        if (id == end) continue;
        char name[16];
        host_snprintf(name, sizeof name, "MFP%u.DAT", extended_group(first));
        load_face_archive(name, "", 0, first, end);
    }
}

void HostModsLoadFaces(void)
{
    memset(custom_face_own, 0, sizeof custom_face_own);
    load_face_archive(CUSTOM_ARCHIVE, HOST_SEP "custom", 1, 0, CustomPortraitCount);
}

/* ---- hooks of patch-faces.ps1 (one HOST_HOOK line each, host-hook.h) ----------------------------
 * ZF = 1: the merc (an added one, 67-98, number in eax or esi) has an own face animation in
 * guest_face_own; the listing then jumps to the code that takes the archive guest_face_archive
 * (death scene) or skips the "speaks as" redirect of patch-roster.ps1 (the entry name). Flags and
 * registers are otherwise the game's. */
#include "host-hook.h"

unsigned int HostCustomMercPortraitAlias(unsigned int merc);

static void select_face_archive(HookRegs *r, uint32_t *merc)
{
    unsigned id = HostCustomMercPortraitAlias(*merc);
    int own = HostIsCustomPortrait(id) ? custom_face_own[HostCustomPortraitIndex(id)] :
              id < sizeof guest_face_own && guest_face_own[id];
    /* A missing custom strip still needs a valid entry in the installed MORF archives. */
    *merc = !own && HostIsCustomPortrait(id) ? (!HostCustomPortraitMatches(id, 0) ? 8u : 0u) : id;
    if (own && !HostIsCustomPortrait(id) && id >= DATA_MERC_FIRST_EXTENDED)
        host_snprintf(guest_face_archive, sizeof guest_face_archive, "dat\\MFP%u.DAT", extended_group(id));
    else if (own) host_strcpy(guest_face_archive, sizeof guest_face_archive,
                              HostIsCustomPortrait(id) ? "dat\\" CUSTOM_ARCHIVE : "dat\\" ARCHIVE_NAME);
    hook_set_flag(r, HOOK_ZF, own);
}

void HookFaceOwnEax(HookRegs *r)
{
    HOOK_COUNT();
    select_face_archive(r, &r->eax);
}

void HookFaceOwnEsi(HookRegs *r)
{
    HOOK_COUNT();
    select_face_archive(r, &r->esi);
}
