#include "host-text.h"
/* Weapons and armour of added items: their own sounds, values and Deadly Games behaviour
 * (patch-weapons.ps1).
 *
 * Everything the game used to look up by a fixed item number for these things now comes from
 * one record per item, guest_wx (16 bytes, layout below). Items 0..135 get the values of the
 * original tables and code, so the original items behave as before. An added item starts with
 * the record of the item it "behaves like" (a Deadly Games item, marked "deadlyGames" in
 * items.json, starts from the plain defaults instead: all of its values are in this file) and is
 * then changed by
 *
 *     <folder of this executable>\data\weapons.json
 *
 *     { "items": [ { "id": 136, "fireSound": "44", "fireVolume": 80, "shotNoise": 15, ... }, ... ] }
 *
 * Keys (all optional; a sound is a name, played from data\sounds\<name>.wav, or the number of
 * one of the game's own tactical sounds 0..84):
 *     fireSound, fireVolume   sound of a shot and its volume (0..127); "none" = silent
 *     shotNoise               how far the shot is heard (the original guns have 10..18)
 *     hitNoise                how far the impact is heard; -1 = the game's random 0..2
 *     reloadSound             sound when a clip is loaded (the game has 15 pistol, 14 rifle)
 *     fires                   1 = launcher: shoots the item attached to it, 2 = mortar: lobs it
 *     minRange                shortest allowed distance in map units (launcher 75, mortar 150)
 *     explosion               explosion kind of the item when it is the projectile (3 = blast)
 *     swingSound              sound when a blade attack starts (the game's knives: 11)
 *     cuts                    1 = machete, 2 = hedge trimmer, 3 = chain saw
 *     armour, armourWear, armourShown   body armour: points taken off a hit, wear factor
 *                             (0 = never wears), percentage shown on the gear screen
 *     pockets                 pockets a vest gives (0..5); kept in guest_item_pockets, which the
 *                             data loader may fill from items.json instead
 *     threat                  what holding it adds to the enemy's rating of the soldier (DG: the
 *                             word at +6 of its weapon record, loc_983C8); -1 = the first game's
 *                             rule (loc_6F8DC: gun 3 x item number, knife and rock 2, combat knife
 *                             5, use 149 thrown item 15)
 *     halfBladeWear           1 = a blade loses only half the condition on a hit (the first game:
 *                             the combat knife, loc_35463; DG: the combat knife and the machete,
 *                             loc_43CA2)
 *
 * Sounds: data\sounds\*.wav, 8-bit mono PCM. They get the sound numbers 85 and up in the
 * enlarged sound table guest_snd (the game's own table had exactly 85 places).
 *
 * Animations: data\weapon-anim.bin (made by editor\tools\extract-dg-weapons.mjs) holds the
 * Deadly Games animation scripts of the launcher, the mortar and the saws and the soldier
 * pictures they use (frame numbers 196..227). Without the file those weapons use the rifle,
 * throw and knife animations.
 *
 * HostModsApply() must call HostModsLoadWeapons() after HostModsLoadData() and settle_like().
 */
#include "host-sys.h"
#include "host-campaign-save.h"
#include "host-hook-flags.h"
#include "host-zoom.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *HostModsDataDir(void);   /* host-mods-data.c */

enum { PoweredToolUse = 144, StabUse = 150, PoweredCursorSide = 16, PoweredCursorFrames = 3 };
enum { BladeCursor = 0x96, BladeCursorDark = 0xa9, BladeCursorTarget = 0x76 };

#define ITEM_CAPACITY   256u
#define WX_BYTES        16u
enum {
    WX_FIRE_SOUND, WX_FIRE_VOLUME, WX_SHOT_NOISE, WX_HIT_NOISE, WX_RELOAD_SOUND, WX_FIRES,
    WX_MIN_RANGE, WX_EXPLOSION, WX_SWING_SOUND, WX_CUTS, WX_ARMOUR, WX_ARMOUR_WEAR,
    WX_ARMOUR_SHOWN, WX_POCKETS, WX_THREAT, WX_HALF_BLADE_WEAR
};
#define SOUND_ORIGINAL  85u     /* places in the game's own table (loc_28F010) */
#define SOUND_CAPACITY  128u
#define STASH_PANEL_EFFECTS 2u
#define NO_SOUND        99u     /* the game's own marker in its fire sound table */

#define ANIM_ROW_BYTES  80u
#define WPN_ROWS        9u      /* launcher, launcher crouched, mortar, mortar crouched, saw raise, aim, cut, lower, machete chop */
#define WPN_FIRST_FRAME 196u
#define WPN_FRAMES      32u     /* frame numbers 196..227 */
#define WPN_DIRECTIONS  8u
#define WPN_FRAME_BYTES (32u * 28u)
#define MAP_TILES       3136u   /* 56 x 56 */

extern unsigned char guest_weapons[ITEM_CAPACITY * 6u];
extern unsigned char guest_like[ITEM_CAPACITY];            /* host-mods.c */
extern unsigned char guest_dg_item[ITEM_CAPACITY];         /* host-mods.c: Deadly Games item number, 0 = none */
extern unsigned char guest_anim_scripts[];                 /* host-mods-crouch.c */

unsigned char guest_wx[ITEM_CAPACITY * WX_BYTES];
unsigned long guest_snd[2u + (SOUND_CAPACITY + STASH_PANEL_EFFECTS) * 2u]; /* address and size, with two leading words for the native loader */
unsigned char guest_wpn_pending[256u * 2u];                /* per soldier: item in flight, fired from a launcher or mortar */
unsigned char guest_wpn_rows[WPN_ROWS * ANIM_ROW_BYTES];
unsigned char *guest_wpn_frames[WPN_DIRECTIONS * WPN_FRAMES];
unsigned char guest_wpn_anim;                              /* 1 when data\weapon-anim.bin was loaded */
unsigned char guest_item_pockets[ITEM_CAPACITY] = { [50] = 2, [51] = 3, [52] = 4, [53] = 5 }; /* pockets a vest gives */
unsigned char guest_wpn_test;                              /* 1 when a test variable is set (see the end of this file) */
unsigned long guest_wpn_scratch[4];                          /* values carried between two places of one game routine */
unsigned char guest_wpn_sounds[2] = { 99, 99 };             /* sound numbers of "chp" (machete chop) and "br" (vegetation breaking) */
/* kinds of noise a listener can name (was loc_9655A: ten names of 10 bytes); 10-12 are the Deadly Games additions */
char guest_noise_names[13][10] = { "UNKNOWN", "MOVEMENT", "CREAKING", "SPLASHING", "IMPACT", "GUNFIRE", "EXPLOSION",
                                   "SCREAM", "IMPACT", "IMPACT", "CHOPPING", "WHIRRING", "CHAINSAW" };

static unsigned char frame_pixels[WPN_DIRECTIONS * WPN_FRAMES * WPN_FRAME_BYTES];
static unsigned char frame_blank[WPN_FRAME_BYTES];
static char sound_names[SOUND_CAPACITY][24];
static unsigned int sound_count = SOUND_ORIGINAL;
static char data_folder[HOST_MAX_PATH + 8];
/* A zero in this array is transparent. A drawn VGA index is stored plus one. */
static uint16_t powered_cursor[PoweredCursorFrames][PoweredCursorSide * PoweredCursorSide];
static int powered_cursor_loaded;

static int data_path(char *out, size_t room, const char *name)
{
    return host_snprintf(out, room, "%s%s", data_folder, name) >= 0;
}

static unsigned char *read_whole(const char *path, size_t limit, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    unsigned char *bytes = NULL;
    if (fseek(file, 0, SEEK_END) == 0) {
        long length = ftell(file);
        if (length > 0 && (size_t)length <= limit && fseek(file, 0, SEEK_SET) == 0) {
            bytes = malloc((size_t)length + 1u);
            if (bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length) {
                bytes[length] = 0;
                *size = (size_t)length;
            } else {
                free(bytes);
                bytes = NULL;
            }
        }
    }
    fclose(file);
    return bytes;
}

