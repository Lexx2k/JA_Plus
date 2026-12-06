#define _CRT_SECURE_NO_WARNINGS
#include "host-text.h"
#include "host-png.h"
#include "host-sys.h"
#include "host-hook.h"
#include "host-platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *HostModsDataDir(void);

enum { TextLimit = 8192, XmlLimit = 4 * 1024 * 1024, PackTextLimit = 512 };
typedef struct TextEntry { const char *key, *text; } TextEntry;
struct HostTextPack {
    unsigned char *file;
    TextEntry entries[PackTextLimit];
    unsigned count;
};
static char stringtable[XmlLimit + 1];
static TextEntry shared_text[TextLimit];
static unsigned shared_count;
static int text_loaded;
unsigned char guest_campaign_dialogue_line_trim = 2;
unsigned int guest_campaign_dialogue_width = 130;
unsigned int guest_campaign_dialogue_top = 7;
unsigned int guest_campaign_dialogue_left = 75;

static int valid_language(const char *language)
{
    return language && *language && strlen(language) < 44 &&
        *language != '-' && strspn(language, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == strlen(language);
}

static const char *asset_language(void)
{
    const char *language = getenv("JA_LANGUAGE");
    return valid_language(language) && host_stricmp(language, "English") ? language : NULL;
}

static const char *relative_asset(const char *root, const char *path)
{
    if (!root || !*root) return NULL;
    size_t length = strlen(root);
    if (host_strnicmp(root, path, length)) return NULL;
    if (root[length - 1] == '/' || root[length - 1] == '\\') return path + length;
    return path[length] == '/' || path[length] == '\\' ? path + length + 1 : NULL;
}

const char *HostLocalizedAssetPath(const char *root, const char *path, char *out, size_t room)
{
    const char *language = asset_language();
    if (!language) return path;
    const char *relative = relative_asset(root, path);
    if (!relative || !*relative ||
        host_snprintf(out, room, "%s" HOST_SEP "%s" HOST_SEP "%s", root, language, relative) < 0 ||
        !HostPathIsFile(out)) return path;
    return out;
}

const char *HostLocalizedFontPath(const char *file, char *out, size_t room)
{
    const char *language = asset_language();
    if (!language) return file;
    const char *data = HostModsDataDir();
    char folder[HOST_MAX_PATH], translation[HOST_MAX_PATH];
    if (!data || !HostPathJoin(folder, sizeof folder, data, "fonts") ||
        !HostPathJoin(translation, sizeof translation, folder, language) ||
        !HostPathJoin(out, room, translation, file) || !HostPathIsFile(out))
        return file;
    return out;
}

static const char *interface_path(const char *path, char out[HOST_MAX_PATH])
{
    if (!asset_language()) return path;
    const char *root = getenv("JA_MENU_ART_DIR");
    if (relative_asset(root, path)) return HostLocalizedAssetPath(root, path, out, HOST_MAX_PATH);
    const char *data = HostModsDataDir();
    const char *relative = relative_asset(data, path);
    if (!relative) return path;
    size_t first = strcspn(relative, "/\\");
    int menu = first == 4 && !host_strnicmp(relative, "menu", first);
    int micky = first == 5 && !host_strnicmp(relative, "micky", first);
    char folder[HOST_MAX_PATH];
    if ((!menu && !micky) || host_snprintf(folder, sizeof folder, "%s" HOST_SEP "%.*s", data, (int)first, relative) < 0)
        return path;
    return HostLocalizedAssetPath(folder, path, out, HOST_MAX_PATH);
}

int HostInterfacePngInfo(const char *path, HostPngInfo *info)
{
    char out[HOST_MAX_PATH];
    const char *chosen = interface_path(path, out);
    return (chosen != path && host_png_file_info(chosen, info)) || host_png_file_info(path, info);
}

int HostInterfacePngDecode(const char *path, int format, unsigned char *out, size_t room, HostPngInfo *info)
{
    char localized[HOST_MAX_PATH];
    const char *chosen = interface_path(path, localized);
    return (chosen != path && host_png_decode_file(chosen, format, out, room, info)) ||
        host_png_decode_file(path, format, out, room, info);
}

/* The VGA fonts already contain these letters. Their glyph indices differ
 * from the DOS code page used by the original German text files. */
static unsigned german_glyph(unsigned code)
{
    switch (code) {
    case 0x00c4: return 0x8f; /* Ä */
    case 0x00d6: return 0x90; /* Ö */
    case 0x00dc: return 0x91; /* Ü */
    case 0x00e4: return 0x92; /* ä */
    case 0x00f6: return 0x93; /* ö */
    case 0x00fc: return 0x94; /* ü */
    case 0x00df: return 0x95; /* ß */
    case 0x00c7: return 'C';
    case 0x00c9: return 'E';
    case 0x00e0: case 0x00e1: case 0x00e2: return 'a';
    case 0x00e7: return 'c';
    case 0x00e8: case 0x00e9: case 0x00ea: return 'e';
    default: return code;
    }
}

static void decode_text(char *text, const char *end, int utf8, int german)
{
    static const char *const entities[] = { "&amp;", "&lt;", "&gt;", "&quot;", "&apos;", "&#9;", "&#10;", "&#13;" };
    static const char decoded[] = "&<>\"'\t\n\r";
    char *out = text;
    while (text < end) {
        if (*text == '&') {
            unsigned i;
            for (i = 0; i < sizeof entities / sizeof entities[0]; ++i) {
                size_t len = strlen(entities[i]);
                if ((size_t)(end - text) < len || strncmp(text, entities[i], len)) continue;
                *out++ = decoded[i];
                text += len;
                break;
            }
            if (i < sizeof entities / sizeof entities[0]) continue;
        }
        unsigned value = (unsigned char)*text++;
        if (!utf8 && value >= 0xc2 && value <= 0xf4) {
            unsigned bytes = value < 0xe0 ? 1 : value < 0xf0 ? 2 : 3;
            unsigned code = value & (0x7fu >> (bytes + 1));
            const char *next = text;
            while (bytes && next < end && ((unsigned char)*next & 0xc0) == 0x80) {
                code = (code << 6) | ((unsigned char)*next++ & 0x3f);
                --bytes;
            }
            if (!bytes) {
                text = (char *)next;
                if (german) code = german_glyph(code);
                value = code <= 255 ? code : '?';
            }
        }
        *out++ = (char)value;
    }
    *out = '\0';
}

static unsigned index_text(char *cursor, TextEntry *entries, unsigned limit, const char *language)
{
    char start[48] = "", close[48] = "";
    int german = language && !host_stricmp(language, "German");
    if (valid_language(language)) {
        snprintf(start, sizeof start, "<%s>", language);
        snprintf(close, sizeof close, "</%s>", language);
    }
    unsigned count = 0;
    while (count < limit && (cursor = strchr(cursor, '<')) != NULL) {
        if (!strncmp(cursor, "<!--", 4)) {
            cursor = strstr(cursor + 4, "-->");
            if (!cursor) break;
            cursor += 3;
            continue;
        }
        if (strncmp(cursor, "<Key", 4) || !strchr(" \t\r\n", cursor[4])) {
            ++cursor;
            continue;
        }
        char *header_end = strchr(cursor + 4, '>');
        if (!header_end) break;
        char *key_end = strstr(header_end + 1, "</Key>");
        if (!key_end) break;
        char *id = strstr(cursor + 4, "ID=");
        cursor = key_end + sizeof "</Key>" - 1;
        if (!id || id >= header_end || (id[3] != '"' && id[3] != '\'')) continue;
        char *id_end = strchr(id + 4, id[3]);
        id += 4;
        if (!id_end || id_end > header_end || strncmp(id, "STR_JAP_", 8)) continue;
        char *text = *start ? strstr(header_end + 1, start) : NULL;
        if (text && text < key_end) text += strlen(start);
        else text = NULL;
        char *text_end = text ? strstr(text, close) : NULL;
        int translated = text_end && text_end <= key_end && text_end != text;
        if (!text_end || text_end > key_end || text_end == text) {
            text = strstr(header_end + 1, "<English>");
            if (!text || text >= key_end) continue;
            text += sizeof "<English>" - 1;
            text_end = strstr(text, "</English>");
        }
        if (!text_end || text_end > key_end) continue;
        *id_end = '\0';
        decode_text(text, text_end, !strncmp(id, "STR_JAP_LAUNCH_", 15), german && translated);
        entries[count].key = id;
        entries[count++].text = text;
    }
    return count;
}

void HostTextReload(void)
{
    text_loaded = 1;
    shared_count = 0;
    const char *language = getenv("JA_LANGUAGE");
    /* Match the four campaign portrait text parameters in the German DOS release. */
    int german = language && !host_stricmp(language, "German");
    guest_campaign_dialogue_line_trim = german ? 3 : 2;
    guest_campaign_dialogue_width = german ? 137 : 130;
    guest_campaign_dialogue_top = german ? 6 : 7;
    guest_campaign_dialogue_left = german ? 70 : 75;
    char path[HOST_MAX_PATH];
    size_t size;
    const char *folder = HostModsDataDir();
    unsigned char *file;
    if (!folder || !HostPathJoin(path, sizeof path, folder, "stringtable.xml") ||
        host_read_file(path, XmlLimit, &file, &size) != 1) {
        fprintf(stderr, "Text: could not read data/stringtable.xml\n");
        return;
    }
    /* Keep loaded strings in the executable image so native calls can receive
     * their addresses on both 32-bit and converted hosts. */
    memcpy(stringtable, file, size + 1);
    free(file);
    shared_count = index_text(stringtable, shared_text, TextLimit, language);
}

static const char *find_text(const TextEntry *entries, unsigned count, const char *key)
{
    for (unsigned i = 0; i < count; ++i)
        if (!strcmp(key, entries[i].key)) return entries[i].text;
    return NULL;
}

const char *HostText(const char *key, const char *fallback)
{
    if (!text_loaded) HostTextReload();
    const char *text = find_text(shared_text, shared_count, key);
    return text ? text : fallback;
}

const char *HostTextResolve(const char *text, const char *fallback)
{
    return !strncmp(text, "STR_JAP_", 8) ? HostText(text, fallback) : text;
}

HostTextPack *HostTextPackReadLanguage(const char *folder, const char *language)
{
    char path[HOST_MAX_PATH];
    size_t size;
    unsigned char *file;
    if (!HostPathJoin(path, sizeof path, folder, "stringtable.xml") ||
        host_read_file(path, XmlLimit, &file, &size) != 1) return NULL;
    HostTextPack *pack = malloc(sizeof *pack);
    if (!pack) { free(file); return NULL; }
    pack->file = file;
    pack->count = index_text((char *)file, pack->entries, PackTextLimit, language);
    return pack;
}

HostTextPack *HostTextPackRead(const char *folder)
{
    return HostTextPackReadLanguage(folder, getenv("JA_LANGUAGE"));
}

const char *HostTextPackFind(const HostTextPack *pack, const char *key)
{
    return pack ? find_text(pack->entries, pack->count, key) : NULL;
}

const char *HostTextPackResolve(const HostTextPack *pack, const char *key, const char *fallback)
{
    const char *text = HostTextPackFind(pack, key);
    return text ? text : HostTextResolve(key, fallback);
}

const char *HostVoiceCue(const HostTextPack *pack, const char *archive, unsigned cue)
{
    char key[64];
    if (host_snprintf(key, sizeof key, "STR_JAP_VOICE_%s_%u", archive, cue) < 0) return NULL;
    return HostTextPackFind(pack, key);
}

void HostEncodeVoiceSubtitle(unsigned char *out, unsigned room, const char *text)
{
    memset(out, 0, room);
    for (unsigned i = 0; i + 1 < room && text[i]; ++i) {
        unsigned char c = (unsigned char)text[i];
        out[i] = c == ' ' ? ' ' : (unsigned char)(c + 1u);
    }
}

void HostTextPackFree(HostTextPack *pack)
{
    if (!pack) return;
    free(pack->file);
    free(pack);
}

/* Keep the argument order and exact conversions, including widths and length
 * modifiers. The original C and DOS formatters receive the same arguments. */
static int format_fields_match(const char *a, const char *b)
{
    for (;;) {
        a = strchr(a, '%');
        b = strchr(b, '%');
        if (!a || !b) return a == b;
        ++a; ++b;
        size_t spec = strspn(a, "0123456789.-+ #hlL*");
        if (strncmp(a, b, spec) || a[spec] != b[spec]) return 0;
        if (!a[spec]) return 1;
        a += spec + 1;
        b += spec + 1;
    }
}

const char *HostTextFormat(const char *key, const char *fallback)
{
    const char *text = HostText(key, fallback);
    return format_fields_match(fallback, text) ? text : fallback;
}

FILE *HostOpenTextCatalogue(const char *folder)
{
    char path[HOST_MAX_PATH];
    if (!folder || !*folder || !HostPathJoin(path, sizeof path, folder, "stringtable.xml")) return NULL;
    host_mkdir(folder);
    FILE *file = host_fopen(path, "wbx");
    if (!file) {
        fprintf(stderr, "Text export: cannot create %s (use a new folder)\n", path);
        return NULL;
    }
    fputs("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Project name=\"JA Plus\">\n  <Package name=\"InstalledText\">\n", file);
    return file;
}

FILE *HostOpenVoiceCatalogue(const char *root, const char *voice)
{
    char folder[HOST_MAX_PATH], set[HOST_MAX_PATH];
    if (!root || !*root || !HostPathJoin(folder, sizeof folder, root, "voices") ||
        !HostPathJoin(set, sizeof set, folder, voice)) return NULL;
    host_mkdir(root);
    host_mkdir(folder);
    return HostOpenTextCatalogue(set);
}

void HostWriteTextEntry(FILE *file, const char *key, const char *text, unsigned limit)
{
    if (!file) return;
    fprintf(file, "    <!-- Up to %u game bytes -->\n    <Key ID=\"%s\"><English>", limit, key);
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        unsigned c = *p;
        if (c == '&') fputs("&amp;", file);
        else if (c == '<') fputs("&lt;", file);
        else if (c == '>') fputs("&gt;", file);
        else if (c == '\t' || c == '\r' || c == '\n') fprintf(file, "&#%u;", c);
        else if (c >= 0x80) { fputc(0xc0 | (c >> 6), file); fputc(0x80 | (c & 63), file); }
        else if (c >= 0x20) fputc(c, file);
        else fputc('?', file);
    }
    fputs("</English></Key>\n", file);
}

