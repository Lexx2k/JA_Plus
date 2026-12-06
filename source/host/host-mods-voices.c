#include "host-text.h"
/* Own voices for added mercs (patch-voices.ps1).
 *
 * The game keeps a merc's voice in five speech archives named after the merc number: AIM\<n>
 * (A.I.M. screen lines), DAY\<n> (lines in the field), PST\<n> (end-of-day lines), NAMES\<n>
 * (the merc saying other mercs' names) and SNDS\<n> (battle sounds), and the texts of the
 * spoken lines in EDT\AIMQUOTE.EDT, DAYQUOTE.EDT and PSTQUOTE.EDT (14, 33 and 15 records of 200
 * bytes per merc). Added mercs (67-98) have none of this, so patch-roster.ps1 makes them use the
 * archives and texts of the merc named in profile byte 78 ("speaks as").
 *
 * With this file and patch-voices.ps1 an added merc speaks with what is in
 *
 *     <data folder>\voices\<merc>\stringtable.xml        STR_JAP_VOICE_<AIM|DAY|PST>_<line>
 *     <data folder>\voices\<merc>\aim\<line>[a|b]*.wav    A.I.M. lines 0-13
 *     <data folder>\voices\<merc>\day\<line>[a|b]*.wav    field lines 0-32
 *     <data folder>\voices\<merc>\pst\<line>[a|b]*.wav    end-of-day lines 0-14
 *     <data folder>\voices\<merc>\battle\<sound>.wav      attack hit ok die good bad nothing empty hmm
 *     <data folder>\voices\<merc>\names\<other merc>*.wav the name of merc <other merc>
 *
 * (8-bit mono PCM WAV; the game plays lines and names at 22050 Hz and battle sounds at 11025 Hz;
 * a file name is the number, an optional part letter, then anything; editor\tools\
 * extract-dg-voices.mjs fills the folder from a Deadly Games installation). It works per line
 * and per kind of sound, so a merc may have only some of it:
 *   - a line with a .wav file is spoken with it and shows the text from the voice table;
 *   - a line with a subtitle entry and no .wav file shows that text without sound (the
 *     archive gets a stretch of silence for it, a second plus 0.06 s per character);
 *   - any other line is borrowed whole (text and voice) from the "speaks as" merc, as before;
 *   - battle sounds and names are the merc's own when the battle\ or names\ folder holds any
 *     recording, otherwise those of the "speaks as" merc. (Before this patch an added merc had
 *     no battle sounds at all: the game looked for SNDS\<its own number>.)
 * An original merc (0-59) can get names\ too: the names of added mercs in its voice. They are
 * added to a copy of its NAMES archive from the disc (JA_CD_ROOT). An archive can hold 255
 * entries (patch-archives.ps1), so every speaker has room for the names of all 99 mercs.
 *
 * At start this file packs the recordings into AIM\<n>, DAY\<n>, PST\<n>, NAMES\<n>, SNDS\<n>
 * in the write folder (JA_ASSET_CACHE), where the game's own loader looks before the disc, and
 * extends the three installed subtitle tables with the registered voice packs. A file is only rewritten when its content changes; ja-voices-generated.txt lists what
 * was generated, and a listed file whose recordings are gone is deleted on the next start. The
 * tables below tell the patched game code what a merc has.
 *
 * HostModsApply() calls HostModsLoadVoices(). build-host.cmd has to compile and link this file.
 */
#include "host-custom-merc.h"
#include "host-sys.h"
#include "host-wav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host-merc-packs.h"
#include "host-mods-fields.h"
#include "host-platform.h"

#define MERC_CAPACITY    DATA_MERC_SLOTS
#define FIRST_ADDED_MERC 67u
#define ORIGINAL_MERCS   60u
#define ARCHIVE_PLACES   256u     /* the most places of 32 bytes the game reads (patch-archives.ps1), header included */
#define PLACE_BYTES      32u
#define MAX_ENTRIES      (ARCHIVE_PLACES - 1u)
#define TEXT_RECORD      200u
#define KINDS            3u
#define MAX_LINES        64u
#define SPEECH_RATE      22050u   /* what the game plays spoken lines at */
#define OWN_NAMES        0x08u
#define OWN_BATTLE       0x10u
#define MARKER_NAME      "ja-voices-generated.txt"
#define VOICE_CACHE_NAME "ja-voices-cache.bin"
#define VOICE_CACHE_MAGIC "JAVCB01"
#define MAX_GENERATED    (MercPackVoiceEnd * 5u + KINDS)

/* Bit <line> of guest_voice_lines[merc * 3 + kind] (kind 0 AIM, 1 DAY, 2 PST): the merc has
 * this line itself. guest_voice_own[merc]: OWN_NAMES, OWN_BATTLE. */
unsigned char guest_voice_lines[MercPackVoiceEnd * KINDS][8];
unsigned char guest_voice_own[MercPackVoiceEnd];

const char *HostModsDataDir(void);   /* host-mods-data.c */
int HostRegisterCustomHdVoice(const unsigned char *pcm, unsigned int length, const char *path);
int HostWriteCustomHdVoiceIndex(FILE *file);
int HostReadCustomHdVoiceIndex(FILE *file);

static const struct kind { const char *folder, *tag, *text_file; unsigned int lines; } kinds[KINDS] = {
    { "aim", "AIM", "EDT" HOST_SEP "AIMQUOTE.EDT", 14 },
    { "day", "DAY", "EDT" HOST_SEP "DAYQUOTE.EDT", 33 },
    { "pst", "PST", "EDT" HOST_SEP "PSTQUOTE.EDT", 15 },
};
static const struct battle { const char *file, *entry; } battle_sounds[] = {
    { "attack", "ATT.8" }, { "hit", "HIT.8" }, { "ok", "OK.8" }, { "die", "DIE.8" }, { "good", "GOOD.VOC" },
    { "bad", "BAD.VOC" }, { "nothing", "NOTHING.VOC" }, { "empty", "EMPTY.VOC" }, { "hmm", "HMM.VOC" },
};

struct sound { unsigned char *data; unsigned long size; char name[16]; };