static unsigned long u32_at(const unsigned char *p)
{
    return p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* DG's SET sprite programs write immediate pixels and advance one row at a time.
 * Decode only those operations. No program from the supplied data file is executed. */
static int decode_powered_cursor(const unsigned char *p, const unsigned char *end, uint16_t *pixels)
{
    unsigned y = 0, drawn = 0;
    while (p < end) {
        unsigned op = *p++;
        unsigned count;
        if (op == 0xc3) return drawn != 0;
        if (op == 0x03 && p < end && *p == 0xfb) {
            ++p;
            ++y;
            continue;
        }
        if (op == 0xc6) count = 1;
        else if (op == 0xc7) count = 4;
        else if (op == 0x66 && p < end && *p++ == 0xc7) count = 2;
        else return 0;
        if (p == end) return 0;
        unsigned address = *p++;
        int x = 0;
        if (address == 0x47 && p < end) x = (int8_t)*p++;
        else if (address != 0x07) return 0;
        if (x < 0 || (unsigned)x + count > PoweredCursorSide || y >= PoweredCursorSide ||
            (size_t)(end - p) < count) return 0;
        for (unsigned i = 0; i < count; ++i) pixels[y * PoweredCursorSide + (unsigned)x + i] = 1u + p[i];
        p += count;
        drawn += count;
    }
    return 0;
}

static void load_powered_cursor(void)
{
    enum { Header = 8 + PoweredCursorFrames * 4 };
    char path[HOST_MAX_PATH];
    powered_cursor_loaded = 0;
    memset(powered_cursor, 0, sizeof powered_cursor);
    if (!data_path(path, sizeof path, "powered-tool-cursor.bin")) return;
    size_t size;
    unsigned char *bytes = read_whole(path, 1024, &size);
    if (!bytes) return;
    if (size >= Header && !memcmp(bytes, "JA1CUR01", 8)) {
        const unsigned char *record = bytes + Header;
        const unsigned char *end = bytes + size;
        powered_cursor_loaded = 1;
        for (unsigned i = 0; i < PoweredCursorFrames; ++i) {
            uint32_t length = u32_at(bytes + 8 + i * 4);
            if (!length || length > (size_t)(end - record) ||
                !decode_powered_cursor(record, record + length, powered_cursor[i])) {
                powered_cursor_loaded = 0;
                break;
            }
            record += length;
        }
    }
    if (powered_cursor_loaded) fprintf(stderr, "Powered-tool cursor: %s\n", path);
    free(bytes);
}

int HostRegisterStashSound(unsigned int panel, const unsigned char *samples, unsigned int size)
{
    unsigned int slot = SOUND_CAPACITY + panel;
    guest_snd[2u + slot * 2u] = (unsigned long)(size_t)samples;
    guest_snd[2u + slot * 2u + 1u] = size;
    return (int)slot;
}

/* The sound number of data\sounds\<name>.wav, loading it the first time; -1 if it cannot be used. */
static int sound_slot(const char *name)
{
    for (unsigned int i = SOUND_ORIGINAL; i < sound_count; ++i)
        if (host_stricmp(sound_names[i], name) == 0) return (int)i;
    if (sound_count >= SOUND_CAPACITY || strlen(name) >= sizeof sound_names[0]) return -1;
    for (const char *c = name; *c; ++c)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-')) return -1;
    char relative[64], path[HOST_MAX_PATH + 80];
    host_snprintf(relative, sizeof relative, "sounds" HOST_SEP "%s.wav", name);
    if (!data_path(path, sizeof path, relative)) return -1;
    size_t size = 0;
    unsigned char *wav = read_whole(path, 4u << 20, &size);
    if (!wav) {
        fprintf(stderr, "Weapons: sound %s is missing\n", path);
        return -1;
    }
    const unsigned char *samples = NULL;
    unsigned long count = 0;
    int good = size > 12 && memcmp(wav, "RIFF", 4) == 0 && memcmp(wav + 8, "WAVE", 4) == 0;
    for (size_t at = 12; good && at + 8 <= size;) {
        unsigned long length = u32_at(wav + at + 4);
        if (length > size - at - 8) { good = 0; break; }
        if (memcmp(wav + at, "fmt ", 4) == 0) {
            /* PCM, one channel, 8 bits; the game plays every effect at 11025 Hz */
            if (length < 16 || wav[at + 8] != 1 || wav[at + 9] != 0 || wav[at + 10] != 1 || wav[at + 22] != 8) good = 0;
        } else if (memcmp(wav + at, "data", 4) == 0) {
            samples = wav + at + 8;
            count = length;
        }
        at += 8 + length + (length & 1u);
    }
    if (!good || !samples || !count) {
        fprintf(stderr, "Weapons: %s is not an 8-bit mono PCM wave file\n", path);
        free(wav);
        return -1;
    }
    unsigned int slot = sound_count++;
    host_strcpy(sound_names[slot], sizeof sound_names[slot], name);
    guest_snd[2u + slot * 2u] = (unsigned long)(size_t)samples;   /* the file stays in memory */
    guest_snd[2u + slot * 2u + 1u] = count;
    return (int)slot;
}

/* ---- a reader for the small JSON file ------------------------------------------------- */

static const char *skip_space(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}

/* Reads a string or a number at p into text (strings without escapes, which is all the file
 * needs); returns the position after it or NULL. *is_text tells which it was. */
static const char *read_scalar(const char *p, char *text, size_t room, int *is_text)
{
    size_t n = 0;
    if (*p == '"') {
        *is_text = 1;
        for (++p; *p && *p != '"'; ++p) {
            if (*p == '\\') return NULL;
            if (n + 1 < room) text[n++] = *p;
        }
        if (*p != '"') return NULL;
        ++p;
    } else {
        *is_text = 0;
        while (*p == '-' || (*p >= '0' && *p <= '9')) {
            if (n + 1 < room) text[n++] = *p;
            ++p;
        }
        if (n == 0) return NULL;
    }
    text[n] = 0;
    return p;
}

static void set_value(unsigned int id, const char *key, const char *text, int is_text)
{
    static const struct { const char *key; int field; int sound; } keys[] = {
        { "fireSound", WX_FIRE_SOUND, 1 }, { "fireVolume", WX_FIRE_VOLUME, 0 }, { "shotNoise", WX_SHOT_NOISE, 0 },
        { "hitNoise", WX_HIT_NOISE, 0 }, { "reloadSound", WX_RELOAD_SOUND, 1 }, { "fires", WX_FIRES, 0 },
        { "minRange", WX_MIN_RANGE, 0 }, { "explosion", WX_EXPLOSION, 0 }, { "swingSound", WX_SWING_SOUND, 1 },
        { "cuts", WX_CUTS, 0 }, { "armour", WX_ARMOUR, 0 }, { "armourWear", WX_ARMOUR_WEAR, 0 },
        { "armourShown", WX_ARMOUR_SHOWN, 0 }, { "pockets", WX_POCKETS, 0 }, { "threat", WX_THREAT, 0 },
        { "halfBladeWear", WX_HALF_BLADE_WEAR, 0 },
    };
    for (unsigned int i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        if (strcmp(keys[i].key, key) != 0) continue;
        long value;
        if (is_text) {
            if (!keys[i].sound) return;
            value = strcmp(text, "none") == 0 ? (long)NO_SOUND : sound_slot(text);
            if (value < 0) return;                      /* missing file: keep what the item had */
        } else {
            value = strtol(text, NULL, 10);
            if (keys[i].sound && (value < 0 || value >= (long)SOUND_ORIGINAL)) value = NO_SOUND;
        }
        if (keys[i].field == WX_POCKETS) guest_item_pockets[id] = (unsigned char)(value < 0 ? 0 : value > 5 ? 5 : value);
        else guest_wx[id * WX_BYTES + (unsigned)keys[i].field] = (unsigned char)(value < 0 ? 0xff : value > 255 ? 255 : value);
        return;
    }
}

static void load_json(void)
{
    char path[HOST_MAX_PATH + 32];
    if (!data_path(path, sizeof path, "weapons.json")) return;
    size_t size = 0;
    char *text = (char *)read_whole(path, 1u << 20, &size);
    if (!text) {
        fprintf(stderr, "Weapons: no %s, added items keep the values of the items they behave like\n", path);
        return;
    }
    const char *p = strstr(text, "\"items\"");
    unsigned int entries = 0;
    int bad = !p;
    if (p) p = strchr(p, '[');
    if (p) ++p; else bad = 1;
    while (!bad) {
        p = skip_space(p);
        if (*p == ',') { ++p; continue; }
        if (*p == ']') break;
        if (*p != '{') { bad = 1; break; }
        /* first pass over the object finds "id", second pass applies the other keys */
        const char *object = p + 1;
        long id = -1;
        for (int pass = 0; pass < 2 && !bad; ++pass) {
            p = object;
            for (;;) {
                p = skip_space(p);
                if (*p == ',') { ++p; continue; }
                if (*p == '}') { ++p; break; }
                char key[32], value[64];
                int is_text;
                p = read_scalar(p, key, sizeof key, &is_text);
                if (!p || !is_text) { bad = 1; break; }
                p = skip_space(p);
                if (*p != ':') { bad = 1; break; }
                p = read_scalar(skip_space(p + 1), value, sizeof value, &is_text);
                if (!p) { bad = 1; break; }
                if (pass == 0) {
                    if (strcmp(key, "id") == 0 && !is_text) id = strtol(value, NULL, 10);
                } else if (id >= 0 && id < (long)ITEM_CAPACITY) {
                    set_value((unsigned)id, key, value, is_text);
                }
            }
        }
        if (id >= 0 && id < (long)ITEM_CAPACITY) ++entries;
    }
    if (bad) fprintf(stderr, "Weapons: %s could not be read to the end\n", path);
    fprintf(stderr, "Weapons: %u item entries, %u sounds (%s)\n", entries, sound_count - SOUND_ORIGINAL, path);
    free(text);
}

static void load_anim(void)
{
    memset(frame_blank, 0x18, sizeof frame_blank);   /* 0x18 is the transparent colour */
    for (unsigned int i = 0; i < WPN_DIRECTIONS * WPN_FRAMES; ++i) guest_wpn_frames[i] = frame_blank;
    char path[HOST_MAX_PATH + 32];
    if (!data_path(path, sizeof path, "weapon-anim.bin")) return;
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "Weapon animations: off, no %s\n", path);
        return;
    }
    unsigned char header[32];
    static unsigned char rows[sizeof guest_wpn_rows];
    int good = fread(header, 1, sizeof header, file) == sizeof header &&
               memcmp(header, "JA1WPN01", 8) == 0 &&
               u32_at(header + 8) == WPN_FIRST_FRAME && u32_at(header + 12) == WPN_FRAMES &&
               u32_at(header + 16) == WPN_DIRECTIONS && u32_at(header + 20) == WPN_FRAME_BYTES &&
               u32_at(header + 24) == WPN_ROWS && u32_at(header + 28) == ANIM_ROW_BYTES &&
               fread(rows, 1, sizeof rows, file) == sizeof rows &&
               fread(frame_pixels, 1, sizeof frame_pixels, file) == sizeof frame_pixels;
    fclose(file);
    if (!good) {
        fprintf(stderr, "Weapon animations: off, %s is not a weapon animation file of this version\n", path);
        return;
    }
    memcpy(guest_wpn_rows, rows, sizeof rows);
    for (unsigned int i = 0; i < WPN_DIRECTIONS * WPN_FRAMES; ++i) guest_wpn_frames[i] = frame_pixels + i * WPN_FRAME_BYTES;
    guest_wpn_anim = 1;
    fprintf(stderr, "Weapon animations: on (%s)\n", path);
}

void HostModsLoadWeapons(void)
{
    host_strcpy(guest_noise_names[10], sizeof guest_noise_names[10], HostText("STR_JAP_TACTICAL_NOISE_CHOPPING", "CHOPPING"));
    host_strcpy(guest_noise_names[11], sizeof guest_noise_names[11], HostText("STR_JAP_TACTICAL_NOISE_WHIRRING", "WHIRRING"));
    host_strcpy(guest_noise_names[12], sizeof guest_noise_names[12], HostText("STR_JAP_TACTICAL_NOISE_CHAINSAW", "CHAINSAW"));
    /* the game's own tables: fire sound and volume of items 0..16 (loc_94DDC; the entries of 15
     * and 16 are what the code read behind the table), shot loudness of the guns (loc_92F00),
     * impact loudness of items 0..32 (loc_92F21), armour of items 45..49 (loc_92F1C, loc_92F12,
     * loc_55500) */
    static const unsigned char fire[17][2] = {
        { 99, 0 }, { 2, 80 }, { 3, 80 }, { 4, 80 }, { 5, 80 }, { 3, 110 }, { 4, 110 }, { 5, 110 }, { 6, 80 },
        { 7, 80 }, { 8, 80 }, { 9, 80 }, { 10, 110 }, { 10, 110 }, { 10, 110 }, { 99, 0 }, { 0, 99 } };
    static const unsigned char shot[15] = { 0, 10, 11, 12, 13, 12, 13, 14, 14, 15, 16, 17, 16, 17, 18 };
    static const unsigned char hit[33] = { 0, 4, 4, 5, 5, 5, 5, 6, 6, 7, 7, 7, 8, 8, 8, 1, 1, 14, 14, 14, 6, 12, 8, 16, 10,
                                           20, 8, 16, 14, 20, 16, 20, 20 };
    static const unsigned char armour[5][3] = { { 10, 50, 20 }, { 15, 40, 30 }, { 20, 30, 40 }, { 30, 20, 60 }, { 10, 50, 20 } };
    for (unsigned int id = 0; id < ITEM_CAPACITY; ++id) {
        unsigned char *wx = guest_wx + id * WX_BYTES;
        memset(wx, 0, WX_BYTES);
        wx[WX_FIRE_SOUND] = id < 17 ? fire[id][0] : NO_SOUND;
        wx[WX_FIRE_VOLUME] = id < 17 ? fire[id][1] : 0;
        wx[WX_SHOT_NOISE] = id < 15 ? shot[id] : 0;
        wx[WX_HIT_NOISE] = id < 33 ? hit[id] : 0xff;
        wx[WX_RELOAD_SOUND] = id < 8 ? 15 : 14;
        wx[WX_SWING_SOUND] = 11;
        wx[WX_THREAT] = 0xff;                   /* the first game's rule, see the top comment */
        wx[WX_HALF_BLADE_WEAR] = id == 16;
        if (id >= 45 && id <= 49) {
            wx[WX_ARMOUR] = armour[id - 45][0];
            wx[WX_ARMOUR_WEAR] = armour[id - 45][1];
            wx[WX_ARMOUR_SHOWN] = armour[id - 45][2];
        }
    }
    /* An added item starts with the record of the item it behaves like; a Deadly Games item keeps
     * the defaults above and takes its own values from weapons.json only. */
    for (unsigned int id = 136; id < ITEM_CAPACITY; ++id)
        if (!guest_dg_item[id] && guest_like[id] < 136) memcpy(guest_wx + id * WX_BYTES, guest_wx + guest_like[id] * WX_BYTES, WX_BYTES);

    const char *data = HostModsDataDir();   /* JA_DATA_DIR or data next to the exe */
    if (!data || host_snprintf(data_folder, sizeof data_folder, "%s" HOST_SEP, data) < 0) return;
    load_json();
    load_anim();
    load_powered_cursor();
    int slot = sound_slot("chp");
    if (slot >= 0) guest_wpn_sounds[0] = (unsigned char)slot;
    slot = sound_slot("br");
    if (slot >= 0) guest_wpn_sounds[1] = (unsigned char)slot;
    if (getenv("JA_TEST_HAND") || getenv("JA_TEST_SLOT") || getenv("JA_WEAPONS_TRACE")) guest_wpn_test = 1;
}

