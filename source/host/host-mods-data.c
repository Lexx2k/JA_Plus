#include "host-text.h"
/* Reads the editable data files of the game before it starts.
 *
 * The data folder is %JA_DATA_DIR%, or the folder "data" next to the running exe. Its layout is
 * defined by editor\data-format.js; host-mods-fields.h is generated from that file, so the
 * editor and this loader agree on the field names and where each field lives in a record.
 *
 *   mercs.json            base profiles and biographies
 *   mercs/<folder>/       drop-in profile, stringtable, portraits and optional speech
 *   items.json            item records, weapon records, "behaves like" or "deadlyGames" (the
 *                         item's number in Deadly Games: it then behaves as there, see
 *                         host-mods.c), names and descriptions
 *   recipes.json          the whole recipe list
 *   portraits\<id>.png    portrait of added merc <id> (67..97): the 148x69 sheet (face 56x50 at
 *                         the top left, three eye frames 46x23 at x 56, three mouth frames
 *                         46x20 at x 102), or just the 56x50 face
 *   portraits\<id>-face.png  its small face, 28x29; made from the portrait when missing
 *   pictures\<n>.png      extra item picture <n> (host-mods-pictures.c reads those)
 *
 * A missing folder, file, entry or field leaves the game's original value in place. A JSON file
 * that does not parse is ignored as a whole (with a line on stderr saying where it broke), so
 * the game never runs on half of an edit.
 *
 * Item and recipe tables live in host arrays (host-mods.c) and are changed there directly.
 * Profiles, texts and portraits are different: the game loads them from files itself, and
 * host.c makes it look in JA_ASSET_CACHE before the installed game. So for those this loader
 * builds the complete file (the installed one with the data applied) and writes it to
 *
 *     <JA_ASSET_CACHE>\EDT\NEWPROF.EDT    99 profiles of 90 bytes          (from mercs.json)
 *     <JA_ASSET_CACHE>\EDT\BIOQUOTE.EDT   256 biographies of 320 bytes    (from mercs.json and packs)
 *     <JA_ASSET_CACHE>\EDT\INVQUOTE.EDT   256 item texts of 270 bytes     (from items.json)
 *     <JA_ASSET_CACHE>\DAT\MAIN.DAT       installed archive + portraits   (from portraits\*.png)
 *
 * THESE FOUR FILES ARE GENERATED. They are overwritten on every start that has data for them;
 * edit the data folder, not them. ja-data-generated.txt in JA_ASSET_CACHE records which of them
 * this loader wrote (with size and checksum). When the source of a recorded file is gone, the
 * file is deleted so the game falls back to the installed one, but only while it still is the
 * file that was written: a file somebody replaced since then is left alone. Nothing else in
 * JA_ASSET_CACHE is ever touched.
 *
 * HostModsApply() calls HostModsLoadData() once the host arrays hold the original tables.
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-custom-merc.h"
#include "host-mods-fields.h"
#include "host-merc-packs.h"
#include "host-campaign-save.h"
#include "host-sys.h"

_Static_assert(CustomMercId == DATA_CUSTOM_MERC_ID, "The editor and host must reserve the same merc slot");

extern unsigned char guest_item_pockets[256]; /* host-mods-weapons.c */

extern unsigned char guest_items[DATA_ITEM_SLOTS * DATA_ITEM_RECORD];
extern unsigned char guest_weapons[DATA_ITEM_SLOTS * DATA_WEAPON_RECORD];
extern unsigned char guest_like[DATA_ITEM_SLOTS];
extern unsigned char guest_dg_item[DATA_ITEM_SLOTS];
extern unsigned char guest_recipes[DATA_RECIPE_SLOTS * 4];
extern unsigned char guest_extra_faces[];
extern unsigned char guest_profiles[];

#define COUNT(a)          ((int)(sizeof(a) / sizeof((a)[0])))
#define JSON_LIMIT        (16u << 20)   /* far above any real data file; stops a stray huge file */
#define ARCHIVE_LIMIT     (64u << 20)
#define ARCHIVE_PLACES    512u          /* patch-roster.ps1; the original reads 160 */
#define FACE_WIDTH        28
#define FACE_HEIGHT       29
#define FACE_COLUMNS      11
#define FACE_SHEET_WIDTH  320
#define ITEM_NONE         255           /* the game uses 0xFF as "no item", so it cannot be an item */
#define MARKER_NAME       "ja-data-generated.txt"

/* ---- files ---------------------------------------------------------------------------------- */

static int join(char out[HOST_MAX_PATH], const char *folder, const char *name)
{
    return host_snprintf(out, HOST_MAX_PATH, "%s" HOST_SEP "%s", folder, name) >= 0;
}

const char *HostModsDataDir(void)
{
    static char folder[HOST_MAX_PATH];
    static int known;
    if (!known) {
        known = 1;
        size_t length = host_getenv("JA_DATA_DIR", folder, HOST_MAX_PATH);
        if (length == 0 || length >= HOST_MAX_PATH) {
            /* Next to the exe rather than in the current directory: the current directory is
             * the installed original game, which stays untouched. */
            folder[0] = '\0';
            length = host_exe_path(folder, HOST_MAX_PATH);
            char *slash = length && length < HOST_MAX_PATH ? strrchr(folder, HOST_SEP_CHAR) : NULL;
            if (!slash || (size_t)(slash - folder) + sizeof HOST_SEP "data" > HOST_MAX_PATH) folder[0] = '\0';
            else memcpy(slash, HOST_SEP "data", sizeof HOST_SEP "data");
        }
    }
    return folder[0] ? folder : NULL;
}

/* The whole file in one allocation with a NUL after it, or NULL if it is missing, empty beyond
 * reading or larger than limit. */
static unsigned char *read_file(const char *path, size_t limit, size_t *size)
{
    FILE *file;
    if ((file = host_fopen(path, "rb")) == NULL) return NULL;
    unsigned char *bytes = NULL;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (length >= 0 && (size_t)length <= limit && fseek(file, 0, SEEK_SET) == 0) {
        bytes = malloc((size_t)length + 1);
        if (bytes && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
            free(bytes);
            bytes = NULL;
        }
    }
    fclose(file);
    if (bytes) {
        bytes[length] = '\0';
        *size = (size_t)length;
    }
    return bytes;
}

static unsigned char *read_data_file(const char *name, size_t limit, size_t *size)
{
    char path[HOST_MAX_PATH];
    const char *folder = HostModsDataDir();
    return folder && join(path, folder, name) ? read_file(path, limit, size) : NULL;
}

/* Start of a generated file: the installed one (current directory, never the copy in
 * JA_ASSET_CACHE, which may be our own earlier output), zero-filled up to the larger size. */
static int read_installed(const char *name, unsigned char *out, size_t room)
{
    size_t size;
    unsigned char *bytes = read_file(name, ARCHIVE_LIMIT, &size);
    if (!bytes) return 0;
    memset(out, 0, room);
    memcpy(out, bytes, size < room ? size : room);
    free(bytes);
    return 1;
}

/* ---- generated files ------------------------------------------------------------------------ */

enum { GEN_PROFILES, GEN_BIOS, GEN_ITEM_TEXT, GEN_ARCHIVE,
       GEN_SIGN_TEXT, GEN_WALL_TEXT, GEN_INTRO_TEXT, GEN_JACK_TEXT, GEN_QUEST_TEXT,
       GEN_BRENDA_TEXT, GEN_NATIVE_TEXT, GEN_SANTINO_TEXT, GEN_COUNT };
static const char *const generated_names[GEN_COUNT] = {
    "EDT" HOST_SEP "NEWPROF.EDT", "EDT" HOST_SEP "BIOQUOTE.EDT", "EDT" HOST_SEP "INVQUOTE.EDT", "DAT" HOST_SEP "MAIN.DAT",
    "EDT" HOST_SEP "SIGQUOTE.EDT", "EDT" HOST_SEP "WALQUOTE.EDT",
    "EDT" HOST_SEP "INTQUOTE.EDT", "EDT" HOST_SEP "JACQUOTE.EDT", "EDT" HOST_SEP "QSTQUOTE.EDT",
    "EDT" HOST_SEP "BREQUOTE.EDT", "EDT" HOST_SEP "NATQUOTE.EDT", "EDT" HOST_SEP "SANQUOTE.EDT",
};
static struct Generated {
    int listed, current;             /* in the marker of the last run / produced by this run */
    unsigned long size, hash;
} generated[GEN_COUNT];
static char write_root[HOST_MAX_PATH];    /* empty: no JA_ASSET_CACHE, nothing can be generated */

static unsigned long checksum(const unsigned char *bytes, size_t size)
{
    unsigned long hash = 2166136261ul;   /* FNV-1a: enough to tell "still our file" from "replaced" */
    for (size_t i = 0; i < size; ++i) hash = ((hash ^ bytes[i]) * 16777619ul) & 0xFFFFFFFFul;
    return hash;
}

/* Returns 2 if the file already had this content, 1 if it was written, 0 if that failed. */
static int write_if_different(const char *path, const unsigned char *bytes, size_t size)
{
    size_t old_size;
    unsigned char *old = read_file(path, ARCHIVE_LIMIT, &old_size);
    int same = old && old_size == size && memcmp(old, bytes, size) == 0;
    free(old);
    if (same) return 2;
    FILE *file;
    if ((file = host_fopen(path, "wb")) == NULL) return 0;
    int ok = fwrite(bytes, 1, size, file) == size;
    if (fclose(file) != 0) ok = 0;
    return ok;
}

static void read_marker(void)
{
    char path[HOST_MAX_PATH], line[512];
    size_t length = host_getenv("JA_ASSET_CACHE", write_root, HOST_MAX_PATH);
    if (length == 0 || length >= HOST_MAX_PATH) write_root[0] = '\0';
    memset(generated, 0, sizeof generated);
    FILE *file;
    if (!write_root[0] || !join(path, write_root, MARKER_NAME) || (file = host_fopen(path, "r")) == NULL) return;
    while (fgets(line, sizeof line, file)) {
        char name[64];
        unsigned long size, hash;
        if (sscanf(line, "%63s %lu %lx", name, &size, &hash) != 3) continue;
        /* Only the names this loader can generate count, whatever else the file may say. */
        for (int i = 0; i < GEN_COUNT; ++i) {
            if (host_stricmp(name, generated_names[i]) != 0) continue;
            generated[i].listed = 1;
            generated[i].size = size;
            generated[i].hash = hash;
        }
    }
    fclose(file);
}

/* Writes one of the generated files and returns a word for the summary line. */
static const char *publish(int which, const unsigned char *bytes, size_t size)
{
    char path[HOST_MAX_PATH], folder[HOST_MAX_PATH];
    if (!write_root[0]) return "not written (JA_ASSET_CACHE is not set)";
    if (!join(path, write_root, generated_names[which])) return "not written (path too long)";
    host_mkdir(write_root);
    memcpy(folder, path, sizeof folder);
    *strrchr(folder, HOST_SEP_CHAR) = '\0';
    host_mkdir(folder);
    int result = write_if_different(path, bytes, size);
    if (!result) return "NOT WRITTEN (cannot write the file)";   /* the old record, if any, stays */
    generated[which].current = 1;
    generated[which].size = (unsigned long)size;
    generated[which].hash = checksum(bytes, size);
    return result == 2 ? "unchanged" : "written";
}