void HostCloseTextCatalogue(FILE *file)
{
    if (!file) return;
    fputs("  </Package>\n</Project>\n", file);
    if (fclose(file)) fprintf(stderr, "Text export: could not finish writing a catalogue\n");
}

/* Original text records use one byte per letter, one higher than the printed
 * value except for spaces. Exporting reads only the installed file. */
void HostExportQuote(FILE *file, const char *key, const unsigned char *record, unsigned room)
{
    if (!file || !record[0] || room > 320) return;
    char text[320];
    unsigned i = 0;
    for (; i + 1 < room && record[i]; ++i)
        text[i] = record[i] == ' ' ? ' ' : (char)(record[i] - 1);
    text[i] = '\0';
    HostWriteTextEntry(file, key, text, room - 1);
}

GUEST_LABEL(loc_9641C);
GUEST_LABEL(loc_9B63C);
GUEST_LABEL(loc_966C9);
GUEST_LABEL(loc_90724);
GUEST_LABEL(loc_90730);
GUEST_LABEL(loc_9073C);

/* The native UI block contains C strings embedded in fixed-size slots, so
 * translating in place also reaches strings copied into composite messages.
 * The three extra formats are the generic unit names ahead of that block. */
enum { NativeTextStart = 0x9641c, NativeTextEnd = 0x9b63c };
enum { ToolbarLabelStart = 0x9673b, ToolbarLabelLast = 0x96759, ToolbarLabelStride = 6 };

