/* Window size and mode from settings.json, which lies next to the exe (HostSettingsDir).
 *
 *     "windowMode": 0               an ordinary window (default)
 *                   1               full screen: a borderless window covering the monitor the
 *                                   window was on (the words "window" / "fullscreen" work too)
 *     "_windowMode": "..."          a note for the reader of the file; the game ignores it
 *     "windowWidth": 1280           size of the picture inside the window, in pixels; leave both
 *     "windowHeight": 800           out (or 0) to keep the size the window had last time
 *
 * The window backend (host-platform-win32.c, host-platform-sdl.c) calls HostWindowReadSettings()
 * once, when the window is shown for the first time, after it has restored the remembered
 * placement (windowPlacement in settings.json): the position is kept, the size comes
 * from the settings. In full-screen mode the remembered placement is left alone
 * (HostWindowFullscreen() tells the backend not to save the full-screen rectangle), so going
 * back to "window" brings the old window back.
 *
 *     "keepAspect": 1              the picture keeps its 16:10 shape (square pixels) and the rest of
 *                                  the window is black (default); 0 stretches it over the window
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-platform.h"
#include "host-zoom.h"

size_t host_getenv(const char *name, char *out, size_t size); /* host-sys.c */

#ifdef _WIN32
#define prefix_compare _strnicmp
#else
#include <strings.h>
#define prefix_compare strncasecmp
#endif

const char *HostModsDataDir(void); /* host-mods-data.c */

/* The folder that holds settings.json: next to the exe, where it is easy to find. When
 * JA_DATA_DIR points the game at another data folder (tests do), the settings are taken from
 * that folder instead, so a test never reads or writes the player's settings; JA_SETTINGS_DIR, when
 * set, names the folder outright (the regression scenarios use their own settings.json). */
const char *HostSettingsDir(void)
{
    static char folder[HOST_PATH];
    static int known;
    /* A replay selects its private settings after the launcher reads the installation path. */
    const char *own = getenv("JA_SETTINGS_DIR");
    if (own && *own && strlen(own) < sizeof folder) return own;
    if (!known) {
        known = 1;
        if (getenv("JA_DATA_DIR") != NULL) {
            const char *data = HostModsDataDir();
            if (data && strlen(data) < sizeof folder) strcpy(folder, data);
        } else {
            const char *exe = HostOsExePath();
            if (strlen(exe) < sizeof folder) strcpy(folder, exe);
            char *slash = strrchr(folder, HOST_SLASH);
            if (slash) *slash = '\0';
            else folder[0] = '\0';
        }
    }
    return folder[0] ? folder : NULL;
}

static int window_fullscreen;
unsigned char guest_island_map_visible;
static int keep_aspect = 1; /* "keepAspect": 0 stretches the picture over the whole window */

/* The text after "key": in the file, or NULL. Good enough for the flat settings file. */
static const char *setting(const char *text, const char *key)
{
    char quoted[64];
    snprintf(quoted, sizeof quoted, "\"%s\"", key);
    const char *at = strstr(text, quoted);
    if (!at) return NULL;
    at += strlen(quoted);
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
    if (*at != ':') return NULL;
    ++at;
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
    return at;
}

static int read_settings_text(char *text, size_t size)
{
    const char *dir = HostSettingsDir();
    char path[HOST_PATH];
    if (!dir || !*dir || !HostPathJoin(path, sizeof path, dir, "settings.json")) return 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    size_t length = fread(text, 1, size - 1, file);
    fclose(file);
    text[length] = '\0';
    return 1;
}

int HostHdMusicEnabled(void)
{
    char text[16384];
    if (!read_settings_text(text, sizeof text)) return 0;
    const char *value = setting(text, "hdMusic");
    return value && (*value == '1' || strncmp(value, "true", 4) == 0);
}

int HostSkipIntros(void)
{
    char text[16384];
    if (!read_settings_text(text, sizeof text)) return 0;
    const char *value = setting(text, "skipintros");
    return value && (*value == '1' || strncmp(value, "true", 4) == 0);
}

/* A 0/1 (or false/true) setting, read once; env (when set) overrides the file for test runs. */
static int switch_setting(const char *key, const char *env, int fallback)
{
    char text[16384], value[8];
    int on = fallback;
    if (read_settings_text(text, sizeof text)) {
        const char *at = setting(text, key);
        if (at && (*at == '0' || *at == '1' || *at == 't' || *at == 'f')) on = *at == '1' || *at == 't';
    }
    if (host_getenv(env, value, sizeof value) > 0) on = value[0] == '1';
    return on;
}

/* The switches below are read once; the settings screen (host-options-screen.c) has them read again
 * after it wrote settings.json. */
static int mouth_known = -1, portraits_known = -1, quick_known = -1, show_through_known = -1;

void HostWindowSettingsChanged(void)
{
    mouth_known = portraits_known = quick_known = show_through_known = -1;
}

/* "showThrough": mercs and seen enemies shine through the scenery over them
   (host-show-through.c). Default off. */
int HostShowThroughEnabled(void)
{
    if (show_through_known < 0) {
        show_through_known = switch_setting("showThrough", "JA_SHOW_THROUGH", 0);
        fprintf(stderr, "Show through: %s\n", show_through_known ? "on" : "off");
    }
    return show_through_known;
}

/* "tacticalMouth": the tactical portraits move their mouths with the battle sounds
   (host-tactical-mouth.c). Default on. */