/* Removes what an earlier run generated and this run did not, then records the present state. */
static void settle_generated(void)
{
    char path[HOST_MAX_PATH], text[1024];
    if (!write_root[0]) return;
    int length = host_snprintf(text, sizeof text,
        "# Files the game generated here from its data folder (name, size, checksum).\n"
        "# A listed file is deleted when its data file is removed. Do not edit.\n");
    int listed = 0;
    for (int i = 0; i < GEN_COUNT; ++i) {
        struct Generated *g = &generated[i];
        if (!g->current && g->listed && join(path, write_root, generated_names[i])) {
            size_t size;
            unsigned char *bytes = read_file(path, ARCHIVE_LIMIT, &size);
            int ours = bytes && size == g->size && checksum(bytes, size) == g->hash;
            free(bytes);
            if (ours && host_delete_file(path)) fprintf(stderr, "Data: removed generated %s (its data is gone)\n", path);
            else if (ours) g->current = 1;   /* could not delete: keep the record for next time */
            else if (bytes) fprintf(stderr, "Data: kept %s (changed since it was generated)\n", path);
        }
        if (!g->current) continue;
        ++listed;
        int more = host_snprintf(text + length, sizeof text - (size_t)length, "%s %lu %08lx\n",
                               generated_names[i], g->size, g->hash);
        if (more > 0) length += more;
    }
    if (!join(path, write_root, MARKER_NAME)) return;
    if (listed) write_if_different(path, (const unsigned char *)text, (size_t)length);
    else host_delete_file(path);   /* our own marker; absent when nothing is generated */
}

/* ---- JSON ----------------------------------------------------------------------------------- */

enum { J_NULL, J_FALSE, J_TRUE, J_NUMBER, J_STRING, J_ARRAY, J_OBJECT };

typedef struct Json {
    int type;
    double number;
    const unsigned char *text;   /* J_STRING: Latin-1 bytes, NUL after them */
    size_t length;
    const char *key;             /* name of this value when it is a member of an object */
    struct Json *first, *next;   /* J_ARRAY, J_OBJECT: first child; next value in the parent */
} Json;

typedef struct JsonBlock { struct JsonBlock *next; int used; Json values[1024]; } JsonBlock;

typedef struct JsonFile {
    unsigned char *bytes;        /* the file; strings are decoded in place and stay in here */
    unsigned char *at, *end;
    JsonBlock *blocks;
    const char *reason;          /* first error */
    size_t reason_at;
    int depth;
} JsonFile;

static Json *json_fail(JsonFile *f, const unsigned char *where, const char *reason)
{
    if (!f->reason) {
        f->reason = reason;
        f->reason_at = (size_t)(where - f->bytes);
    }
    return NULL;
}

static Json *json_new(JsonFile *f, int type)
{
    if (!f->blocks || f->blocks->used == COUNT(f->blocks->values)) {
        JsonBlock *block = malloc(sizeof *block);
        if (!block) return json_fail(f, f->at, "out of memory");
        block->next = f->blocks;
        block->used = 0;
        f->blocks = block;
    }
    Json *value = &f->blocks->values[f->blocks->used++];
    memset(value, 0, sizeof *value);
    value->type = type;
    return value;
}

static void json_space(JsonFile *f)
{
    while (f->at < f->end && (*f->at == ' ' || *f->at == '\t' || *f->at == '\r' || *f->at == '\n')) ++f->at;
}

static int hex4(const unsigned char *p, const unsigned char *end, unsigned *value)
{
    if (end - p < 4) return 0;
    *value = 0;
    for (int i = 0; i < 4; ++i) {
        unsigned c = p[i], digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'f') digit = (c | 0x20) - 'a' + 10;
        else return 0;
        *value = *value * 16 + digit;
    }
    return 1;
}

/* Decodes the string that starts at the opening quote f->at, in place: the decoded form is
 * never longer than the source, and the game's text is one byte per character anyway. UTF-8
 * and \u escapes above 255 become '?'. A byte that is not valid UTF-8 is taken as the Latin-1
 * character it most likely is (a file saved by an editor in the Windows code page). */
static int json_string(JsonFile *f, const unsigned char **text, size_t *length)
{
    unsigned char *read = f->at + 1, *write = read;
    *text = write;
    for (;;) {
        if (read >= f->end) return json_fail(f, f->at, "string without closing quote") != NULL;
        unsigned c = *read++;
        if (c == '"') break;
        if (c < 0x20) return json_fail(f, read - 1, "line break or control character in a string") != NULL;
        if (c == '\\') {
            if (read >= f->end) return json_fail(f, f->at, "string without closing quote") != NULL;
            c = *read++;
            switch (c) {
            case '"': case '\\': case '/': break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'u': {
                unsigned low;
                if (!hex4(read, f->end, &c)) return json_fail(f, read - 2, "\\u needs four hex digits") != NULL;
                read += 4;
                /* A surrogate pair is one character; it is above 255 either way. */
                if (c >= 0xD800 && c <= 0xDBFF && f->end - read >= 6 && read[0] == '\\' && read[1] == 'u' &&
                    hex4(read + 2, f->end, &low) && low >= 0xDC00 && low <= 0xDFFF) read += 6;
                break;
            }
            default: return json_fail(f, read - 2, "unknown escape in a string") != NULL;
            }
        } else if (c >= 0xC0 && c < 0xF8) {
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            unsigned point = c & (0x3Fu >> more);
            int valid = f->end - read >= more;
            for (int i = 0; valid && i < more; ++i) {
                if ((read[i] & 0xC0) != 0x80) valid = 0;
                else point = (point << 6) | (read[i] & 0x3Fu);
            }
            if (valid) {
                read += more;
                c = point;
            }
        }
        *write++ = (unsigned char)(c > 255 ? '?' : c);
    }
    *write = '\0';   /* at or before the closing quote, which is behind us */
    *length = (size_t)(write - *text);
    f->at = read;
    return 1;
}

static Json *json_number(JsonFile *f)
{
    const unsigned char *p = f->at;
    if (*p == '-') ++p;
    if (*p == '0') ++p;
    else if (*p >= '1' && *p <= '9') while (*p >= '0' && *p <= '9') ++p;
    else return json_fail(f, f->at, "a value was expected here");
    if (*p == '.') {
        if (p[1] < '0' || p[1] > '9') return json_fail(f, p, "digits expected after the decimal point");
        for (++p; *p >= '0' && *p <= '9'; ++p) {}
    }
    if (*p == 'e' || *p == 'E') {
        ++p;
        if (*p == '+' || *p == '-') ++p;
        if (*p < '0' || *p > '9') return json_fail(f, p, "digits expected in the exponent");
        while (*p >= '0' && *p <= '9') ++p;
    }
    Json *value = json_new(f, J_NUMBER);
    if (!value) return NULL;
    value->number = strtod((const char *)f->at, NULL);   /* the buffer ends in a NUL */
    f->at = (unsigned char *)p;
    return value;
}

static Json *json_value(JsonFile *f)
{
    json_space(f);
    if (f->at >= f->end) return json_fail(f, f->at, "the file ends where a value was expected");
    unsigned char c = *f->at;
    if (c == '{' || c == '[') {
        unsigned char close = c == '{' ? '}' : ']';
        Json *parent = json_new(f, c == '{' ? J_OBJECT : J_ARRAY), **link;
        if (!parent) return NULL;
        /* Recursion follows the nesting of the file; real data is three levels deep. */
        if (++f->depth > 64) return json_fail(f, f->at, "nested too deeply");
        link = &parent->first;
        ++f->at;
        json_space(f);
        if (f->at < f->end && *f->at == close) {
            ++f->at;
            --f->depth;
            return parent;
        }
        for (;;) {
            const unsigned char *key = NULL;
            size_t key_length;
            json_space(f);
            if (close == '}') {
                if (f->at >= f->end || *f->at != '"') return json_fail(f, f->at, "a quoted name was expected here");
                if (!json_string(f, &key, &key_length)) return NULL;
                json_space(f);
                if (f->at >= f->end || *f->at != ':') return json_fail(f, f->at, "':' expected after a name");
                ++f->at;
            }
            Json *child = json_value(f);
            if (!child) return NULL;
            child->key = (const char *)key;
            *link = child;
            link = &child->next;
            json_space(f);
            if (f->at < f->end && *f->at == ',') { ++f->at; continue; }
            if (f->at < f->end && *f->at == close) { ++f->at; break; }
            return json_fail(f, f->at, close == '}' ? "',' or '}' expected" : "',' or ']' expected");
        }
        --f->depth;
        return parent;
    }
    if (c == '"') {
        Json *value = json_new(f, J_STRING);
        if (!value || !json_string(f, &value->text, &value->length)) return NULL;
        return value;
    }
    static const struct { const char *word; int type; } words[] = {
        { "true", J_TRUE }, { "false", J_FALSE }, { "null", J_NULL }
    };
    for (int i = 0; i < COUNT(words); ++i) {
        size_t length = strlen(words[i].word);
        if ((size_t)(f->end - f->at) < length || memcmp(f->at, words[i].word, length) != 0) continue;
        f->at += length;
        return json_new(f, words[i].type);
    }
    return json_number(f);
}

static void json_close(JsonFile *f)
{
    while (f->blocks) {
        JsonBlock *next = f->blocks->next;
        free(f->blocks);
        f->blocks = next;
    }
    free(f->bytes);
    memset(f, 0, sizeof *f);
}

/* The last member of that name, as JSON.parse keeps the last of a repeated name. */
static const Json *json_member(const Json *object, const char *key)
{
    const Json *found = NULL;
    if (!object || object->type != J_OBJECT) return NULL;
    for (const Json *member = object->first; member; member = member->next)
        if (strcmp(member->key, key) == 0) found = member;
    return found;
}

/* The values below follow what data-format.js does with a JSON value, so that a file the
 * editor would read one way is not read another way here: Number(value) | 0, and !!value. */
static long json_int(const Json *value)
{
    double number = 0;
    switch (value->type) {
    case J_TRUE: number = 1; break;
    case J_NUMBER: number = value->number; break;
    case J_STRING: {
        char *end;
        number = strtod((const char *)value->text, &end);
        while (*end == ' ') ++end;
        if (*end || end != (const char *)value->text + value->length) number = 0;   /* NaN | 0 */
        break;
    }
    default: break;   /* null and false are 0; arrays and objects are NaN, which | 0 makes 0 */
    }
    if (!(number == number) || number - number != 0) return 0;   /* NaN, infinity */
    number = fmod(trunc(number), 4294967296.0);
    if (number >= 2147483648.0) number -= 4294967296.0;
    if (number < -2147483648.0) number += 4294967296.0;
    return (long)number;
}

static int json_truth(const Json *value)
{
    switch (value->type) {
    case J_NULL: case J_FALSE: return 0;
    case J_NUMBER: return value->number == value->number && value->number != 0;
    case J_STRING: return value->length != 0;
    default: return 1;
    }
}

static unsigned char clamp_byte(long value)
{
    return (unsigned char)(value < 0 ? 0 : value > 255 ? 255 : value);
}

/* Entry numbers are taken strictly: an id that is not a whole number in range names nothing. */
static int json_id(const Json *entry, int limit)
{
    const Json *id = json_member(entry, "id");
    if (!id || id->type != J_NUMBER || id->number < 0 || id->number >= limit || id->number != floor(id->number)) return -1;
    return (int)id->number;
}

/* Opens <data folder>\<name> and finds the array `key` of its top-level object.
 * Returns 1 with *list set, 0 if there is no such file, -1 if it is unusable (logged). */
static int json_open(JsonFile *f, const char *name, const char *key, const Json **list)
{
    size_t size;
    memset(f, 0, sizeof *f);
    f->bytes = read_data_file(name, JSON_LIMIT, &size);
    if (!f->bytes) return 0;
    f->at = f->bytes;
    f->end = f->bytes + size;
    if (size >= 3 && memcmp(f->bytes, "\xEF\xBB\xBF", 3) == 0) f->at += 3;   /* Notepad's byte order mark */
    const Json *root = json_value(f);
    if (root) {
        json_space(f);
        if (f->at < f->end) json_fail(f, f->at, "text after the end of the data");
    }
    *list = f->reason ? NULL : key ? json_member(root, key) : root;
    if (!f->reason && (!*list || (*list)->type != (key ? J_ARRAY : J_OBJECT)))
        json_fail(f, f->bytes, key ? "the top-level list is missing" : "the profile must be an object");
    if (f->reason) {
        fprintf(stderr, "Data %s: IGNORED, the game uses its original data: %s at byte %u (%s)\n",
                name, f->reason, (unsigned)f->reason_at, HostModsDataDir());
        json_close(f);
        return -1;
    }
    return 1;
}

/* ---- records -------------------------------------------------------------------------------- */

