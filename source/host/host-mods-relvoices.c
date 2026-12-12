#include "host-text.h"
/* Lines and reactions of the "likes" relation, taken from Deadly Games (patch-relvoices.ps1, see
 * docs\deadly-games-quirks-and-relations.md). Needs host-mods-quirks.c (guest_likes).
 *
 * A fourth kind of spoken line, "rel", next to the game's A.I.M., field and end-of-day lines, so
 * those keep their sizes (14, 33, 15 lines per merc):
 *
 *     <data folder>\voices\<merc>\stringtable.xml        STR_JAP_VOICE_REL_<line>
 *     <data folder>\voices\<merc>\rel\<line>[a|b]*.wav    8-bit mono PCM, 22050 Hz
 *
 *   rel 0  joins although he would refuse, because the merc he likes is on the team
 *          (Deadly Games A.I.M. line 15)
 *   rel 1  a teammate he likes has died (Deadly Games field line 11)
 *   rel 2  warns about a blocked gun shot
 *   rel 3  free
 *
 * At start this file writes EDT\RELQUOTE.EDT (99 mercs x 4 records of 200 bytes, the game's text
 * coding) and the speech archives REL\<merc> (entries "<merc>REL<line>[A|B].8") into the write
 * folder, for every merc 0-63 and 67-98 that has any of it; a line with a text and no recording
 * gets silence long enough to read it (as host-mods-voices.c does). guest_rel_lines[merc] bit
 * <line> tells the patched code which lines a merc has; a line he lacks is not spoken.
 * ja-relvoices-generated.txt lists the generated files; one whose source is gone is deleted.
 *
 * The reactions (called from the patched game code, cdecl, every register saved by the caller):
 *   guest_rel_died(dead, soldiers)   a team merc died: which teammates say rel 1 (bit per slot)
 *   guest_rel_fired(merc)  a merc was dismissed and took offence (the game set his
 *                                    "refuses to return"): who liked him asks 25 % more
 *   guest_rel_complain[merc]         1 = complain (turnover) at the next end of day
 *
 * HostModsApply() calls HostModsLoadRelVoices() after HostModsLoadVoices() and
 * HostModsLoadQuirks(). build-host.cmd has to compile and link this file.
 */
#include "host-sys.h"
#include "host-wav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-merc-packs.h"
#include "host-custom-merc.h"
#include "host-expanded-roster.h"
#include "host-campaign-save.h"

#define MERCS          256u
#define REL_LINES      4u
#define TEXT_RECORD    200u
#define ARCHIVE_PLACES 80u
#define PLACE_BYTES    32u
#define MAX_ENTRIES    (ARCHIVE_PLACES - 1u)
#define SPEECH_RATE    22050u
#define SOLDIER_BYTES  0x200u
#define TEAM_SLOTS     8u
#define PROFILE_BYTES  0x5Au
#define MARKER_NAME    "ja-relvoices-generated.txt"
#define MAX_GENERATED  MercPackVoiceEnd

extern unsigned char guest_likes[];       /* host-mods-quirks.c */
extern unsigned char guest_profiles[];    /* host-mods.c (patch-roster.ps1) */
unsigned char *HostReadGuestHdVoice(const char *path, unsigned long *size, unsigned long guest_rate);
int HostRegisterCustomHdVoice(const unsigned char *pcm, unsigned int length, const char *path);
const char *HostModsDataDir(void);        /* host-mods-data.c */

char guest_rel_text_name[16] = "RELQUOTE.EDT";   /* read by the game as EDT\RELQUOTE.EDT */
char guest_rel_folder[8] = "REL";               /* archive REL\<merc>, entry <merc>REL<line>.8 */
unsigned char guest_rel_lines[MercPackVoiceEnd]; /* bit <line>: the archive has rel line <line> */
unsigned char guest_rel_join = 0xFF;            /* merc that joins for his friend (set by the hire check) */
static unsigned int field_rel_line;             /* nonzero while the field-line routine speaks it */
unsigned char guest_rel_complain[MERCS];        /* 1 = complain at the next end of day */
unsigned int guest_rel_mask;                    /* result of guest_rel_died: team slots that speak */
static unsigned char raised[MERCS];             /* the 25 % was already added (Deadly Games: a flag) */

static uint32_t warned_shooter, warned_origin, warned_target;
static int warning_height = -1;
static int warning_speaking;

