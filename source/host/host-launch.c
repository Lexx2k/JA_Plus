/* Start-up of the Windows game without a launcher script.
 *
 * host.c calls HostLaunchStart() first thing in main(). It does what "Start Jagged Alliance.cmd"
 * did, with defaults next to the exe, and every environment variable still wins when it is set:
 *
 *   JA_INSTALL       the original game (JA.EXE, JA1.gog). Default: "gameFolder" in settings.json
 *                    (HostSettingsDir(), host-mods-window.c); without the key, the current
 *                    directory if it holds JA.EXE; otherwise the player is asked (folder dialog)
 *                    and the answer is written back into settings.json. The process changes into
 *                    this folder (the game opens its own files relative to it).
 *   JA_CD_ROOT       the game disc as files. Default: <exe dir>\cache\disc, extracted once from
 *                    <game folder>\JA1.gog (an ISO 9660 image) on the first start.
 *   JA_SOUND_CFG     default: <exe dir>\cache\sound.cfg, written from the bytes below.
 *   JA_ASSET_CACHE   generated DOS resources; installed default: <exe dir>\cache\generated.
 *                    Explicit write roots and isolated replays keep their private assets.
 *   JA_WRITE_ROOT    default: <exe dir>\saves\working.
 *   JA_SAVE_LIBRARY default: <exe dir>\saves, or <JA_WRITE_ROOT>\saves for explicit write roots.
 *   JA_MENU_ART_DIR  default: <data folder>\menu (HostModsDataDir()).
 *   JA_RECORD_INPUT  default when this start writes its own log: <exe dir>\debug.log.input.
 *
 * Logging: when stderr is neither a file nor a pipe (a double-click start), the output goes to
 * <exe dir>\debug.log, new on every start, unbuffered (every line is in the file at once, so a
 * crash or a kill leaves everything up to the fault lines), with the build's hashes at the top.
 * At the next start the previous debug.log, its input recording and save snapshot move into
 * <exe dir>\logs\ja-<start time>.log*; the newest 20 sessions are kept. In that case this
 * process stays a small supervisor: it runs the game as a child process of the same exe (sharing
 * the log), waits, and shows a message box naming debug.log when the game ends abnormally.
 * "debugConsole": 1 in settings.json (or JA_CONSOLE=1) opens a console that shows the same lines
 * live; the file is written as well. Neither happens when the output is redirected (tests).
 *
 * Exit status 102 ("Could not map VGA memory": Windows placed something over 0xA0000) is
 * handled here too: the exe is copied to a new file name in the same folder (Windows gives a new
 * file a new load address), the copy runs with the same arguments and environment, its exit
 * status is passed on and the copy is deleted; at most 8 copies. In a supervised start the
 * supervisor does this; in a start with redirected output (tests) host.c calls
 * HostLaunchVgaFailed() at the failure.
 *
 *   JA_LAUNCH_TEST=1       message boxes and dialogs become log lines and are answered
 *                          automatically: questions take their default answer, the folder dialog
 *                          answers JA_LAUNCH_TEST_PICK (a path) or "cancel" when it is not set;
 *                          the disc progress window is not shown (also not with JA_HIDE_DISPLAY).
 *   JA_LAUNCH_SUPERVISE=1  supervise (child process) also when stderr is redirected (tests).
 *   JA_LAUNCH_CHILD        set by this module for its child processes; nothing is redone there.
 */
#define _CRT_SECURE_NO_WARNINGS
#ifndef _WIN32
#define _FILE_OFFSET_BITS 64
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-platform.h"
#include "host-input-trace.h"
#include "host-sys.h"
#include "host-text.h"

#ifdef _WIN32
#define name_compare _stricmp
#define prefix_compare _strnicmp
#define seek64 _fseeki64
#define LIBRARY_NAME "ADLMIDI.dll"
#define SYSTEM_NAME "Windows"
#else
#include <strings.h>
#include <sys/types.h>
#define name_compare strcasecmp
#define prefix_compare strncasecmp
#define seek64 fseeko
#define LIBRARY_NAME "libADLMIDI.so"
#define SYSTEM_NAME "the system"
#endif
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

const char *HostModsDataDir(void);  /* host-mods-data.c */
const char *HostSettingsDir(void);  /* host-mods-window.c */
int HostSavesPrepare(void);         /* host-mods-saves.c */

#define KEEP_SESSIONS   20
#define KEEP_SNAPSHOTS  3       /* save snapshots for replay (about 35 MB each), this session's included */
#define VGA_RETRIES     8
#define EXIT_VGA        102
#define SECTOR          2048u
#define MAX_DISC_FILES  4096
#define SUPPORTED_EXE   "93C51FF7"   /* SHA-256 of JA.EXE, English GOG version 1.13 */

/* The 82-byte SOUND.CFG the Windows host wants (digital: SB16.DIG port 220, music: MPU401.MDI);
 * the installed SOUND.CFG names SBPRO1.MDI for music, which the host does not drive. */
static const unsigned char sound_cfg[82] = {
    0x20,0x02,0x07,0x00,0x01,0x00,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x03,0x00,0x73,0x62,0x31,0x36,0x2E,0x64,0x69,0x67,0x00,0x00,0x00,0x00,0x00,0x00,
    0x20,0x02,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x09,0x00,0x6D,0x70,0x75,0x34,0x30,0x31,0x2E,0x6D,0x64,0x69,0x00,0x00,0x00,0x00,
    0x01,0x00 };

static char exe_path[HOST_PATH], exe_dir[HOST_PATH];
static int test_mode, quiet_ui;
static char log_path[HOST_PATH];

/* ---- small helpers ---------------------------------------------------------------------------- */

static int env_on(const char *name)
{
    const char *v = getenv(name);
    return v && *v && strcmp(v, "0") != 0;
}

static int env_set(const char *name)
{
    const char *v = getenv(name);
    return v && *v;
}

static void set_env(const char *name, const char *value)
{
    HostOsSetEnv(name, value);   /* the C runtime's copy (getenv) and the one children get */
}