static const char *write_root;
static char generated[MAX_GENERATED][24];   /* files written or confirmed by this run, relative to the write folder */
static unsigned int generated_count;
static int voice_publish_failed;
static unsigned char *texts[KINDS];         /* the text files being built, MERC_CAPACITY mercs each, or NULL */
static unsigned int recordings, mercs_with_voice, silent_lines;
static unsigned long recorded_bytes, silent_bytes;

struct voice_pack { char key[CustomVoiceKeySize], label[CustomVoiceKeySize]; int female; };
static struct voice_pack packs[CustomVoiceEnd - CustomVoiceFirst];
static unsigned pack_count;
static const char *const bank_names[] = {"male", "female"};

const char *HostCustomMercVoiceKey(unsigned id)
{
    return HostIsCustomVoice(id) ? packs[id - CustomVoiceFirst].key : "";
}

int HostCustomMercVoiceFolder(unsigned int id, const char *voices, char *out, unsigned int size)
{
    if (id < CustomVoiceFirst || id >= CustomVoiceFirst + pack_count) return 0;
    const struct voice_pack *pack = &packs[id - CustomVoiceFirst];
    return host_snprintf(out, size, "%s" HOST_SEP "custom" HOST_SEP "%s" HOST_SEP "%s",
                         voices, bank_names[pack->female], pack->key) >= 0;
}

const char *HostCustomMercVoiceName(int id)
{
    if (!HostIsCustomVoice(id)) return "None";
    const struct voice_pack *pack = &packs[id - CustomVoiceFirst];
    return pack->label[0] ? pack->label : pack->key;
}

int HostCustomMercFindVoice(int gender, const char *key)
{
    for (unsigned i = 0; i < pack_count; ++i)
        if (packs[i].female == gender && !host_stricmp(packs[i].key, key))
            return (int)i + CustomVoiceFirst;
    return CustomVoiceNone;
}

int HostCustomMercVoiceStep(int gender, int current, int direction)
{
    int ids[CustomVoiceEnd - CustomVoiceFirst], n = 0, at = -1;
    for (unsigned i = 0; i < pack_count; ++i) {
        if (packs[i].female != gender) continue;
        if (current == (int)i + CustomVoiceFirst) at = n;
        ids[n++] = (int)i + CustomVoiceFirst;
    }
    if (at < 0) return n ? ids[0] : CustomVoiceNone;
    return ids[(at + n + (direction < 0 ? -1 : 1)) % n];
}

struct discover_bank { char folder[HOST_MAX_PATH]; int female; };

static int discover_pack(const char *name, int is_dir, void *context)
{
    struct discover_bank *bank = context;
    if (!is_dir || name[0] == '.' || strlen(name) >= CustomVoiceKeySize) return 0;
    if (HostCustomMercFindVoice(bank->female, name) != CustomVoiceNone) {
        fprintf(stderr, "Voices: duplicate pack %s/%s\n", bank_names[bank->female], name);
        return 0;
    }
    if (pack_count == sizeof packs / sizeof packs[0]) {
        fprintf(stderr, "Voices: no free archive for %s/%s\n", bank_names[bank->female], name);
        return 0;
    }
    unsigned i = pack_count++;
    packs[i].female = bank->female;
    host_strcpy(packs[i].key, sizeof packs[i].key, name);
    return 0;
}

static int compare_packs(const void *left, const void *right)
{
    const struct voice_pack *a = left, *b = right;
    if (a->female != b->female) return a->female - b->female;
    return host_stricmp(a->key, b->key);
}

static void discover_voices(const char *voices)
{
    memset(packs, 0, sizeof packs);
    pack_count = 0;
    struct discover_bank bank;
    for (bank.female = 0; voices && bank.female <= 1; ++bank.female) {
        if (host_snprintf(bank.folder, sizeof bank.folder, "%s" HOST_SEP "custom" HOST_SEP "%s",
                          voices, bank_names[bank.female]) >= 0)
            host_list_dir(bank.folder, "*", discover_pack, &bank);
    }
    qsort(packs, pack_count, sizeof packs[0], compare_packs);
}

static unsigned char *read_file(const char *path, unsigned long *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    unsigned char *data = NULL;
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) length = ftell(file);
    if (length > 0 && length < 0x4000000L && fseek(file, 0, SEEK_SET) == 0) {
        data = malloc((size_t)length + 1u);
        if (data && fread(data, 1, (size_t)length, file) != (size_t)length) { free(data); data = NULL; }
    }
    fclose(file);
    if (data) { data[length] = 0; *size = (unsigned long)length; }
    return data;
}

static unsigned char *read_voice_wav(const char *path, unsigned long *size, unsigned long *rate, int hd)
{
    unsigned long length = 0;
    unsigned char *file = read_file(path, &length);
    HostPcmWav wav;
    const char *problem = "cannot be read";
    if (file && HostParsePcmWav(file, length, &wav)) {
        *rate = wav.rate;
        problem = "no sound data";
        if (wav.data) {
            if (wav.bits != 8 && (!hd || wav.bits != 16))
                problem = hd ? "must be 8-bit or 16-bit mono PCM" : "must be 8-bit mono PCM";
            else if (hd && (*rate < 8000 || *rate > 48000 || wav.size > *rate * 90u * (wav.bits / 8) ||
                            (wav.bits == 16 && (wav.size & 1))))
                problem = "invalid sample rate or duration for HD voice";
            else if (wav.size) {
                memmove(file, wav.data, wav.size);
                if (hd && wav.bits == 8) {
                    unsigned char *expanded = realloc(file, wav.size * 2u);
                    if (!expanded) { free(file); return NULL; }
                    file = expanded;
                    for (size_t i = wav.size; i-- > 0;) {
                        file[i * 2 + 1] = file[i] ^ 0x80u;
                        file[i * 2] = 0;
                    }
                    wav.size *= 2u;
                }
                *size = (unsigned long)wav.size;
                return file;
            }
        }
    } else if (file) problem = "not a WAV file";
    fprintf(stderr, "Voices: %s left out, %s\n", path, problem);
    free(file);
    return NULL;
}

static unsigned char *read_wav(const char *path, unsigned long *size, unsigned long *rate)
{
    return read_voice_wav(path, size, rate, 0);
}

unsigned char *HostReadHdVoiceWav(const char *path, unsigned long *size, unsigned long *rate)
{
    return read_voice_wav(path, size, rate, 1);
}

