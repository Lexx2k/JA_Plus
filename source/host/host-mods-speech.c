/* Spoken descriptions for added items (patch-speech.ps1).
 *
 * The game takes an item's spoken description from one of three speech archives chosen by item
 * number (INV\1_54, INV\55_81, INV\82_135) and looks up the entry "<item>.8", or
 * "<item>_<units>.8" when the item stacks (stack size in the item record above 1). The
 * archives on the disc have 80 places, and INV\82_135 has 5 of them left, so the added items
 * (136 and up) get archives of their own.
 *
 * With the patch, the archive name for items 136 and up comes from guest_speech_archives
 * below (8 bytes per item number). The recordings are ordinary WAV files in
 *
 *     <folder of this executable>\data\speech\<item>.wav       the description (one unit)
 *     <folder of this executable>\data\speech\<item>_<n>.wav   a stack of n units, n = 2..9
 *
 * (8-bit mono PCM; the game plays them at 22050 Hz; editor\tools\extract-dg-speech.mjs fills
 * the folder from a Deadly Games installation). At start this file packs them into archives
 * INV\S0, INV\S1, ... in the write folder (JA_ASSET_CACHE), where the game's own loader finds
 * them, at most 255 entries each, and points the items at their archive. <item>.wav is entered
 * both as "<item>.8" and as "<item>_1.8", so it is found whether or not the item stacks. An
 * archive file is only rewritten when its content changes. Items without a recording keep
 * "82_135": no entry there, so the game shows the text without speech, as it does for original
 * items that have no recording.
 *
 * HostModsApply() calls HostModsLoadSpeech(). build-host.cmd has to compile and link this file.
 *
 * This file also holds the game's archive directories (patch-archives.ps1): every speech archive
 * (NAMES, AIM, DAY, PST, SNDS, INV, ...) is read into guest_speech_dir, up to 256 places, and
 * the DAT archives of the second handle (TITLE, SANIM, OFFICE, MF1, MF2, MFX, ...) into
 * guest_dat_dir, up to 128 places; the game reads as many places as an archive's header names
 * (at +16), at most that. An archive written for the game may therefore hold 255 entries; its
 * place count must be the number of places its directory really has.
 */
#include "host-sys.h"
#include "host-wav.h"
#include "host-text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *HostModsDataDir(void);   /* host-mods-data.c */

#define ITEM_CAPACITY    256u
#define FIRST_ADDED_ITEM 136u
#define ARCHIVE_PLACES   256u     /* the most places of 32 bytes the game reads, header included */
#define DAT_PLACES       128u     /* the same for the DAT archives */
#define PLACE_BYTES      32u
#define MAX_STACK        9u
#define SPEECH_RATE      22050u
#define NO_RECORDING     "82_135" /* the game's own archive for the highest item numbers */

char guest_speech_archives[ITEM_CAPACITY][8];   /* archive name in INV\ per item number */

/* The game's directory buffers (patch-archives.ps1); 80 places at 0x10C6D8 and 44 at 0x10C158 before. */
unsigned char guest_speech_dir[ARCHIVE_PLACES * PLACE_BYTES];
unsigned char guest_dat_dir[DAT_PLACES * PLACE_BYTES];

struct sound { unsigned char *data; unsigned long size; char name[16]; };

static unsigned char *read_file(const char *path, unsigned long *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    unsigned char *data = NULL;
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) length = ftell(file);
    if (length > 0 && length < 0x4000000L && fseek(file, 0, SEEK_SET) == 0) {
        data = malloc((size_t)length);
        if (data && fread(data, 1, (size_t)length, file) != (size_t)length) { free(data); data = NULL; }
    }
    fclose(file);
    if (data) *size = (unsigned long)length;
    return data;
}

/* The samples of an 8-bit mono PCM WAV file; NULL for a missing file or (with a message)
 * anything else. */