/* A new or loaded campaign starts without the raises and complaints of the previous one. */
void HostRelVoicesReset(void)
{
    warned_shooter = 0;
    memset(raised, 0, sizeof raised);
    memset(guest_rel_complain, 0, sizeof guest_rel_complain);
}

/* Campaign block JARELAT: one two-byte entry (merc, bit 0 = raised, bit 1 = complaint pending) per
 * merc that has either. Nothing is written when nobody has. Older builds stop at the unknown mark,
 * so the block goes last. */
void HostRelVoicesSave(HookRegs *r)
{
    static unsigned char block[12 + MERCS * 2];
    uint32_t length = 0;
    for (unsigned merc = 0; merc < MERCS; ++merc) {
        unsigned flags = (raised[merc] ? 1u : 0u) | (guest_rel_complain[merc] ? 2u : 0u);
        if (!flags) continue;
        block[12 + length++] = (unsigned char)merc;
        block[12 + length++] = (unsigned char)flags;
    }
    if (!length) return;
    memcpy(block, CampaignRelMark, 8);
    memcpy(block + 8, &length, sizeof length);
    HostCampaignWrite(r, block, 12 + length);
}

int HostRelVoicesLoad(HookRegs *r, uint32_t length)
{
    static unsigned char entries[MERCS * 2];
    if (!length || length > sizeof entries || (length & 1) || !HostCampaignRead(r, entries, length)) return 0;
    for (uint32_t i = 0; i < length; i += 2) {
        raised[entries[i]] = entries[i + 1] & 1;
        guest_rel_complain[entries[i]] = (entries[i + 1] >> 1) & 1;
    }
    return 1;
}

static int log_on = -1;
static int logging(void)
{
    if (log_on < 0) { const char *v = getenv("JA_QUIRK_LOG"); log_on = v && *v && *v != '0'; }
    return log_on;
}

/* ---- files ------------------------------------------------------------------------------------ */
struct sound { unsigned char *data; unsigned long size; char name[16]; };
static const char *write_root;
static char generated[MAX_GENERATED][24];
static unsigned int generated_count, recordings, text_only, mercs_with_lines;

static unsigned char *read_file(const char *path, unsigned long *size)
{
    FILE *file = NULL;
    if ((file = host_fopen(path, "rb")) == NULL) return NULL;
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

static unsigned char *read_wav(const char *path, unsigned long *size)
{
    unsigned long length = 0;
    unsigned char *file = read_file(path, &length);
    HostPcmWav wav;
    if (file && HostParsePcmWav(file, length, &wav) && wav.bits == 8 && wav.size) {
        memmove(file, wav.data, wav.size);
        *size = (unsigned long)wav.size;
        return file;
    }
    fprintf(stderr, "Relation voices: %s left out, not an 8-bit mono PCM WAV file\n", path);
    free(file);
    return NULL;
}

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
        FILE *file = NULL;
        if ((file = host_fopen(path, "wb")) != NULL) {
            good = fwrite(bytes, 1, size, file) == size;
            if (fclose(file) != 0) good = 0;
        }
        if (!good) fprintf(stderr, "Relation voices: could not write %s\n", path);
    }
    if (good && generated_count < MAX_GENERATED) host_strcpy(generated[generated_count++], sizeof generated[0], relative);
    return good;
}

static int write_archive(unsigned int merc, struct sound *entries, unsigned int count)
{
    char relative[24], name[16];
    host_snprintf(relative, sizeof relative, "%s" HOST_SEP "%u", guest_rel_folder, merc);
    host_snprintf(name, sizeof name, "%u", merc);
    unsigned long total = ARCHIVE_PLACES * PLACE_BYTES;
    for (unsigned int i = 0; i < count; ++i) total += entries[i].size;
    unsigned char *image = calloc(1, total);
    int good = 0;
    if (image) {
        host_strcpy((char *)image, 16, name);
        HostWriteLe32(image + 16, ARCHIVE_PLACES);
        HostWriteLe32(image + 20, count + 1u);
        unsigned long offset = ARCHIVE_PLACES * PLACE_BYTES;
        for (unsigned int i = 0; i < count; ++i) {
            unsigned char *place = image + (i + 1u) * PLACE_BYTES;
            host_strcpy((char *)place, 16, entries[i].name);
            HostWriteLe32(place + 16, offset);
            HostWriteLe32(place + 20, entries[i].size);
            memcpy(image + offset, entries[i].data, entries[i].size);
            offset += entries[i].size;
        }
        good = publish(relative, image, total);
        free(image);
    }
    return good;
}