static void set_field(unsigned char *record, const DataField *field, const Json *value)
{
    unsigned char *at = record + field->offset;
    switch (field->kind) {
    case FIELD_STR: {
        /* Stored plain (not coded like the text files), cut to leave room for the NUL, and
         * padded with zeros so nothing of a longer earlier name shows through. */
        char number[32];
        const unsigned char *text = value->text;
        size_t length = value->length;
        if (value->type == J_NUMBER) {
            host_snprintf(number, sizeof number, "%.15g", value->number);
            text = (const unsigned char *)number;
            length = strlen(number);
        } else if (value->type == J_STRING) {
            text = (const unsigned char *)HostTextResolve((const char *)text, NULL);
            if (!text) return;
            length = strlen((const char *)text);
        } else {
            return;
        }
        if (length > (size_t)field->length - 1) length = (size_t)field->length - 1;
        memset(at, 0, (size_t)field->length);
        memcpy(at, text, length);
        break;
    }
    case FIELD_U16: {
        long number = json_int(value);
        number = number < 0 ? 0 : number > 65535 ? 65535 : number;
        at[0] = (unsigned char)(number & 255);
        at[1] = (unsigned char)(number >> 8);
        break;
    }
    case FIELD_FLAG:
        /* Some original records hold a non-zero value other than 1 here; "true" keeps it. */
        if (json_truth(value) != (*at != 0)) *at = (unsigned char)json_truth(value);
        break;
    default:
        *at = clamp_byte(json_int(value));
        break;
    }
}

static void set_fields(unsigned char *record, const DataField *fields, int count, const Json *object)
{
    for (int i = 0; i < count; ++i) {
        const Json *value = json_member(object, fields[i].key);
        if (value) set_field(record, &fields[i], value);
    }
}

/* The game's text files store every character one higher (spaces unchanged). Bytes after the
 * terminating zero are left as they were, exactly as the editor does. */
static void encode_resolved_text(unsigned char *out, size_t room, const char *resolved)
{
    const unsigned char *text = (const unsigned char *)resolved;
    if (!text) return;
    size_t length = 0;
    for (; length < room - 1 && text[length]; ++length)
        out[length] = (unsigned char)(text[length] == ' ' ? ' ' : text[length] + 1);
    out[length] = '\0';
}

static void encode_text(unsigned char *out, size_t room, const Json *string)
{
    encode_resolved_text(out, room, HostTextResolve((const char *)string->text, NULL));
}

static void set_merc_equipment(unsigned char *record, const Json *entry)
{
    const Json *equipment = json_member(entry, "equipment");
    if (!equipment || equipment->type != J_ARRAY) return;
    int slot = 0;
    for (const Json *item = equipment->first; item && slot < MERC_EQUIPMENT_COUNT; item = item->next, ++slot)
        record[MERC_EQUIPMENT_OFFSET + slot] = (unsigned char)(json_int(item) & 255);
}

static unsigned char fixed_merc_slots[DATA_MERC_SLOTS];

static void load_mercs(void)
{
    static unsigned char profiles[DATA_LEGACY_MERC_SLOTS * DATA_MERC_RECORD];
    static unsigned char bios[DATA_MERC_SLOTS * DATA_BIO_RECORD];
    JsonFile file;
    const Json *list = NULL;
    int parsed = json_open(&file, "mercs.json", "mercs", &list);
    if (!read_installed("EDT" HOST_SEP "NEWPROF.EDT", profiles, sizeof profiles) ||
        !read_installed("EDT" HOST_SEP "BIOQUOTE.EDT", bios, sizeof bios)) {
        fprintf(stderr, "Data mercs.json: not applied, EDT\\NEWPROF.EDT or EDT\\BIOQUOTE.EDT of the installed game cannot be read\n");
        if (parsed > 0) json_close(&file);
        return;
    }
    int applied = 0, skipped = 0;
    for (const Json *entry = list ? list->first : NULL; entry; entry = entry->next) {
        int id = json_id(entry, DATA_LEGACY_MERC_SLOTS);
        if (entry->type != J_OBJECT || id < 0) { ++skipped; continue; }
        unsigned char *record = profiles + id * DATA_MERC_RECORD;
        set_merc_equipment(record, entry);
        ++applied;
        if (id == CustomMercId) continue;
        set_fields(record, merc_fields, COUNT(merc_fields), entry);
        if (id >= DATA_FIRST_ADDED_MERC && record[42]) fixed_merc_slots[id] = 1;
        /* Bytes the game does not read, kept so that a round trip through the files loses nothing. */
        const Json *unused = json_member(entry, "unused");
        for (int i = 0; i < COUNT(merc_unused); ++i) {
            char key[16];
            host_snprintf(key, sizeof key, "%d", merc_unused[i]);
            const Json *value = json_member(unused, key);
            if (value) record[merc_unused[i]] = (unsigned char)(json_int(value) & 255);
        }
        const Json *bio = json_member(entry, "biography");
        if (bio && bio->type == J_STRING) encode_text(bios + id * DATA_BIO_RECORD, DATA_BIO_RECORD, bio);
    }
    if (parsed > 0) json_close(&file);
    const char *wrote_profiles = publish(GEN_PROFILES, profiles, sizeof profiles);
    const char *wrote_bios = publish(GEN_BIOS, bios, sizeof bios);
    fprintf(stderr, "Data mercs.json: %d mercs applied, %d entries skipped; %s %s, %s %s (%s)\n", applied, skipped,
            generated_names[GEN_PROFILES], wrote_profiles, generated_names[GEN_BIOS], wrote_bios, HostModsDataDir());
}

static void load_items(void)
{
    static unsigned char texts[DATA_ITEM_SLOTS * DATA_ITEM_TEXT_RECORD];
    JsonFile file;
    const Json *list;
    if (json_open(&file, "items.json", "items", &list) <= 0) return;
    /* Without the installed texts the tables still apply; only the names cannot be built. */
    int have_texts = read_installed("EDT" HOST_SEP "INVQUOTE.EDT", texts, sizeof texts);
    int applied = 0, skipped = 0;
    for (const Json *entry = list->first; entry; entry = entry->next) {
        int id = json_id(entry, ITEM_NONE);
        if (entry->type != J_OBJECT || id < 0) { ++skipped; continue; }
        set_fields(guest_items + id * DATA_ITEM_RECORD, item_fields, COUNT(item_fields), entry);
        const Json *weapon = json_member(entry, "weapon");
        unsigned char *weapon_record = guest_weapons + id * DATA_WEAPON_RECORD;
        if (weapon && weapon->type == J_OBJECT) set_fields(weapon_record, weapon_fields, COUNT(weapon_fields), weapon);
        else if (id >= DATA_FIRST_ADDED_ITEM) memset(weapon_record, 0, DATA_WEAPON_RECORD);
        /* Only an original item can be imitated: its number is what the game's fixed tests and
         * tables know. host-mods.c (settle_like) then makes it agree with the weapon class. */
        const Json *like = json_member(entry, "behavesLike");
        if (like && like->type == J_NUMBER && id >= DATA_FIRST_ADDED_ITEM &&
            like->number >= 0 && like->number < DATA_FIRST_ADDED_ITEM && like->number == floor(like->number))
            guest_like[id] = (unsigned char)like->number;
        /* A Deadly Games item behaves as it did there; host-mods.c ignores "behavesLike" for it. */
        const Json *dg = json_member(entry, "deadlyGames");
        if (dg && dg->type == J_NUMBER && id >= DATA_FIRST_ADDED_ITEM && dg->number >= 1 && dg->number <= 255 &&
            dg->number == floor(dg->number))
            guest_dg_item[id] = (unsigned char)dg->number;
        /* Pockets a vest gives: its own table, read by the game through patch-weapons.ps1. */
        const Json *pockets = json_member(entry, "pockets");
        if (pockets && pockets->type == J_NUMBER && pockets->number >= 0 && pockets->number <= 5)
            guest_item_pockets[id] = (unsigned char)pockets->number;
        unsigned char *text = texts + id * DATA_ITEM_TEXT_RECORD;
        const Json *name = json_member(entry, "name"), *description = json_member(entry, "description");
        if (name && name->type == J_STRING) encode_text(text, DATA_ITEM_NAME_BYTES, name);
        if (description && description->type == J_STRING)
            encode_text(text + DATA_ITEM_NAME_BYTES, DATA_ITEM_TEXT_RECORD - DATA_ITEM_NAME_BYTES, description);
        ++applied;
    }
    json_close(&file);
    const char *wrote = have_texts ? publish(GEN_ITEM_TEXT, texts, sizeof texts)
                                   : "not written (the installed file cannot be read)";
    fprintf(stderr, "Data items.json: %d items applied, %d entries skipped; %s %s (%s)\n", applied, skipped,
            generated_names[GEN_ITEM_TEXT], wrote, HostModsDataDir());
}

static void load_recipes(void)
{
    JsonFile file;
    const Json *list;
    if (json_open(&file, "recipes.json", "recipes", &list) <= 0) return;
    /* The file is the whole list: record i is entry i, and whatever lies behind the last
     * entry is cleared, so deleting a line in the file deletes the recipe. */
    int count = 0, ignored = 0;
    for (const Json *entry = list->first; entry; entry = entry->next) {
        if (count == DATA_RECIPE_SLOTS) { ++ignored; continue; }
        if (entry->type == J_OBJECT) {
            unsigned char *record = guest_recipes + count * 4;
            for (int i = 0; i < COUNT(recipe_fields); ++i) {
                const Json *value = json_member(entry, recipe_fields[i].key);
                if (value) record[recipe_fields[i].offset] = (unsigned char)(json_int(value) & 255);
            }
        }
        ++count;
    }
    json_close(&file);
    memset(guest_recipes + count * 4, 0, (size_t)(DATA_RECIPE_SLOTS - count) * 4);
    fprintf(stderr, "Data recipes.json: %d recipes, %d beyond the %d places ignored (%s)\n",
            count, ignored, DATA_RECIPE_SLOTS, HostModsDataDir());
}

/* ---- portraits ------------------------------------------------------------------------------ */

/* host-mods-pictures.c: the PNG decoder and the colour matching shared with item pictures. */
int HostModsReadPng(const char *path, unsigned char *rgba, unsigned room, unsigned *width, unsigned *height);
unsigned char HostModsNearestColour(const unsigned char *palette, const unsigned char *allowed, const unsigned char *rgb);

enum { SHEET_WIDTH = MercSheetWidth, SHEET_HEIGHT = MercSheetHeight, BIG_FACE_WIDTH = 56, BIG_FACE_HEIGHT = 50 };