static void default_env(const char *name, const char *value)
{
    if (env_set(name)) {
        fprintf(stderr, "Launch: %s=%s (from the environment)\n", name, getenv(name));
        return;
    }
    set_env(name, value);
    fprintf(stderr, "Launch: %s=%s\n", name, value);
}

static int join(char out[HOST_PATH], const char *a, const char *b)
{
    return HostPathJoin(out, HOST_PATH, a, b);
}

static void copy_text(char *out, size_t size, const char *text)
{
    snprintf(out, size, "%s", text);
}

/* ---- messages: a message box, or a log line and the default answer in test mode ---------------- */

static int ask(const char *text, int buttons, int icon, int default_no, int test_answer)
{
    fprintf(stderr, "Launch message: %s\n", text);
    if (test_mode || quiet_ui) {
        fprintf(stderr, "Launch message answered automatically: %s\n",
                test_answer == HostAnswerYes ? "yes" : test_answer == HostAnswerNo ? "no" : test_answer == HostAnswerOk ? "OK" : "cancel");
        return test_answer;
    }
    return HostAsk(text, buttons, icon, default_no);
}

static void notify(const char *text, int icon)
{
    ask(text, HostAskOk, icon, 0, HostAnswerOk);
}

/* ---- SHA-256 (FIPS 180-4) ------------------------------------------------------------------- */

typedef struct Sha256 { uint32_t state[8]; uint64_t length; unsigned char block[64]; unsigned int used; } Sha256;

static const uint32_t sha_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(Sha256 *s, const unsigned char *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; ++i) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = ROTR(w[i - 15], 7) ^ ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROTR(w[i - 2], 17) ^ ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->state[0]; b = s->state[1]; c = s->state[2]; d = s->state[3];
    e = s->state[4]; f = s->state[5]; g = s->state[6]; h = s->state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t t1 = h + (ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25)) + ((e & f) ^ (~e & g)) + sha_k[i] + w[i];
        uint32_t t2 = (ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->state[0] += a; s->state[1] += b; s->state[2] += c; s->state[3] += d;
    s->state[4] += e; s->state[5] += f; s->state[6] += g; s->state[7] += h;
}

static void sha_start(Sha256 *s)
{
    static const uint32_t initial[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->state, initial, sizeof initial);
    s->length = 0;
    s->used = 0;
}

static void sha_add(Sha256 *s, const unsigned char *p, size_t n)
{
    s->length += n;
    while (n) {
        size_t take = 64 - s->used < n ? 64 - s->used : n;
        memcpy(s->block + s->used, p, take);
        s->used += (unsigned int)take;
        p += take;
        n -= take;
        if (s->used == 64) { sha_block(s, s->block); s->used = 0; }
    }
}