/* ---- called by the game (patch-weapons.ps1), C calling convention ---------------------- */

static int crouched_script(const unsigned char *script)
{
    size_t row = (size_t)(script - guest_anim_scripts) / ANIM_ROW_BYTES;
    if (script < guest_anim_scripts) return 0;
    return row == 5 || (row >= 68 && row < 76);
}

/* A soldier starts the animation state whose script is `row` (already the crouched variant
 * where the crouch patch chose one). Returns the script to play: the Deadly Games one when the
 * item in his hand has its own animation. tiles = the map (8 bytes per tile, byte 5 = who
 * stands there). */
unsigned char *HostWpnRow(unsigned char *soldier, unsigned char *row, const unsigned char *tiles)
{
    if (!guest_wpn_anim || row < guest_anim_scripts) return row;
    size_t offset = (size_t)(row - guest_anim_scripts);
    if (offset % ANIM_ROW_BYTES || offset / ANIM_ROW_BYTES >= 76) return row;
    unsigned int state = (unsigned int)(offset / ANIM_ROW_BYTES);
    const unsigned char *wx = guest_wx + soldier[0] * WX_BYTES;
    if (guest_wpn_test && soldier[0x17a] < 8 && (wx[WX_FIRES] || wx[WX_CUTS]))
        fprintf(stderr, "Weapons: soldier %u item %u starts state row %u (pending %u)\n", soldier[0x17a], soldier[0], state, soldier[0x1be]);
    const unsigned char *now = (const unsigned char *)guest_ptr(*(const uint32_t *)(soldier + 0x90));
    if (guest_wpn_test && soldier[0x17a] == 0) {
        static int told;
        if (!told) {
            told = 1;
            int roofs = 0, first = -1, last = -1;
            for (unsigned int t = 0; t < MAP_TILES; ++t)
                if (tiles[t * 8u + 3u] >= 0x52 && tiles[t * 8u + 3u] <= 0x72) { ++roofs; if (first < 0) first = (int)t; last = (int)t; }
            fprintf(stderr, "Weapons: map has %d roof tiles (%d..%d); soldier 0 stands on tile %u\n", roofs, first, last,
                    soldier[0x112] | ((unsigned)soldier[0x113] << 8));
        }
    }
    if (wx[WX_FIRES] == 1) {
        if (state == 0x1e) return guest_wpn_rows + 0 * ANIM_ROW_BYTES;
        if (state == 0x1e + 42) return guest_wpn_rows + 1 * ANIM_ROW_BYTES;
    } else if (wx[WX_FIRES] == 2) {
        if (state == 0x27) return guest_wpn_rows + (crouched_script(now) ? 3 : 2) * ANIM_ROW_BYTES;
    } else if (wx[WX_CUTS] >= 2) {
        if (state >= 0x22 && state <= 0x25) return guest_wpn_rows + (4 + state - 0x22) * ANIM_ROW_BYTES;
    } else if (wx[WX_CUTS] == 1 && state == 0x24) {
        unsigned int target = soldier[0xdc] | ((unsigned)soldier[0xdd] << 8);
        if (target < MAP_TILES && (tiles[target * 8u + 5u] & 0x7f) >= 0x30) return guest_wpn_rows + 8 * ANIM_ROW_BYTES;
    }
    return row;
}

void HostWpnTrace(const char *what, int a, int b, int c);

/* The native tile has no damage byte. Keep the cut with its sector and original
 * plant, including completed cuts after native sector caches expire. */
enum { VegSectors = 60, VegCleared = 255, VegEntryBytes = 5 };
typedef struct { unsigned char structure, damage; } PlantCut;
static PlantCut plant_cuts[VegSectors][MAP_TILES];
static unsigned sector_cut_count[VegSectors];
GUEST_LABEL(loc_22A039);

/* Native campaign records hold a hinge tile and matching key code. DG can
 * decrement its signed lock strength directly; JA1 must keep the key code
 * intact until the lock breaks. Track only partial damage separately. */
enum { LockSectors = 60, LocksPerSector = 12 };
static uint8_t lock_damage[LockSectors][LocksPerSector];
GUEST_LABEL(loc_22A035);
GUEST_LABEL(loc_222B74);
GUEST_LABEL(loc_100A18);   /* the map: 8 bytes per tile */

/* Closed-door IDs are shared across tilesets. Classify the door artwork first. */
static int wooden_door(unsigned tileset, unsigned tile)
{
    switch (tileset) {
    case 0: case 1: case 3: case 4: case 7: case 8: break;
    default: return 0;
    }
    unsigned structure = G8(GL(loc_100A18) + tile * 8u + 1);
    switch (structure) {
    case 61: case 62: case 67: case 69:
    case 92: case 93: case 98: case 100: return 1;
    default: return 0;
    }
}

void HookBulletDoorLock(HookRegs *r)
{
    HOOK_COUNT();
    /* DG loc_60058, loc_105FA8 and loc_105FBA, for JA1's ten tilesets. */
    static const uint8_t resistance[] = {10, 10, 29, 10, 10, 20, 20, 10, 5, 20};
    unsigned sector = G8(GL(loc_22A039)), tileset = G8(GL(loc_22A035) + 3);
    unsigned tile = (uint16_t)r->edi;
    hook_set_flag(r, HOOK_CF, 0);
    /* Preserve EAX and ECX for the native per-hit check on all other doors
     * and weapons. The class-3 group includes both 12-gauge guns and rifles. */
    const unsigned char *weapon = guest_weapons + 6u * G8(r->esi + 0x1f5);
    unsigned ammo = weapon[1];
    int shotgun = (weapon[0] == 2 || weapon[0] == 3) && ammo == 59;
    int rifle = weapon[0] == 3 && (ammo == 60 || ammo == 61);
    int cumulative = (shotgun || rifle) && sector < LockSectors && tile < MAP_TILES && wooden_door(tileset, tile);
    hook_set_flag(r, HOOK_ZF, !cumulative);
    if (!cumulative) return;
    uint32_t record = GL(loc_222B74) + sector * 0xb1;
    for (unsigned slot = 0; slot < LocksPerSector; ++slot, record += 4) {
        if (G16(record) != tile) continue;
        int code = G16(record + 2);
        if (code < 1 || code > 200) return;
        int padlock = code > 100;
        int strength = padlock ? code - 100 : code;
        /* JA1 has one difficulty value for gunfire, shared by both lock types. */
        if (strength >= 50) return;
        int hit = (int32_t)r->eax - resistance[tileset] * (padlock ? 2 : 1);
        if (hit <= 0) return;
        if (rifle) hit /= 2;
        int total = lock_damage[sector][slot] + hit;
        if (total < strength) {
            lock_damage[sector][slot] = (uint8_t)total;
        } else {
            lock_damage[sector][slot] = 0;
            G16(record + 2) = 0;
            hook_set_flag(r, HOOK_CF, 1);
        }
        return;
    }
}

void HostLockDamageReset(void)
{
    memset(lock_damage, 0, sizeof lock_damage);
}

void HostLockDamageSave(HookRegs *r)
{
    uint8_t block[12 + sizeof lock_damage];
    uint32_t size = sizeof lock_damage;
    for (unsigned i = 0; i < LockSectors; ++i) {
        for (unsigned j = 0; j < LocksPerSector; ++j) {
            if (!lock_damage[i][j]) continue;
            memcpy(block, CampaignLockMark, 8);
            memcpy(block + 8, &size, 4);
            memcpy(block + 12, lock_damage, size);
            HostCampaignWrite(r, block, sizeof block);
            return;
        }
    }
}

int HostLockDamageLoad(HookRegs *r, uint32_t length)
{
    if (length != sizeof lock_damage) return 0;
    uint8_t payload[sizeof lock_damage];
    if (!HostCampaignRead(r, payload, length)) return 0;
    for (unsigned i = 0; i < length; ++i) if (payload[i] >= 100) return 0;
    memcpy(lock_damage, payload, length);
    return 1;
}
/* Hardness of vegetation structures 0x27..0x36 (DG table loc_105634, the row shared by its
 * tilesets 0-13, which include the first game's ten): 0 = soft, 1 = tree. */
static int veg_hardness(unsigned int structure)
{
    static const unsigned char row[16] = { 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0 };
    return structure >= 0x27 && structure <= 0x36 ? row[structure - 0x27] : 2;
}

/* loc_2F2B8 can switch the same fallow tree between structures 0x34..0x36. */
static int same_plant(unsigned saved, unsigned current)
{
    return saved == current || (saved >= 0x34 && saved <= 0x36 && current >= 0x34 && current <= 0x36);
}

static void clear_plant(unsigned char *tiles, unsigned tile)
{
    tiles[tile * 8u + 1] = 0x19;
    if (tile + 56u < MAP_TILES) {
        unsigned char *south = tiles + (tile + 56u) * 8u + 4;
        *south = (unsigned char)((*south & 0x80) | 0x63);
    }
}

static int veg_damage(unsigned char *tiles, const unsigned char *classes, unsigned tile, int damage)
{
    unsigned sector = G8(GL(loc_22A039));
    if (sector >= VegSectors || tile >= MAP_TILES) return 0;
    unsigned char structure = tiles[tile * 8u + 1];
    int hardness = veg_hardness(structure);
    if (classes[structure] != 6 || hardness >= 2 || damage <= 0) return 0;
    PlantCut *cut = &plant_cuts[sector][tile];
    if (!cut->damage) ++sector_cut_count[sector];
    int taken = damage + (same_plant(cut->structure, structure) ? cut->damage : 0);
    cut->structure = structure;
    if (taken < (hardness ? 100 : 50)) {
        cut->damage = (unsigned char)taken;
        return 0;
    }
    cut->damage = VegCleared;
    clear_plant(tiles, tile);
    return 1;
}