static unsigned int load_texts(const char *folder, unsigned int merc, unsigned char *texts)
{
    HostTextPack *pack = HostTextPackRead(folder);
    if (!pack) return 0;
    unsigned int found = 0;
    for (unsigned int line = 0; line < REL_LINES; ++line) {
        const char *text = HostVoiceCue(pack, "REL", line);
        if (!text) continue;
        HostEncodeVoiceSubtitle(texts + (merc * REL_LINES + line) * TEXT_RECORD, TEXT_RECORD, text);
        found |= 1u << line;
    }
    HostTextPackFree(pack);
    return found;
}

struct Recordings { const char *folder; unsigned int merc, count, recorded; struct sound *entries; int hd; };

static int add_recording(const char *name, int is_dir, void *context)
{
    struct Recordings *r = context;
    char path[HOST_MAX_PATH + 64];
    const char *at = name;
    unsigned int line = 0;
    if (is_dir || *at < '0' || *at > '9') return 0;
    while (*at >= '0' && *at <= '9' && line < 1000u) line = line * 10u + (unsigned int)(*at++ - '0');
    char part = (char)(*at & ~0x20);
    part = (part == 'A' || part == 'B') && (at[1] == ' ' || at[1] == '.' || at[1] == '-' || at[1] == '_') ? part : 0;
    if (line >= REL_LINES || r->count >= MAX_ENTRIES) { fprintf(stderr, "Relation voices: %s\\rel\\%s left out, no such line\n", r->folder, name); return 0; }
    if (!r->hd && (HostIsCustomVoice(r->merc) || r->merc >= MercPackVoiceFirst) &&
        (r->recorded & (1u << line))) return 0;
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "%srel" HOST_SEP "%s",
                      r->folder, r->hd ? "hd" HOST_SEP : "", name) < 0) return 0;
    struct sound *s = &r->entries[r->count];
    char localized[HOST_MAX_PATH + 64];
    const char *chosen = HostLocalizedAssetPath(r->folder, path, localized, sizeof localized);
    s->data = r->hd ? HostReadGuestHdVoice(chosen, &s->size, SPEECH_RATE) : read_wav(chosen, &s->size);
    if (!s->data && chosen != path) {
        chosen = path;
        s->data = r->hd ? HostReadGuestHdVoice(chosen, &s->size, SPEECH_RATE) : read_wav(chosen, &s->size);
    }
    if (!s->data) return 0;
    char letter[2] = { part, 0 };
    host_snprintf(s->name, sizeof s->name, "%u%s%u%s.8", r->merc, guest_rel_folder, line, letter);
    int twice = 0;
    for (unsigned int i = 0; i < r->count; ++i) twice |= host_stricmp(r->entries[i].name, s->name) == 0;
    if (twice) { fprintf(stderr, "Relation voices: %s left out, a second recording for %s\n", path, s->name); free(s->data); return 0; }
    if (r->hd) HostRegisterCustomHdVoice(s->data, (unsigned int)s->size, chosen);
    r->recorded |= 1u << line;
    ++r->count;
    ++recordings;
    return 0;
}