static void sha_finish(Sha256 *s, unsigned char digest[32])
{
    uint64_t bits = s->length * 8;
    unsigned char pad = 0x80, zero = 0, size[8];
    sha_add(s, &pad, 1);
    while (s->used != 56) sha_add(s, &zero, 1);
    for (int i = 0; i < 8; ++i) size[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha_add(s, size, 8);
    for (int i = 0; i < 8; ++i) {
        digest[i * 4] = (unsigned char)(s->state[i] >> 24);
        digest[i * 4 + 1] = (unsigned char)(s->state[i] >> 16);
        digest[i * 4 + 2] = (unsigned char)(s->state[i] >> 8);
        digest[i * 4 + 3] = (unsigned char)s->state[i];
    }
}

static int sha256_file(const char *path, char hex[65])
{
    hex[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static unsigned char buffer[1 << 20];
    unsigned char digest[32];
    Sha256 s;
    sha_start(&s);
    size_t got;
    while ((got = fread(buffer, 1, sizeof buffer, f)) > 0) sha_add(&s, buffer, got);
    int ok = !ferror(f);
    fclose(f);
    if (!ok) return 0;
    sha_finish(&s, digest);
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02X", digest[i]);
    return 1;
}

/* ---- logging ---------------------------------------------------------------------------------- */

static int compare_names(const void *a, const void *b)
{
    return strcmp(*(const char *const *)b, *(const char *const *)a); /* newest (largest name) first */
}

typedef struct NameList { char (*names)[HOST_PATH]; char **order; int count, limit; } NameList;

static int collect_log(const char *name, int is_dir, void *context)
{
    NameList *list = context;
    size_t len = strlen(name);
    if (is_dir || len < 5 || name_compare(name + len - 4, ".log") != 0) return 1;
    if (list->count < list->limit) {
        copy_text(list->names[list->count], HOST_PATH, name);
        list->order[list->count] = list->names[list->count];
        ++list->count;
    }
    return 1;
}

typedef struct Removal { const char *dir; } Removal;

static int remove_entry(const char *name, int is_dir, void *context)
{
    const Removal *removal = context;
    char path[HOST_PATH];
    if (!join(path, removal->dir, name)) return 1;
    if (is_dir) HostPathRemoveTree(path);
    else HostPathDeleteForce(path);
    return 1;
}

/* Keeps the newest `keep` sessions: ja-<stamp>.log and everything named ja-<stamp>.log.* (input
 * recording, its .saves snapshot folder, replay folders). Sessions older than the newest `snapshots`
 * keep their small files only. */
static void prune_sessions(const char *dir, int keep, int snapshots)
{
    static char names[512][HOST_PATH];
    static char *order[512];
    NameList list = { names, order, 0, 512 };
    if (!HostPathList(dir, "ja-*.log", collect_log, &list)) return;
    qsort(order, list.count, sizeof order[0], compare_names);
    for (int i = snapshots; i < list.count; ++i) {
        char path[HOST_PATH], pattern[HOST_PATH];
        int drop = i >= keep;
        if (drop && join(path, dir, order[i])) HostPathDeleteForce(path);
        if (snprintf(pattern, HOST_PATH, drop ? "%s.*" : "%s.input.saves*", order[i]) >= HOST_PATH) continue;
        Removal removal = { dir };
        HostPathList(dir, pattern, remove_entry, &removal);
    }
}

static void hash_line(const char *label, const char *path)
{
    char hex[65];
    if (sha256_file(path, hex)) fprintf(stderr, "%s SHA-256 %s\n", label, hex);
    else fprintf(stderr, "%s missing: %s\n", label, path);
}

static int debug_console_wanted(void);

/* Moves the previous session's debug.log (with debug.log.input and its .saves snapshot) into
 * logs\ja-<start time>.log*. 1 = debug.log is free now. */
static int archive_previous(const char *debug_log, const char *dir)
{
    if (HostPathAttributes(debug_log) < 0) return 1;
    char stamp[32] = "";
    FILE *f;
    if ((f = fopen(debug_log, "rb")) != NULL) {
        unsigned y, mo, d, h, mi, s;
        char line[96] = "";
        if (!fgets(line, sizeof line, f)) line[0] = 0;
        fclose(f);
        if (sscanf(line, "Launch started %u-%u-%u %u:%u:%u", &y, &mo, &d, &h, &mi, &s) == 6)
            snprintf(stamp, sizeof stamp, "ja-%04u%02u%02u-%02u%02u%02u", y, mo, d, h, mi, s);
    }
    if (!stamp[0]) {
        HostTime t;
        if (!HostPathModifiedLocal(debug_log, &t)) HostOsLocalTime(&t);   /* no start line: when the log was last written */
        snprintf(stamp, sizeof stamp, "ja-%04u%02u%02u-%02u%02u%02u", t.year, t.month, t.day, t.hour, t.minute, t.second);
    }
    char target[HOST_PATH];
    for (int n = 1; n < 100; ++n) {
        char suffix[8] = "";
        if (n > 1) snprintf(suffix, sizeof suffix, "-%d", n);
        if (snprintf(target, HOST_PATH, "%s" HOST_SLASH_TEXT "%s%s.log", dir, stamp, suffix) >= HOST_PATH) return 0;
        if (HostPathAttributes(target) < 0) break;
    }
    if (!HostPathRename(debug_log, target, 2)) return 0;   /* in use by a running game */
    static const char *const parts[] = { ".input", ".input.saves" };
    for (int i = 0; i < 2; ++i) {
        char from[HOST_PATH], to[HOST_PATH];
        if (snprintf(from, HOST_PATH, "%s%s", debug_log, parts[i]) >= HOST_PATH ||
            snprintf(to, HOST_PATH, "%s%s", target, parts[i]) >= HOST_PATH) continue;
        if (HostPathAttributes(from) < 0) continue;
        if (!HostPathRename(from, to, 0)) {
            /* a folder on another drive cannot be moved; drop it rather than mix it into the next session */
            if (HostPathIsDir(from)) HostPathRemoveTree(from); else HostPathDeleteForce(from);
        }
    }
    return 1;
}

/* stdout and stderr into a new log file; 1 when done. */
static int open_log(void)
{
    char dir[HOST_PATH];
    if (!join(dir, exe_dir, "logs")) return 0;
    HostPathMakeDirs(dir);
    if (!HostPathIsDir(dir)) return 0;
    HostTime t;
    HostOsLocalTime(&t);
    char debug_log[HOST_PATH];
    int archived = join(debug_log, exe_dir, "debug.log") && archive_previous(debug_log, dir);
    prune_sessions(dir, KEEP_SESSIONS - 1, KEEP_SNAPSHOTS - 1);
    int console = debug_console_wanted();
    char console_note[160] = "";
    int opened = 0;
    if (archived) {
        copy_text(log_path, sizeof log_path, debug_log);
        opened = HostOsOpenLog(log_path, console, test_mode, console_note, sizeof console_note);
    }
    /* debug.log is held by another running game: this session logs into logs\ directly */
    for (int n = 1; n < 100 && opened == 0; ++n) {
        char suffix[8] = "";
        if (n > 1) snprintf(suffix, sizeof suffix, "-%d", n);
        if (snprintf(log_path, HOST_PATH, "%s" HOST_SLASH_TEXT "ja-%04u%02u%02u-%02u%02u%02u%s.log", dir,
                     t.year, t.month, t.day, t.hour, t.minute, t.second, suffix) >= HOST_PATH) return 0;
        opened = HostOsOpenLog(log_path, console, test_mode, console_note, sizeof console_note);
    }
    if (opened <= 0) return 0;
    if (opened == 2) fprintf(stderr, "Launch: debug console on (%s)\n", console_note);
    else if (console_note[0]) fprintf(stderr, "Launch: debug console wanted but not opened (%s)\n", console_note);

    fprintf(stderr, "Launch started %04u-%02u-%02u %02u:%02u:%02u\n", t.year, t.month, t.day, t.hour, t.minute, t.second);
    char when[32] = "?";
    HostOsLinkTime(when, sizeof when);
    fprintf(stderr, "Windows executable %s, linked %s\n", exe_path, when);
    hash_line("Windows executable", exe_path);
    char dll[HOST_PATH];
    if (join(dll, exe_dir, LIBRARY_NAME)) hash_line("ADLMIDI library", dll);
    return 1;
}

/* ---- settings.json: "gameFolder" -------------------------------------------------------------- */

#include "host-settings-json.h"

static Entry entries[MAX_KEYS];
static int entry_count;

static int settings_path(char path[HOST_PATH], const char *suffix)
{
    const char *dir = HostSettingsDir();
    return dir && snprintf(path, HOST_PATH, "%s" HOST_SLASH_TEXT "settings.json%s", dir, suffix) < HOST_PATH;
}

/* -1 = no file, 0 = unreadable, 1 = parsed into entries */
static int load_settings(void)
{
    char path[HOST_PATH];
    if (!settings_path(path, "")) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int ok = read_settings_object(f, entries, &entry_count);
    fclose(f);
    return ok;
}

static const char *setting_value(const char *key)
{
    for (int i = 0; i < entry_count; ++i) if (!strcmp(entries[i].key, key)) return entries[i].value;
    return NULL;
}

/* "debugConsole": 1 / true in settings.json, or JA_CONSOLE=1 */
static int debug_console_wanted(void)
{
    if (env_set("JA_CONSOLE")) return env_on("JA_CONSOLE");
    if (load_settings() <= 0) return 0;
    const char *v = setting_value("debugConsole");
    return v && (*v == '1' || !strcmp(v, "true") || !strcmp(v, "\"1\""));
}

/* JSON string text (with quotes) -> UTF-8; 0 when it is not a string. */
static int json_string(const char *v, char *out, size_t size)
{
    if (!v || *v != '"') return 0;
    size_t o = 0;
    for (++v; *v && *v != '"'; ++v) {
        unsigned c = (unsigned char)*v;
        if (c == '\\') {
            ++v;
            switch (*v) {
            case 'n': c = '\n'; break; case 't': c = '\t'; break; case 'r': c = '\r'; break;
            case 'b': c = '\b'; break; case 'f': c = '\f'; break;
            case 'u': {
                char hex[5] = { 0 };
                for (int i = 0; i < 4 && v[1]; ++i) hex[i] = *++v;
                c = (unsigned)strtoul(hex, NULL, 16);
                char u[4]; int n = 0;
                if (c < 0x80) u[n++] = (char)c;
                else if (c < 0x800) { u[n++] = (char)(0xC0 | c >> 6); u[n++] = (char)(0x80 | (c & 63)); }
                else { u[n++] = (char)(0xE0 | c >> 12); u[n++] = (char)(0x80 | ((c >> 6) & 63)); u[n++] = (char)(0x80 | (c & 63)); }
                for (int i = 0; i < n && o + 1 < size; ++i) out[o++] = u[i];
                continue;
            }
            default: c = (unsigned char)*v; break;
            }
        }
        if (o + 1 < size) out[o++] = (char)c;
    }
    out[o] = 0;
    return 1;
}

static char *json_quote(const char *s)
{
    size_t n = strlen(s);
    char *q = malloc(n * 2 + 3), *o = q;
    if (!q) return NULL;
    *o++ = '"';
    for (; *s; ++s) {
        if (*s == '"' || *s == '\\') *o++ = '\\';
        *o++ = *s;
    }
    *o++ = '"';
    *o = 0;
    return q;
}

static char *copy_string(const char *s)
{
    size_t n = strlen(s) + 1;
    char *c = malloc(n);
    if (c) memcpy(c, s, n);
    return c;
}

static const char game_folder_note[] =
    "\"The folder of your original Jagged Alliance installation (English GOG version 1.13, the folder with JA.EXE and JA1.gog). "
    "Write backslashes doubled. The game asks for the folder when this is wrong.\"";

/* Sets "gameFolder" (and its note when missing) in settings.json, keeping every other key and its
 * place: one key per line, written to settings.json.tmp, then moved over the file. */
static int save_game_folder(const char *utf8_folder)
{
    char path[HOST_PATH], temp[HOST_PATH];
    if (!settings_path(path, "") || !settings_path(temp, ".tmp")) return 0;
    int state = load_settings();
    if (state == 0) {
        fprintf(stderr, "Launch: %s is not a readable JSON object; the game folder was not saved\n", path);
        return 0;
    }
    if (state < 0) clear_settings(entries, &entry_count);
    int at = -1, note = -1;
    for (int i = 0; i < entry_count; ++i) {
        if (!strcmp(entries[i].key, "gameFolder")) at = i;
        if (!strcmp(entries[i].key, "_gameFolder")) note = i;
    }
    char *value = json_quote(utf8_folder);
    if (!value) return 0;
    if (at < 0) {
        /* new keys go first: the note, then the folder */
        int add = note < 0 ? 2 : 1;
        if (entry_count + add > (int)COUNT(entries)) { free(value); return 0; }
        char *key = copy_string("gameFolder");
        Entry description = { NULL, NULL };
        if (note < 0) {
            description.key = copy_string("_gameFolder");
            description.value = copy_string(game_folder_note);
        }
        if (!key || (note < 0 && (!description.key || !description.value))) {
            free(key); free(value); free(description.key); free(description.value);
            return 0;
        }
        memmove(entries + add, entries, sizeof entries[0] * entry_count);
        entry_count += add;
        if (note < 0) entries[0] = description;
        at = add - 1;
        entries[at].key = key;
        entries[at].value = NULL;
    }
    free(entries[at].value);
    entries[at].value = value;
    FILE *f = fopen(temp, "wb");
    if (!f) { fprintf(stderr, "Launch: cannot write %s\n", temp); return 0; }
    int ok = write_settings_object(f, entries, entry_count);
    if (fclose(f) != 0) ok = 0;
    if (ok && !HostPathRename(temp, path, 1)) ok = 0;
    fprintf(stderr, ok ? "Launch: game folder saved in %s\n" : "Launch: cannot replace %s\n", path);
    return ok;
}

/* ---- the game folder ------------------------------------------------------------------------- */

enum { FOLDER_OK, FOLDER_NO_GAME, FOLDER_NO_DISC };

static int check_folder(const char *folder)
{
    char p[HOST_PATH];
    if (!join(p, folder, "JA.EXE") || !HostPathIsFile(p)) return FOLDER_NO_GAME;
    if (!env_set("JA_CD_ROOT") && (!join(p, folder, "JA1.gog") || !HostPathIsFile(p))) return FOLDER_NO_DISC;
    return FOLDER_OK;
}

static const char *folder_problem(int state)
{
    return state == FOLDER_NO_GAME ? HostText("STR_JAP_LAUNCH_MISSING_EXE", "it does not contain JA.EXE")
         : HostText("STR_JAP_LAUNCH_MISSING_DISC", "it contains JA.EXE but not the game disc image JA1.gog");
}

/* Folder dialog; the path in the file layer's encoding, or "" when cancelled. */
static int pick_folder(char *out, size_t size)
{
    out[0] = 0;
    if (test_mode || quiet_ui) {
        const char *answer = getenv("JA_LAUNCH_TEST_PICK");
        fprintf(stderr, "Launch dialog: choose the Jagged Alliance folder; answered automatically: %s\n", answer && *answer ? answer : "cancel");
        if (answer && *answer) copy_text(out, size, answer);  /* given in the file layer's encoding */
        return out[0] != 0;
    }
    char utf8[HOST_PATH * 3];
    if (HostPickFolder(HostText("STR_JAP_LAUNCH_CHOOSE_FOLDER", "Choose your Jagged Alliance folder (the one with JA.EXE and JA1.gog)"), utf8, sizeof utf8) &&
        !HostPathFromUtf8(utf8, out, size)) {
        out[0] = 0;
        notify(HostText("STR_JAP_LAUNCH_FOLDER_CHARACTERS", "The chosen folder's name contains characters the game cannot use. Please choose or rename another folder."), HostIconWarning);
    }
    fprintf(stderr, "Launch dialog: folder chosen: %s\n", out[0] ? out : "(cancelled)");
    return out[0] != 0;
}

/* The version check: a warning only, the game may still work. */
static void check_version(const char *folder)
{
    char exe[HOST_PATH], hex[65];
    if (!join(exe, folder, "JA.EXE") || !sha256_file(exe, hex)) return;
    fprintf(stderr, "Launch: game folder %s, JA.EXE SHA-256 %s\n", folder, hex);
    if (!prefix_compare(hex, SUPPORTED_EXE, 8)) return;
    char text[1024];
    snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_UNSUPPORTED_VERSION",
        "The Jagged Alliance in\n%s\nis not the supported version.\n\n"
        "This game is built for the English GOG version 1.13 of Jagged Alliance (JA.EXE with SHA-256 %s...). "
        "Other versions may show wrong texts, lose files or crash.\n\nStart anyway?"), folder, SUPPORTED_EXE);
    if (ask(text, HostAskYesNo, HostIconWarning, 0, HostAnswerYes) != HostAnswerYes) HostOsExit(1);
}