/* Wraps samples as a Creative Voice file, the form of the game's .VOC entries (one sound block). */
static unsigned char *make_voc(unsigned char *pcm, unsigned long *size, unsigned long rate)
{
    static const unsigned char header[27] = "Creative Voice File\x1a\x1a\0\x0a\x01\x29\x11";
    unsigned long length = *size;
    unsigned char *voc = length < 0xFFFF00ul ? malloc(length + 33u) : NULL;
    if (voc) {
        if (rate < 4000) rate = 4000;
        memcpy(voc, header, 26);
        voc[26] = 1;
        voc[27] = (unsigned char)(length + 2);
        voc[28] = (unsigned char)((length + 2) >> 8);
        voc[29] = (unsigned char)((length + 2) >> 16);
        voc[30] = (unsigned char)(256u - 1000000u / rate);   /* 22050 Hz gives 211, 11025 Hz gives 166, as in the game's files */
        voc[31] = 0;
        memcpy(voc + 32, pcm, length);
        voc[32 + length] = 0;
        *size = length + 33u;
    }
    free(pcm);
    return voc;
}

/* The guest archive supplies 8-bit fallback audio and a key for the HD mixer. */
unsigned char *HostReadGuestHdVoice(const char *path, unsigned long *size, unsigned long guest_rate)
{
    unsigned long bytes = 0, rate = 0;
    unsigned char *pcm = HostReadHdVoiceWav(path, &bytes, &rate);
    if (!pcm) return NULL;
    unsigned long frames = bytes / 2u;
    *size = (unsigned long)(((uint64_t)frames * guest_rate + rate - 1u) / rate);
    if (*size < 34) *size = 34;
    unsigned char *data = malloc(*size);
    if (data) {
        for (unsigned long i = 0; i < *size; ++i) {
            unsigned long at = (unsigned long)((uint64_t)i * rate / guest_rate);
            data[i] = at < frames ? pcm[at * 2u + 1] ^ 0x80u : 128u;
        }
    }
    free(pcm);
    return data;
}

static int load_recording(struct sound *sound, const char *path, int hd, int voc, unsigned long guest_rate)
{
    unsigned long rate = guest_rate;
    sound->data = hd ? HostReadGuestHdVoice(path, &sound->size, guest_rate) : read_wav(path, &sound->size, &rate);
    if (!sound->data) return 0;
    if (voc) sound->data = make_voc(sound->data, &sound->size, rate);
    if (!sound->data) return 0;
    if (hd) {
        const unsigned char *raw = sound->data + (voc ? 32 : 0);
        unsigned int length = (unsigned int)sound->size - (voc ? 33u : 0u);
        HostRegisterCustomHdVoice(raw, length, path);
        if (voc) HostRegisterCustomHdVoice(raw + 1, length - 1, path);
    }
    return 1;
}

static void remember(const char *relative)
{
    if (generated_count < MAX_GENERATED) host_strcpy(generated[generated_count++], sizeof generated[0], relative);
}

/* Writes <write folder>\<relative> (folders are made) unless it already has this content. */
static int publish(const char *relative, const unsigned char *bytes, unsigned long size)
{
    char path[HOST_MAX_PATH + 32];
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", write_root, relative) < 0) return 0;
    char *slash = strrchr(path, HOST_SEP_CHAR);
    host_mkdir(write_root);
    *slash = '\0';
    host_mkdir(path);
    *slash = HOST_SEP_CHAR;
    unsigned long old_size = 0;
    unsigned char *old = read_file(path, &old_size);
    int good = old && old_size == size && memcmp(old, bytes, size) == 0;
    free(old);
    if (!good) {
        FILE *file = fopen(path, "wb");
        if (file) {
            good = fwrite(bytes, 1, size, file) == size;
            if (fclose(file) != 0) good = 0;
        }
        if (!good) fprintf(stderr, "Voices: could not write %s\n", path);
    }
    if (good) remember(relative);
    else voice_publish_failed = 1;
    return good;
}

/* Builds one archive from entries[0..count-1] (after "before", the places of an existing
 * archive to keep, or NULL) and frees the sounds. */
static int write_archive(const char *folder, unsigned int merc, struct sound *entries, unsigned int count,
                         const unsigned char *before, unsigned long before_size)
{
    char relative[24], name[16];
    unsigned int kept = 0;
    host_snprintf(relative, sizeof relative, "%s" HOST_SEP "%u", folder, merc);
    host_snprintf(name, sizeof name, "%u", merc);
    if (before) {
        kept = HostReadLe32(before + 20);
        kept = kept ? kept - 1u : 0;
        unsigned long before_places = before_size >= PLACE_BYTES ? HostReadLe32(before + 16) : 0;
        if (before_places > before_size / PLACE_BYTES || kept >= before_places || kept > MAX_ENTRIES) {
            fprintf(stderr, "Voices: %s on the disc is not an archive the game reads, only the added sounds are kept\n", relative);
            before = NULL;
            kept = 0;
        }
    }
    if (kept + count > MAX_ENTRIES) {
        fprintf(stderr, "Voices: %s holds %u sounds, the game reads %u; the last %u are left out\n",
                relative, kept + count, MAX_ENTRIES, kept + count - MAX_ENTRIES);
        for (unsigned int i = MAX_ENTRIES - kept; i < count; ++i) free(entries[i].data);
        count = MAX_ENTRIES - kept;
    }
    unsigned long places = kept + count + 1u;   /* the directory has exactly the places in use */
    unsigned long total = places * PLACE_BYTES;
    for (unsigned int i = 0; i < kept; ++i) total += HostReadLe32(before + (i + 1u) * PLACE_BYTES + 20);
    for (unsigned int i = 0; i < count; ++i) total += entries[i].size;
    unsigned char *image = calloc(1, total);
    int good = 0;
    if (image) {
        host_strcpy((char *)image, 16, name);
        HostWriteLe32(image + 16, places);
        HostWriteLe32(image + 20, kept + count + 1u);
        unsigned long offset = places * PLACE_BYTES;
        good = 1;
        for (unsigned int i = 0; i < kept + count && good; ++i) {
            unsigned char *place = image + (i + 1u) * PLACE_BYTES;
            const unsigned char *data;
            unsigned long size;
            if (i < kept) {
                const unsigned char *old = before + (i + 1u) * PLACE_BYTES;
                memcpy(place, old, 16);
                size = HostReadLe32(old + 20);
                if (HostReadLe32(old + 16) > before_size || size > before_size - HostReadLe32(old + 16)) { good = 0; break; }
                data = before + HostReadLe32(old + 16);
            } else {
                host_strcpy((char *)place, 16, entries[i - kept].name);
                data = entries[i - kept].data;
                size = entries[i - kept].size;
            }
            HostWriteLe32(place + 16, offset);
            HostWriteLe32(place + 20, size);
            memcpy(image + offset, data, size);
            offset += size;
        }
        if (good) good = publish(relative, image, total);
        free(image);
    }
    for (unsigned int i = 0; i < count; ++i) {
        if (good) { ++recordings; recorded_bytes += entries[i].size; }
        free(entries[i].data);
    }
    return good;
}