int HostTacticalMouthEnabled(void)
{
    if (mouth_known < 0) {
        mouth_known = switch_setting("tacticalMouth", "JA_TACTICAL_MOUTH", 1);
        fprintf(stderr, "Tactical mouth movement: %s\n", mouth_known ? "on" : "off");
    }
    return mouth_known;
}

/* "detailedPortraits": the tactical portrait boxes show the big A.I.M. portrait scaled into the
   face at window resolution (host-detailed-portraits.c). Default off. */
int HostDetailedPortraitsEnabled(void)
{
    if (portraits_known < 0) {
        portraits_known = switch_setting("detailedPortraits", "JA_DETAILED_PORTRAITS", 0);
        fprintf(stderr, "Detailed portraits: %s\n", portraits_known ? "on" : "off");
    }
    return portraits_known;
}

int HostWindowFullscreen(void)
{
    return window_fullscreen;
}

void HostWindowNoteFullscreen(int on)
{
    window_fullscreen = on;
}

/* Mode and size from settings.json: *fullscreen 1 for full screen, *width / *height the asked
 * picture size (0 when not given or out of range). 0 = no settings file. */
int HostWindowReadSettings(int *fullscreen, long *width, long *height)
{
    static char text[16384];
    *fullscreen = 0;
    *width = *height = 0;
    if (!read_settings_text(text, sizeof text)) return 0;

    const char *aspect = setting(text, "keepAspect");
    if (aspect) keep_aspect = !(*aspect == '0' || *aspect == 'f');
    const char *mode = setting(text, "windowMode");
    const char *w = setting(text, "windowWidth"), *h = setting(text, "windowHeight");
    long asked_w = w ? strtol(w, NULL, 10) : 0, asked_h = h ? strtol(h, NULL, 10) : 0;
    if (mode && (*mode == '1' || prefix_compare(mode, "\"fullscreen\"", 12) == 0 || prefix_compare(mode, "\"1\"", 3) == 0))
        *fullscreen = 1;
    if (asked_w >= 320 && asked_h >= 200 && asked_w <= 16384 && asked_h <= 16384) {
        *width = asked_w;
        *height = asked_h;
    }
    return 1;
}

static long scale(long a, long b, long c) { return (long)(((long long)a * b + c / 2) / c); } /* MulDiv */

static int wide_picture;
int HostWindowWide(void) { return wide_picture; }

/* Painting, pointer mapping and confinement share this rectangle. */
void HostWindowPicture(const HostRect *client, HostRect *picture)
{
    *picture = *client;
    long width = client->right - client->left, height = client->bottom - client->top;
    wide_picture = 0;
    if (width <= 0 || height <= 0) return;
    long fit_w = width, fit_h = scale(width, 200, 320);
    if (fit_h > height) { fit_h = height; fit_w = scale(height, 320, 200); }
    int extra = window_fullscreen ? (int)scale(width - fit_w, 200, fit_h ? fit_h : 1) : 0;
    int available = HostZoomWideExtent(extra, (int)width, (int)height);
    if (extra > 0 && (HostWideTacticalActive() || HostWideInventoryVisible())) {
        if (available > 0) {
            fit_w = available >= extra ? width : fit_w + scale(available, fit_h, 200);
            wide_picture = 1;
        }
    } else if (!keep_aspect && !(window_fullscreen && (guest_island_map_visible || HostTacticalOverviewActive()))) {
        return;
    }
    picture->left = client->left + (width - fit_w) / 2;
    picture->top = client->top + (height - fit_h) / 2;
    picture->right = picture->left + fit_w;
    picture->bottom = picture->top + fit_h;
}

/* "quickSelect": 1 in settings.json: one press of F1..F8 selects that merc at once (the game itself
 * only points him out on the first press and selects him on the second). host.c sends the key twice.
 * Test aid: environment JA_QUICK_SELECT=1 / 0 overrides the file. */
int HostQuickSelect(void)
{
    if (quick_known >= 0) return quick_known;
    quick_known = 0;
    const char *value = getenv("JA_QUICK_SELECT");
    if (value && *value) return quick_known = value[0] == '1';
    static char text[16384];
    if (!read_settings_text(text, sizeof text)) return quick_known;
    const char *at = setting(text, "quickSelect");
    if (at && (*at == '1' || *at == 't')) quick_known = 1;
    fprintf(stderr, "Quick select (F1..F8 select at once): %s\n", quick_known ? "on" : "off");
    return quick_known;
}

/* ---- hook of patch-office-tooltip.ps1 (one HOST_HOOK line per site, host-hook.h) --------------
 * The 91 x 11 tooltip of the office screen is clipped before it is saved, restored or drawn:
 * edx = left, ebx = top; the rectangle stays inside the 320 x 200 frame. The flags are those of the
 * last comparison (cmp ebx, 189), as the former routine left them. */
#include "host-hook-util.h"

void HookOfficeClip(HookRegs *r)
{
    HOOK_COUNT();
    int32_t left = (int32_t)r->edx, top = (int32_t)r->ebx;
    if (left < 0) left = 0;
    if (left > 229) left = 229;
    if (top < 0) top = 0;
    hook_flags_cmp(r, (uint32_t)top, 189, 32);
    if (top > 189) top = 189;
    r->edx = (uint32_t)left;
    r->ebx = (uint32_t)top;
}