int HostWpnHasProjectileAction(unsigned item)
{
    return guest_wx[item * WX_BYTES + WX_FIRES] != 0;
}

void HostWpnVegReset(void)
{
    memset(plant_cuts, 0, sizeof plant_cuts);
    memset(sector_cut_count, 0, sizeof sector_cut_count);
}

void HostWpnVegSave(HookRegs *r)
{
    unsigned count = 0;
    for (unsigned sector = 0; sector < VegSectors; ++sector) count += sector_cut_count[sector];
    if (!count) return;
    uint32_t length = count * VegEntryBytes;
    unsigned char *block = malloc(12u + length);
    if (!block) return;
    memcpy(block, CampaignVegMark, 8);
    memcpy(block + 8, &length, 4);
    unsigned char *out = block + 12;
    for (unsigned sector = 0; sector < VegSectors; ++sector) {
        if (!sector_cut_count[sector]) continue;
        for (unsigned tile = 0; tile < MAP_TILES; ++tile) {
            PlantCut cut = plant_cuts[sector][tile];
            if (!cut.damage) continue;
            *out++ = (unsigned char)sector;
            *out++ = (unsigned char)tile;
            *out++ = (unsigned char)(tile >> 8);
            *out++ = cut.structure;
            *out++ = cut.damage;
        }
    }
    HostCampaignWrite(r, block, 12u + length);
    free(block);
}

void HostWpnVegLoad(HookRegs *r, uint32_t length)
{
    if (!length || length > VegSectors * MAP_TILES * VegEntryBytes || length % VegEntryBytes) return;
    unsigned char *bytes = malloc(length);
    if (!bytes) return;
    if (HostCampaignRead(r, bytes, length)) {
        int previous = -1;
        for (unsigned pos = 0; pos < length; pos += VegEntryBytes) {
            const unsigned char *entry = bytes + pos;
            unsigned tile = entry[1] | (unsigned)entry[2] << 8;
            int key = entry[0] * MAP_TILES + (int)tile;
            int hardness = veg_hardness(entry[3]);
            if (entry[0] >= VegSectors || tile >= MAP_TILES || key <= previous || hardness >= 2 ||
                !entry[4] || (entry[4] != VegCleared && entry[4] >= (hardness ? 100 : 50))) {
                free(bytes);
                return;
            }
            previous = key;
        }
        for (unsigned pos = 0; pos < length; pos += VegEntryBytes) {
            const unsigned char *entry = bytes + pos;
            unsigned tile = entry[1] | (unsigned)entry[2] << 8;
            plant_cuts[entry[0]][tile] = (PlantCut){entry[3], entry[4]};
            ++sector_cut_count[entry[0]];
        }
    }
    free(bytes);
}

/* A grenade-size explosion on a plant (DG loc_438BB): 25 points. */
int HostWpnVegBlast(unsigned int tile, unsigned char *tiles, const unsigned char *classes)
{
    if (tile >= MAP_TILES || classes[tiles[tile * 8u + 1u]] != 6 || veg_hardness(tiles[tile * 8u + 1u]) >= 2) return 0;
    int gone = veg_damage(tiles, classes, tile, 25);
    HostWpnTrace("explosion on vegetation: tile, gone, damage", (int)tile, gone, 25);
    return gone;
}

/* May the item cut what stands on the tile (nobody is there)? DG loc_64021: machete and
 * trimmer soft vegetation, chain saw also trees. */
int HostWpnCanCut(unsigned int item, unsigned int tile, const unsigned char *tiles, const unsigned char *classes)
{
    unsigned int cuts = guest_wx[(item & 0xffu) * WX_BYTES + WX_CUTS];
    if (!cuts || tile >= MAP_TILES) return 0;
    unsigned int structure = tiles[tile * 8u + 1u];
    if (classes[structure] != 6) return 0;
    return veg_hardness(structure) < (cuts == 3 ? 2 : 1);
}

/* A blade attack lands on a tile without a person (DG loc_43DFB). Returns bits: 1 = play the
 * breaking sound, 2 = the plant is gone, 4 = make the machete's chopping noise. */
int HostWpnCut(unsigned char *soldier, unsigned char *tiles, const unsigned char *classes)
{
    unsigned int cuts = guest_wx[soldier[0] * WX_BYTES + WX_CUTS];
    unsigned int tile = soldier[0xdc] | ((unsigned)soldier[0xdd] << 8);
    if (!cuts || tile >= MAP_TILES || classes[tiles[tile * 8u + 1u]] != 6) return 0;
    int hardness = veg_hardness(tiles[tile * 8u + 1u]);
    int aim = (signed char)soldier[0x1fd], dexterity = (signed char)soldier[0x18c], health = (signed char)soldier[0x183];
    if (dexterity <= 0) dexterity = 1;
    int damage, result = 1;
    if (cuts == 1) {
        if (hardness >= 1) return 0;
        damage = rand() % 5 + dexterity / 10 + health / 10 + aim;
        result |= 4;
    } else if (cuts == 2) {
        if (hardness >= 1) return 0;
        damage = rand() % 10 + 10 + dexterity / 10 + 2 * aim;
    } else {
        if (hardness >= 2) return 0;
        damage = rand() % 20 + 30 + 3 * aim;
    }
    if (guest_wpn_test && getenv("JA_TEST_CUT")) damage = atoi(getenv("JA_TEST_CUT"));   /* test aid */
    if (veg_damage(tiles, classes, tile, damage)) result |= 2;
    HostWpnTrace("cut: tile, damage, result", (int)tile, damage, result);
    return result;
}

/* An explosion on a roof (DG loc_1CCAC, loc_19310): the roof piece is removed. Returns bits:
 * 1 = the game has to recompute the tile, 2 = a roof was damaged. overlay_class = the game's
 * class per roof/overlay number, pass = its word per tile. */
int HostWpnRoofHit(unsigned int tile, unsigned char *tiles, const unsigned char *overlay_class, const unsigned short *pass)
{
    if (tile < 56u || tile + 56u >= MAP_TILES) return 0;
    unsigned char *p = tiles + tile * 8u, *north = p - 56 * 8, *south = p + 56 * 8;
    int result = 0;
    unsigned int class = overlay_class[p[3]];
    if (class >= 0x12) {
        unsigned int low = 0, base = 0, add = 0;
        if (class == 0x12) { low = 0x53; base = 0x52; add = 9; }
        else if (class == 0x13) { low = 0x5e; base = 0x5d; add = 0x14; }
        else if (class == 0x14) { low = 0x69; base = 0x68; add = 0x1f; }
        result = 2;
        if (p[3] == 0x73) {
            p[3] = 0;
            if (pass[tile] == 0x4b1) result |= 1;
        }
        if (low) {      /* the same steps as the game's own roof removal (loc_14C92), three roof materials */
            unsigned int edge = p[2];
            if (north[3] <= low) north[3] = 0;
            if ((edge == 0x49 || edge == 0x4a || edge == 0x4c) && south[3] >= base) {
                if (p[3] > low + 1) p[3] = (unsigned char)(edge == 0x4c ? low : edge + add);
            } else {
                p[3] = 0;
            }
        }
    }
    if (p[1] == 0x57) {
        unsigned int x = north[3];
        if (x == 0x53 || x == 0x5e || x == 0x69) north[3] = 0;
    }
    HostWpnTrace("roof hit: tile, result, roof byte now", (int)tile, result, p[3]);
    return result;
}

/* ---- test aids --------------------------------------------------------------------------
 * JA_TEST_HAND="soldier:item:count:condition[:attached item:attached count:attached condition];..."
 * puts an item into a soldier's hand the first time that soldier is animated after the
 * variable was read (soldier numbers 0..7 are the player's team in order).
 * JA_WEAPONS_TRACE=1 writes every sound the game starts to the log. */
void HostWpnTestSoldier(unsigned char *soldier)
{
    static int parsed;
    static struct { int soldier, done; unsigned char record[6]; } gifts[16];
    static int count;
    if (!parsed) {
        parsed = 1;
        const char *p = getenv("JA_TEST_HAND");
        while (p && *p && count < 16) {
            int values[7] = { 0, 0, 1, 100, 0, 0, 0 }, n = 0;
            while (n < 7) {
                values[n++] = atoi(p);
                while (*p && *p != ':' && *p != ';') ++p;
                if (*p != ':') break;
                ++p;
            }
            gifts[count].soldier = values[0];
            for (int i = 0; i < 6; ++i) gifts[count].record[i] = (unsigned char)values[i + 1];
            ++count;
            if (*p == ';') ++p;
        }
    }
    /* JA_TEST_SLOT="soldier:offset of the item place in the soldier record:item[:units];..." (chest 60,
     * vest 72, pockets 84, 96, ...); units default to 1, pieces of a stack get condition 100 */
    static int slots_done;
    if (!slots_done && soldier[0x17a] == 0) {
        slots_done = 1;
        for (const char *p = getenv("JA_TEST_SLOT"); p && *p;) {
            int who = atoi(p), offset = 0, item = 0, units = 1;
            const char *q = strchr(p, ':'), *end = strchr(p, ';');
            if (q) { offset = atoi(q + 1); q = strchr(q + 1, ':'); }
            if (q) { item = atoi(q + 1); q = strchr(q + 1, ':'); }
            if (q && (!end || q < end)) units = atoi(q + 1);
            if (who == 0 && offset > 0 && offset + 12 <= 0x90) {
                memset(soldier + offset, 0, 12);
                soldier[offset] = (unsigned char)item;
                soldier[offset + 1] = (unsigned char)units;
                soldier[offset + 2] = 100;
                for (int piece = 2; piece <= units && piece <= 5; ++piece) soldier[offset + 6 + piece] = 100;
            }
            p = strchr(p, ';');
            if (p) ++p;
        }
    }
    for (int i = 0; i < count; ++i) {
        if (gifts[i].done || soldier[0x17a] != gifts[i].soldier) continue;
        gifts[i].done = 1;
        memcpy(soldier, gifts[i].record, 6);
        fprintf(stderr, "Test: soldier %d holds item %u (count %u, condition %u, attached %u)\n", gifts[i].soldier,
                gifts[i].record[0], gifts[i].record[1], gifts[i].record[2], gifts[i].record[3]);
    }
}

void HostWpnTraceSound(unsigned int slot, int volume)
{
    static int on = -1;
    if (on < 0) on = getenv("JA_WEAPONS_TRACE") != NULL;
    if (!on) return;
    fprintf(stderr, "Sound %u%s%s volume %d\n", slot, slot >= SOUND_ORIGINAL && slot < sound_count ? " " : "",
            slot >= SOUND_ORIGINAL && slot < sound_count ? sound_names[slot] : "", volume);
}