void HookTacticalToolbarLabel(HookRegs *r)
{
    HOOK_COUNT();
    unsigned offset = r->eax - (GL(loc_966C9) + (ToolbarLabelStart - 0x966c9));
    if (offset > ToolbarLabelLast - ToolbarLabelStart || offset % ToolbarLabelStride) return;
    char key[32];
    host_snprintf(key, sizeof key, "STR_JAP_NATIVE_%05X", ToolbarLabelStart + offset);
    const char *text = HostText(key, NULL);
    if (text) r->eax = guest_addr(text);
}

static int native_candidate(const char *text, unsigned size, unsigned id)
{
    if (size < 2 || id == 0x964bc || id == 0x964cc || id == 0x964dc) return 0; /* sound names */
    int letters = 0;
    for (unsigned i = 0; i < size; ++i) {
        unsigned c = (unsigned char)text[i];
        if (c == '\\' || c == '/' || (c < 0x20 && c != '\n' && c != '\r' && c != '\t') || (c >= 0x7f && c != 0xb1))
            return 0;
        c |= 0x20;
        letters += c >= 'a' && c <= 'z';
    }
    return letters >= 2;
}

static int native_parameters_match(const char *source, const char *translation)
{
    if (!format_fields_match(source, translation)) return 0;
    static const char *const tokens[] = { "MEMBER", "$AMOUN", "$AMOUNT$", "$AMOUNTBID$", "$BUYAMOUNT$" };
    for (unsigned i = 0; i < sizeof tokens / sizeof tokens[0]; ++i) {
        const char *a = source, *b = translation;
        size_t size = strlen(tokens[i]);
        while ((a = strstr(a, tokens[i])) && (b = strstr(b, tokens[i]))) { a += size; b += size; }
        if (a || strstr(b, tokens[i])) return 0;
    }
    return 1;
}

