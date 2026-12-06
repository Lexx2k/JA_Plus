/* The launcher and the game keep independent settings caches but share their file format.
 * Keys retain their escaped spelling, and values retain their original JSON text. */
#ifndef HOST_SETTINGS_JSON_H
#define HOST_SETTINGS_JSON_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef HOST_SETTINGS_MAX_KEYS
#define HOST_SETTINGS_MAX_KEYS 128
#endif
enum { MAX_KEYS = HOST_SETTINGS_MAX_KEYS, FILE_LIMIT = 256 * 1024 };
typedef struct Entry { char *key, *value; } Entry;

static const char *skip_space(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}

static const char *skip_string(const char *p)
{
    if (*p++ != '"') return NULL;
    while (*p && *p != '"') {
        if (*p == '\\') { if (!*++p) return NULL; }
        else if ((unsigned char)*p < 0x20) return NULL;
        ++p;
    }
    return *p == '"' ? p + 1 : NULL;
}

static const char *skip_value(const char *p, int depth)
{
    p = skip_space(p);
    if (depth > 32) return NULL;
    if (*p == '"') return skip_string(p);
    if (*p == '{' || *p == '[') {
        char close = *p == '{' ? '}' : ']';
        p = skip_space(p + 1);
        if (*p == close) return p + 1;
        for (;;) {
            if (close == '}') {
                p = skip_string(skip_space(p));
                if (!p) return NULL;
                p = skip_space(p);
                if (*p++ != ':') return NULL;
            }
            p = skip_value(p, depth + 1);
            if (!p) return NULL;
            p = skip_space(p);
            if (*p == ',') { p = skip_space(p + 1); continue; }
            return *p == close ? p + 1 : NULL;
        }
    }
    const char *start = p;
    while (*p && strchr("+-0123456789.eEtruefalsn", *p)) ++p;
    if (p == start) return NULL;
    size_t n = (size_t)(p - start);
    if ((n == 4 && !strncmp(start, "true", 4)) || (n == 5 && !strncmp(start, "false", 5)) || (n == 4 && !strncmp(start, "null", 4))) return p;
    char *end;
    strtod(start, &end);
    return end == p ? p : NULL;
}

static char *copy_span(const char *from, const char *to)
{
    size_t n = (size_t)(to - from);
    char *s = malloc(n + 1);
    if (s) { memcpy(s, from, n); s[n] = '\0'; }
    return s;
}

static int parse_settings_object(const char *text, Entry *entries, int *count)
{
    const char *p = skip_space(text);
    if (*p != '{') return 0;
    p = skip_space(p + 1);
    if (*p == '}') return *skip_space(p + 1) == '\0';
    for (;;) {
        const char *key = skip_space(p), *key_end = skip_string(key);
        if (!key_end) return 0;
        p = skip_space(key_end);
        if (*p++ != ':') return 0;
        const char *value = skip_space(p), *value_end = skip_value(value, 0);
        if (!value_end || (*count) >= MAX_KEYS) return 0;
        Entry *entry = &entries[(*count)++];
        entry->key = copy_span(key + 1, key_end - 1);
        entry->value = copy_span(value, value_end);
        if (!entry->key || !entry->value) return 0;
        p = skip_space(value_end);
        if (*p == ',') { p = skip_space(p + 1); continue; }
        if (*p != '}') return 0;
        return *skip_space(p + 1) == '\0';
    }
}

static void clear_settings(Entry *entries, int *count)
{
    while (*count > 0) {
        Entry *entry = &entries[--*count];
        free(entry->key);
        free(entry->value);
    }
}

static int read_settings_object(FILE *file, Entry *entries, int *count)
{
    clear_settings(entries, count);
    char *text = malloc(FILE_LIMIT + 1);
    if (!text) return 0;
    size_t n = fread(text, 1, FILE_LIMIT, file);
    int complete = (n < FILE_LIMIT || fgetc(file) == EOF) && !ferror(file);
    text[n] = '\0';
    size_t bom = n >= 3 && !memcmp(text, "\xef\xbb\xbf", 3) ? 3 : 0;
    int ok = complete && !memchr(text, 0, n) && parse_settings_object(text + bom, entries, count);
    free(text);
    if (!ok) clear_settings(entries, count);
    return ok;
}

static int write_settings_object(FILE *file, const Entry *entries, int count)
{
    fputs("{\n", file);
    for (int i = 0; i < count; ++i)
        fprintf(file, "  \"%s\": %s%s\n", entries[i].key, entries[i].value, i + 1 < count ? "," : "");
    fputs("}\n", file);
    return !ferror(file);
}

#endif