void HostWpnTrace(const char *what, int a, int b, int c)
{
    static int on = -1;
    if (on < 0) on = getenv("JA_WEAPONS_TRACE") != NULL;
    if (on) fprintf(stderr, "Weapons: %s %d %d %d\n", what, a, b, c);
}

/* ---- the hooks (patch-weapons.ps1) -------------------------------------------------------------
 *
 * Each place in the listing is one HOST_HOOK line, sometimes followed by the conditional jump the
 * former macro made (named at each hook). The hooks are translated line by line from those macros
 * (DG loc_ numbers are Deadly Games functions the behaviour comes from). Where the listing reads
 * flags after the hook line, the hook leaves the flags of the compare the macro ended with
 * (host-hook-flags.h); where the decision jump needs a flag the macro did not leave, and the
 * listing on that path sets its own flags first, the hook sets that flag (noted there). The game
 * routines run through host_guest_call with the registers the macro gave them; afterwards the
 * registers the macro did not restore are those the routine returned with. */


GUEST_LABEL(loc_108158);   /* class per structure number */
GUEST_LABEL(loc_108258);   /* word per tile (passability) */
GUEST_LABEL(loc_109AD8);   /* class per roof/overlay number */
GUEST_LABEL(loc_284E58);   /* noise: loudness factor per terrain */
GUEST_LABEL(loc_5AB78);    /* explosion kind of an item */
GUEST_LABEL(loc_27D24);    /* show a message */
GUEST_LABEL(loc_23944);    /* who/what is on a tile */
GUEST_LABEL(loc_23530);    /* terrain of a tile */
GUEST_LABEL(loc_727D0);    /* make a noise */
GUEST_LABEL(loc_2BE54);    /* recompute a tile */
GUEST_LABEL(loc_5CB34);    /* play a sound */

extern unsigned char guest_items[];                          /* host-mods-data.c: 12 bytes per item */
void HostCrouchFrame(HookRegs *r);                           /* host-mods-crouch.c */

/* byte `field` of the guest_wx record at "shl reg, 4" offset o (the macros index with the whole
 * register, so does this) */
static uint8_t wx_at(uint32_t o, unsigned field)
{
    return G8(guest_addr(guest_wx) + o + field);
}
#define WXO(item) ((uint32_t)(item) << 4)
#define WPN_ROW_ADDR(n) (guest_addr(guest_wpn_rows) + (uint32_t)(n) * ANIM_ROW_BYTES)

static void wpn_call(HookRegs *g, uint32_t routine)
{
    host_guest_call(g, routine, 0, NULL);
}

/* The camera action plays its shutter only after the native exposure check. */
void HookWpnCameraSound(HookRegs *r)
{
    int slot = sound_slot("cam");
    if (slot >= 0) r->eax = (uint32_t)slot;
}

unsigned char guest_turn_sound_owner; /* Last ordinary AI team announced in this sweep. */

/* DG tactical effect 47 (FX/OVER, TM2.8), played once through JA's digital FX channels. */
const char *HostSettingText(const char *key); /* host-mods-options.c */

void HookTurnSound(HookRegs *r)
{
    int slot = sound_slot("turn-change");
    if (slot < 0) return;
    HookRegs g = *r;
    g.eax = (uint32_t)slot;
    g.edx = 11025;
    const char *quiet = HostSettingText("quietTurnSound");
    g.ebx = quiet && (!strcmp(quiet, "true") || !strcmp(quiet, "1")) ? 30 : 70;
    g.ecx = 1;
    wpn_call(&g, GL(loc_5CB34));
}

/* the soldier's script pointer minus the address of the launcher row (below 2 * 80: one of the
 * two launcher scripts) */
static uint32_t launcher_offset(uint32_t soldier)
{
    return G32(soldier + 0x90) - WPN_ROW_ADDR(0);
}

/* Shot (loc_58DE4), eax = weapon in use: CF = 1 when it has a fire sound to play at the shot (jae
 * skips the sound). A mortar plays its sound from its animation script (command 437). */
void HookWpnFireGate(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t o = WXO(r->eax);
    if (wx_at(o, WX_FIRES) == 2) {
        hook_flags_cmp(r, 2, 2, 8);   /* and clc: CF is already 0 */
        return;
    }
    hook_flags_cmp(r, wx_at(o, WX_FIRE_SOUND), 0x63, 8);
}

/* Impact noise (loc_5713C), esi = soldier, eax = weapon in use: eax becomes the item in flight
 * when the weapon is a launcher or mortar. */
void HookWpnProj(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t fires = wx_at(WXO(r->eax), WX_FIRES);
    hook_flags_cmp(r, fires, 0, 8);
    if (fires) r->eax = guest_wpn_pending[G8(r->esi + 0x17a) * 2u];
}

/* A dud (DG loc_5F878), bl = weapon in use of soldier esi: bl becomes the item in flight. */
void HookWpnProjB(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t item = r->ebx & 0xffu;
    uint8_t fires = wx_at(WXO(item), WX_FIRES);
    hook_flags_cmp(r, fires, 0, 8);
    if (fires) item = guest_wpn_pending[G8(r->esi + 0x17a) * 2u];
    r->ebx = (r->ebx & ~0xffu) | (item & 0xffu);
}

/* al = explosion kind of the attack with the item in the soldier's hand; for a launcher or mortar
 * the kind of the item attached to it (DG loc_65484). ecx is kept. */
static void wpn_kind(HookRegs *r, uint32_t soldier)
{
    uint32_t ecx = r->ecx;
    uint32_t item = G8(soldier), o = WXO(item);
    uint8_t fires = wx_at(o, WX_FIRES);
    hook_flags_cmp(r, fires, 0, 8);
    if (fires) {
        item = G8(soldier + 3);
        o = WXO(item);
    }
    uint8_t kind = wx_at(o, WX_EXPLOSION);
    hook_flags_cmp(r, kind, 0, 8);
    if (kind) {
        r->eax = kind;
        return;
    }
    HookRegs g = *r;
    g.eax = item;
    g.ecx = o;
    wpn_call(&g, GL(loc_5AB78));
    *r = g;
    r->ecx = ecx;
}

void HookWpnKindEsi(HookRegs *r)   /* loc_5AC9F */
{
    HOOK_COUNT();
    wpn_kind(r, r->esi);
}

void HookWpnKindEdx(HookRegs *r)   /* loc_5ABCC */
{
    HOOK_COUNT();
    wpn_kind(r, r->edx);
}

/* After the shot (DG loc_62424), eax = use type of the hand item of soldier esi: ZF = 1 when it
 * is handled as a throw (a throw, or a launcher). */
void HookWpnIsThrow(HookRegs *r)
{
    HOOK_COUNT();
    if (r->eax == 0x95u) {
        hook_flags_cmp(r, r->eax, 0x95u, 32);
        return;
    }
    hook_flags_cmp(r, wx_at(WXO(G8(r->esi)), WX_FIRES), 1, 8);
}

/* After the shot: ebx = hand item, esi = soldier, eax = twice the units of the item. "Greater"
 * afterwards (jg) = no wear roll. Launcher and mortar: roll random(2) (eax = 2), and only above
 * condition 1. Other weapons: the game's ITEMCMP ebx, 0xe (patch-items.ps1). */
void HookWpnWear(HookRegs *r)
{
    HOOK_COUNT();
    if (wx_at(WXO(r->ebx), WX_FIRES)) {
        r->eax = 2;
        hook_flags_cmp(r, 2, GS8(r->esi + 2) > 1 ? 2 : 1, 32);
        return;
    }
    uint32_t value = r->ebx;
    if (value >= 0x88u && value <= 0xffu) value = guest_like[value];
    hook_flags_cmp(r, value, 0xe, 32);
}

/* Enemy rating of a soldier (loc_6F8DC), edi = soldier, dl = his hand item, esi = the rating so
 * far. The item's own "threat" is added and ZF = 1 (jz loc_6F9E7); 0xFF = the first game's rule
 * by item number follows (ZF = 0). Deadly Games adds the word at +6 of every item's weapon
 * record instead (DG loc_983C8). */
void HookWpnThreat(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t item = r->edx & 0xffu, threat = wx_at(WXO(item), WX_THREAT);
    if (guest_wpn_test) HostWpnTrace("threat: item, own value (255 = by number), rating before", (int)item, (int)threat, (int)r->esi);
    if (threat == 0xffu) {
        hook_set_flag(r, HOOK_ZF, 0);
        return;
    }
    r->esi += threat;
    hook_set_flag(r, HOOK_ZF, 1);
}

/* Blade wear on a hit (before loc_35499), eax = the blade, esi = its record, bl = the condition it
 * loses. ZF = 0 halves the loss (the first game: the combat knife; Deadly Games: the combat knife
 * and the machete, DG loc_43CA2); ZF = 1 (jz loc_35499) keeps it. */
void HookWpnBladeWear(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t item = r->eax & 0xffu, half = wx_at(WXO(item), WX_HALF_BLADE_WEAR);
    if (guest_wpn_test) HostWpnTrace("blade wear: item, halved, loss before halving", (int)item, (int)half, (int)(r->ebx & 0xffu));
    hook_set_flag(r, HOOK_ZF, half ? 0 : 1);
}

/* After the shot (loc_59273), esi = soldier who just fired. Launcher or mortar: the attached item
 * is in flight now and leaves the weapon; ZF = 0 (jnz loc_592A8, past the game's count). */
void HookWpnLaunched(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t s = r->esi;
    uint8_t fires = wx_at(WXO(G8(s)), WX_FIRES);
    hook_flags_cmp(r, fires, 0, 8);
    if (!fires) return;
    G8(s + 0x1e4) = G8(s + 5);
    guest_wpn_pending[G8(s + 0x17a) * 2u] = G8(s + 3);
    G8(s + 3) = 0;
    G8(s + 4) = 0;
    G8(s + 5) = 0;
}

/* "Can this soldier attack" (loc_58544 in loc_584A0, ebx = soldier): not with an empty launcher
 * or mortar (DG loc_616BD): eax = -6 and ZF = 0 (the macro WPNCANATTACK then returns). On that path
 * the former macro left ZF = 1 from its compare; at the return nobody reads it. (In the full build
 * patch-enemy-launcher-ammo.ps1 replaces this place, so the hook is not assembled there.) */
void HookWpnCanAttack(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t fires = wx_at(WXO(G8(r->ebx)), WX_FIRES);
    hook_flags_cmp(r, fires, 0, 8);
    if (!fires) return;
    hook_flags_cmp(r, G8(r->ebx + 3), 0, 8);
    if (G8(r->ebx + 3)) {
        hook_set_flag(r, HOOK_ZF, 1);   /* go on: the listing sets its own flags next */
        return;
    }
    r->eax = 0xfffffffau;
    hook_set_flag(r, HOOK_ZF, 0);
}

/* Click on a target (loc_1DE9D) and the throw branch of "use item" (loc_5A563), esi = soldier:
 * "Weapon not loaded!" when his launcher or mortar is empty (DG loc_27063, loc_64CBE); ZF = 0
 * then (jnz to the place the macro left through). On the other path ZF = 1; the listing compares
 * next. */