static void native_text(FILE *catalogue, char *original, unsigned id, unsigned limit)
{
    char key[32];
    host_snprintf(key, sizeof key, "STR_JAP_NATIVE_%05X", id);
    HostWriteTextEntry(catalogue, key, original, limit);
    /* Toolbar labels use the stringtable directly at draw time. */
    if (id >= ToolbarLabelStart && id <= ToolbarLabelLast &&
        (id - ToolbarLabelStart) % ToolbarLabelStride == 0) return;
    const char *text = HostText(key, NULL);
    if (!text || !strcmp(original, text)) return;
    size_t size = strlen(text);
    if (size > limit || !native_parameters_match(original, text)) {
        fprintf(stderr, "Text: %s ignored (limit %u bytes or incompatible placeholders)\n", key, limit);
        return;
    }
    memset(original, 0, limit + 1);
    memcpy(original, text, size);
}

static unsigned native_capacity(unsigned id, unsigned length)
{
    /* Fixed-width records in the English executable. Their trailing zeros are
     * usable by translations, after checking that the live slot is still empty. */
    static const struct { unsigned first, last, width; } slots[] = {
        { 0x9645c, 0x9646e, 6 },
        { 0x96474, 0x96484, 8 },
        { 0x964c4, 0x964e4, 8 },
        { 0x964ec, 0x965b4, 10 },
        { 0x965d6, 0x9661e, 12 },
        { 0x9662a, 0x96662, 8 },
        { 0x9666a, 0x96696, 11 },
        { 0x966a1, 0x966c1, 8 },
        { 0x966c9, 0x966ed, 6 },
        { 0x9673b, 0x96759, 6 },
        { 0x9675f, 0x96813, 12 },
        { 0x96aef, 0x972d8, 15 },
        { 0x972e7, 0x99957, 120 },
        { 0x999cf, 0x9aea1, 26 },
        { 0x9aebb, 0x9af01, 10 },
        { 0x9af0b, 0x9b59b, 80 },
    };
    for (unsigned i = 0; i < sizeof slots / sizeof slots[0]; ++i) {
        if (id >= slots[i].first && id <= slots[i].last &&
            (id - slots[i].first) % slots[i].width == 0 && length < slots[i].width)
            return slots[i].width - 1;
    }
    return length;
}