/* Finds the game folder and changes into it. 0 = the player gave up. */
static int resolve_game_folder(char folder[HOST_PATH])
{
    char text[1024];
    if (env_set("JA_INSTALL")) {
        copy_text(folder, HOST_PATH, getenv("JA_INSTALL"));
        int state = check_folder(folder);
        if (state != FOLDER_OK) {
            snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_INSTALL_INVALID", "JA_INSTALL names %s, but %s."), folder, folder_problem(state));
            notify(text, HostIconError);
            return 0;
        }
        fprintf(stderr, "Launch: game folder %s (JA_INSTALL)\n", folder);
    } else {
        int state = load_settings();
        char utf8[HOST_PATH * 3] = "";
        int has_key = state > 0 && json_string(setting_value("gameFolder"), utf8, sizeof utf8) && utf8[0];
        int problem = -1;
        if (has_key) {
            if (!HostPathFromUtf8(utf8, folder, HOST_PATH)) problem = FOLDER_NO_GAME;
            else problem = check_folder(folder);
            if (problem == FOLDER_OK) fprintf(stderr, "Launch: game folder %s (settings.json)\n", folder);
        } else {
            /* no key: the current directory when it holds the game (test scripts start there) */
            if (!HostPathCurrent(folder, HOST_PATH)) folder[0] = 0;
            if (check_folder(folder) == FOLDER_OK) {
                fprintf(stderr, "Launch: game folder %s (current directory; settings.json has no \"gameFolder\")\n", folder);
                problem = FOLDER_OK;
            }
        }
        if (problem != FOLDER_OK) {
            char where[HOST_PATH] = "settings.json";
            settings_path(where, "");
            if (has_key)
                snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_CONFIGURED_GAME_MISSING",
                    "Jagged Alliance cannot find the original game.\n\nThe game folder in\n%s\nis\n%s\nbut %s.\n\n"
                    "Please choose the folder of your Jagged Alliance installation (English GOG version 1.13: the folder with JA.EXE and JA1.gog)."),
                    where, utf8, folder_problem(problem));
            else
                snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_GAME_REQUIRED",
                    "This game needs your original Jagged Alliance (English GOG version 1.13).\n\n"
                    "Please choose its folder: the one with JA.EXE and JA1.gog. It is saved in\n%s"), where);
            if (ask(text, HostAskOkCancel, HostIconInfo, 0, HostAnswerOk) != HostAnswerOk) return 0;
            for (;;) {
                char chosen[HOST_PATH];
                if (!pick_folder(chosen, sizeof chosen)) {
                    notify(HostText("STR_JAP_LAUNCH_CHOOSE_AGAIN", "Jagged Alliance cannot start without the original game. Start it again to choose the folder."), HostIconInfo);
                    return 0;
                }
                int state2 = check_folder(chosen);
                if (state2 == FOLDER_OK) { copy_text(folder, HOST_PATH, chosen); break; }
                snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_FOLDER_INVALID", "The folder\n%s\ncannot be used: %s.\n\nPlease choose another folder."), chosen, folder_problem(state2));
                if (ask(text, HostAskOkCancel, HostIconWarning, 0, HostAnswerCancel) != HostAnswerOk) return 0;
            }
            char full[HOST_PATH];
            if (HostPathFull(folder, full, sizeof full)) copy_text(folder, HOST_PATH, full);
            check_version(folder);
            char u[HOST_PATH * 3];
            if (HostPathToUtf8(folder, u, sizeof u)) save_game_folder(u);
            goto chosen;
        }
    }
    check_version(folder);