/* Calls each(number, part, path, context) for every "<number>[a|b]<anything>.wav" in a folder,
 * in directory order; part is 0, 'A' or 'B'. */
struct each_wav_call {
    const char *folder;
    void (*each)(unsigned int, char, const char *, void *);
    void *context;
};

static int each_wav_entry(const char *name, int is_dir, void *context)
{
    const struct each_wav_call *call = context;
    char path[HOST_MAX_PATH + 32];
    const char *at = name;
    if (is_dir) return 0;
    if (*at < '0' || *at > '9') return 0;
    unsigned int number = 0;
    while (*at >= '0' && *at <= '9' && number < 100000u) number = number * 10u + (unsigned int)(*at++ - '0');
    char part = (char)(*at & ~0x20);
    /* "08b informer.wav" has a part, "08 bad day.wav" and "08.wav" have none */
    part = (part == 'A' || part == 'B') && (at[1] == ' ' || at[1] == '.' || at[1] == '-' || at[1] == '_') ? part : 0;
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", call->folder, name) >= 0) call->each(number, part, path, call->context);
    return 0;
}

static void each_wav(const char *folder, void (*each)(unsigned int, char, const char *, void *), void *context)
{
    char pattern[HOST_MAX_PATH + 32];
    struct each_wav_call call = { folder, each, context };
    if (host_snprintf(pattern, sizeof pattern, "%s" HOST_SEP "*.wav", folder) < 0) return;
    host_list_dir(folder, "*.wav", each_wav_entry, &call);
}

struct collect {
    struct sound entries[MAX_ENTRIES + 1u];
    unsigned int count, merc, limit;
    const char *tag;           /* "AIM": spoken line "<merc>AIM<line>[A|B].8"; NULL: name "<nn>.VOC" */
    unsigned char *lines;      /* line bits to set, or NULL */
    unsigned char recorded[8]; /* lines that have a recording (any part) */
    unsigned int preferred_count;
    int hd;
    const char *folder;
};

static int load_voice_asset(struct sound *sound, const char *folder, const char *path, int hd, int voc, unsigned rate)
{
    char localized[HOST_MAX_PATH + 32];
    const char *chosen = HostLocalizedAssetPath(folder, path, localized, sizeof localized);
    return (chosen != path && load_recording(sound, chosen, hd, voc, rate)) ||
        load_recording(sound, path, hd, voc, rate);
}

static void collect_sound(unsigned int number, char part, const char *path, void *context)
{
    struct collect *c = context;
    if (number >= c->limit || (!c->tag && part)) { fprintf(stderr, "Voices: %s left out, no such %s\n", path, c->tag ? "line" : "merc"); return; }
    if (c->count >= MAX_ENTRIES) return;
    struct sound *s = &c->entries[c->count];
    if (c->tag) {
        char letter[2] = { part, 0 };
        host_snprintf(s->name, sizeof s->name, "%u%s%u%s.8", c->merc, c->tag, number, letter);
    } else {
        host_snprintf(s->name, sizeof s->name, "%02u.VOC", number);
    }
    for (unsigned int i = 0; i < c->count; ++i)
        if (host_stricmp(c->entries[i].name, s->name) == 0) {
            if (i >= c->preferred_count)
                fprintf(stderr, "Voices: %s left out, a second recording for %s\n", path, s->name);
            return;
        }
    if (!load_voice_asset(s, c->folder, path, c->hd, !c->tag, SPEECH_RATE)) return;
    if (c->tag) {
        c->lines[number >> 3] |= (unsigned char)(1u << (number & 7u));
        c->recorded[number >> 3] |= (unsigned char)(1u << (number & 7u));
    }
    ++c->count;
}

static void collect_recordings(const char *folder, const char *hd_folder, const char *kind, struct collect *c)
{
    char path[HOST_MAX_PATH + 32];
    c->folder = folder;
    if (hd_folder && host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", hd_folder, kind) >= 0) {
        c->hd = 1;
        each_wav(path, collect_sound, c);
        c->hd = 0;
        c->preferred_count = c->count;
    }
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", folder, kind) >= 0)
        each_wav(path, collect_sound, c);
}

/* The text files start as the installed ones, with room for every merc. */
static unsigned long text_rows(void)
{
    unsigned long rows = CustomVoiceFirst + pack_count;
    for (unsigned bank = MercPackVoiceFirst; bank < MercPackVoiceEnd; ++bank)
        if (HostMercPackVoiceFolder(bank)) rows = bank + 1;
    return rows;
}

static unsigned long stock_rows[KINDS];

static unsigned char *text_file(unsigned int kind)
{
    if (!texts[kind]) {
        unsigned long room = text_rows() * kinds[kind].lines * TEXT_RECORD, size = 0;
        unsigned char *installed = read_file(kinds[kind].text_file, &size);   /* current directory: the installed game */
        texts[kind] = calloc(1, room);
        if (texts[kind] && installed) {
            memcpy(texts[kind], installed, size < room ? size : room);
            stock_rows[kind] = size / (kinds[kind].lines * TEXT_RECORD);
        }
        if (!installed) fprintf(stderr, "Voices: %s not found, original mercs lose these texts\n", kinds[kind].text_file);
        free(installed);
    }
    return texts[kind];
}