static void load_merc(const char *voices, unsigned int merc, unsigned char *texts)
{
    char fallback[HOST_MAX_PATH + 32], rel[HOST_MAX_PATH + 32];
    static struct sound entries[MAX_ENTRIES];
    const char *folder = HostMercPackVoiceFolder(merc);
    if (!folder && HostIsCustomVoice(merc)) {
        if (!HostCustomMercVoiceFolder(merc, voices, fallback, sizeof fallback)) return;
        folder = fallback;
    }
    if (!folder) {
        if (merc >= MercPackVoiceFirst ||
            host_snprintf(fallback, sizeof fallback, "%s" HOST_SEP "%u", voices, merc) < 0) return;
        folder = fallback;
    }
    unsigned int with_text = load_texts(folder, merc, texts);
    struct Recordings found = { folder, merc, 0, 0, entries, 0 };
    if ((HostIsCustomVoice(merc) || merc >= MercPackVoiceFirst) &&
        host_snprintf(rel, sizeof rel, "%s" HOST_SEP "hd" HOST_SEP "rel", folder) >= 0) {
        found.hd = 1;
        host_list_dir(rel, "*.wav", add_recording, &found);
        found.hd = 0;
    }
    if (host_snprintf(rel, sizeof rel, "%s" HOST_SEP "rel", folder) >= 0) host_list_dir(rel, "*.wav", add_recording, &found);
    unsigned int count = found.count, recorded = found.recorded;
    for (unsigned int line = 0; line < REL_LINES && count < MAX_ENTRIES; ++line) {
        if (!(with_text & (1u << line)) || (recorded & (1u << line))) continue;
        struct sound *s = &entries[count];
        unsigned long length = (unsigned long)strlen((const char *)texts + (merc * REL_LINES + line) * TEXT_RECORD);
        s->size = SPEECH_RATE + length * (SPEECH_RATE * 6u / 100u);
        s->data = malloc(s->size);
        if (!s->data) continue;
        memset(s->data, 0x80, s->size);
        host_snprintf(s->name, sizeof s->name, "%u%s%u.8", merc, guest_rel_folder, line);
        ++count;
        ++text_only;
    }
    /* a line is spoken only when it has a text (a recording alone would show an empty box) */
    if (count && write_archive(merc, entries, count)) {
        guest_rel_lines[merc] = (unsigned char)with_text;
        if (with_text) ++mercs_with_lines;
    }
    for (unsigned int i = 0; i < count; ++i) free(entries[i].data);
}

static void settle_generated(void)
{
    char path[HOST_MAX_PATH + 32], line[64];
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "%s", write_root, MARKER_NAME) < 0) return;
    FILE *file = NULL;
    if ((file = host_fopen(path, "r")) != NULL) {
        while (fgets(line, sizeof line, file)) {
            char old[HOST_MAX_PATH + 64];
            size_t length = strcspn(line, "\r\n");
            line[length] = 0;
            if (!length || line[0] == '#' || strstr(line, "..") || strchr(line, ':') ||
                strchr(line, HOST_SEP_CHAR == '\\' ? '/' : '\\') ||
                !strchr(line, HOST_SEP_CHAR) || strchr(line, HOST_SEP_CHAR) != strrchr(line, HOST_SEP_CHAR)) continue;
            unsigned int i = 0;
            while (i < generated_count && host_stricmp(generated[i], line) != 0) ++i;
            if (i == generated_count && host_snprintf(old, sizeof old, "%s" HOST_SEP "%s", write_root, line) >= 0 && host_delete_file(old))
                fprintf(stderr, "Relation voices: removed generated %s\n", old);
        }
        fclose(file);
    }
    if (!generated_count) { host_delete_file(path); return; }
    if ((file = host_fopen(path, "w")) == NULL) return;
    fputs("# Files the game generated here from data\\voices (relation lines). Do not edit.\n", file);
    for (unsigned int i = 0; i < generated_count; ++i) fprintf(file, "%s\n", generated[i]);
    fclose(file);
}

void HostModsLoadRelVoices(void)
{
    char voices[HOST_MAX_PATH + 32], relative[32];
    memset(guest_rel_lines, 0, sizeof guest_rel_lines);
    write_root = getenv("JA_ASSET_CACHE");
    const char *data = HostModsDataDir();
    if (!write_root || !*write_root) { fprintf(stderr, "Relation voices: off, JA_ASSET_CACHE is not set\n"); return; }
    unsigned char *texts = calloc(MercPackVoiceEnd * REL_LINES, TEXT_RECORD);
    if (texts && data && host_snprintf(voices, sizeof voices, "%s" HOST_SEP "voices", data) >= 0) {
        for (unsigned int merc = 0; merc < 99u; ++merc)
            if (merc < 64u || merc >= 67u) load_merc(voices, merc, texts);
        for (unsigned bank = CustomVoiceFirst; bank < CustomVoiceEnd; ++bank)
            load_merc(voices, bank, texts);
        for (unsigned bank = MercPackVoiceFirst; bank < MercPackVoiceEnd; ++bank)
            load_merc(voices, bank, texts);
        host_snprintf(relative, sizeof relative, "EDT" HOST_SEP "%s", guest_rel_text_name);
        if (mercs_with_lines && !publish(relative, texts, MercPackVoiceEnd * REL_LINES * TEXT_RECORD))
            memset(guest_rel_lines, 0, sizeof guest_rel_lines);
    }
    free(texts);
    settle_generated();
    fprintf(stderr, "Relation voices: %u mercs with lines, %u recordings, %u lines as text only\n", mercs_with_lines, recordings, text_only);
}