chosen:
    if (!HostPathSetCurrent(folder)) {
        snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_FOLDER_OPEN_FAILED", "Cannot open the game folder %s (error %lu)."), folder, HostOsLastError());
        notify(text, HostIconError);
        return 0;
    }
    set_env("JA_INSTALL", folder);   /* child processes take the same folder without asking */
    return 1;
}

/* ---- the game disc: JA1.gog (ISO 9660) -> cache\disc ----------------------------------------- */

typedef struct DiscFile { char path[96]; uint32_t sector, size; } DiscFile;
static DiscFile *disc_files;
static int disc_count;

static int read_at(FILE *f, unsigned long long offset, void *buffer, size_t size)
{
    return seek64(f, (long long)offset, SEEK_SET) == 0 && fread(buffer, 1, size, f) == size;
}

static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int walk_dir(FILE *f, uint32_t sector, uint32_t size, const char *prefix, int depth)
{
    if (depth > 8 || size > 4u << 20) return 0;
    unsigned char *dir = malloc(size);
    if (!dir || !read_at(f, (unsigned long long)sector * SECTOR, dir, size)) { free(dir); return 0; }
    int ok = 1;
    for (uint32_t at = 0; at < size && ok;) {
        unsigned len = dir[at];
        if (len == 0) { at = (at / SECTOR + 1) * SECTOR; continue; }   /* records do not cross sectors */
        if (len < 34 || at + len > size) { ok = 0; break; }
        const unsigned char *r = dir + at;
        unsigned name_len = r[32];
        at += len;
        if (name_len == 1 && (r[33] == 0 || r[33] == 1)) continue;     /* "." and ".." */
        if (33 + name_len > len) { ok = 0; break; }
        char name[64];
        unsigned n = 0;
        for (unsigned i = 0; i < name_len && r[33 + i] != ';' && n + 1 < sizeof name; ++i) name[n++] = (char)r[33 + i];
        if (n && name[n - 1] == '.') --n;                               /* "README." -> "README" */
        name[n] = 0;
        char path[96];
        if (snprintf(path, sizeof path, "%s%s%s", prefix, *prefix ? HOST_SLASH_TEXT : "", name) >= (int)sizeof path || !n) { ok = 0; break; }
        if (r[25] & 0x80) { ok = 0; break; }                             /* multi-extent files: not on this disc */
        if (r[25] & 2) ok = walk_dir(f, le32(r + 2), le32(r + 10), path, depth + 1);
        else {
            if (disc_count >= MAX_DISC_FILES) { ok = 0; break; }
            DiscFile *d = &disc_files[disc_count++];
            copy_text(d->path, sizeof d->path, path);
            d->sector = le32(r + 2);
            d->size = le32(r + 10);
        }
    }
    free(dir);
    return ok;
}