static void load_stock_subtitles(const char *voices)
{
    const char *export_root = getenv("JA_EXPORT_STOCK_TEXT");
    for (unsigned merc = 0; merc < FIRST_ADDED_MERC; ++merc) {
        char folder[HOST_MAX_PATH], bank[16];
        host_snprintf(bank, sizeof bank, "%u", merc);
        HostTextPack *pack = HostPathJoin(folder, sizeof folder, voices, bank) ? HostTextPackRead(folder) : NULL;
        FILE *catalogue = HostOpenVoiceCatalogue(export_root, bank);
        if (!pack && !catalogue) continue;
        for (unsigned kind = 0; kind < KINDS; ++kind) {
            for (unsigned line = 0; line < kinds[kind].lines; ++line) {
                const char *text = HostVoiceCue(pack, kinds[kind].tag, line);
                if ((!text && !catalogue) || !text_file(kind) || merc >= stock_rows[kind]) continue;
                unsigned char *record = texts[kind] + (merc * kinds[kind].lines + line) * TEXT_RECORD;
                char key[64];
                host_snprintf(key, sizeof key, "STR_JAP_VOICE_%s_%u", kinds[kind].tag, line);
                HostExportQuote(catalogue, key, record, TEXT_RECORD);
                if (!text) continue;
                if (strlen(text) >= TEXT_RECORD) {
                    fprintf(stderr, "Text: voice %u, %s ignored (limit %u bytes)\n", merc, key, TEXT_RECORD - 1);
                    continue;
                }
                HostEncodeVoiceSubtitle(record, TEXT_RECORD, text);
            }
        }
        HostCloseTextCatalogue(catalogue);
        HostTextPackFree(pack);
    }
}

static void load_subtitles(const char *folder, unsigned merc)
{
    int custom = HostIsCustomVoice(merc);
    const char *language = custom ? getenv("JA_VOICE_LANGUAGE") : NULL;
    HostTextPack *pack = language && *language ? HostTextPackReadLanguage(folder, language) : HostTextPackRead(folder);
    if (!pack) return;
    if (custom) {
        const char *label = HostTextPackFind(pack, "STR_JAP_VOICE_NAME");
        if (label) host_strcpy(packs[merc - CustomVoiceFirst].label, CustomVoiceKeySize, label);
    }
    for (unsigned kind = 0; kind < KINDS; ++kind) {
        if (custom && kind != 1) continue;
        for (unsigned line = 0; line < kinds[kind].lines; ++line) {
            const char *text = HostVoiceCue(pack, kinds[kind].tag, line);
            if (!text || !text_file(kind)) continue;
            unsigned char *record = texts[kind] + (merc * kinds[kind].lines + line) * TEXT_RECORD;
            HostEncodeVoiceSubtitle(record, TEXT_RECORD, text);
            guest_voice_lines[merc * KINDS + kind][line >> 3] |= (unsigned char)(1u << (line & 7u));
        }
    }
    HostTextPackFree(pack);
}

static int folder_exists(const char *path)
{
    return host_dir_exists(path);
}

/* The native loader packs four fixed sounds per soldier. Supply silence for
 * omitted entries in a partial pack so a slot cannot repeat another sound. */
static void complete_battle_bank(struct collect *c)
{
    const unsigned total = sizeof battle_sounds / sizeof battle_sounds[0];
    if (!c->count || c->count == total) return;
    for (unsigned i = 0; i < total; ++i) {
        const char *name = battle_sounds[i].entry;
        unsigned j = 0;
        while (j < c->count && strcmp(c->entries[j].name, name)) ++j;
        if (j < c->count) continue;
        struct sound *s = &c->entries[c->count];
        s->size = 32;
        s->data = malloc(s->size);
        if (!s->data) break;
        memset(s->data, 128, s->size);
        if (strstr(name, ".VOC")) s->data = make_voc(s->data, &s->size, 11025);
        if (!s->data) break;
        host_strcpy(s->name, sizeof s->name, name);
        ++c->count;
    }
    if (c->count != total)
        while (c->count) free(c->entries[--c->count].data);
}