/* ---- reactions -------------------------------------------------------------------------------- */
static unsigned char *on_team(unsigned int merc)
{
    unsigned capacity = HostRosterCapacity();
    for (unsigned slot = 0; slot < capacity; ++slot) {
        unsigned char *s = guest_ptr(HostRosterRecord(slot));
        if (s[0x182] && s[0x179] == merc && (signed char)s[0x183] > 0) return s;
    }
    return NULL;
}

/* Deadly Games loc_4B650 (loop at loc_4BA5F): every member of the dead merc's team, other than
 * him, who is on the team (+0x1A9), present (+0x1AA), not out (+0x1A2) and not dying (+0x1C2),
 * has 15 life or more and likes him, says field line 11 (queued by loc_21FB8, 5 s later).
 * Here: on the team (+0x182), not dying (+0x188), life (+0x183) 15 or more, likes him, has rel 1. */
unsigned int guest_rel_died(const unsigned char *dead, const unsigned char *soldiers)
{
    unsigned int merc = dead[0x179];
    guest_rel_mask = 0;
    if (merc >= MERCS) return 0;
    for (unsigned int slot = 0; slot < TEAM_SLOTS; ++slot) {
        const unsigned char *s = soldiers + slot * SOLDIER_BYTES;
        unsigned int who = s[0x179];
        if (s == dead || !s[0x182] || s[0x188] || (signed char)s[0x183] < 15 || who >= MERCS || guest_likes[who] != merc) continue;
        unsigned bank = HostMercPackVoice(who);
        if (guest_rel_lines[bank] & 2u) guest_rel_mask |= 1u << slot;
        if (logging()) fprintf(stderr, "RELATIONS died: merc %d (slot %u) liked merc %u: %s\n", who, slot, merc,
                               (guest_rel_lines[bank] & 2u) ? "says rel 1" : "has no rel 1 line, silent");
    }
    if (logging()) fflush(stderr);
    return guest_rel_mask;
}

/* Deadly Games loc_589A4 -> loc_58CA4: a merc is let go before he served his minimum and takes
 * offence (refuses to return); every merc who likes him gets a flag (2 = on the team then,
 * 1 = not), which adds 25 % of his fee to what he asks (loc_88F98) and, on the team, makes him
 * complain. Here the trigger is the game's own "takes offence" (loc_5097C sets profile byte 61),
 * the 25 % goes onto the profile fee once, and a liker on the team complains at the next end of
 * day (turnover). A liker on the team gets it on his contract salary (+0x110) too: the game copies
 * that over the profile fee at every end of day (loc_65B40), which would take the raise back. */
static void guest_rel_fired(int merc)
{
    if (merc < 0 || (unsigned int)merc >= MERCS) return;
    for (unsigned int who = 0; who < MERCS; ++who) {
        if ((who >= 64u && who < 67u) || who == (unsigned int)merc || guest_likes[who] != (unsigned int)merc) continue;
        unsigned char *profile = guest_profiles + who * PROFILE_BYTES;
        unsigned char *member = on_team(who);
        const unsigned char *from = member ? member + 0x110 : profile + 0x28;
        unsigned int fee = from[0] | (from[1] << 8), before = fee;
        if (!raised[who]) {
            fee += (fee * 25u) / 100u;
            if (fee > 0xFFFFu) fee = 0xFFFFu;
            profile[0x28] = (unsigned char)fee;
            profile[0x29] = (unsigned char)(fee >> 8);
            if (member) memcpy(member + 0x110, profile + 0x28, 2);
            raised[who] = 1;
        }
        if (member) guest_rel_complain[who] = 1;
        if (logging()) fprintf(stderr, "RELATIONS fired: merc %u liked merc %d: fee %u -> %u%s\n", who, merc, before, fee,
                               member ? ", on the team: complains at the end of the day" : "");
    }
    if (logging()) fflush(stderr);
}