static int read_iso(FILE *f)
{
    unsigned char pvd[SECTOR];
    if (!read_at(f, 16ull * SECTOR, pvd, SECTOR) || pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5) != 0) return 0;
    if ((pvd[128] | pvd[129] << 8) != SECTOR) return 0;   /* logical block size */
    disc_files = calloc(MAX_DISC_FILES, sizeof *disc_files);
    disc_count = 0;
    return disc_files && walk_dir(f, le32(pvd + 156 + 2), le32(pvd + 156 + 10), "", 0);
}

static void progress(const char *text) { HostProgressText(text); }

static void progress_open(void)
{
    if (test_mode || quiet_ui || env_set("JA_HIDE_DISPLAY")) return;
    HostProgressOpen();
}

/* Copies one file out of the image: to <name>.part, then renamed, so an interrupted copy is redone. */
static int extract_file(FILE *image, const DiscFile *d, const char *target, unsigned long long *done, unsigned long long total, const char *image_name)
{
    char part[HOST_PATH];
    if (snprintf(part, HOST_PATH, "%s.part", target) >= HOST_PATH) return 0;
    FILE *out = fopen(part, "wb");
    if (!out) return 0;
    static unsigned char buffer[4 << 20];
    unsigned long long offset = (unsigned long long)d->sector * SECTOR;
    uint32_t left = d->size;
    int ok = 1;
    static uint64_t last_tick;
    while (left && ok) {
        uint32_t chunk = left < sizeof buffer ? left : (uint32_t)sizeof buffer;
        ok = read_at(image, offset, buffer, chunk) && fwrite(buffer, 1, chunk, out) == chunk;
        offset += chunk;
        left -= chunk;
        *done += chunk;
        uint64_t now = HostOsTicks();
        if (now - last_tick >= 200) {
            last_tick = now;
            char text[256];
            snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_PREPARING_DISC",
                "Preparing the game files for the first start: copying the game disc out of %s.\n\n%llu of %llu MB (%u %%)"),
                image_name, *done >> 20, total >> 20, (unsigned)(total ? *done * 100 / total : 100));
            progress(text);
        }
    }
    if (fclose(out) != 0) ok = 0;
    if (ok) ok = HostPathRename(part, target, 1);
    if (!ok) HostPathDelete(part);
    return ok;
}