void HookWpnSayLoaded(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t fires = wx_at(WXO(G8(r->esi)), WX_FIRES);
    hook_flags_cmp(r, fires, 0, 8);
    if (!fires) return;
    hook_flags_cmp(r, G8(r->esi + 3), 0, 8);
    if (G8(r->esi + 3)) {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    HookRegs g = *r;
    g.eax = guest_addr(HostText("STR_JAP_TACTICAL_WPN_NOT_LOADED", "Weapon not loaded!"));
    wpn_call(&g, GL(loc_27D24));
    *r = g;
    hook_set_flag(r, HOOK_ZF, 0);
}

/* Cursor (loc_1C410 in loc_1C39C), dl = hand item of the soldier remembered in guest_wpn_scratch:
 * the "cannot" cursor while nothing is loaded (DG loc_2484C): ZF = 1 (jz loc_1C42C, with the flags
 * of the compare). Otherwise ZF = 0; the listing goes on with xor. */
void HookWpnCursor(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = WXO(r->edx & 0xffu);
    uint8_t fires = wx_at(r->eax, WX_FIRES);
    if (fires) {
        r->eax = (uint32_t)guest_wpn_scratch[0];
        hook_flags_cmp(r, G8(r->eax + 3), 0, 8);
        if (!G8(r->eax + 3)) return;
    }
    hook_set_flag(r, HOOK_ZF, 0);
}

GUEST_LABEL(loc_284F11);  /* selected soldier slot */
GUEST_LABEL(loc_100958);  /* soldier addresses by slot */

/* These native player action sites share the stab handling with powered tools.
 * The actual item class remains 144, so enemy melee selection still only sees class 150. */
void HookWpnPoweredAsStab(HookRegs *r)
{
    if ((r->eax & 0xffu) == PoweredToolUse) r->eax = (r->eax & ~0xffu) | StabUse;
}

/* The readied blade cursor keeps its existing input behavior. Substitute DG artwork for
 * its normal, dark and on-target frames if the selected soldier is using a powered tool. */
void HookWpnDrawPoweredCursor(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, 0);
    if (!powered_cursor_loaded) return;
    unsigned frame;
    switch (r->edx) {
    case BladeCursor: frame = 0; break;
    case BladeCursorDark: frame = 1; break;
    case BladeCursorTarget: frame = 2; break;
    default: return;
    }
    unsigned slot = G8(GL(loc_284F11));
    if (slot >= 64) return;
    uint32_t soldier = G32(GL(loc_100958) + slot * 4u);
    if (!soldier || guest_items[G8(soldier) * 12u] != PoweredToolUse) return;
    if (r->ebx != HostZoomPictureStride) return;

    unsigned char *picture = guest_ptr(r->eax);
    int left = (int32_t)r->ecx;
    int top = (int32_t)HOOK_STACK(r, 0);
    for (int y = 0; y < PoweredCursorSide; ++y) {
        int row = top + y;
        if (row < 0 || row >= HostZoomPictureRows) continue;
        for (int x = 0; x < PoweredCursorSide; ++x) {
            int column = left + x;
            unsigned color = powered_cursor[frame][y * PoweredCursorSide + x];
            if (color && column >= 0 && column < HostZoomPictureStride)
                picture[row * HostZoomPictureStride + column] = (unsigned char)(color - 1);
        }
    }
    hook_set_flag(r, HOOK_CF, 1);
}

/* Cursor range (DG loc_27876): edx = longest distance, eax = distance. "Less" afterwards (jge
 * not taken) = out of range, also when closer than the item's shortest distance (WPNMINSAVE). */
void HookWpnRangeCmp(HookRegs *r)
{
    HOOK_COUNT();
    if ((int32_t)r->edx < (int32_t)r->eax) {
        hook_flags_cmp(r, r->edx, r->eax, 32);
        return;
    }
    hook_flags_cmp(r, r->eax, (uint32_t)guest_wpn_scratch[1], 32);
}

/* Line-of-fire test (loc_58274), edx = item: the launcher aims at the ground under the target (DG
 * loc_61379): eax = 0x3e9, edx = 0 for a launcher, else 0xfa0. */
void HookWpnLofHeight(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t fires = wx_at(WXO(r->edx), WX_FIRES);
    hook_flags_cmp(r, fires, 1, 8);
    r->eax = 0x3e9;
    r->edx = 0xfa0;
    if (fires == 1) {
        r->edx = 0;
        hook_flags_test(r, 0, 32);
    }
}

/* Shot at a person (loc_596DC area), esi = soldier: a launcher aims low (DG loc_62EE4): target
 * height 0 and ZF = 1 (jz loc_5979B). eax = item * 16 on both paths, as the macro left it. */
void HookWpnAimLow(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = WXO(G8(r->esi));
    uint8_t fires = wx_at(r->eax, WX_FIRES);
    hook_flags_cmp(r, fires, 1, 8);
    if (fires == 1) G16(r->esi + 0xe2) = 0;
}

/* Projectile picture (loc_57E..), cl = explosion kind, esi = soldier: ZF = 1 (jz) = draw it like
 * a bullet: no explosion, or a launcher's grenade (DG loc_60EDC). */
void HookWpnSprite(HookRegs *r)
{
    HOOK_COUNT();
    if (!(r->ecx & 0xffu)) {
        hook_flags_test(r, 0, 8);
        return;
    }
    hook_flags_cmp(r, wx_at(WXO(G8(r->esi + 0x1f5)), WX_FIRES), 1, 8);
}

/* Throw range (loc_58AB8, eax = soldier, edx = item, ebx and ecx on the stack): a mortar's range
 * is the item's range without the thrower's strength and health (DG loc_61C48): eax = range * 15,
 * ZF = 1 (the listing then pops ebx, ecx and returns). ecx = item * 16 on both paths. */
void HookWpnFlatRange(HookRegs *r)
{
    HOOK_COUNT();
    r->ecx = WXO(r->edx);
    uint8_t fires = wx_at(r->ecx, WX_FIRES);
    hook_flags_cmp(r, fires, 2, 8);
    if (fires != 2) return;
    r->ebx = r->edx * 3u;
    r->eax = (uint32_t)guest_items[r->ebx * 4u + 9u] * 15u;
}

/* Throw action points (loc_58B43): esi = (dexterity/2 + 50) * 20/10 -> * 13/10 for a mortar (DG
 * loc_61CA8); guest_wpn_scratch[2] = "fires" of the item (WPNAPSAVE). */
void HookWpnMortarAp(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, (uint32_t)guest_wpn_scratch[2], 2, 32);
    if ((uint32_t)guest_wpn_scratch[2] != 2) return;
    r->esi = (uint32_t)((int32_t)(r->esi * 13u) / 20);
}

/* Throw chance (loc_58BB0, edi = thrower, esi = chance so far): mortar base chance (DG
 * loc_5F170). eax and edx as the macro left them. */
void HookWpnMortarBase(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = WXO(G8(r->edi));
    uint8_t fires = wx_at(r->eax, WX_FIRES);
    hook_flags_cmp(r, fires, 2, 8);
    if (fires != 2) return;
    uint32_t e = r->edi;
    int32_t sum = GS8(e + 0x18c) + GS8(e + 0x191) + GS8(e + 0x18d) + (int32_t)((uint32_t)GS8(e + 0x192) * 10u);
    uint32_t edx = sum < 0 ? 3u : 0u;   /* cdq, and edx, 3 */
    sum = (int32_t)((uint32_t)sum + edx);
    sum >>= 2;                          /* sar eax, 2 */
    r->edx = edx;
    r->eax = (uint32_t)sum;
    r->esi = (uint32_t)sum;
}

/* Throw chance at loc_58C6C (ecx = distance): a mortar cannot hit below 150 (the routine returns
 * 0: CF = 1, jb loc_58DDC, its own end, with esi = 0, so eax = 0 as the macro returned) and loses
 * (distance - 150) / 5 above (CF = 0, ZF = 0, ja loc_58CDF). Other items: ZF = 1, CF = 0, the
 * listing goes on. The listing sets its own flags on each of the three paths. */
void HookWpnMortarDist(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = WXO(G8(r->edi));
    if (wx_at(r->eax, WX_FIRES) != 2) {
        hook_set_flag(r, HOOK_ZF, 1);
        hook_set_flag(r, HOOK_CF, 0);
        return;
    }
    hook_flags_cmp(r, r->ecx, 0x96, 32);
    if ((int32_t)r->ecx < 0x96) {
        r->eax = 0;
        r->esi = 0;
        hook_set_flag(r, HOOK_CF, 1);
        return;
    }
    if (r->ecx != 0x96u) {
        int32_t over = (int32_t)(r->ecx - 0x96u);
        r->eax = (uint32_t)(over / 5);
        r->edx = (uint32_t)(over % 5);
        r->esi -= r->eax;
    }
    hook_set_flag(r, HOOK_CF, 0);
    hook_set_flag(r, HOOK_ZF, 0);
}

/* Throw chance, edi = thrower: for a mortar the injury (cl) and the low-stat penalty (eax) count
 * half. */
void HookWpnMortarHalfCl(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t fires = wx_at(WXO(G8(r->edi)), WX_FIRES);
    hook_flags_cmp(r, fires, 2, 8);
    if (fires == 2) r->ecx = (r->ecx & ~0xffu) | ((r->ecx & 0xffu) >> 1);
}

void HookWpnMortarHalfEax(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t fires = wx_at(WXO(G8(r->edi)), WX_FIRES);
    hook_flags_cmp(r, fires, 2, 8);
    if (fires == 2) r->eax >>= 1;
}

/* Throw chance (loc_58DC6), esi = chance: a mortar's chance is scaled by its condition. */
void HookWpnMortarCond(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_test(r, r->esi, 32);
    if ((int32_t)r->esi <= 0) return;
    uint8_t fires = wx_at(WXO(G8(r->edi)), WX_FIRES);
    hook_flags_cmp(r, fires, 2, 8);
    if (fires != 2) return;
    r->esi = (uint32_t)((int32_t)((uint32_t)(int32_t)GS8(r->edi + 2) * r->esi) / 100);
}

/* Throw (loc_594D7 in loc_59364): bx = longest distance, word [esp+4] = distance, byte [esp+8] =
 * item. "Less" afterwards (jge loc_5956C not taken) = move the target to distance bx. A mortar's
 * shell cannot land nearer than 150 or farther than its range (DG loc_62D63). */
void HookWpnThrowClamp(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t sp = HOOK_ESP(r);
    uint32_t item = G8(sp + 8);
    uint32_t distance = G16(sp + 4);
    if (wx_at(WXO(item), WX_FIRES) != 2) {
        hook_flags_cmp(r, r->ebx, distance, 16);
        return;
    }
    r->ebx = (uint32_t)guest_items[item * 3u * 4u + 9u] * 15u;
    hook_flags_cmp(r, r->ebx, distance, 16);
    if ((int16_t)r->ebx < (int16_t)distance) return;
    hook_flags_cmp(r, distance, 0x96, 16);
    if ((int16_t)distance >= 0x96) return;
    r->ebx = 0x96;
}