void guest_rel_log(int kind, int a, int b)
{
    if (!logging()) return;
    if (kind == 1) fprintf(stderr, "RELATIONS hire: merc %d joins for his friend and says rel 0\n", a);
    else if (kind == 2) fprintf(stderr, "RELATIONS complaint: merc %d complains (turnover) about the friend who was let go\n", a);
    else if (kind == 3) fprintf(stderr, "RELATIONS field: slot %d says rel 1 (friend died)\n", a);
    else fprintf(stderr, "RELATIONS %d: %d %d\n", kind, a, b);
    fflush(stderr);
}

/* ---- the hooks of patch-relvoices.ps1 ----------------------------------------------------------
 * One HOST_HOOK line in the listing each (host-hook.h). The hire check (R0, which merc joins for
 * his friend) and the complaint (R3) are part of HookQuirkHire and HookQuirkComplaint in
 * host-mods-quirks.c, which share guest_rel_join and guest_rel_complain with this file. */
#include "host-hook-util.h"

GUEST_LABEL(loc_FA958);   /* the soldier records, slot 0 */
GUEST_LABEL(loc_903AC);
GUEST_LABEL(loc_92DEC);   /* the slot's queue entry */
GUEST_LABEL(loc_299B8);   /* a merc speaks a field line */
GUEST_LABEL(loc_1B2A4);   /* queues a line (DG loc_21FB8) */
GUEST_LABEL(loc_580CC);   /* cover along a gun projectile path */
GUEST_LABEL(loc_27D24);   /* tactical message */
GUEST_LABEL(loc_284F1B);  /* tactical pointer mode */
GUEST_LABEL(loc_1C464);   /* refresh the pointer for that mode */
extern unsigned char guest_items[];
int HostWpnHasProjectileAction(unsigned item);
unsigned int HostCustomMercVoiceAlias(unsigned int merc);

static unsigned int field_voice_bank(unsigned int merc)
{
    unsigned int alias = HostCustomMercVoiceAlias(merc);
    return alias != merc ? alias : HostMercPackVoice(merc);
}

/* R0, loc_22014 (A.I.M. hire; al = merc, ebx = line, edx = the line's text record; stack at the
 * call of loc_24F08: [esp] text buffer, [esp+4] kind): line 10 "joins" becomes rel 0 when the merc
 * joined for his friend. The note is used up at the next call. */
void HookRelAimLine(HookRegs *r)
{
    HOOK_COUNT();
    unsigned int merc = r->eax & 0xffu;
    unsigned bank = HostMercPackVoice(merc);
    if (r->ebx == 0xa && merc == guest_rel_join && (guest_rel_lines[bank] & 0x1u)) {
        G32(HOOK_ESP(r) + 0x4) = 0xb;
        G32(HOOK_ESP(r) + 0x8) = bank;
        r->edx = bank << 2;
        r->ebx = 0;
        guest_rel_log(1, (int)r->eax, 0);
    }
    guest_rel_join = 0xff;
}

/* R1, loc_299B8 field line routine (edi = merc; stack at the call of loc_24F08: [esp] text buffer,
 * [esp+4] kind): a field relation line uses kind 11 and the selected voice archive. */
void HookRelFieldLine(HookRegs *r)
{
    HOOK_COUNT();
    unsigned int line = field_rel_line;
    if (!line) return;
    field_rel_line = 0;
    G32(HOOK_ESP(r) + 0x4) = 0xb;
    unsigned bank = field_voice_bank(r->edi);
    G32(HOOK_ESP(r) + 0x8) = bank;
    r->edx = bank * 4u;
    r->ebx = line;
}

/* R1, loc_1B3B0 (the slot's queued line, dl): line 0x40 is rel 1, spoken through loc_299B8 (esi =
 * soldier). ZF = 1: done (jz loc_1B4C7). */
void HookRelQueue(HookRegs *r)
{
    HOOK_COUNT();
    unsigned int line = r->edx & 0xffu;
    hook_flags_cmp(r, line, 0x40, 8);
    if (line != 0x40) return;
    guest_rel_log(3, G8(r->esi + 0x17a), 0);
    HookRegs g = *r;
    uint32_t args[1] = { 1 };
    g.ecx = GL(loc_903AC);
    g.ebx = (uint32_t)(GS32(GL(loc_92DEC)) >> 0x10);
    g.edx = 0xb;
    g.eax = r->esi;
    field_rel_line = 1;
    host_guest_call(&g, GL(loc_299B8), 1, args);
    field_rel_line = 0;
    hook_take_regs(r, &g);
    hook_set_flag(r, HOOK_ZF, 1);
}