static void load_merc(const char *folder, unsigned int merc)
{
    static struct collect c;
    char sub[HOST_MAX_PATH + 32];
    if (!folder_exists(folder)) return;
    char hd_path[HOST_MAX_PATH + 32];
    const char *hd_folder = NULL;
    if ((HostIsCustomVoice(merc) || merc >= MercPackVoiceFirst) &&
        host_snprintf(hd_path, sizeof hd_path, "%s" HOST_SEP "hd", folder) >= 0 && folder_exists(hd_path))
        hd_folder = hd_path;
    unsigned int before = recordings;

    /* names: an added merc's own archive, or added names for an original merc's archive */
    memset(&c, 0, sizeof c);
    c.merc = merc;
    c.limit = MERC_CAPACITY;
    collect_recordings(folder, hd_folder, "names", &c);
    if (c.count && merc >= FIRST_ADDED_MERC) {
        if (write_archive("NAMES", merc, c.entries, c.count, NULL, 0)) guest_voice_own[merc] |= OWN_NAMES;
    } else if (c.count) {
        const char *disc = getenv("JA_CD_ROOT");
        unsigned long size = 0;
        unsigned char *original = NULL;
        if (disc && host_snprintf(sub, sizeof sub, "%s" HOST_SEP "NAMES" HOST_SEP "%u", disc, merc) >= 0) original = read_file(sub, &size);
        if (original) write_archive("NAMES", merc, c.entries, c.count, original, size);
        else {
            fprintf(stderr, "Voices: names of merc %u left out, its NAMES archive was not found on the disc (JA_CD_ROOT)\n", merc);
            for (unsigned int i = 0; i < c.count; ++i) free(c.entries[i].data);
        }
        free(original);
    }
    if (merc < FIRST_ADDED_MERC) return;

    /* spoken lines: texts first (they mark lines as the merc's own), then the recordings */
    load_subtitles(folder, merc);
    for (unsigned int kind = 0; kind < KINDS; ++kind) {
        if (HostIsCustomVoice(merc) && kind != 1) continue;
        unsigned char *bits = guest_voice_lines[merc * KINDS + kind];
        memset(&c, 0, sizeof c);
        c.merc = merc;
        c.limit = kinds[kind].lines;
        c.tag = kinds[kind].tag;
        c.lines = bits;
        collect_recordings(folder, hd_folder, kinds[kind].folder, &c);
        int any = 0;
        for (unsigned int i = 0; i < 8; ++i) any |= bits[i];
        /* A line with a text and no recording gets silence, long enough to read the text. With
         * no entry at all the game would play whatever name it loaded last. */
        for (unsigned int line = 0; line < kinds[kind].lines && texts[kind] && c.count < MAX_ENTRIES; ++line) {
            if (!(bits[line >> 3] & (1u << (line & 7u))) || (c.recorded[line >> 3] & (1u << (line & 7u)))) continue;
            struct sound *s = &c.entries[c.count];
            unsigned long length = (unsigned long)strlen((const char *)texts[kind] + (merc * kinds[kind].lines + line) * TEXT_RECORD);
            s->size = SPEECH_RATE + length * (SPEECH_RATE * 6u / 100u);
            s->data = malloc(s->size);
            if (!s->data) continue;
            memset(s->data, 0x80, s->size);
            host_snprintf(s->name, sizeof s->name, "%u%s%u.8", merc, kinds[kind].tag, line);
            ++c.count;
            ++silent_lines;
            silent_bytes += s->size;
        }
        /* The game opens the archive for every line of its own, so it exists even when all of
         * them are text only. Without it, or without the text file, the lines stay borrowed. */
        if (any && !(text_file(kind) && write_archive(kinds[kind].tag, merc, c.entries, c.count, NULL, 0))) memset(bits, 0, 8);
    }

    /* battle sounds */
    memset(&c, 0, sizeof c);
    for (unsigned int i = 0; i < sizeof battle_sounds / sizeof battle_sounds[0]; ++i) {
        struct sound *s = &c.entries[c.count];
        const char *file = battle_sounds[i].file;
        int voc = strstr(battle_sounds[i].entry, ".VOC") != NULL;
        int loaded = hd_folder &&
            host_snprintf(sub, sizeof sub, "%s" HOST_SEP "battle" HOST_SEP "%s.wav", hd_folder, file) >= 0 &&
            load_voice_asset(s, folder, sub, 1, voc, 11025);
        if (!loaded && (host_snprintf(sub, sizeof sub, "%s" HOST_SEP "battle" HOST_SEP "%s.wav", folder, file) < 0 ||
                        !load_voice_asset(s, folder, sub, 0, voc, 11025))) continue;
        host_strcpy(s->name, sizeof s->name, battle_sounds[i].entry);
        ++c.count;
    }
    if (HostIsCustomVoice(merc)) complete_battle_bank(&c);
    if (c.count && write_archive("SNDS", merc, c.entries, c.count, NULL, 0)) guest_voice_own[merc] |= OWN_BATTLE;
    if (recordings != before) ++mercs_with_voice;
}

/* Deletes what an earlier run generated and this one did not, then lists the present files. */
static void settle_generated(void)
{
    char path[HOST_MAX_PATH + 32], line[64];
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", write_root, MARKER_NAME) < 0) return;
    FILE *file = fopen(path, "r");
    if (file) {
        while (fgets(line, sizeof line, file)) {
            char old[HOST_MAX_PATH + 64];
            size_t length = strcspn(line, "\r\n");
            line[length] = 0;
            /* only names this file can have produced: <FOLDER>\<number or text file>, nothing that climbs */
            if (!length || line[0] == '#' || strstr(line, "..") || strchr(line, ':') ||
                strchr(line, HOST_SEP_CHAR == '\\' ? '/' : '\\') ||
                !strchr(line, HOST_SEP_CHAR) || strchr(line, HOST_SEP_CHAR) != strrchr(line, HOST_SEP_CHAR)) continue;
            unsigned int i = 0;
            while (i < generated_count && host_stricmp(generated[i], line) != 0) ++i;
            if (i == generated_count && host_snprintf(old, sizeof old, "%s" HOST_SEP "%s", write_root, line) >= 0 && host_delete_file(old))
                fprintf(stderr, "Voices: removed generated %s (its recordings are gone)\n", old);
        }
        fclose(file);
    }
    if (!generated_count) { host_delete_file(path); return; }
    file = fopen(path, "w");
    if (!file) return;
    fputs("# Files the game generated here from data\\voices. A listed file is deleted when its recordings are removed. Do not edit.\n", file);
    for (unsigned int i = 0; i < generated_count; ++i) fprintf(file, "%s\n", generated[i]);
    fclose(file);
}

/* Cache only the generated voice data. Input names, sizes and modification
 * times let us check it without opening and decoding every WAV. */