/* Throw: the mortar shell flies at 4 steps per tick (DG loc_61D8C); esi = soldier. The listing
 * keeps the macro name WPNSTEPS (patch-bullets.ps1 anchors on it). */
void HookWpnSteps(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t fires = wx_at(WXO(G8(r->esi + 0x1f5)), WX_FIRES);
    hook_flags_cmp(r, fires, 2, 8);
    if (fires == 2) G8(r->esi + 0x1cb) = 4;
}

/* Soldier drawing: eax = frame number within a direction, ebx = direction * 182 * 4; ebx becomes
 * the address of the pixels. Frames 196-227 come from guest_wpn_frames (eax = direction * 32 +
 * frame - 196), the others as the crouch patch draws them. */
void HookWpnFrame(HookRegs *r)
{
    HOOK_COUNT();
    if (r->eax < WPN_FIRST_FRAME) {
        HostCrouchFrame(r);
        return;
    }
    uint32_t frame = r->eax - WPN_FIRST_FRAME;
    uint32_t direction = (r->ebx / 0x2d8u) & 7u;
    r->eax = (direction << 5) + frame;
    /* a frame number past 227 only comes from a damaged script file: draw nothing */
    r->ebx = guest_addr(frame < WPN_FRAMES ? guest_wpn_frames[r->eax] : frame_blank);
}

/* Script row of a state being started: the Deadly Games script where the item has one
 * (HostWpnRow). After HookCrouchRow / HookCrouchRowQueued. */
void HookWpnRow(HookRegs *r)   /* esi = soldier, edx = row */
{
    HOOK_COUNT();
    if (!guest_wpn_anim) return;
    r->edx = guest_addr(HostWpnRow(guest_ptr(r->esi), guest_ptr(r->edx), guest_ptr(GL(loc_100A18))));
}

void HookWpnRowQueued(HookRegs *r)   /* ecx = soldier, esi = row */
{
    HOOK_COUNT();
    if (!guest_wpn_anim) return;
    r->esi = guest_addr(HostWpnRow(guest_ptr(r->ecx), guest_ptr(r->esi), guest_ptr(GL(loc_100A18))));
}

/* "Below" afterwards (CF) = soldier esi plays one of the two launcher scripts: the idle request at
 * the end of the launcher script (jb loc_1818F, it lowered the weapon itself) and the attack start
 * (jb loc_5AF9C: the launcher keeps its script). */
void HookWpnLauncherScript(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, launcher_offset(r->esi), 2u * ANIM_ROW_BYTES, 32);
}

/* Attack start (loc_5AD97): the launcher script counts as aimed (eax = 1; DG loc_657A8). */
void HookWpnAimed(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t offset = launcher_offset(r->esi);
    hook_flags_cmp(r, offset, 2u * ANIM_ROW_BYTES, 32);
    if (offset < 2u * ANIM_ROW_BYTES) r->eax = 1;
}

/* Fire command (loc_1915B): outside the launcher script it fires only a started attack (soldier
 * byte 0x1be = 2); ZF = 0 = not now (jnz loc_1927A). In the launcher script ZF = 1 (the listing
 * calls the shot next, no flag is read). */
void HookWpnFireGuard(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t offset = launcher_offset(r->esi);
    hook_flags_cmp(r, offset, 2u * ANIM_ROW_BYTES, 32);
    if (offset < 2u * ANIM_ROW_BYTES) {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    hook_flags_cmp(r, G8(r->esi + 0x1be), 2, 8);
}

/* Finishing a projectile after its target's hit reaction can overlap the
 * shooter's next attack. The target tile already belongs to that new order
 * once its attack is queued (1) or started (2). */
void HookWpnFinishProjectile(HookRegs *r)
{
    unsigned attack = G8(r->eax + 0x1be);
    if (attack != 1 && attack != 2)
        G16(r->eax + 0xdc) = 0xc41;
}

/* Script stepper, ax = command word of soldier esi: command 437 (mortar sound, DG loc_1EB8A) and
 * 493 in the machete chop script (chop sound, DG loc_1F668) play their sound; ZF = 0 then (jnz
 * loc_1927A, the next command). Other commands: ZF = 1, the listing compares next. */
void HookWpnCmd(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t command = r->eax & 0xffffu, s = r->esi;
    uint32_t sound, volume;
    if (command == 0x1b5u) {
        hook_flags_cmp(r, G8(s + 0x9c), 0, 8);
        if (GS8(s + 0x9c) <= 0) goto next;
        uint32_t o = WXO(G8(s));
        volume = (uint32_t)(int32_t)(int8_t)wx_at(o, WX_FIRE_VOLUME);
        sound = wx_at(o, WX_FIRE_SOUND);
    } else if (command == 0x1edu) {
        uint32_t offset = G32(s + 0x90) - WPN_ROW_ADDR(8);
        hook_flags_cmp(r, offset, ANIM_ROW_BYTES, 32);
        if (offset >= ANIM_ROW_BYTES) goto plain;
        hook_flags_cmp(r, G8(s + 0x9c), 0, 8);
        if (GS8(s + 0x9c) <= 0) goto next;
        sound = guest_wpn_sounds[0];
        volume = 0x68;
    } else {
        hook_flags_cmp(r, command, 0x1ed, 16);
        goto plain;
    }
    r->eax = sound;
    r->ebx = volume;
    hook_flags_cmp(r, sound, 0x63, 32);
    if (sound < 0x63u) {
        HookRegs g = *r;
        g.ecx = 1;
        g.edx = 0x2b11;
        wpn_call(&g, GL(loc_5CB34));
        *r = g;
    }
next:
    hook_set_flag(r, HOOK_ZF, 0);
    return;
plain:
    hook_set_flag(r, HOOK_ZF, 1);
}

/* A blade attack starts (DG loc_1E396), esi = soldier: eax = the item's swing sound, 0x63 for
 * none (a machete going for vegetation: its chop script plays the chop sound). */
void HookWpnSwing(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t o = WXO(G8(r->esi));
    r->eax = o;
    hook_flags_cmp(r, wx_at(o, WX_CUTS), 1, 8);
    if (wx_at(o, WX_CUTS) == 1) {
        uint32_t tile = G16(r->esi + 0xdc);
        hook_flags_cmp(r, tile, 0xc40, 32);
        if (tile < 0xc40u) {
            HookRegs g = *r;
            g.eax = tile;
            wpn_call(&g, GL(loc_23944));
            uint32_t who = g.eax & 0xffu;
            *r = g;
            hook_flags_cmp(r, who, 0x40, 8);
            if (who >= 0x40u) {
                r->eax = 0x63;
                return;
            }
        }
    }
    r->eax = wx_at(o, WX_SWING_SOUND);
}

/* Soldier esi makes a noise of the given loudness and kind at his target tile (the macro
 * WPNNOISE: every register is kept; the flags are those loc_727D0 returned with). */
static void wpn_noise(HookRegs *r, uint32_t loudness, uint32_t kind)
{
    HookRegs g = *r;
    uint32_t tile = (uint32_t)(int32_t)GS16(r->esi + 0xdc);
    g.ebp = tile;
    g.eax = tile;
    g.ebx = 0;
    wpn_call(&g, GL(loc_23530));
    g.ebx = (g.ebx & ~0xffu) | (g.eax & 0xffu);
    g.ebx = (g.ebx & ~0xffu) | G8(g.ebx + GL(loc_284E58));
    g.ebx &= 0xffu;
    g.eax = G8(r->esi + 0x17a);
    g.edx = tile;
    g.ecx = loudness;
    host_guest_call(&g, GL(loc_727D0), 1, &kind);
    r->eflags = g.eflags;
}

/* Script command 438 (loc_18916) of soldier esi: chain saw and trimmer are heard when their
 * cutting script gets there (DG loc_1EBD3). */
void HookWpnSawNoise(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t offset = G32(r->esi + 0x90) - WPN_ROW_ADDR(6);
    hook_flags_cmp(r, offset, ANIM_ROW_BYTES, 32);
    if (offset >= ANIM_ROW_BYTES) return;
    if (wx_at(WXO(G8(r->esi)), WX_CUTS) == 3) wpn_noise(r, 0x1e, 0xc);
    else wpn_noise(r, 0x12, 0xb);
}

/* "Use item" (loc_59EA1): esi = soldier, edi = tile, byte [esp+0x10] = who stands there. A
 * cutting blade may be used on vegetation where nobody stands (DG loc_64021): eax = 1 and ZF = 0
 * (jnz loc_59EFD). Otherwise ZF = 1 (the listing sets its own flags next). */
void HookWpnCutCheck(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t who = G8(HOOK_ESP(r) + 0x10);
    if (who != 0x40u) {
        hook_flags_cmp(r, who, 0x40, 8);
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    r->eax = (uint32_t)HostWpnCanCut(G8(r->esi + 0x1a6), r->edi, guest_ptr(GL(loc_100A18)), guest_ptr(GL(loc_108158)));
    hook_flags_test(r, r->eax, 32);
}

/* The blade lands on a tile without a person (loc_35531, soldier esi; DG loc_43DFB, loc_5FC84):
 * cut the plant; eax = HostWpnCut's bits. Something was cut: the tile recomputed, the breaking
 * sound, the chopping noise, and ZF = 0 (jnz loc_35576, which sets its own flags). */
void HookWpnCut(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t result = (uint32_t)HostWpnCut(guest_ptr(r->esi), guest_ptr(GL(loc_100A18)), guest_ptr(GL(loc_108158)));
    r->eax = result;
    hook_flags_test(r, result, 32);
    if (!result) return;
    if (result & 2) {
        HookRegs g = *r;
        g.eax = G16(r->esi + 0xdc);
        wpn_call(&g, GL(loc_2BE54));
    }
    if ((result & 1) && GS8(r->esi + 0x9c) > 0) {
        uint32_t sound = guest_wpn_sounds[1];
        if (sound < 0x63u) {
            HookRegs g = *r;
            g.eax = sound;
            g.ecx = 1;
            g.ebx = 0x58;
            g.edx = 0x2b11;
            wpn_call(&g, GL(loc_5CB34));
        }
    }
    if (result & 4) wpn_noise(r, 9, 0xa);
    hook_set_flag(r, HOOK_ZF, 0);
}

/* Structure destruction (loc_351A2): ebp = tile, dword [esp+0x20] = 0 for a grenade-size
 * explosion, which takes 25 points off a plant (DG loc_438BB); a plant that is gone has its tile
 * recomputed. Every register is kept. */
void HookWpnVegBlast(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t size = G32(HOOK_ESP(r) + 0x20);
    hook_flags_cmp(r, size, 0, 32);
    if (size) return;
    int gone = HostWpnVegBlast(r->ebp, guest_ptr(GL(loc_100A18)), guest_ptr(GL(loc_108158)));
    hook_flags_test(r, (uint32_t)gone, 32);
    if (!gone) return;
    HookRegs g = *r;
    g.eax = r->ebp;
    wpn_call(&g, GL(loc_2BE54));
    r->eflags = g.eflags;
}

/* Both sector entry (after native story and tree updates) and quickload already
 * have path costs. Recompute just the plants the restored map still contains. */
void HookWpnVegRestore(HookRegs *r)
{
    HOOK_COUNT();
    unsigned sector = G8(GL(loc_22A039));
    if (sector >= VegSectors || !sector_cut_count[sector]) return;
    unsigned char *tiles = guest_ptr(GL(loc_100A18));
    for (unsigned tile = 0; tile < MAP_TILES; ++tile) {
        PlantCut cut = plant_cuts[sector][tile];
        unsigned structure = tiles[tile * 8u + 1];
        if (cut.damage != VegCleared || !same_plant(cut.structure, structure)) continue;
        clear_plant(tiles, tile);
        HookRegs args = *r;
        args.eax = tile;
        wpn_call(&args, GL(loc_2BE54));
    }
}

/* Explosion effect (loc_17525): ecx = tile, byte [esp] = 0xff when the projectile came down on a
 * roof: the roof piece goes (tile recomputed) and "Roof damaged!" (DG loc_1CCAC). Every register
 * is kept. */
void HookWpnRoof(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t mark = G8(HOOK_ESP(r));
    hook_flags_cmp(r, mark, 0xff, 8);
    if (mark != 0xffu) return;
    uint32_t result = (uint32_t)HostWpnRoofHit(r->ecx, guest_ptr(GL(loc_100A18)), guest_ptr(GL(loc_109AD8)),
                                               guest_ptr(GL(loc_108258)));
    hook_flags_test(r, result & 1u, 8);
    if (result & 1) {
        HookRegs g = *r;
        g.eax = r->ecx;
        wpn_call(&g, GL(loc_2BE54));
    }
    hook_flags_test(r, result & 2u, 8);
    if (result & 2) {
        HookRegs g = *r;
        g.eax = guest_addr(HostText("STR_JAP_TACTICAL_WPN_ROOF_DAMAGED", "Roof damaged!"));
        wpn_call(&g, GL(loc_27D24));
        r->eflags = g.eflags;
    }
}

/* Item use (loc_59940): a throw-class weapon in hand (use type 0x95) triples the base miss offset
 * ebx (DG loc_62922); ecx = the item place. eax = item * 3 as the former lines left it. */
void HookWpnScatter(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t item = G8(r->ecx);
    r->eax = item * 3u;
    uint8_t use = guest_items[r->eax * 4u];
    hook_flags_cmp(r, use, 0x95, 8);
    if (use == 0x95u) r->ebx *= 3u;
}

/* Test aids: every sound the game starts (loc_5CB34, eax = sound, ebx = volume) and every script
 * step of soldier eax (loc_18498); nothing unless JA_TEST_HAND, JA_TEST_SLOT or JA_WEAPONS_TRACE
 * is set. */
void HookWpnTraceSound(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, guest_wpn_test, 0, 8);
    if (guest_wpn_test) HostWpnTraceSound(r->eax, (int)r->ebx);
}

void HookWpnTest(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, guest_wpn_test, 0, 8);
    if (guest_wpn_test) HostWpnTestSoldier(guest_ptr(r->eax));
}