static unsigned long u32_at(const unsigned char *p)
{
    return p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static void put_u32(unsigned char *p, unsigned long value)
{
    for (int i = 0; i < 4; ++i) p[i] = (unsigned char)(value >> (8 * i));
}

/* An entry of an archive held in memory, by name (case ignored), or NULL. */
const unsigned char *HostModsArchiveEntry(const unsigned char *archive, size_t archive_size, const char *name, size_t *size)
{
    unsigned long used = archive_size >= 32 ? u32_at(archive + 20) : 0;
    for (unsigned long i = 0; i + 1 < used && 64 + i * 32 <= archive_size; ++i) {
        const unsigned char *place = archive + 32 + i * 32;
        unsigned long offset = u32_at(place + 16), length = u32_at(place + 20);
        char entry_name[17] = { 0 };
        memcpy(entry_name, place, 16);
        if (host_stricmp(entry_name, name) != 0 || offset > archive_size || length > archive_size - offset) continue;
        *size = length;
        return archive + offset;
    }
    return NULL;
}

/* One entry of the installed DAT\MAIN.DAT as an allocation the caller frees, or NULL.
 * host-mods-pictures.c takes the item-picture palette from it. */
unsigned char *HostModsInstalledEntry(const char *name, size_t *size)
{
    size_t archive_size;
    unsigned char *archive = read_file("DAT" HOST_SEP "MAIN.DAT", ARCHIVE_LIMIT, &archive_size), *copy = NULL;
    const unsigned char *entry = archive ? HostModsArchiveEntry(archive, archive_size, name, size) : NULL;
    if (entry && (copy = malloc(*size ? *size : 1)) != NULL) memcpy(copy, entry, *size);
    free(archive);
    return copy;
}

/* The pixels of an 8-bit PCX with a palette at its end (all the game's pictures are), or NULL. */
static unsigned char *pcx_decode(const unsigned char *pcx, size_t size, int *width, int *height)
{
    if (size < 128 + 769 || pcx[0] != 10) return NULL;
    int w = (pcx[8] | pcx[9] << 8) - (pcx[4] | pcx[5] << 8) + 1;
    int h = (pcx[10] | pcx[11] << 8) - (pcx[6] | pcx[7] << 8) + 1;
    int pitch = pcx[66] | pcx[67] << 8;
    if (w < 1 || h < 1 || w > 1024 || h > 1024 || pitch < w || pitch > 2048) return NULL;
    unsigned char *pixels = calloc((size_t)w * h, 1);
    if (!pixels) return NULL;
    size_t at = 128, end = size - 769;
    for (long i = 0, total = (long)pitch * h; i < total && at < end;) {
        unsigned char value = pcx[at++];
        int run = 1;
        if ((value & 0xC0) == 0xC0) {
            run = value & 63;
            value = pcx[at++];   /* at most the byte before the palette: still inside the file */
        }
        for (; run && i < total; --run, ++i)
            if (i % pitch < w) pixels[(i / pitch) * w + i % pitch] = value;
    }
    *width = w;
    *height = h;
    return pixels;
}

unsigned char *HostModsInstalledPixels(const char *name, int *width, int *height, unsigned char palette[768])
{
    size_t size = 0;
    unsigned char *entry = HostModsInstalledEntry(name, &size);
    unsigned char *pixels = entry ? pcx_decode(entry, size, width, height) : NULL;
    if (pixels && entry[size - 769] == 12) memcpy(palette, entry + size - 768, 768);
    else { free(pixels); pixels = NULL; }
    free(entry);
    return pixels;
}

/* Portrait as shown by the game, using the generated MAIN.DAT when present. */
static const unsigned char *live_pack_portrait(unsigned id);

int HostModsPortraitSheet(int id, uint32_t rgb[MercSheetWidth * MercSheetHeight])
{
    char root[HOST_MAX_PATH], path[HOST_MAX_PATH], name[4];
    size_t root_length = host_getenv("JA_ASSET_CACHE", root, sizeof root);
    size_t archive_size = 0, size = 0;
    unsigned char *archive = NULL, *installed = NULL;
    const unsigned char *entry = NULL;
    int width = 0, height = 0;
    host_snprintf(name, sizeof name, "%d", id);
    entry = live_pack_portrait((unsigned)id);
    if (entry) size = 128 + 2 * SHEET_WIDTH * SHEET_HEIGHT + 769;
    if (!entry && root_length && root_length < sizeof root &&
        host_snprintf(path, sizeof path, "%s" HOST_SEP "DAT" HOST_SEP "MAIN.DAT", root) >= 0) {
        archive = read_file(path, ARCHIVE_LIMIT, &archive_size);
        if (archive) entry = HostModsArchiveEntry(archive, archive_size, name, &size);
    }
    if (!entry) entry = installed = HostModsInstalledEntry(name, &size);
    unsigned char *pixels = entry ? pcx_decode(entry, size, &width, &height) : NULL;
    int valid = pixels && width == SHEET_WIDTH && height == SHEET_HEIGHT;
    if (valid) {
        const unsigned char *palette = entry + size - 768;
        for (int i = 0; i < width * height; ++i) {
            const unsigned char *colour = palette + 3u * pixels[i];
            rgb[i] = (uint32_t)colour[0] << 16 | (uint32_t)colour[1] << 8 | colour[2];
        }
    }
    free(pixels);
    free(installed);
    free(archive);
    return valid;
}

/* A portrait sheet as the PCX the game expects: the header of an installed portrait, each row
 * run-length coded on its own, then the palette. Returns its size; out holds the worst case. */
#define PCX_WORST (128 + 2 * SHEET_WIDTH * SHEET_HEIGHT + 769)
static size_t pcx_encode(const unsigned char *pixels, int width, int height,
                         const unsigned char *header, const unsigned char *palette, unsigned char *out)
{
    size_t at = 128;
    int pitch = (width + 1) & ~1;
    memcpy(out, header, 128);
    out[66] = (unsigned char)pitch;
    out[67] = (unsigned char)(pitch >> 8);
    for (int y = 0; y < height; ++y) {
        const unsigned char *row = pixels + y * width;
        for (int x = 0; x < width;) {
            unsigned char value = row[x];
            int run = 1;
            while (x + run < width && run < 63 && row[x + run] == value) ++run;
            /* A lone byte with its two top bits set would read as a run count, so it is
             * written as a run of one. */
            if (run > 1 || (value & 0xC0) == 0xC0) out[at++] = (unsigned char)(0xC0 | run);
            out[at++] = value;
            x += run;
        }
        if (pitch != width) out[at++] = 0;
    }
    out[at++] = 12;
    memcpy(out + at, palette, 768);
    return at + 768;
}

/* What an imported picture may use: the palette of the installed pictures of its kind, and of
 * that only the colours those pictures really use. The rest of the palette belongs to other
 * things on the same screen, and some of it is cycled or replaced while the game runs. */
typedef struct Colours {
    int ready;
    unsigned char header[128];   /* portrait only */
    unsigned char palette[768];
    unsigned char allowed[256];
} Colours;

static void portrait_colours(const unsigned char *archive, size_t archive_size, Colours *colours)
{
    size_t size;
    const unsigned char *first = HostModsArchiveEntry(archive, archive_size, "0", &size);
    int width = 0, height = 0, any = 0;
    if (!first || size < 128 + 769) return;
    unsigned char *pixels = pcx_decode(first, size, &width, &height);
    int decoded = pixels != NULL;
    free(pixels);
    /* Its header is reused as it is, so it must describe exactly the sheet we store. */
    if (!decoded || width != SHEET_WIDTH || height != SHEET_HEIGHT) return;
    memcpy(colours->header, first, 128);
    memcpy(colours->palette, first + size - 768, 768);
    for (int id = 0; id < 60; ++id) {
        char name[8];
        host_snprintf(name, sizeof name, "%d", id);
        const unsigned char *entry = HostModsArchiveEntry(archive, archive_size, name, &size);
        pixels = entry ? pcx_decode(entry, size, &width, &height) : NULL;
        if (pixels && width >= BIG_FACE_WIDTH && height >= BIG_FACE_HEIGHT)
            for (int y = 0; y < BIG_FACE_HEIGHT; ++y)
                for (int x = 0; x < BIG_FACE_WIDTH; ++x) any = colours->allowed[pixels[y * width + x]] = 1;
        free(pixels);
    }
    colours->ready = any;
}

static void small_face_colours(const unsigned char *archive, size_t archive_size, Colours *colours)
{
    size_t size;
    const unsigned char *sheet = HostModsArchiveEntry(archive, archive_size, "FACES.PCX", &size);
    int width = 0, height = 0;
    unsigned char *pixels = sheet ? pcx_decode(sheet, size, &width, &height) : NULL;
    /* The first 66 cells are the faces of the original game, six rows of eleven. */
    if (pixels && width >= FACE_COLUMNS * FACE_WIDTH && height >= 6 * FACE_HEIGHT) {
        memcpy(colours->palette, sheet + size - 768, 768);
        for (int y = 0; y < 6 * FACE_HEIGHT; ++y)
            for (int x = 0; x < FACE_COLUMNS * FACE_WIDTH; ++x) colours->allowed[pixels[y * width + x]] = 1;
        colours->ready = 1;
    }
    free(pixels);
}

static Colours small_colours;

const unsigned char *HostTacticalFacePalette(const unsigned char **allowed)
{
    if (!small_colours.ready) {
        size_t size = 0;
        unsigned char *archive = read_file("DAT" HOST_SEP "MAIN.DAT", ARCHIVE_LIMIT, &size);
        if (archive) small_face_colours(archive, size, &small_colours);
        free(archive);
    }
    *allowed = small_colours.allowed;
    return small_colours.ready ? small_colours.palette : NULL;
}

static void to_palette(const unsigned char *rgba, int count, const Colours *colours, unsigned char *out)
{
    for (int i = 0; i < count; ++i) out[i] = HostModsNearestColour(colours->palette, colours->allowed, rgba + i * 4);
}

typedef struct ArchiveEntry { char name[17]; const unsigned char *data; unsigned long size; } ArchiveEntry;
typedef struct LocalizedPanel { unsigned char *data; size_t size; } LocalizedPanel;

static const char *const localized_panel_names[] = {
    "AIMSCRN.PCX", "ASSMAP.PCC", "ASSPAN.PCC", "BASSMAP.PCC", "DECEASED.PCC",
    "FINANCE.PCC", "GUARDPAN.PCC", "INVAMB.PCC", "INVMAP.PCC", "MAPPAN.PCC",
    "PANEL_S.PCC", "PANELS.PCC", "POPINV.PCC", "POSTFIN.PCC", "POSTPAN.PCC",
    "STATBGND.PCX"
};

static void load_localized_panels(const unsigned char *installed, size_t installed_size,
                                  LocalizedPanel panels[COUNT(localized_panel_names)])
{
    const char *language = getenv("JA_LANGUAGE");
    const char *data = HostModsDataDir();
    char folder[HOST_MAX_PATH];
    if (!language || !*language || !host_stricmp(language, "English") ||
        !data || !join(folder, data, "menu")) return;
    for (int i = 0; i < COUNT(localized_panel_names); ++i) {
        const char *name = localized_panel_names[i];
        char png_name[16];
        size_t stem = strcspn(name, ".");
        for (size_t j = 0; j < stem; ++j) png_name[j] = (char)tolower((unsigned char)name[j]);
        memcpy(png_name + stem, ".png", sizeof ".png");
        char path[HOST_MAX_PATH], localized[HOST_MAX_PATH];
        if (!join(path, folder, png_name)) continue;
        const char *chosen = HostLocalizedAssetPath(folder, path, localized, sizeof localized);
        if (chosen == path) continue;

        size_t stock_size;
        const unsigned char *stock = HostModsArchiveEntry(installed, installed_size, name, &stock_size);
        int width, height;
        unsigned char *pixels = stock ? pcx_decode(stock, stock_size, &width, &height) : NULL;
        HostPngInfo info;
        if (!pixels || !host_png_decode_file(chosen, HOST_PNG_INDEX8, pixels, (size_t)width * height, &info) ||
            info.width != (unsigned)width || info.height != (unsigned)height) {
            fprintf(stderr, "Interface art: ignored %s (expected an indexed PNG matching the installed dimensions)\n",
                    chosen);
            free(pixels);
            continue;
        }

        /* Preserve palette indices for the DOS renderer when replacing the cached archive entry. */
        unsigned char *replacement = malloc(128 + 2 * (size_t)((width + 1) & ~1) * height + 769);
        if (replacement) {
            unsigned char palette[768];
            memcpy(palette, stock + stock_size - sizeof palette, sizeof palette);
            for (unsigned j = 0; j < info.palette_count; ++j)
                memcpy(palette + j * 3, info.palette[j], 3);
            size_t size = pcx_encode(pixels, width, height, stock, palette, replacement);
            panels[i] = (LocalizedPanel){ replacement, size };
            fprintf(stderr, "Interface art: loaded %s\n", chosen);
        }
        free(pixels);
    }
}

enum { RosterPortraitSlots = CustomMercId - DATA_FIRST_ADDED_MERC,
       PortraitSlots = RosterPortraitSlots + CustomPortraitCount };
static int merc_pack_slot(unsigned id);
static int add_pack_portrait_places(ArchiveEntry *entries, unsigned long *count);
static void record_pack_portrait_offset(const char *name, unsigned long offset);

static int portrait_id_for_slot(int slot)
{
    return slot < RosterPortraitSlots ? DATA_FIRST_ADDED_MERC + slot :
           HostCustomPortraitId(slot - RosterPortraitSlots);
}

typedef struct {
    char stem[CustomPortraitKeySize + 2];
    int gender;
    int duplicate;
} CustomPortrait;
static CustomPortrait custom_portraits[CustomPortraitCount];

static const char *portrait_key(const CustomPortrait *portrait)
{
    return portrait->stem + (portrait->gender >= 0 ? 2 : 0);
}

static int discover_custom_portrait(const char *name, int is_dir, void *context)
{
    int *next = context;
    size_t length = strlen(name);
    if (is_dir || length <= 4 || strcmp(name + length - 4, ".png")) return 0;
    length -= 4;
    int gender = name[1] == '_' && (name[0] == 'm' || name[0] == 'w') ? name[0] == 'w' : -1;
    size_t prefix = gender >= 0 ? 2 : 0;
    if (length <= prefix || length - prefix >= CustomPortraitKeySize) return 0;
    const char *key = name + prefix;
    if (strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != length - prefix)
        return 0;
    static const char *const companions[] = { "-face", "-mouth", "-talk", "-camo" };
    for (unsigned i = 0; i < COUNT(companions); ++i) {
        size_t size = strlen(companions[i]);
        if (length >= size && !strncmp(name + length - size, companions[i], size)) return 0;
    }

    unsigned index = CustomPortraitCount;
    char *end;
    unsigned long number = strtoul(key, &end, 10);
    if (end != key && end == name + length && key[0] != '0' && number <= CustomPortraitSlate)
        index = HostCustomPortraitIndex((unsigned)number);

    for (int i = 0; i < *next; ++i) {
        CustomPortrait *existing = &custom_portraits[i];
        if (*existing->stem && strlen(portrait_key(existing)) == length - prefix &&
            !host_strnicmp(portrait_key(existing), key, length - prefix)) {
            existing->duplicate = 1;
            fprintf(stderr, "Custom portraits: duplicate name %s\n", name);
            return 0;
        }
    }
    if (index >= CustomPortraitCount) {
        if (*next == CustomPortraitCount) {
            fprintf(stderr, "Custom portraits: no free slot for %s\n", name);
            return 0;
        }
        index = (unsigned)(*next)++;
    }
    CustomPortrait *portrait = &custom_portraits[index];
    memcpy(portrait->stem, name, length);
    portrait->stem[length] = '\0';
    portrait->gender = gender;
    return 0;
}

static int compare_custom_portraits(const void *left, const void *right)
{
    return host_stricmp(portrait_key(left), portrait_key(right));
}

static void discover_custom_portraits(void)
{
    memset(custom_portraits, 0, sizeof custom_portraits);
    char folder[HOST_MAX_PATH];
    const char *data = HostModsDataDir();
    int next = CustomPortraitLegacyCount;
    if (data && host_snprintf(folder, sizeof folder, "%s" HOST_SEP "portraits" HOST_SEP "custom", data) >= 0)
        host_list_dir(folder, "*.png", discover_custom_portrait, &next);
    qsort(custom_portraits + CustomPortraitLegacyCount, next - CustomPortraitLegacyCount,
          sizeof custom_portraits[0], compare_custom_portraits);
}

const char *HostCustomPortraitKey(unsigned id)
{
    const CustomPortrait *portrait = HostIsCustomPortrait(id) ? &custom_portraits[HostCustomPortraitIndex(id)] : NULL;
    return portrait && *portrait->stem && !portrait->duplicate ? portrait_key(portrait) : "";
}

int HostCustomPortraitFind(const char *key)
{
    for (unsigned i = 0; *key && i < CustomPortraitCount; ++i) {
        unsigned id = HostCustomPortraitId(i);
        if (HostModsHasCustomPortrait(id) && !host_stricmp(key, HostCustomPortraitKey(id))) return (int)id;
    }
    return -1;
}

int HostCustomPortraitMatches(unsigned id, int gender)
{
    if (!HostIsCustomPortrait(id)) return 0;
    int tag = custom_portraits[HostCustomPortraitIndex(id)].gender;
    return tag < 0 || tag == (gender == 1);
}

int HostCustomPortraitPath(char *path, size_t capacity, unsigned id, const char *suffix)
{
    const char *data = HostModsDataDir();
    return data && *HostCustomPortraitKey(id) &&
           host_snprintf(path, capacity, "%s" HOST_SEP "portraits" HOST_SEP "custom" HOST_SEP "%s%s.png",
                         data, custom_portraits[HostCustomPortraitIndex(id)].stem, suffix) >= 0;
}

static unsigned char custom_faces[CustomPortraitCount][FACE_WIDTH * FACE_HEIGHT];
static unsigned char custom_loaded[CustomPortraitCount];

int HostModsHasCustomPortrait(int id)
{
    return HostIsCustomPortrait(id) && custom_loaded[HostCustomPortraitIndex(id)];
}

void HostModsSelectCustomFace(int id)
{
    const unsigned char *face = custom_faces[HostCustomPortraitIndex(id)];
    unsigned char *cell = guest_extra_faces + RosterPortraitSlots / FACE_COLUMNS * FACE_HEIGHT * FACE_SHEET_WIDTH
                                            + RosterPortraitSlots % FACE_COLUMNS * FACE_WIDTH;
    for (int y = 0; y < FACE_HEIGHT; ++y)
        memcpy(cell + y * FACE_SHEET_WIDTH, face + y * FACE_WIDTH, FACE_WIDTH);
}

/* The installed archive with the portraits added (or replaced, by name), in the layout the game
 * reads: a 32-byte header place (number of places at 16, used places including the header at
 * 20), 32-byte entries (name[16], offset, size), data after the last place. NULL if the
 * installed archive is not what we expect or there is no room. */
static unsigned char *build_archive(const unsigned char *installed, size_t installed_size,
                                    unsigned char *const portraits[], const size_t portrait_sizes[],
                                    const LocalizedPanel panels[], size_t *out_size)
{
    static ArchiveEntry entries[ARCHIVE_PLACES];
    if (installed_size < 32) return NULL;
    unsigned long used = u32_at(installed + 20), count = used ? used - 1 : 0;
    if (!used || used > ARCHIVE_PLACES || 32 + count * 32 > installed_size) return NULL;
    for (unsigned long i = 0; i < count; ++i) {
        const unsigned char *place = installed + 32 + i * 32;
        unsigned long offset = u32_at(place + 16), size = u32_at(place + 20);
        if (offset > installed_size || size > installed_size - offset) return NULL;
        memcpy(entries[i].name, place, 16);
        entries[i].name[16] = '\0';
        entries[i].data = installed + offset;
        entries[i].size = size;
    }
    for (int panel = 0; panel < COUNT(localized_panel_names); ++panel) {
        if (!panels[panel].data) continue;
        for (unsigned long i = 0; i < count; ++i) {
            if (host_stricmp(entries[i].name, localized_panel_names[panel])) continue;
            entries[i].data = panels[panel].data;
            entries[i].size = (unsigned long)panels[panel].size;
            break;
        }
    }
    if (!add_pack_portrait_places(entries, &count)) return NULL;
    for (int slot = 0; slot < PortraitSlots; ++slot) {
        if (!portraits[slot]) continue;
        char name[17];
        host_snprintf(name, sizeof name, "%d", portrait_id_for_slot(slot));
        unsigned long at = 0;
        while (at < count && host_stricmp(entries[at].name, name) != 0) ++at;
        if (at == count) {
            if (count + 1 >= ARCHIVE_PLACES) {
                if (slot < RosterPortraitSlots) return NULL;
                fprintf(stderr, "Custom portraits: %s skipped, the main archive is full\n",
                        HostCustomPortraitKey((unsigned)portrait_id_for_slot(slot)));
                continue;
            }
            memcpy(entries[count++].name, name, sizeof name);
        }
        if (slot >= RosterPortraitSlots) custom_loaded[slot - RosterPortraitSlots] = 1;
        entries[at].data = portraits[slot];
        entries[at].size = (unsigned long)portrait_sizes[slot];
    }
    size_t total = ARCHIVE_PLACES * 32;
    for (unsigned long i = 0; i < count; ++i) {
        if (entries[i].size > ARCHIVE_LIMIT - total) return NULL;
        total += entries[i].size;
    }
    unsigned char *out = calloc(total, 1);
    if (!out) return NULL;
    memcpy(out, installed, 16);
    put_u32(out + 16, ARCHIVE_PLACES);
    put_u32(out + 20, count + 1);
    size_t at = ARCHIVE_PLACES * 32;
    for (unsigned long i = 0; i < count; ++i) {
        unsigned char *place = out + 32 + i * 32;
        memcpy(place, entries[i].name, strnlen(entries[i].name, 15));   /* 15: the name keeps its NUL */
        put_u32(place + 16, (unsigned long)at);
        put_u32(place + 20, entries[i].size);
        record_pack_portrait_offset(entries[i].name, (unsigned long)at);
        memcpy(out + at, entries[i].data, entries[i].size);
        at += entries[i].size;
    }
    *out_size = total;
    return out;
}

/* Full path of a portrait file if it exists. */
static int portrait_file(char path[HOST_MAX_PATH], int id, const char *suffix)
{
    const char *folder = HostModsDataDir();
    int found = HostIsCustomPortrait(id) ? HostCustomPortraitPath(path, HOST_MAX_PATH, id, suffix) :
        folder && host_snprintf(path, HOST_MAX_PATH, "%s" HOST_SEP "portraits" HOST_SEP "%d%s.png", folder, id, suffix) >= 0;
    return found &&
           host_path_exists(path);
}

/* The portrait sheet of `id` in its own true colours, for the detailed tactical portraits
 * (host-detailed-portraits.c). Added mercs and custom portraits come straight from their PNG in
 * the data folder (portraits\<id>.png, portraits\custom\<id>.png), not from the palette-reduced
 * PCX made of it; a PNG of only the 56x50 face gets eye and mouth frames that repeat the face.
 * Everything else is the game's own PCX with the palette stored in it. 1 = rgb holds the sheet. */
int HostModsPortraitTrueColour(int id, uint32_t rgb[MercSheetWidth * MercSheetHeight])
{
    char path[HOST_MAX_PATH];
    const char *pack = HostMercPackFolder((unsigned)id);
    if (pack ? join(path, pack, "portrait.png") && host_path_exists(path) :
        (id >= DATA_FIRST_ADDED_MERC || HostIsCustomPortrait((unsigned)id)) && portrait_file(path, id, "")) {
        static unsigned char rgba[SHEET_WIDTH * SHEET_HEIGHT * 4];
        unsigned width = 0, height = 0;
        int result = HostModsReadPng(path, rgba, SHEET_WIDTH * SHEET_HEIGHT, &width, &height);
        int whole = width == SHEET_WIDTH && height == SHEET_HEIGHT;
        if (result > 0 && (whole || (width == BIG_FACE_WIDTH && height == BIG_FACE_HEIGHT))) {
            for (unsigned y = 0; y < SHEET_HEIGHT; ++y)
                for (unsigned x = 0; x < SHEET_WIDTH; ++x) {
                    unsigned sx = x, sy = y;
                    if (!whole) {
                        /* eyes 46x23 at x 56 over face (5,5), mouth 46x20 at x 102 over face (5,30) */
                        if (x < BIG_FACE_WIDTH) { if (y >= BIG_FACE_HEIGHT) { rgb[y * SHEET_WIDTH + x] = 0; continue; } }
                        else if (x < 102) { sx = 5 + x - 56; sy = 5 + y % 23; }
                        else { sx = 5 + x - 102; sy = 30 + y % 20; }
                        if (sx >= BIG_FACE_WIDTH || sy >= BIG_FACE_HEIGHT) { rgb[y * SHEET_WIDTH + x] = 0; continue; }
                    }
                    const unsigned char *p = rgba + ((size_t)sy * width + sx) * 4;
                    rgb[y * SHEET_WIDTH + x] = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
                }
            return 1;
        }
    }
    return HostModsPortraitSheet(id, rgb);
}

/* Portrait sheet from a decoded PNG: either the whole 148x69 sheet, or only the 56x50 face,
 * in which case the eye and mouth frames repeat the face (it then neither blinks nor talks). */
static unsigned char *portrait_from_png(const unsigned char *rgba, unsigned width, const Colours *colours, size_t *size)
{
    static unsigned char sheet[SHEET_WIDTH * SHEET_HEIGHT], face[BIG_FACE_WIDTH * BIG_FACE_HEIGHT];
    if (width == SHEET_WIDTH) {
        to_palette(rgba, SHEET_WIDTH * SHEET_HEIGHT, colours, sheet);
    } else {
        to_palette(rgba, BIG_FACE_WIDTH * BIG_FACE_HEIGHT, colours, face);
        memset(sheet, 0, sizeof sheet);
        for (int y = 0; y < BIG_FACE_HEIGHT; ++y) memcpy(sheet + y * SHEET_WIDTH, face + y * BIG_FACE_WIDTH, BIG_FACE_WIDTH);
        for (int frame = 0; frame < 3; ++frame) {
            /* Native talking head overlays (loc_27D64 and loc_27F40). */
            for (int y = 0; y < 23; ++y)
                memcpy(sheet + (frame * 23 + y) * SHEET_WIDTH + 56, face + (5 + y) * BIG_FACE_WIDTH + 5, 46);
            for (int y = 0; y < 20; ++y)
                memcpy(sheet + (frame * 20 + y) * SHEET_WIDTH + 102, face + (30 + y) * BIG_FACE_WIDTH + 5, 46);
        }
    }
    unsigned char *pcx = malloc(PCX_WORST);
    if (pcx) *size = pcx_encode(sheet, SHEET_WIDTH, SHEET_HEIGHT, colours->header, colours->palette, pcx);
    return pcx;
}

enum { PackKeyBytes = 64, PackPortraitBytes = PCX_WORST, PackSmallBytes = FACE_WIDTH * FACE_HEIGHT };
static const char *const shipped_merc_ids[] = {
    "dg.malice", "dg.mouse", "dg.postie", "dg.nails", "dg.scope", "dg.leon", "dg.dyno", "dg.buzz", "dg.spam"
};
static const char *const pack_relation_fields[] = {
    "comesToHate", "grudge", "refusesToJoin", "grudge2", "grudge3", "likes"
};
static const unsigned char pack_relation_offsets[] = { 58, 59, 60, 76, 77, 79 };
static unsigned shipped_merc_slot(const char *key)
{
    for (unsigned i = 0; i < COUNT(shipped_merc_ids); ++i)
        if (!strcmp(key, shipped_merc_ids[i])) return DATA_FIRST_ADDED_MERC + i;
    return DATA_MERC_SLOTS;
}

enum { OriginalAimMercs = 60 };
typedef struct MercPack {
    char key[PackKeyBytes];
    char folder[HOST_MAX_PATH], voice_folder[HOST_MAX_PATH];
    char relation_keys[COUNT(pack_relation_fields)][PackKeyBytes];
    unsigned char liked_by[OriginalAimMercs];
    unsigned char profile[DATA_MERC_RECORD], bio[DATA_BIO_RECORD];
    unsigned char *portrait;
    unsigned char small[PackSmallBytes];
} MercPack;
typedef struct MercBinding {
    char key[PackKeyBytes];
    unsigned char profile[DATA_MERC_RECORD], bio[DATA_BIO_RECORD];
    unsigned char small[PackSmallBytes];
    unsigned char *portrait;
    const MercPack *pack;
} MercBinding;
extern unsigned char guest_likes[];
static MercPack merc_packs[DATA_MERC_SLOTS];
static MercBinding merc_bindings[DATA_MERC_SLOTS];
/* Only fill vacant likes in the live table. Never edit the original profiles or saves. */
static unsigned char pack_like_active[OriginalAimMercs];
static unsigned merc_pack_count;
static unsigned long pack_portrait_offsets[DATA_MERC_SLOTS];
static unsigned char fallback_small[PackSmallBytes];
static unsigned char fallback_portrait[PackPortraitBytes];

static const unsigned char *live_pack_portrait(unsigned id)
{
    if (!HostMercPackBound(id)) return NULL;
    const MercBinding *bound = merc_bindings + id;
    const unsigned char *picture = bound->pack ? bound->pack->portrait : bound->portrait;
    return picture ? picture : fallback_portrait;
}

static int merc_pack_slot(unsigned id)
{
    return HostIsRosterMerc(id) && !HostIsCustomPortrait(id) && !fixed_merc_slots[id];
}

static int shipped_slot(unsigned id)
{
    return id >= DATA_FIRST_ADDED_MERC && id < DATA_FIRST_ADDED_MERC + COUNT(shipped_merc_ids);
}

static int add_pack_portrait_places(ArchiveEntry *entries, unsigned long *count)
{
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id) {
        if (!merc_pack_slot(id)) continue;
        if (*count + 1 >= ARCHIVE_PLACES) return 0;
        ArchiveEntry *entry = entries + (*count)++;
        host_snprintf(entry->name, sizeof entry->name, "%u", id);
        entry->data = fallback_portrait;
        entry->size = PackPortraitBytes;
    }
    return 1;
}