static int prepare_disc(const char *game_folder)
{
    char cache[HOST_PATH], disc[HOST_PATH], marker[HOST_PATH], image_path[HOST_PATH], text[1024];
    if (!join(cache, exe_dir, "cache") || !join(disc, cache, "disc") || !join(marker, disc, "disc-complete.txt") ||
        !join(image_path, game_folder, "JA1.gog")) return 0;
    long long image_size;
    uint64_t image_time;
    if (!HostPathModified(image_path, &image_size, &image_time)) return 0;
    char stamp[128];
    snprintf(stamp, sizeof stamp, "JA1.gog %lu%010lu %08lX%08lX",
             (unsigned long)((unsigned long long)image_size >> 32), (unsigned long)(image_size & 0xffffffffu),
             (unsigned long)(image_time >> 32), (unsigned long)(image_time & 0xffffffffu));
    /* fast path: the marker of a complete extraction from this very image */
    FILE *m;
    char line[160] = "";
    if ((m = fopen(marker, "rb")) != NULL) { if (!fgets(line, sizeof line, m)) line[0] = 0; fclose(m); }
    line[strcspn(line, "\r\n")] = 0;
    char probe[HOST_PATH];
    if (!strcmp(line, stamp) && join(probe, disc, "DAT" HOST_SLASH_TEXT "TILES0.DAT") && HostPathIsFile(probe)) {
        fprintf(stderr, "Launch: game disc ready in %s\n", disc);
        set_env("JA_CD_ROOT", disc);
        return 1;
    }

    uint64_t started = HostOsTicks();
    FILE *image = fopen(image_path, "rb");
    if (!image || !read_iso(image)) {
        if (image) fclose(image);
        snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_DISC_UNREADABLE", "The game disc image\n%s\ncannot be read (it is not a CD image this game knows)."), image_path);
        notify(text, HostIconError);
        return 0;
    }
    HostPathDelete(marker);
    unsigned long long total = 0, missing = 0, done = 0;
    int to_copy = 0;
    char target[HOST_PATH];
    for (int i = 0; i < disc_count; ++i) {
        total += disc_files[i].size;
        if (!join(target, disc, disc_files[i].path) || HostPathSize(target) != (long long)disc_files[i].size) {
            missing += disc_files[i].size;
            ++to_copy;
        }
    }
    fprintf(stderr, "Launch: game disc %s holds %d files, %llu bytes; %d files (%llu bytes) to copy into %s\n",
            image_path, disc_count, total, to_copy, missing, disc);
    if (to_copy) {
        HostPathMakeDirs(disc);
        uint64_t free_bytes;
        if (HostDiskFree(disc, &free_bytes, NULL, NULL, NULL, NULL) && free_bytes < missing + (16u << 20)) {
            snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_DISK_SPACE",
                "The game needs %llu MB of free space in\n%s\nto prepare its files (first start only); only %llu MB are free."),
                (missing >> 20) + 16, disc, (unsigned long long)(free_bytes >> 20));
            notify(text, HostIconError);
            fclose(image);
            return 0;
        }
        progress_open();
        const char *image_name = "JA1.gog";
        unsigned last_percent = 0;
        for (int i = 0; i < disc_count; ++i) {
            const DiscFile *d = &disc_files[i];
            if (!join(target, disc, d->path)) continue;
            if (HostPathSize(target) == (long long)d->size) continue;
            char folder[HOST_PATH];
            copy_text(folder, sizeof folder, target);
            char *slash = strrchr(folder, HOST_SLASH);
            if (slash) { *slash = 0; HostPathMakeDirs(folder); }
            if (!extract_file(image, d, target, &done, missing, image_name)) {
                HostProgressClose();
                fclose(image);
                snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_DISC_COPY_FAILED", "Could not copy %s out of the game disc image into\n%s\n(error %lu)."), d->path, disc, HostOsLastError());
                notify(text, HostIconError);
                return 0;
            }
            unsigned percent = (unsigned)(missing ? done * 100 / missing : 100);
            if (percent / 10 != last_percent / 10) fprintf(stderr, "Launch: game disc %u %% copied\n", percent);
            last_percent = percent;
        }
        HostProgressClose();
    }
    fclose(image);
    if ((m = fopen(marker, "wb")) != NULL) {
        fprintf(m, "%s\n%d files, %llu bytes, from %s\n", stamp, disc_count, total, image_path);
        fclose(m);
    }
    fprintf(stderr, "Launch: game disc prepared in %s in %llu ms\n", disc, (unsigned long long)(HostOsTicks() - started));
    free(disc_files);
    disc_files = NULL;
    set_env("JA_CD_ROOT", disc);
    return 1;
}

static int prepare_sound_cfg(void)
{
    char cache[HOST_PATH], path[HOST_PATH];
    if (!join(cache, exe_dir, "cache") || !join(path, cache, "sound.cfg")) return 0;
    unsigned char now[sizeof sound_cfg + 1];
    FILE *f;
    size_t n = 0;
    if ((f = fopen(path, "rb")) != NULL) { n = fread(now, 1, sizeof now, f); fclose(f); }
    if (n != sizeof sound_cfg || memcmp(now, sound_cfg, sizeof sound_cfg) != 0) {
        HostPathMakeDirs(cache);
        if ((f = fopen(path, "wb")) == NULL) return 0;
        int ok = fwrite(sound_cfg, 1, sizeof sound_cfg, f) == sizeof sound_cfg;
        if (fclose(f) != 0 || !ok) return 0;
    }
    set_env("JA_SOUND_CFG", path);
    fprintf(stderr, "Launch: JA_SOUND_CFG=%s\n", path);
    return 1;
}

/* ---- child processes: the supervised game, and fresh copies on exit status 102 ----------------- */

static unsigned long run_image(const char *image)
{
    unsigned long code = HostOsRunChild(image);
    if (test_mode && env_set("JA_LAUNCH_TEST_VGA") && atoi(getenv("JA_LAUNCH_TEST_VGA")) > 0) {
        char left[16];   /* the child used one of the simulated failures */
        snprintf(left, sizeof left, "%d", atoi(getenv("JA_LAUNCH_TEST_VGA")) - 1);
        set_env("JA_LAUNCH_TEST_VGA", left);
    }
    return code;
}

/* Runs fresh copies of this exe until one gets past the VGA mapping (or VGA_RETRIES were tried). */
static unsigned long run_fresh_copies(void)
{
    unsigned long code = EXIT_VGA;
    for (int n = 1; n <= VGA_RETRIES && code == EXIT_VGA; ++n) {
        char copy[HOST_PATH];
        fprintf(stderr, "Launch: the video memory range (0xA0000) is taken in this process; starting a fresh copy of the program (attempt %d)\n", n);
        if (!HostOsFreshImage(n, copy, sizeof copy)) break;
        code = run_image(copy);
        HostOsFreshImageDone(copy);
    }
    return code;
}

/* host.c: at "Could not map VGA memory". Returns the exit status for main(). */
int HostLaunchVgaFailed(void)
{
    HostOsDescribeRange(0xA0000, 0xC0000);   /* what lies in the video range: for the log */
    if (env_set("JA_LAUNCH_CHILD") || !exe_path[0]) return EXIT_VGA;  /* the supervisor retries */
    return (int)run_fresh_copies();
}

static int supervise(void)
{
    fprintf(stderr, "Launch: starting the game\n");
    unsigned long code = run_image(exe_path);
    if (code == EXIT_VGA) code = run_fresh_copies();
    HostTime t;
    HostOsLocalTime(&t);
    fprintf(stderr, "Launch ended %04u-%02u-%02u %02u:%02u:%02u with exit status %lu.\n", t.year, t.month, t.day, t.hour, t.minute, t.second, code);
    if (code != 0) {
        char text[1024];
        if (code == EXIT_VGA)
            snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_MEMORY_RANGE",
                "Jagged Alliance could not start: %s did not give it the memory range it needs (exit status %lu after %d attempts).\n\nThe log file is\n%s\n\nOpen the log file?"),
                SYSTEM_NAME, code, VGA_RETRIES + 1, log_path);
        else
            snprintf(text, sizeof text, HostTextFormat("STR_JAP_LAUNCH_EXIT_ERROR",
                "Jagged Alliance ended unexpectedly (exit status %lu, 0x%08lX).\n\nThe log file is\n%s\n\nOpen the log file?"),
                code, code, log_path);
        if (ask(text, HostAskYesNo, HostIconError, 1, HostAnswerNo) == HostAnswerYes)
            HostOsOpenDocument(log_path);
    }
    HostOsCloseLog();
    return (int)code;
}