/* ---- rounds from a stack (patch-round-stacks.ps1) ----------------------------------------------
 *
 * A launcher or mortar holds exactly one round in its attachment bytes (+3 item, +4 units, +5
 * condition). The game only lets a single piece of a stackable item be dropped on the attachment
 * place, so a stack of grenades or mortar shells had to be split by hand first. Here a stack may be
 * dropped on an unloaded launcher or mortar: one piece (the first, as the game's own "take one off"
 * loc_535E8 does) is loaded and the rest stays on the pointer. On a weapon loaded with the same item
 * the former round joins the rest on the pointer; a weapon loaded with another item refuses a stack
 * (the pointer could not hold both). A single round on a loaded weapon is the game's own swap.
 *
 * Records written while an item was not stackable carry units 99 ("one item"). For a stackable item
 * that would read as 99 pieces (count shown, "take one" leaves 98, the map loader fills conditions of
 * 98 pieces past the record). Such records are made one piece wherever records come in: each map
 * record as it is read, the ground items of a restored sector, and every soldier, ground item and the
 * pointer after a save is loaded. An attached round always counts one. */

GUEST_LABEL(loc_222B50);   /* the item record on the pointer (12 bytes) */
GUEST_LABEL(loc_222B68);   /* the pointer's former record while an item is dropped on a place */
GUEST_LABEL(loc_FA958);    /* the 48 soldier records, 0x200 bytes each */
GUEST_LABEL(loc_EB160);    /* the 200 ground item records, 12 bytes each */

enum { REC_BYTES = 12, STACK_PIECES = 5, SOLDIERS = 48, SOLDIER_BYTES = 0x200, SOLDIER_PLACES = 12,
       GROUND_ITEMS = 200 };

static unsigned int stack_size(unsigned int item)
{
    return guest_items[item * 12u + 4];             /* the item's stack size */
}

/* Deadly Games treats a loose mortar shell as a single item without a number.
 * Older JA Plus saves can still carry that shell with the numeric count of 1. */
static int hide_single_shell_count(uint8_t item, uint32_t units)
{
    return units == 1 && guest_dg_item[item] == 32 && stack_size(item) == 1;
}

void HookStackSlotCount(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, hide_single_shell_count(G8(HOOK_ESP(r) + 0x24), r->eax));
}

void HookStackBeltCount(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t record = HOOK_STACK(r, 0x10 / 4);
    hook_set_flag(r, HOOK_ZF, hide_single_shell_count(G8(record), r->edx));
}

/* units 99 (or anything above the five pieces a record holds) on a stackable item is one piece;
 * an attached stackable round is one piece. Returns 1 when the record changed. */
static int round_stacks_settle(uint32_t record)
{
    int changed = 0;
    uint8_t item = G8(record), attached = G8(record + 3);
    if (item && stack_size(item) > 1 && G8(record + 1) > STACK_PIECES) {
        G8(record + 1) = 1;
        memset(guest_ptr(record + 8), 0, 4);
        changed = 1;
    }
    if (attached && stack_size(attached) > 1 && G8(record + 4) != 1) {
        G8(record + 4) = 1;
        changed = 1;
    }
    return changed;
}

static void round_stacks_settle_all(const char *when)
{
    unsigned int changed = 0;
    for (unsigned int s = 0; s < SOLDIERS; ++s)
        for (unsigned int place = 0; place < SOLDIER_PLACES; ++place)
            changed += (unsigned)round_stacks_settle(GL(loc_FA958) + s * SOLDIER_BYTES + place * REC_BYTES);
    for (unsigned int i = 0; i < GROUND_ITEMS; ++i) changed += (unsigned)round_stacks_settle(GL(loc_EB160) + i * REC_BYTES);
    changed += (unsigned)round_stacks_settle(GL(loc_222B50));
    if (changed) fprintf(stderr, "Stacks: %u single-item record(s) of stackable items made one piece (%s)\n", changed, when);
}

/* loc_4A970 (may the pointer's item edi go on the attachment place of the hand item ebp): ZF = 1 lets
 * a stack go on to the recipe search (jz loc_4A9CA); ZF = 0 leaves the game's own tests. */
void HookStackAttachAllow(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t held = r->edi, hand = r->ebp;
    uint8_t item = G8(held), weapon = G8(hand);
    uint8_t loaded = G8(hand + 3);
    int allow = item && weapon && guest_wx[weapon * WX_BYTES + WX_FIRES] && (!loaded || loaded == item) && !G8(held + 3) &&
                stack_size(item) > 1 && G8(held + 1) > 1 && stack_size(weapon) <= 1;
    hook_set_flag(r, HOOK_ZF, allow);
}

/* The pointer's item goes on the attachment place of soldier record `hand` (it replaces the game's
 * copy of loc_222B68 bytes 0..2 to hand +3..5). A stackable item loads one piece; the others stay on
 * the pointer, which the game has just given the former attachment (nothing: a stack is only let
 * through to an unloaded weapon). */
static void stack_attach(unsigned char *hand, const unsigned char *saved, unsigned char *pointer)
{
    uint8_t item = saved[0], units = saved[1];
    memcpy(hand + 3, saved, 3);
    if (stack_size(pointer[0]) > 1 && pointer[1] > STACK_PIECES) {
        pointer[1] = 1;
        memset(pointer + 8, 0, 4);
    }
    if (!item || stack_size(item) <= 1) return;
    hand[4] = 1;
    if (units > STACK_PIECES) units = 1;           /* a former single item (units 99) */
    if (units <= 1) return;                          /* a single round: the game's own swap */
    uint8_t rest[REC_BYTES];
    memcpy(rest, saved, REC_BYTES);
    rest[1] = (uint8_t)(units - 1);
    rest[2] = rest[8];                               /* the second piece comes first, as in loc_535E8 */
    memmove(rest + 8, rest + 9, 3);
    rest[11] = 0;
    /* A stack only gets here onto an unloaded weapon or one loaded with the same item
     * (HookStackAttachAllow): the former round joins the rest as its last piece; the stack has room,
     * since one piece just left it. */
    if (pointer[0] == item && rest[1] < STACK_PIECES && rest[1] < stack_size(item)) {
        rest[1]++;
        rest[6 + rest[1]] = pointer[2];
    } else if (pointer[0]) {                         /* not reached: undo, nothing is lost */
        memcpy(hand + 3, pointer, 3);
        memcpy(pointer, saved, REC_BYTES);
        return;
    }
    memcpy(pointer, rest, REC_BYTES);
    HostWpnTrace("stack loaded: item, units on the pointer, weapon", item, rest[1], hand[0]);
}

void HostSwapWeaponAttachment(unsigned char *hand, unsigned char *pointer)
{
    unsigned char saved[REC_BYTES];
    memcpy(saved, pointer, sizeof saved);
    memset(pointer, 0, REC_BYTES);
    memcpy(pointer, hand + 3, 3);
    stack_attach(hand, saved, pointer);
}

void HookStackAttachTeam(HookRegs *r)   /* team screen, ebp = soldier */
{
    HOOK_COUNT();
    stack_attach(guest_ptr(r->ebp), guest_ptr(GL(loc_222B68)), guest_ptr(GL(loc_222B50)));
}

void HookStackAttachTactical(HookRegs *r)   /* tactical inventory, esi = soldier */
{
    HOOK_COUNT();
    stack_attach(guest_ptr(r->esi), guest_ptr(GL(loc_222B68)), guest_ptr(GL(loc_222B50)));
}

/* A map record has just been read into the ground items (loc_2ED97; [esp+0x5c] = its offset), before
 * the game fills in the conditions of the pieces of a stack. */
void HookStackMapRecord(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t record = GL(loc_EB160) + HOOK_STACK(r, 0x5c / 4);
    if (round_stacks_settle(record))
        fprintf(stderr, "Stacks: map record of item %u made one piece\n", G8(record));
}

/* The ground items of a sector were restored, or a save was loaded (after its last block). */
void HookStackSettle(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    round_stacks_settle_all("load");}