static void record_pack_portrait_offset(const char *name, unsigned long offset)
{
    char *end;
    unsigned long id = strtoul(name, &end, 10);
    if (*name && !*end && id < DATA_MERC_SLOTS && merc_pack_slot((unsigned)id))
        pack_portrait_offsets[id] = offset;
}

static void pad_pack_portrait(unsigned char *dest, const unsigned char *source, size_t size)
{
    if (size < 897 || size > PackPortraitBytes) return;
    size_t body = size - 769;
    memcpy(dest, source, body);
    memset(dest + body, 0, PackPortraitBytes - size);
    memcpy(dest + PackPortraitBytes - 769, source + body, 769);
}

static void pack_small_face(const unsigned char *rgba, unsigned width, unsigned char *out)
{
    for (int y = 0; y < FACE_HEIGHT; ++y)
        for (int x = 0; x < FACE_WIDTH; ++x)
            out[y * FACE_WIDTH + x] = HostModsNearestColour(small_colours.palette,
                small_colours.allowed, rgba + ((size_t)(y * BIG_FACE_HEIGHT / FACE_HEIGHT) * width + x * 2) * 4);
}

static void read_pack_portraits(const Colours *big_colours)
{
    static unsigned char rgba[SHEET_WIDTH * SHEET_HEIGHT * 4];
    for (int y = 0; y < BIG_FACE_HEIGHT; ++y) {
        for (int x = 0; x < BIG_FACE_WIDTH; ++x) {
            int dx = x - 28, dy = y - 20;
            int head = dx * dx * 16 + dy * dy * 10 < 2500;
            int torso = y > 34 && dx * dx < (y - 31) * 35;
            unsigned char *pixel = rgba + (y * BIG_FACE_WIDTH + x) * 4;
            pixel[0] = head || torso ? 35 : 110;
            pixel[1] = head || torso ? 30 : 83;
            pixel[2] = head || torso ? 25 : 55;
            pixel[3] = 255;
        }
    }
    size_t size = 0;
    unsigned char *silhouette = portrait_from_png(rgba, BIG_FACE_WIDTH, big_colours, &size);
    if (silhouette) pad_pack_portrait(fallback_portrait, silhouette, size);
    free(silhouette);
    pack_small_face(rgba, BIG_FACE_WIDTH, fallback_small);
    for (unsigned i = 0; i < merc_pack_count; ++i) {
        MercPack *pack = merc_packs + i;
        char path[HOST_MAX_PATH];
        unsigned width = 0, height = 0;
        memcpy(pack->small, fallback_small, sizeof pack->small);
        if (join(path, pack->folder, "portrait.png") &&
            HostModsReadPng(path, rgba, SHEET_WIDTH * SHEET_HEIGHT, &width, &height) > 0 &&
            ((width == SHEET_WIDTH && height == SHEET_HEIGHT) ||
             (width == BIG_FACE_WIDTH && height == BIG_FACE_HEIGHT))) {
            size_t bytes = 0;
            unsigned char *pcx = portrait_from_png(rgba, width, big_colours, &bytes);
            if (pcx) {
                pack->portrait = malloc(PackPortraitBytes);
                if (pack->portrait) pad_pack_portrait(pack->portrait, pcx, bytes);
                free(pcx);
            }
            pack_small_face(rgba, width, pack->small);
        }
        if (join(path, pack->folder, "portrait-face.png") &&
            HostModsReadPng(path, rgba, FACE_WIDTH * FACE_HEIGHT, &width, &height) > 0 &&
            width == FACE_WIDTH && height == FACE_HEIGHT)
            to_palette(rgba, PackSmallBytes, &small_colours, pack->small);
    }
}