void HostApplyNativeText(FILE *catalogue)
{
    const unsigned size = NativeTextEnd - NativeTextStart;
    if (GL(loc_9B63C) - GL(loc_9641C) != size) {
        fprintf(stderr, "Text: native string block has an unexpected layout\n");
        return;
    }
    char *start = (char *)guest_ptr(GL(loc_9641C));
    for (unsigned at = 0; at < size;) {
        char *end = memchr(start + at, 0, size - at);
        if (!end) break;
        unsigned length = (unsigned)(end - (start + at)), id = NativeTextStart + at;
        unsigned limit = native_capacity(id, length);
        switch (id) {
        case 0x9641c: case 0x9643c: limit = 31; break;
        case 0x9648c: case 0x964a4: limit = 23; break;
        case 0x9ad01: case 0x9ae39: case 0x9ae53: limit = 25; break;
        }
        if (limit > length) {
            if (limit >= size - at) limit = length;
            for (unsigned pad = length + 1; pad <= limit; ++pad)
                if (start[at + pad]) { limit = pad - 1; break; }
        }
        if (native_candidate(start + at, length, id)) native_text(catalogue, start + at, id, limit);
        at += limit + 1;
    }
    const uint32_t names[] = { GL(loc_90724), GL(loc_90730), GL(loc_9073C) };
    const unsigned ids[] = { 0x90724, 0x90730, 0x9073c };
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) {
        char *text = (char *)guest_ptr(names[i]);
        native_text(catalogue, text, ids[i], (unsigned)strlen(text));
    }
}

void HookScrollLabelText(HookRegs *r)
{
    r->eax = guest_addr(HostText("STR_JAP_OPTIONS_SCROLL_SPEED", "Scroll Speed"));
}