static unsigned char *read_wav(const char *path, unsigned long *size)
{
    unsigned long length = 0;
    unsigned char *file = read_file(path, &length);
    if (!file) return NULL;
    HostPcmWav wav;
    const char *problem = "not a WAV file";
    if (HostParsePcmWav(file, length, &wav)) {
        problem = "no sound data";
        if (wav.data && wav.bits != 8) problem = "must be 8-bit mono PCM";
        else if (wav.size) {
            if (wav.rate != SPEECH_RATE)
                fprintf(stderr, "Item speech: %s is %lu Hz; the game plays it at %u Hz\n",
                        path, (unsigned long)wav.rate, SPEECH_RATE);
            memmove(file, wav.data, wav.size);
            *size = (unsigned long)wav.size;
            return file;
        }
    }
    fprintf(stderr, "Item speech: %s left out, %s\n", path, problem);
    free(file);
    return NULL;
}

/* Writes one archive (entries[0..count-1]) as <root>\INV\<name> unless it is there already.
 * Neighbouring entries with the same data pointer are two names of one sound. */
static int write_archive(const char *root, const char *name, const struct sound *entries, unsigned int count)
{
    unsigned long places = count + 1u;   /* the directory has exactly the places in use */
    unsigned long total = places * PLACE_BYTES;
    for (unsigned int i = 0; i < count; ++i)
        if (i == 0 || entries[i].data != entries[i - 1].data) total += entries[i].size;
    unsigned char *image = calloc(1, total);
    if (!image) return 0;
    host_strcpy((char *)image, 16, name);
    HostWriteLe32(image + 16, places);
    HostWriteLe32(image + 20, count + 1u);
    unsigned long offset = places * PLACE_BYTES;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned char *place = image + (i + 1u) * PLACE_BYTES;
        host_strcpy((char *)place, 16, entries[i].name);
        if (i > 0 && entries[i].data == entries[i - 1].data) {
            memcpy(place + 16, place - PLACE_BYTES + 16, 8);
            continue;
        }
        HostWriteLe32(place + 16, offset);
        HostWriteLe32(place + 20, entries[i].size);
        memcpy(image + offset, entries[i].data, entries[i].size);
        offset += entries[i].size;
    }

    char path[HOST_MAX_PATH + 32];
    int good = 0;
    host_mkdir(root);
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "INV", root) >= 0) {
        host_mkdir(path);
        if (host_snprintf(path, sizeof path, "%s" HOST_SEP "INV" HOST_SEP "%s", root, name) >= 0) {
            unsigned long old_size = 0;
            unsigned char *old = read_file(path, &old_size);
            good = old && old_size == total && memcmp(old, image, total) == 0;
            free(old);
            if (!good) {
                FILE *file = fopen(path, "wb");
                if (file) {
                    good = fwrite(image, 1, total, file) == total;
                    if (fclose(file) != 0) good = 0;
                }
                if (!good) fprintf(stderr, "Item speech: could not write %s\n", path);
            }
        }
    }
    free(image);
    return good;
}