/* The native AI checks a random target height. Sampling fixed heights leaves the
 * live shot roll alone and keeps the warning stable on repeated orders. */
void HookWarningLofSample(HookRegs *r)
{
    if (warning_height >= 0) r->eax = (uint32_t)warning_height;
    hook_set_flag(r, HOOK_CF, warning_height >= 0);
}

static int shot_cover_chance(const HookRegs *r)
{
    unsigned int sum = 0;
    for (warning_height = 250; warning_height <= 750; warning_height += 250) {
        HookRegs g = *r;
        g.eax = r->esi;
        g.edx = r->edi;
        g.ebx = 0;
        host_guest_call(&g, GL(loc_580CC), 0, NULL);
        sum += g.eax & 0xffu;
    }
    warning_height = -1;
    return (int)(sum / 3u);
}

void HookClearShotWarning(HookRegs *r)
{
    (void)r;
    warned_shooter = 0;
}

/* Ordinary field dialogue can focus the speaker after closing. Keep the
 * existing view and aim point for a refused shot. */
void HookKeepShotWarningView(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, warning_speaking);
}

/* Valid player attack click in turns, before entering the native fire order. */
void HookWarnBlockedShot(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_CF, 0);
    if (warning_height >= 0 || G8(r->esi + 0x17a) >= TEAM_SLOTS || r->edi >= 56u * 56u) return;
    unsigned int item = G8(r->esi);
    if (guest_items[item * 12u] != 0x92u || HostWpnHasProjectileAction(item)) return;

    unsigned int origin = G16(r->esi + 0x114);
    int chance = shot_cover_chance(r);
    if (logging()) fprintf(stderr, "Shot warning: tile %u to %u, cover %d%%\n", origin, r->edi, chance);
    if (chance >= 10) {
        warned_shooter = 0;
        return;
    }
    if (warned_shooter == r->esi && warned_origin == origin && warned_target == r->edi) return;
    warned_shooter = r->esi;
    warned_origin = origin;
    warned_target = r->edi;

    unsigned int merc = G8(r->esi + 0x179);
    unsigned int bank = field_voice_bank(merc);
    HookRegs g = *r;
    if (bank < MercPackVoiceEnd && (guest_rel_lines[bank] & 4u)) {
        uint32_t args[1] = { 1 };
        g.eax = r->esi;
        g.edx = 0xb;
        g.ebx = 0x40;
        g.ecx = GL(loc_903AC);
        unsigned int mode = G8(GL(loc_284F1B));
        field_rel_line = 2;
        warning_speaking = 1;
        host_guest_call(&g, GL(loc_299B8), 1, args);
        warning_speaking = 0;
        field_rel_line = 0;
        if (G8(GL(loc_284F1B)) != mode) {
            G8(GL(loc_284F1B)) = (unsigned char)mode;
            g = *r;
            g.eax = r->esi;
            host_guest_call(&g, GL(loc_1C464), 0, NULL);
        }
    } else {
        g.eax = guest_addr(HostText("STR_JAP_TACTICAL_NO_CLEAR_SHOT", "No clear shot!"));
        host_guest_call(&g, GL(loc_27D24), 0, NULL);
    }
    if (logging()) fprintf(stderr, "Shot warning: withheld gun order, voice %u\n", bank);
    hook_set_flag(r, HOOK_CF, 1);
}

/* R1, a team merc died (loc_3A66B; esi = him): every teammate who liked him queues rel 1 (loc_1B2A4
 * = DG loc_21FB8) as line 0x40. */
void HookRelDied(HookRegs *r)
{
    HOOK_COUNT();
    guest_rel_died(guest_ptr(r->esi), guest_ptr(GL(loc_FA958)));
    for (unsigned int slot = 0; slot < 8; ++slot) {
        if (!(guest_rel_mask & (1u << slot))) continue;
        HookRegs g = *r;
        uint32_t args[1] = { 0 };
        g.eax = slot;
        g.edx = 0x40;
        g.ebx = 0;
        g.ecx = 0xc41;
        host_guest_call(&g, GL(loc_1B2A4), 1, args);
    }
}

/* R2, loc_5097C: a merc was dismissed and took offence (esi = soldier). */
void HookRelFired(HookRegs *r)
{
    HOOK_COUNT();
    guest_rel_fired((int)G8(r->esi + 0x179));
}