static int pack_key_valid(const char *key)
{
    size_t n = strnlen(key, PackKeyBytes);
    return n && n < PackKeyBytes &&
           strspn(key, "abcdefghijklmnopqrstuvwxyz0123456789_-." ) == n &&
           key[0] != '.' && key[n - 1] != '.';
}

static const char *pack_text(const Json *entry, const char *field, HostTextPack *table)
{
    const Json *value = json_member(entry, field);
    return value && value->type == J_STRING ?
        HostTextPackResolve(table, (const char *)value->text, NULL) : NULL;
}

/* The native A.I.M. text renderer stops at unsupported high bytes. Preserve
 * the whole label with Latin-1 transliteration on the English game fonts. */
static void copy_pack_text(char *out, size_t room, const char *text)
{
    static const char latin1[] =
        "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
        "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
    size_t at = 0;
    for (const unsigned char *p = (const unsigned char *)text; p && *p && at + 1 < room; ++p) {
        const char *pair = NULL;
        switch (*p) {
        case 0xc4: pair = "Ae"; break;
        case 0xd6: pair = "Oe"; break;
        case 0xdc: pair = "Ue"; break;
        case 0xdf: pair = "ss"; break;
        case 0xe4: pair = "ae"; break;
        case 0xf6: pair = "oe"; break;
        case 0xfc: pair = "ue"; break;
        }
        out[at++] = pair ? pair[0] : *p < 128 ? (char)*p : *p >= 0xc0 ? latin1[*p - 0xc0] : '?';
        if (pair && at + 1 < room) out[at++] = pair[1];
    }
    out[at] = '\0';
}

static int read_merc_pack(const char *name, int is_dir, void *context)
{
    const char *data = context;
    if (!is_dir || !pack_key_valid(name)) return 0;
    if (merc_pack_count == DATA_MERC_SLOTS) {
        fprintf(stderr, "Merc packs: catalogue full, %s and remaining folders were left out\n", name);
        return 1;
    }
    char relative[HOST_MAX_PATH], folder[HOST_MAX_PATH], file_name[HOST_MAX_PATH];
    if (!join(relative, "mercs", name) || !join(folder, data, relative) ||
        !join(file_name, relative, "merc.json")) return 0;
    JsonFile file;
    const Json *entry;
    if (json_open(&file, file_name, NULL, &entry) <= 0) return 0;
    MercPack *pack = merc_packs + merc_pack_count;
    const Json *id = json_member(entry, "id");
    const char *key = id && id->type == J_STRING ? (const char *)id->text : "";
    HostTextPack *table = HostTextPackRead(folder);
    const char *nick = pack_text(entry, "shortName", table), *full = pack_text(entry, "name", table);
    if (pack_key_valid(key) && nick && *nick && full && *full) {
        host_strcpy(pack->key, sizeof pack->key, key);
        host_strcpy(pack->folder, sizeof pack->folder, folder);
        set_fields(pack->profile, merc_fields, COUNT(merc_fields), entry);
        for (int i = 0; i < COUNT(pack_relation_fields); ++i) {
            const Json *relation = json_member(entry, pack_relation_fields[i]);
            if (!relation || relation->type != J_NUMBER) pack->profile[pack_relation_offsets[i]] = 99;
            if (relation && relation->type == J_STRING && pack_key_valid((const char *)relation->text))
                host_strcpy(pack->relation_keys[i], PackKeyBytes, (const char *)relation->text);
        }
        const Json *liked_by = json_member(entry, "likedBy");
        if (liked_by && liked_by->type == J_ARRAY) {
            for (const Json *who = liked_by->first; who; who = who->next) {
                if (who->type == J_NUMBER && who->number >= 0 && who->number < OriginalAimMercs &&
                    who->number == floor(who->number))
                    pack->liked_by[(unsigned)who->number] = 1;
                else fprintf(stderr, "Merc packs: invalid likedBy entry in %s\n", file_name);
            }
        }
        copy_pack_text((char *)pack->profile, 10, nick);
        copy_pack_text((char *)pack->profile + 10, 30, full);
        char bio[DATA_BIO_RECORD];
        copy_pack_text(bio, sizeof bio, pack_text(entry, "biography", table));
        encode_resolved_text(pack->bio, sizeof pack->bio, bio);
        set_merc_equipment(pack->profile, entry);
        if (pack->profile[78] >= 60 && (pack->profile[78] < 67 || pack->profile[78] > 75))
            pack->profile[78] = 0;
        const Json *voice = json_member(entry, "voiceSet");
        const char *voice_key = voice && voice->type == J_STRING ? (const char *)voice->text : "";
        if (*voice_key) {
            char base[HOST_MAX_PATH];
            if (pack_key_valid(voice_key) && join(base, data, "voices" HOST_SEP "mercs"))
                join(pack->voice_folder, base, voice_key);
        } else {
            join(pack->voice_folder, folder, "voices");
        }
        if (pack->profile[42]) ++merc_pack_count;
        else memset(pack, 0, sizeof *pack);
    }
    if (!pack->key[0]) fprintf(stderr, "Merc packs: invalid ID, name or health in %s\n", file_name);
    HostTextPackFree(table);
    json_close(&file);
    return 0;
}