/* Copy old loose campaign data and preferences once. Keep the originals and give existing working
 * files priority. Publish whole files so an interrupted copy can be retried on the next launch. */
typedef struct WorkingImport { const char *source, *target; char part[HOST_PATH]; int ok; } WorkingImport;

static int import_working_file(const char *name, int is_dir, void *context)
{
    WorkingImport *job = context;
    if (is_dir || (!HostIsCampaignFile(name) && name_compare(name, "ja-settings.json") != 0 &&
        name_compare(name, "ja-zoom.txt") != 0 && name_compare(name, "window-placement.txt") != 0)) return 1;
    char source[HOST_PATH], target[HOST_PATH];
    if (!join(source, job->source, name) || !join(target, job->target, name)) return job->ok = 0;
    if (HostPathIsFile(target)) return 1;
    job->ok = HostPathCopy(source, job->part, 0) && HostPathRename(job->part, target, 0);
    return job->ok;
}

static int prepare_installed_saves(const char *library, const char *working)
{
    char marker[HOST_PATH], lock_path[HOST_PATH];
    if (!join(marker, working, "working-imported.txt") || !join(lock_path, working, "working-import.lock")) return 0;
    HostPathMakeDirs(working);
    if (!HostPathIsFile(marker)) {
        FILE *lock = host_try_file_lock(lock_path);
        if (!lock) return 0;
        int ok = HostPathIsFile(marker);
        if (!ok) {
            WorkingImport job = { library, working, "", 1 };
            if (join(job.part, working, "working-import.part") &&
                HostPathList(library, "*", import_working_file, &job) && job.ok) {
                FILE *done = fopen(marker, "wbx");
                ok = done && fclose(done) == 0;
            }
        }
        fclose(lock);
        if (!ok) return 0;
    }
    return HostSavesPrepare();
}

/* ---- entry ------------------------------------------------------------------------------------ */

/* Returns -1 to run the game in this process, otherwise the exit status for main() to return. */
int HostLaunchStart(void)
{
    copy_text(exe_path, sizeof exe_path, HostOsExePath());
    if (!exe_path[0]) return -1;
    copy_text(exe_dir, sizeof exe_dir, exe_path);
    char *slash = strrchr(exe_dir, HOST_SLASH);
    if (slash) *slash = 0;
    test_mode = env_on("JA_LAUNCH_TEST");
    int runs_game_here = env_set("JA_LAUNCH_CHILD") || (HostOsStderrRedirected() && !env_on("JA_LAUNCH_SUPERVISE"));
    if (test_mode && runs_game_here && env_set("JA_LAUNCH_TEST_VGA") && atoi(getenv("JA_LAUNCH_TEST_VGA")) > 0) {
        /* test aid: the next N game processes find the video range taken (exercises the fallback) */
        char left[16];
        snprintf(left, sizeof left, "%d", atoi(getenv("JA_LAUNCH_TEST_VGA")) - 1);
        set_env("JA_LAUNCH_TEST_VGA", left);
        HostOsReserveFixed(0xA0000, 0x10000);
    }
    if (env_set("JA_LAUNCH_CHILD")) return -1;   /* everything below was done by the supervisor */

    char language[64];
    if (load_settings() > 0) {
        if (json_string(setting_value("language"), language, sizeof language))
            default_env("JA_LANGUAGE", language);
        if (json_string(setting_value("voiceLanguage"), language, sizeof language))
            default_env("JA_VOICE_LANGUAGE", language);
    }

    int own_log = !HostOsStderrRedirected() && open_log();
    HostOsRemoveStaleImages();

    char folder[HOST_PATH];
    if (!resolve_game_folder(folder)) return 1;
    if (!env_set("JA_CD_ROOT")) {
        if (!prepare_disc(folder)) return 1;
        fprintf(stderr, "Launch: JA_CD_ROOT=%s\n", getenv("JA_CD_ROOT"));
    } else fprintf(stderr, "Launch: JA_CD_ROOT=%s (from the environment)\n", getenv("JA_CD_ROOT"));
    if (!env_set("JA_SOUND_CFG")) {
        if (!prepare_sound_cfg()) fprintf(stderr, "Launch: could not write the sound configuration; the installed SOUND.CFG is used\n");
    } else fprintf(stderr, "Launch: JA_SOUND_CFG=%s (from the environment)\n", getenv("JA_SOUND_CFG"));

    char path[HOST_PATH];
    if (!env_set("JA_WRITE_ROOT")) {
        char library[HOST_PATH], working[HOST_PATH];
        if (!join(library, exe_dir, "saves") || !join(working, library, "working")) return 1;
        if (!join(path, exe_dir, "cache" HOST_SLASH_TEXT "generated")) return 1;
        default_env("JA_ASSET_CACHE", path);
        default_env("JA_SAVE_LIBRARY", library);
        default_env("JA_WRITE_ROOT", working);
        if (!env_set("JA_REPLAY_INPUT") && !prepare_installed_saves(library, working)) {
            fprintf(stderr, "Could not prepare the installed campaign saves in %s\n", library);
            return 1;
        }
    }
    const char *data = HostModsDataDir();
    if (data && join(path, data, "menu")) default_env("JA_MENU_ART_DIR", path);
    if (own_log && snprintf(path, HOST_PATH, "%s.input", log_path) < HOST_PATH) default_env("JA_RECORD_INPUT", path);

    if (own_log || env_on("JA_LAUNCH_SUPERVISE")) return supervise();
    return -1;
}