void HostModsLoadSpeech(void)
{
    for (unsigned int item = 0; item < ITEM_CAPACITY; ++item) host_strcpy(guest_speech_archives[item], 8, NO_RECORDING);

    char folder[HOST_MAX_PATH + 32];
    const char *data = HostModsDataDir();   /* JA_DATA_DIR or data next to the exe */
    if (!data || host_snprintf(folder, sizeof folder, "%s" HOST_SEP "speech", data) < 0) return;
    if (!host_path_exists(folder)) {
        fprintf(stderr, "Item speech: none, no %s\n", folder);
        return;
    }
    const char *root = getenv("JA_ASSET_CACHE");
    if (!root || !*root) {
        fprintf(stderr, "Item speech: off, JA_ASSET_CACHE is not set (the archives are built there)\n");
        return;
    }

    static struct sound entries[ARCHIVE_PLACES - 1u];
    static unsigned char in_archive[ITEM_CAPACITY];   /* items collected for the archive being built */
    unsigned int count = 0, archive = 0, items = 0, sounds = 0;
    unsigned long bytes = 0;
    for (unsigned int item = FIRST_ADDED_ITEM; item <= ITEM_CAPACITY; ++item) {
        struct sound found[MAX_STACK + 1u];
        unsigned int n = 0;
        if (item < ITEM_CAPACITY && archive < 100u) {
            for (unsigned int units = 1; units <= MAX_STACK; ++units) {
                char path[HOST_MAX_PATH + 64];
                if (units == 1) host_snprintf(path, sizeof path, "%s" HOST_SEP "%u.wav", folder, item);
                else host_snprintf(path, sizeof path, "%s" HOST_SEP "%u_%u.wav", folder, item, units);
                unsigned long size = 0;
                char localized[HOST_MAX_PATH];
                const char *chosen = HostLocalizedAssetPath(folder, path, localized, sizeof localized);
                unsigned char *data = read_wav(chosen, &size);
                if (!data && chosen != path) data = read_wav(path, &size);
                if (!data) continue;
                if (units == 1) {   /* asked for as <item>.8 or, when the item stacks, <item>_1.8 */
                    found[n].data = data; found[n].size = size;
                    host_snprintf(found[n].name, sizeof found[n].name, "%u.8", item);
                    ++n;
                }
                found[n].data = data; found[n].size = size;
                host_snprintf(found[n].name, sizeof found[n].name, "%u_%u.8", item, units);
                ++n;
                ++sounds;
                bytes += size;
            }
        }
        /* The archive is full, or this was the last item: write what was collected. */
        if (count && (item == ITEM_CAPACITY || count + n > ARCHIVE_PLACES - 1u)) {
            char name[8];
            host_snprintf(name, sizeof name, "S%u", archive);
            int written = write_archive(root, name, entries, count);
            for (unsigned int i = FIRST_ADDED_ITEM; i < ITEM_CAPACITY; ++i) {
                if (in_archive[i] && written) host_strcpy(guest_speech_archives[i], 8, name);
                in_archive[i] = 0;
            }
            for (unsigned int i = 0; i < count; ++i)
                if (i == 0 || entries[i].data != entries[i - 1].data) free(entries[i].data);
            count = 0;
            ++archive;
        }
        if (n) {
            memcpy(entries + count, found, n * sizeof found[0]);
            count += n;
            in_archive[item] = 1;
            ++items;
        }
    }
    fprintf(stderr, "Item speech: %u recordings (%lu bytes) for %u added items in %u archive(s) %s\\INV\\S* (from %s)\n",
            sounds, bytes, items, archive, root, folder);
}

/* ---- hook of patch-archives.ps1 (one HOST_HOOK line, host-hook.h) ------------------------------
 * The archive loader (loc_53338) has read the directory with one fread of places * 32 bytes
 * (loc_758AD, eax = the bytes read; [esp+0x20] = the archive's header place: places at +0x10, used
 * places at +0x14; [esp+0x28] = the places asked for). The loader accepts a shorter file (at least
 * the header place), limits the used count in the header to the places actually read, and the
 * count the rest of the loader uses to the places the archive says it has.
 * ZF = 1: the directory is usable (jz loc_533F2); ZF = 0: nothing was read (the listing returns
 * -2, as it did for a failed read). edx = the header place, ebx = its place count, as before. */
#include "host-hook-util.h"

void HookArchiveDirRead(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t esp = HOOK_ESP(r);
    uint32_t places_read = r->eax >> 5;
    uint32_t header = G32(esp + 0x20);
    r->eax = places_read;
    r->edx = header;
    if (!places_read) {
        hook_set_flag(r, HOOK_ZF, 0);
        return;
    }
    if (G32(header + 0x14) > places_read) G32(header + 0x14) = places_read;
    uint32_t places = G32(header + 0x10);
    r->ebx = places;
    if (places && places < places_read) r->eax = places;
    G32(esp + 0x28) = r->eax;
    hook_set_flag(r, HOOK_ZF, 1);
}