static int compare_merc_packs(const void *left, const void *right)
{
    const MercPack *a = left, *b = right;
    int order = strcmp(a->key, b->key);
    return order ? order : strcmp(a->folder, b->folder);
}

static void discover_merc_packs(void)
{
    const char *data = HostModsDataDir();
    char folder[HOST_MAX_PATH];
    if (!data || !join(folder, data, "mercs") || !host_dir_exists(folder)) return;
    host_list_dir(folder, "*", read_merc_pack, (void *)data);
    qsort(merc_packs, merc_pack_count, sizeof merc_packs[0], compare_merc_packs);
    unsigned out = 0;
    for (unsigned i = 0; i < merc_pack_count; ++i) {
        if ((i && !strcmp(merc_packs[i - 1].key, merc_packs[i].key)) ||
            (i + 1 < merc_pack_count && !strcmp(merc_packs[i + 1].key, merc_packs[i].key))) {
            fprintf(stderr, "Merc packs: duplicate ID %s in %s\n", merc_packs[i].key, merc_packs[i].folder);
            continue;
        }
        if (out != i) merc_packs[out] = merc_packs[i];
        ++out;
    }
    merc_pack_count = out;
}

static const MercPack *find_shipped_merc(unsigned id)
{
    if (shipped_slot(id))
        for (unsigned i = 0; i < merc_pack_count; ++i)
            if (shipped_merc_slot(merc_packs[i].key) == id) return merc_packs + i;
    return NULL;
}

const char *HostMercPackFolder(unsigned id)
{
    return HostMercPackInstalled(id) ? merc_bindings[id].pack->folder : NULL;
}

const char *HostMercPackVoiceFolder(unsigned bank)
{
    const MercPack *pack = NULL;
    if (shipped_slot(bank)) {
        pack = find_shipped_merc(bank);
    } else {
        unsigned index = bank - MercPackVoiceFirst;
        if (index < merc_pack_count && !shipped_slot(shipped_merc_slot(merc_packs[index].key)))
            pack = merc_packs + index;
    }
    return pack && pack->voice_folder[0] && host_dir_exists(pack->voice_folder) ? pack->voice_folder : NULL;
}

unsigned HostMercPackVoice(unsigned id)
{
    if (id >= DATA_MERC_SLOTS || shipped_slot(id) || !merc_bindings[id].pack) return id;
    return MercPackVoiceFirst + (unsigned)(merc_bindings[id].pack - merc_packs);
}

int HostMercPackBound(unsigned id)
{
    return id < DATA_MERC_SLOTS && merc_bindings[id].key[0];
}

int HostMercPackInstalled(unsigned id)
{
    return id < DATA_MERC_SLOTS && merc_bindings[id].pack;
}

void HostMercPacksClear(void)
{
    for (unsigned who = 0; who < OriginalAimMercs; ++who) {
        if (pack_like_active[who]) guest_likes[who] = 99;
        pack_like_active[who] = 0;
    }
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id) {
        MercBinding *bound = merc_bindings + id;
        if (bound->key[0] && merc_pack_slot(id))
            memset(guest_profiles + id * DATA_MERC_RECORD, 0, DATA_MERC_RECORD);
        if (bound->key[0]) guest_likes[id] = 99;
        free(bound->portrait);
        memset(bound, 0, sizeof *bound);
    }
}

static void mount_pack_profiles(int keep_team)
{
    void HostDetailedPortraitsResetArt(void);
    void HostTacticalMouthResetArt(void);
    HostDetailedPortraitsResetArt();
    HostTacticalMouthResetArt();
    unsigned next = DATA_FIRST_ADDED_MERC;
    for (unsigned i = 0; i < merc_pack_count; ++i) {
        const MercPack *pack = merc_packs + i;
        unsigned id = DATA_FIRST_ADDED_MERC;
        while (id <= DATA_MERC_LAST && strcmp(merc_bindings[id].key, pack->key)) ++id;
        if (id > DATA_MERC_LAST) {
            id = shipped_merc_slot(pack->key);
            if (id < DATA_MERC_SLOTS) {
                if (!merc_pack_slot(id) || HostMercPackBound(id)) continue;
            } else {
                while (next <= DATA_MERC_LAST && (!merc_pack_slot(next) || shipped_slot(next) ||
                       HostMercPackBound(next) || guest_profiles[next * DATA_MERC_RECORD + 42] ||
                       (keep_team && HostMercPackTeamMember(next)))) ++next;
                if (next > DATA_MERC_LAST) {
                    fprintf(stderr, "Merc packs: A.I.M. roster full, %s was left out\n", pack->key);
                    continue;
                }
                id = next++;
            }
            MercBinding *bound = merc_bindings + id;
            host_strcpy(bound->key, sizeof bound->key, pack->key);
            const unsigned char *legacy = guest_profiles + id * DATA_MERC_RECORD;
            memcpy(bound->profile, shipped_slot(id) && legacy[42] ? legacy : pack->profile, sizeof bound->profile);
        }
        merc_bindings[id].pack = pack;
    }
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id) {
        if (!HostMercPackBound(id)) continue;
        MercBinding *bound = merc_bindings + id;
        const int hired = keep_team && HostMercPackTeamMember(id);
        unsigned char *profile = guest_profiles + id * DATA_MERC_RECORD;
        memcpy(profile, bound->profile, DATA_MERC_RECORD);
        if (bound->pack) {
            memcpy(profile, bound->pack->profile, 40);
            for (int i = 0; i < COUNT(pack_relation_fields); ++i) {
                const char *key = bound->pack->relation_keys[i];
                if (!*key) continue;
                unsigned other = DATA_FIRST_ADDED_MERC;
                while (other <= DATA_MERC_LAST && strcmp(merc_bindings[other].key, key)) ++other;
                profile[pack_relation_offsets[i]] = other <= DATA_MERC_LAST ? (unsigned char)other : 99;
            }
        }
        guest_likes[id] = profile[79];
        if (bound->pack && getenv("JA_QUIRK_LOG"))
            fprintf(stderr, "QUIRKS profile: %s (%u) quirk %u likes %u\n",
                    bound->key, id, (unsigned)profile[47], (unsigned)profile[79]);
        if (!bound->pack && !hired) profile[42] = 0;
        if (profile[42] && hired && profile[75] < 50) profile[75] = 100;
        const unsigned char *small = bound->pack ? bound->pack->small : bound->portrait ? bound->small : fallback_small;
        unsigned slot = id - DATA_FIRST_ADDED_MERC;
        unsigned char *cell = guest_extra_faces + (slot / FACE_COLUMNS) * FACE_HEIGHT * FACE_SHEET_WIDTH +
                                                 (slot % FACE_COLUMNS) * FACE_WIDTH;
        for (int y = 0; y < FACE_HEIGHT; ++y)
            memcpy(cell + y * FACE_SHEET_WIDTH, small + y * FACE_WIDTH, FACE_WIDTH);
    }
    /* Catalogue order is by permanent ID, independent of campaign slot assignment. */
    for (unsigned i = 0; i < merc_pack_count; ++i) {
        const MercPack *pack = merc_packs + i;
        unsigned id = DATA_FIRST_ADDED_MERC;
        while (id <= DATA_MERC_LAST && merc_bindings[id].pack != pack) ++id;
        if (id > DATA_MERC_LAST) continue;
        for (unsigned who = 0; who < OriginalAimMercs; ++who) {
            if (!pack->liked_by[who] || guest_likes[who] != 99) continue;
            guest_likes[who] = (unsigned char)id;
            pack_like_active[who] = 1;
            if (getenv("JA_QUIRK_LOG"))
                fprintf(stderr, "QUIRKS pack: %u likes %s (%u)\n", who, pack->key, id);
        }
    }
    HostModsMountRosterFaces();
}

void HostMercPacksReset(int keep_team)
{
    HostMercPacksClear();
    mount_pack_profiles(keep_team);
}

enum { PackSaveBase = 2 + PackKeyBytes + DATA_MERC_RECORD + DATA_BIO_RECORD,
       PackSavePortrait = PackPortraitBytes + PackSmallBytes };
static unsigned char pack_save_entry[PackSaveBase + PackSavePortrait];

void HostMercPacksSave(HookRegs *r)
{
    unsigned char keep_art[DATA_MERC_SLOTS] = {0};
    uint32_t length = 0;
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id) {
        if (!HostMercPackBound(id)) continue;
        keep_art[id] = HostMercPackTeamMember(id) != 0;
        length += PackSaveBase + (keep_art[id] ? PackSavePortrait : 0);
    }
    if (!length) return;
    unsigned char header[12];
    memcpy(header, MercPackSaveMark, 8);
    memcpy(header + 8, &length, 4);
    if (!HostCampaignWrite(r, header, sizeof header)) return;
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id) {
        if (!HostMercPackBound(id)) continue;
        const MercBinding *bound = merc_bindings + id;
        unsigned char *out = pack_save_entry;
        *out++ = (unsigned char)id;
        *out++ = keep_art[id];
        memcpy(out, bound->key, PackKeyBytes);
        out += PackKeyBytes;
        memcpy(out, guest_profiles + id * DATA_MERC_RECORD, DATA_MERC_RECORD);
        if (!bound->pack && !keep_art[id]) out[42] = bound->profile[42];
        out += DATA_MERC_RECORD;
        memcpy(out, bound->pack ? bound->pack->bio : bound->bio, DATA_BIO_RECORD);
        out += DATA_BIO_RECORD;
        if (keep_art[id]) {
            const unsigned char *picture = bound->pack ? bound->pack->portrait : bound->portrait;
            memcpy(out, picture ? picture : fallback_portrait, PackPortraitBytes);
            out += PackPortraitBytes;
            memcpy(out, bound->pack ? bound->pack->small : bound->portrait ? bound->small : fallback_small, PackSmallBytes);
            out += PackSmallBytes;
        }
        if (!HostCampaignWrite(r, pack_save_entry, (unsigned)(out - pack_save_entry))) return;
    }
}