static uint64_t hash_bytes(uint64_t hash, const void *value, size_t size)
{
    const unsigned char *bytes = value;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

static uint64_t hash_string(uint64_t hash, const char *value)
{
    if (!value) value = "";
    return hash_bytes(hash, value, strlen(value) + 1);
}

#define VOICE_HASH_SEED UINT64_C(14695981039346656037)

static uint64_t file_stamp(const char *path, int *present)
{
    long long size = -1;
    uint64_t modified = 0;
    *present = HostPathModified(path, &size, &modified);
    uint64_t hash = hash_string(VOICE_HASH_SEED, path);
    hash = hash_bytes(hash, &size, sizeof size);
    return hash_bytes(hash, &modified, sizeof modified);
}

struct voice_tree {
    uint64_t hash;
    const char *folder;
    unsigned depth;
    int ok;
};

static int scan_voice_entry(const char *name, int is_dir, void *context)
{
    struct voice_tree *tree = context;
    const char *dot = strrchr(name, '.');
    if (!is_dir && (!dot || (host_stricmp(dot, ".wav") && host_stricmp(dot, ".xml")))) return 1;
    char path[HOST_MAX_PATH + 32];
    if (!HostPathJoin(path, sizeof path, tree->folder, name)) return tree->ok = 0;
    if (is_dir) {
        if (tree->depth >= 12) return tree->ok = 0;
        struct voice_tree child = { hash_string(VOICE_HASH_SEED, path), path, tree->depth + 1, 1 };
        if (!HostPathList(path, "*", scan_voice_entry, &child) || !child.ok) return tree->ok = 0;
        /* Directory enumeration order is not part of the cache key. */
        tree->hash ^= hash_bytes(hash_string(VOICE_HASH_SEED, path), &child.hash, sizeof child.hash);
    } else {
        int present;
        tree->hash ^= file_stamp(path, &present);
        if (!present) return tree->ok = 0;
    }
    return 1;
}

static int voice_inputs(const char *voices, uint64_t *key)
{
    uint64_t hash = hash_string(VOICE_HASH_SEED, HostModsDataDir());
    hash = hash_string(hash, getenv("JA_LANGUAGE"));
    hash = hash_string(hash, getenv("JA_VOICE_LANGUAGE"));
    const char *disc = getenv("JA_CD_ROOT");
    hash = hash_string(hash, disc);
    if (voices) {
        struct voice_tree tree = { hash_string(VOICE_HASH_SEED, voices), voices, 0, 1 };
        if (!HostPathList(voices, "*", scan_voice_entry, &tree) || !tree.ok) return 0;
        hash = hash_bytes(hash, &tree.hash, sizeof tree.hash);
    }
    for (unsigned bank = 0; bank < MercPackVoiceEnd; ++bank) {
        const char *folder = HostMercPackVoiceFolder(bank);
        hash = hash_string(hash, folder);
        if (!folder || !folder_exists(folder)) continue;
        struct voice_tree tree = { hash_string(VOICE_HASH_SEED, folder), folder, 0, 1 };
        if (!HostPathList(folder, "*", scan_voice_entry, &tree) || !tree.ok) return 0;
        hash = hash_bytes(hash, &tree.hash, sizeof tree.hash);
    }
    int present;
    char path[HOST_MAX_PATH + 32];
    for (unsigned i = 0; i < KINDS; ++i) {
        if (!HostPathFull(kinds[i].text_file, path, sizeof path)) return 0;
        uint64_t stamp = file_stamp(path, &present);
        hash = hash_bytes(hash, &stamp, sizeof stamp);
    }
    for (unsigned merc = 0; disc && merc < ORIGINAL_MERCS; ++merc) {
        if (host_snprintf(path, sizeof path, "%s" HOST_SEP "NAMES" HOST_SEP "%u", disc, merc) < 0) return 0;
        uint64_t stamp = file_stamp(path, &present);
        hash = hash_bytes(hash, &stamp, sizeof stamp);
    }
    *key = hash;
    return 1;
}

struct voice_cache_header {
    char magic[8];
    uint64_t inputs, outputs;
    uint32_t files;
    unsigned char lines[sizeof guest_voice_lines], own[sizeof guest_voice_own];
    struct voice_pack names[CustomVoiceEnd - CustomVoiceFirst];
    uint32_t packs;
};

static int voice_outputs(unsigned count, uint64_t *key)
{
    uint64_t hash = VOICE_HASH_SEED;
    char path[HOST_MAX_PATH + 32];
    for (unsigned i = 0; i <= count; ++i) {
        const char *name = i == count ? MARKER_NAME : generated[i];
        if (!*name || (i < count && !memchr(name, 0, sizeof generated[0])) ||
            !HostPathJoin(path, sizeof path, write_root, name)) return 0;
        int present;
        uint64_t stamp = file_stamp(path, &present);
        if (!present) return 0;
        hash = hash_bytes(hash, &stamp, sizeof stamp);
    }
    *key = hash;
    return 1;
}

static int use_voice_cache(const char *path, uint64_t inputs)
{
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    struct voice_cache_header header;
    uint64_t outputs;
    int ok = fread(&header, sizeof header, 1, file) == 1 &&
        !memcmp(header.magic, VOICE_CACHE_MAGIC, sizeof header.magic) && header.inputs == inputs &&
        header.files > 0 && header.files <= MAX_GENERATED && header.packs == pack_count &&
        fread(generated, sizeof generated[0], header.files, file) == header.files &&
        voice_outputs(header.files, &outputs) && outputs == header.outputs &&
        HostReadCustomHdVoiceIndex(file);
    fclose(file);
    if (!ok) return 0;
    generated_count = header.files;
    memcpy(guest_voice_lines, header.lines, sizeof guest_voice_lines);
    memcpy(guest_voice_own, header.own, sizeof guest_voice_own);
    memcpy(packs, header.names, sizeof packs);
    fprintf(stderr, "Voices: using %u cached archives and subtitle tables\n", generated_count);
    return 1;
}

static void save_voice_cache(const char *path, uint64_t inputs)
{
    struct voice_cache_header header = {0};
    char temp[HOST_MAX_PATH + 64];
    if (!generated_count || voice_publish_failed || !voice_outputs(generated_count, &header.outputs) ||
        host_snprintf(temp, sizeof temp, "%s.%lu.tmp", path, HostOsProcessId()) < 0) return;
    memcpy(header.magic, VOICE_CACHE_MAGIC, sizeof header.magic);
    header.inputs = inputs;
    header.files = generated_count;
    header.packs = pack_count;
    memcpy(header.lines, guest_voice_lines, sizeof header.lines);
    memcpy(header.own, guest_voice_own, sizeof header.own);
    memcpy(header.names, packs, sizeof packs);
    FILE *file = fopen(temp, "wb");
    if (!file) return;
    int ok = fwrite(&header, sizeof header, 1, file) == 1 &&
        fwrite(generated, sizeof generated[0], generated_count, file) == generated_count &&
        HostWriteCustomHdVoiceIndex(file);
    if (fclose(file) != 0) ok = 0;
    if (!ok || !HostPathRename(temp, path, 1)) host_delete_file(temp);
}

void HostModsLoadVoices(void)
{
    char voices[HOST_MAX_PATH + 32];
    memset(guest_voice_lines, 0, sizeof guest_voice_lines);
    memset(guest_voice_own, 0, sizeof guest_voice_own);
    write_root = getenv("JA_ASSET_CACHE");
    const char *data = HostModsDataDir();
    if (!write_root || !*write_root) {
        fprintf(stderr, "Voices: off, JA_ASSET_CACHE is not set (the archives are built there)\n");
        return;
    }
    int have = data && host_snprintf(voices, sizeof voices, "%s" HOST_SEP "voices", data) >= 0 && folder_exists(voices);
    discover_voices(have ? voices : NULL);
    char cache_path[HOST_MAX_PATH + 32], lock_path[HOST_MAX_PATH + 32];
    FILE *lock = NULL;
    uint64_t inputs = 0;
    int cacheable = !getenv("JA_EXPORT_STOCK_TEXT") &&
        HostPathJoin(cache_path, sizeof cache_path, write_root, VOICE_CACHE_NAME) &&
        HostPathJoin(lock_path, sizeof lock_path, write_root, "ja-voices-cache.lock");
    if (cacheable) {
        for (unsigned i = 0; i < 200 && !(lock = host_try_file_lock(lock_path)); ++i)
            HostOsSleep(10);
        cacheable = lock && voice_inputs(have ? voices : NULL, &inputs);
        if (cacheable && use_voice_cache(cache_path, inputs)) {
            fclose(lock);
            return;
        }
        if (lock) host_delete_file(cache_path);
    }
    if (have) {
        load_stock_subtitles(voices);
        char folder[HOST_MAX_PATH + 32];
        for (unsigned int merc = 0; merc < CustomMercId; ++merc)
            if (merc < ORIGINAL_MERCS || merc >= FIRST_ADDED_MERC) {
                const char *bundled = HostMercPackVoiceFolder(merc);
                if (bundled) load_merc(bundled, merc);
                else if (host_snprintf(folder, sizeof folder, "%s" HOST_SEP "%u", voices, merc) >= 0)
                    load_merc(folder, merc);
            }
        for (unsigned i = 0; i < pack_count; ++i)
            if (HostCustomMercVoiceFolder(CustomVoiceFirst + i, voices, folder, sizeof folder))
                load_merc(folder, CustomVoiceFirst + i);
    }
    for (unsigned bank = MercPackVoiceFirst; bank < MercPackVoiceEnd; ++bank) {
        const char *folder = HostMercPackVoiceFolder(bank);
        if (folder) load_merc(folder, bank);
    }
    {
        unsigned long rows = text_rows();
        for (unsigned int kind = 0; kind < KINDS; ++kind) {
            if (!texts[kind]) continue;
            if (!publish(kinds[kind].text_file, texts[kind], rows * kinds[kind].lines * TEXT_RECORD))
                for (unsigned int merc = 0; merc < MercPackVoiceEnd; ++merc) memset(guest_voice_lines[merc * KINDS + kind], 0, 8);
            free(texts[kind]);
            texts[kind] = NULL;
        }
    }
    settle_generated();
    uint64_t confirmed;
    if (cacheable && voice_inputs(have ? voices : NULL, &confirmed) && inputs == confirmed)
        save_voice_cache(cache_path, inputs);
    if (lock) fclose(lock);
    if (generated_count) fprintf(stderr, "Voices: %u recordings (%lu bytes) of %u added mercs and %u lines of text without sound, in %u files under %s (from %s)\n",
                      recordings - silent_lines, recorded_bytes - silent_bytes, mercs_with_voice, silent_lines, generated_count, write_root, voices);
    else fprintf(stderr, "Voices: none, no %s\\voices\n", data ? data : "data folder");
}

/* ---- hooks of patch-voices.ps1 (one HOST_HOOK line each, host-hook.h) -------------------------------
 * An added merc (67-98) may have lines, a NAMES archive or battle sounds of its own; otherwise the
 * game uses the merc named in profile byte 78 ("speaks as"), as patch-roster.ps1 made it. */
#include "host-hook.h"

extern unsigned char guest_profiles[];   /* host-mods.c */
unsigned int HostCustomMercVoiceAlias(unsigned int merc);

/* loc_24F08 (a spoken line; ecx = merc 67..98, esi = kind 0 AIM, 1 DAY, 2 PST, ebx = line): CF = 1
 * when the line is the merc's own (text and archive are taken under his own number), CF = 0 when it
 * is borrowed from the "speaks as" merc. */
void HookVoiceLine(HookRegs *r)
{
    HOOK_COUNT();
    int own = 0;
    if (r->ebx < 0x40u && r->esi < KINDS && r->ecx < DATA_MERC_SLOTS) {
        unsigned merc = r->ecx;
        unsigned bank = HostMercPackVoice(merc);
        if (bank == merc && HostMercPackBound(merc) && !HostMercPackInstalled(merc)) {
            hook_set_flag(r, HOOK_CF, 0);
            return;
        }
        uint32_t row = bank * KINDS + r->esi;
        own = (guest_voice_lines[row][r->ebx >> 3] >> (r->ebx & 7u)) & 1;
        if (own && bank != merc) {
            r->edx = bank * kinds[r->esi].lines;
            HOOK_STACK(r, 5) = bank;
        }
    }
    hook_set_flag(r, HOOK_CF, own);
}

/* eax = merc number: an added merc without the own archive (mask) is replaced by the merc he
 * speaks as. Returns 1 when he has it. */
static int voice_pick(HookRegs *r, unsigned int mask)
{
    unsigned speaker = r->eax;
    uint32_t merc = r->eax = HostCustomMercVoiceAlias(speaker);
    if (speaker == CustomMercId && merc != speaker) return (guest_voice_own[merc] & mask) != 0;
    if (!HostIsRosterMerc(merc) && merc != CustomMercId) return 0;
    unsigned bank = HostMercPackVoice(merc);
    if ((!HostMercPackBound(merc) || bank != merc || HostMercPackInstalled(merc)) &&
        (guest_voice_own[bank] & mask)) {
        r->eax = bank;
        return 1;
    }
    r->eax = guest_profiles[merc * 0x5au + 0x4e];
    return 0;
}

/* loc_24D14 (a merc saying another merc's name, archive NAMES\<n>): ZF = 1 when the merc has his own
 * NAMES archive; the listing then also skips the test that stops everyone from number 64 up. */
void HookVoiceNames(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, voice_pick(r, 0x08));
}

/* loc_24E44 (battle sounds, archive SNDS\<n>): the own archive, or the one of the merc he speaks as. */
void HookVoiceBattle(HookRegs *r)
{
    HOOK_COUNT();
    (void)voice_pick(r, 0x10);
}

/* The native loader packs sounds by adding the lengths of preceding slots.
 * An empty soldier slot is skipped, so discard its old lengths as well as
 * its pointers before packing the new squad and the following enemy sounds. */
extern unsigned long guest_snd[];
void HookVoiceResetSquadBanks(HookRegs *r)
{
    (void)r;
    enum { FirstSquadSound = 45, SquadSlots = 8, SoundsPerSlot = 4 };
    memset(guest_snd + 2 + FirstSquadSound * 2, 0,
           SquadSlots * SoundsPerSlot * 2 * sizeof guest_snd[0]);
}