int HostMercPacksLoad(HookRegs *r, unsigned length)
{
    HostMercPacksClear();
    int ok = length > 0 && length <= DATA_MERC_SLOTS * sizeof pack_save_entry;
    while (ok && length) {
        if (length < PackSaveBase || !HostCampaignRead(r, pack_save_entry, PackSaveBase)) { ok = 0; break; }
        length -= PackSaveBase;
        const unsigned char *in = pack_save_entry;
        unsigned id = *in++, art = *in++;
        if (id >= DATA_MERC_SLOTS || !merc_pack_slot(id) || HostMercPackBound(id) || art > 1 ||
            !pack_key_valid((const char *)in) ||
            (shipped_slot(id) != (shipped_merc_slot((const char *)in) < DATA_MERC_SLOTS)) ||
            (shipped_slot(id) && shipped_merc_slot((const char *)in) != id)) { ok = 0; break; }
        for (unsigned other = DATA_FIRST_ADDED_MERC; other <= DATA_MERC_LAST; ++other)
            if (!strcmp(merc_bindings[other].key, (const char *)in)) { ok = 0; break; }
        if (!ok) break;
        MercBinding *bound = merc_bindings + id;
        memcpy(bound->key, in, PackKeyBytes);
        in += PackKeyBytes;
        memcpy(bound->profile, in, DATA_MERC_RECORD);
        bound->profile[9] = bound->profile[39] = 0;
        in += DATA_MERC_RECORD;
        memcpy(bound->bio, in, DATA_BIO_RECORD);
        bound->bio[DATA_BIO_RECORD - 1] = 0;
        if (!art) continue;
        if (length < PackSavePortrait || !HostCampaignRead(r, pack_save_entry, PackSavePortrait)) { ok = 0; break; }
        length -= PackSavePortrait;
        int width = 0, height = 0;
        unsigned char *pixels = pcx_decode(pack_save_entry, PackPortraitBytes, &width, &height);
        if (pixels && width == SHEET_WIDTH && height == SHEET_HEIGHT) {
            bound->portrait = malloc(PackPortraitBytes);
            if (bound->portrait) memcpy(bound->portrait, pack_save_entry, PackPortraitBytes);
            memcpy(bound->small, pack_save_entry + PackPortraitBytes, PackSmallBytes);
        }
        free(pixels);
    }
    if (!ok) {
        fprintf(stderr, "Merc packs: invalid campaign roster block\n");
        HostMercPacksClear();
    }
    mount_pack_profiles(1);
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id)
        if (HostMercPackBound(id) && !merc_bindings[id].pack)
            fprintf(stderr, "Merc packs: %s is missing from this campaign\n", merc_bindings[id].key);
    return ok;
}

int HostMercPackAsset(const char *path)
{
    const char *name = path + strlen(path);
    while (name > path && name[-1] != '/' && name[-1] != '\\') --name;
    if (!host_stricmp(name, "MAIN.DAT")) return 1;
    if (!host_stricmp(name, "BIOQUOTE.EDT")) return 2;
    return 0;
}

static void overlay_pack_read(unsigned long offset, unsigned char *data, size_t length,
                              unsigned long start, const unsigned char *bytes, size_t size)
{
    if (offset >= start + size || start >= offset + length) return;
    size_t from = offset > start ? offset - start : 0;
    size_t into = start > offset ? start - offset : 0;
    size_t count = size - from < length - into ? size - from : length - into;
    memcpy(data + into, bytes + from, count);
}

void HostMercPackRead(int asset, unsigned long offset, unsigned char *data, size_t length)
{
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id) {
        if (!HostMercPackBound(id)) continue;
        const MercBinding *bound = merc_bindings + id;
        if (asset == 1 && pack_portrait_offsets[id]) {
            const unsigned char *picture = bound->pack ? bound->pack->portrait : bound->portrait;
            if (picture) overlay_pack_read(offset, data, length, pack_portrait_offsets[id], picture, PackPortraitBytes);
        } else if (asset == 2) {
            const unsigned char *bio = bound->pack ? bound->pack->bio : bound->bio;
            overlay_pack_read(offset, data, length, id * DATA_BIO_RECORD, bio, DATA_BIO_RECORD);
        }
    }
}

static void load_portraits(void)
{
    static unsigned char rgba[SHEET_WIDTH * SHEET_HEIGHT * 4], small[FACE_WIDTH * FACE_HEIGHT * 4];
    static Colours big_colours;
    unsigned char *portraits[PortraitSlots] = { 0 };
    size_t sizes[PortraitSlots] = { 0 };
    char path[HOST_MAX_PATH];
    int count = 0, faces = 0, refused = 0;
    memset(custom_loaded, 0, sizeof custom_loaded);
    discover_custom_portraits();
    size_t installed_size = 0;
    unsigned char *installed = read_file("DAT" HOST_SEP "MAIN.DAT", ARCHIVE_LIMIT, &installed_size);
    if (installed) {
        portrait_colours(installed, installed_size, &big_colours);
        small_face_colours(installed, installed_size, &small_colours);
    }
    if (!big_colours.ready || !small_colours.ready) {
        fprintf(stderr, "Data portraits: not loaded, the installed DAT\\MAIN.DAT has no usable portrait 0 or FACES.PCX to take the colours from\n");
        free(installed);
        return;
    }
    read_pack_portraits(&big_colours);
    for (int slot = 0; slot < PortraitSlots; ++slot) {
        int id = portrait_id_for_slot(slot), have_small = 0;
        unsigned width = 0, height = 0;
        if (portrait_file(path, id, "")) {
            int result = HostModsReadPng(path, rgba, SHEET_WIDTH * SHEET_HEIGHT, &width, &height);
            int whole = width == SHEET_WIDTH && height == SHEET_HEIGHT;
            if (result > 0 && (whole || (width == BIG_FACE_WIDTH && height == BIG_FACE_HEIGHT)) &&
                (portraits[slot] = portrait_from_png(rgba, width, &big_colours, &sizes[slot])) != NULL) {
                ++count;
                /* Stand-in for a missing small face: the big one at roughly half size. */
                for (int y = 0; y < FACE_HEIGHT; ++y)
                    for (int x = 0; x < FACE_WIDTH; ++x)
                        memcpy(small + (y * FACE_WIDTH + x) * 4,
                               rgba + ((size_t)(y * BIG_FACE_HEIGHT / FACE_HEIGHT) * width + x * 2) * 4, 4);
                have_small = 1;
            } else {
                ++refused;
                if (result) fprintf(stderr, "Data portraits: %d.png refused, it is %u x %u; a portrait is 148 x 69, or 56 x 50 for the face alone\n", id, width, height);
                else fprintf(stderr, "Data portraits: %d.png refused, it cannot be read as a PNG\n", id);
            }
        }
        if (portrait_file(path, id, "-face")) {
            /* Read into its own buffer first: a refused file must not spoil the stand-in. */
            static unsigned char own[FACE_WIDTH * FACE_HEIGHT * 4];
            int result = HostModsReadPng(path, own, FACE_WIDTH * FACE_HEIGHT, &width, &height);
            if (result > 0 && width == FACE_WIDTH && height == FACE_HEIGHT) {
                memcpy(small, own, sizeof own);
                have_small = 1;
            } else {
                ++refused;
                if (result) fprintf(stderr, "Data portraits: %d-face.png refused, it is %u x %u; a small face is 28 x 29\n", id, width, height);
                else fprintf(stderr, "Data portraits: %d-face.png refused, it cannot be read as a PNG\n", id);
            }
        }
        if (have_small) {
            if (HostIsCustomPortrait(id)) {
                to_palette(small, FACE_WIDTH * FACE_HEIGHT, &small_colours, custom_faces[HostCustomPortraitIndex(id)]);
                ++faces;
                continue;
            }
            /* One sheet for all added mercs, laid out like the game's own FACES.PCX. */
            unsigned char indexed[FACE_WIDTH * FACE_HEIGHT];
            unsigned char *cell = guest_extra_faces + (slot / FACE_COLUMNS) * FACE_HEIGHT * FACE_SHEET_WIDTH
                                                    + (slot % FACE_COLUMNS) * FACE_WIDTH;
            to_palette(small, FACE_WIDTH * FACE_HEIGHT, &small_colours, indexed);
            for (int y = 0; y < FACE_HEIGHT; ++y)
                memcpy(cell + y * FACE_SHEET_WIDTH, indexed + y * FACE_WIDTH, FACE_WIDTH);
            ++faces;
        }
    }
    const char *wrote = "not needed";
    {
        size_t size = 0;
        LocalizedPanel panels[COUNT(localized_panel_names)] = { 0 };
        load_localized_panels(installed, installed_size, panels);
        unsigned char *archive = build_archive(installed, installed_size, portraits, sizes, panels, &size);
        for (int i = 0; i < COUNT(panels); ++i) free(panels[i].data);
        wrote = archive ? publish(GEN_ARCHIVE, archive, size) : "NOT WRITTEN (the installed archive is damaged or full)";
        if (!archive || !generated[GEN_ARCHIVE].current) {
            memset(custom_loaded, 0, sizeof custom_loaded);
            memset(pack_portrait_offsets, 0, sizeof pack_portrait_offsets);
        }
        free(archive);
    }
    free(installed);
    for (int i = 0; i < COUNT(portraits); ++i) free(portraits[i]);
    fprintf(stderr, "Data portraits: %d portraits, %d small faces, %d files refused; %s %s (%s)\n",
            count, faces, refused, generated_names[GEN_ARCHIVE], wrote, HostModsDataDir());
}

static void load_stock_quotes(int file, const char *tag, const HostTextPack *pack,
                              int dialogue, FILE *catalogue)
{
    enum { Record = 200 };
    size_t size;
    unsigned char *quotes = read_file(generated_names[file], ARCHIVE_LIMIT, &size);
    if (!quotes) return;
    unsigned changed = 0;
    for (unsigned row = 0; row < size / Record; ++row) {
        char key[64];
        host_snprintf(key, sizeof key, "STR_JAP_%s_%s_%u", dialogue ? "VOICE" : "CAMPAIGN", tag, row);
        unsigned char *record = quotes + row * Record;
        HostExportQuote(catalogue, key, record, Record);
        const char *text = dialogue ? HostTextPackFind(pack, key) : HostText(key, NULL);
        if (!text) continue;
        if (strlen(text) >= Record) {
            fprintf(stderr, "Text: %s ignored (limit %d bytes)\n", key, Record - 1);
            continue;
        }
        HostEncodeVoiceSubtitle(record, Record, text);
        ++changed;
    }
    if (changed) fprintf(stderr, "Text: %u records in %s %s\n", changed, generated_names[file], publish(file, quotes, size));
    free(quotes);
}

static void load_campaign_text(void)
{
    const char *data = HostModsDataDir(), *export_root = getenv("JA_EXPORT_STOCK_TEXT");
    FILE *catalogue = HostOpenTextCatalogue(export_root);
    HostApplyNativeText(catalogue);
    load_stock_quotes(GEN_SIGN_TEXT, "SIGN", NULL, 0, catalogue);
    load_stock_quotes(GEN_WALL_TEXT, "WALL", NULL, 0, catalogue);
    HostCloseTextCatalogue(catalogue);

    static const struct { const char *voice, *tag, *extra_tag; int file, extra_file; } voices[] = {
        { "briefing", "INT", NULL, GEN_INTRO_TEXT, 0 },
        { "jack", "JAC", "QST", GEN_JACK_TEXT, GEN_QUEST_TEXT },
        { "brenda", "BRE", NULL, GEN_BRENDA_TEXT, 0 },
        { "natives", "NAT", NULL, GEN_NATIVE_TEXT, 0 },
        { "santino", "SAN", NULL, GEN_SANTINO_TEXT, 0 },
    };
    for (int i = 0; i < COUNT(voices); ++i) {
        char folder[HOST_MAX_PATH], name[64];
        host_snprintf(name, sizeof name, "voices" HOST_SEP "%s", voices[i].voice);
        HostTextPack *pack = data && join(folder, data, name) ? HostTextPackRead(folder) : NULL;
        FILE *file = HostOpenVoiceCatalogue(export_root, voices[i].voice);
        if (pack || file) {
            load_stock_quotes(voices[i].file, voices[i].tag, pack, 1, file);
            if (voices[i].extra_tag)
                load_stock_quotes(voices[i].extra_file, voices[i].extra_tag, pack, 1, file);
        }
        HostCloseTextCatalogue(file);
        HostTextPackFree(pack);
    }
}

void HostModsLoadData(void)
{
    read_marker();
    discover_merc_packs();
    load_mercs();
    load_items();
    load_recipes();
    load_portraits();
    load_campaign_text();
    settle_generated();
}
