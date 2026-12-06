/* Game options in <data folder>\settings.json (patch-options.ps1).
 *
 * Every entry of the tactical options screen has a key there:
 *     "soundVolume": 0..10   Sound FX: 0 = off (as OFF before), 10 = full (as ON before)
 *     "musicVolume": 0..10   Music:    0 = off, 10 = full
 *     "scrollSpeed": 1..5    1 = the original normal speed, 5 = the original Fast Scroll
 *     "fastAnims": 1..10     1 = Fast Anims OFF (default), 10 = ON (old true/false read as 10/1)
 *     "altScroll", "shadows", "subtitles", "itemInfo", "showPaths", "palCycling",
 *     "followMove", "stepSounds", "dayReplays", "fastFiring", "safetyMove", "mercOks": true/false
 *     "bloodStains": true/false (settings.json only, false by default)
 * A missing key keeps the game's own default (volumes: 10). The values are the player's
 * preferences: the game takes them at start (and for a new game) and they win over the copies
 * that save games still carry. Changing an option in the game rewrites the file at once; keys
 * this module does not know (bulletSpeedPercent, ...) keep their text and place,
 * one key per line. A file that cannot be read as a JSON object is reported once, the game uses
 * its defaults, and the file is left alone until the player changes an option (then it is kept
 * as settings.json.bad and a new file is written).
 *
 * Game side (patch-options.ps1): the option bytes loc_1163B8 (16), the sound volume loc_963A8 and
 * the music volume loc_963A0 (volumes 0..100, step * 10; the option byte is 0 for step 0).
 * HostOptionsApply() puts the file's values into the game, HostOptionsChanged() is called after
 * every change and writes the file. The settings screen (host-options-screen.c) reads and writes
 * through HostOptionValue / HostOptionSet (the sixteen options) and HostSettingText /
 * HostSettingWrite (any key of the file). HostModsApply() calls HostModsLoadOptions(). The volume steps
 * and the Fast Anims steps of the options screens are the hooks at the end of this file.
 */
#include "host-hook.h"
#include "host-sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *HostModsDataDir(void); /* host-mods-data.c */
GUEST_LABEL(loc_1163B8);   /* the option bytes */
GUEST_LABEL(loc_963A8);    /* the sound (effects) volume, dword 0..100 */
GUEST_LABEL(loc_963A0);    /* the music volume, dword 0..100 */
#define OPTION_BYTES ((unsigned char *)guest_ptr(GL(loc_1163B8)))
/* the volume of option 0 (sound) or 1 (music) */
static uint32_t option_volume_address(int i) { return i == 0 ? GL(loc_963A8) : GL(loc_963A0); }

enum { OPTIONS = 16, BloodStainsOption = OPTIONS, SETTINGS = OPTIONS + 1,
       KIND_STEP, KIND_SPEED, KIND_BOOL, KIND_ANIM };

static const struct { const char *key; int kind; } option_keys[SETTINGS] = {
    { "soundVolume", KIND_STEP }, { "musicVolume", KIND_STEP }, { "scrollSpeed", KIND_SPEED },
    { "altScroll", KIND_BOOL }, { "shadows", KIND_BOOL }, { "subtitles", KIND_BOOL },
    { "itemInfo", KIND_BOOL }, { "showPaths", KIND_BOOL }, { "palCycling", KIND_BOOL },
    { "fastAnims", KIND_ANIM }, { "followMove", KIND_BOOL }, { "stepSounds", KIND_BOOL },
    { "dayReplays", KIND_BOOL }, { "fastFiring", KIND_BOOL }, { "safetyMove", KIND_BOOL },
    { "mercOks", KIND_BOOL },
    { "bloodStains", KIND_BOOL },
};

unsigned char guest_blood_stains; /* A host-only preference, not a native option byte. */
/* scroll speed step 1..5 <-> option byte (patch-scroll.ps1: 0 = step 1, 2..4 = steps 2..4, 1 = step 5) */
static const unsigned char speed_byte[6] = { 0, 0, 2, 3, 4, 1 };
static const int byte_speed[5] = { 1, 5, 2, 3, 4 };
/* Fast Anims step 1..10 <-> option byte (patch-options.ps1: 0 = step 1, 1 = step 10, 2..9 = steps 2..9) */
static const unsigned char anim_byte[11] = { 0, 0, 2, 3, 4, 5, 6, 7, 8, 9, 1 };
static const int byte_anim[10] = { 1, 10, 2, 3, 4, 5, 6, 7, 8, 9 };

#include "host-settings-json.h"
static Entry entries[MAX_KEYS];
static int entry_count, loaded, malformed, settings_dirty;
static int file_value[OPTIONS], file_has[OPTIONS];   /* our values as in the file */

static int option_index(const char *key)
{
    for (int i = 0; i < SETTINGS; ++i) if (strcmp(option_keys[i].key, key) == 0) return i;
    return -1;
}

const char *HostSettingsDir(void); /* host-mods-window.c: the folder of settings.json, next to the exe */
static int settings_path(char path[HOST_MAX_PATH], const char *suffix)
{
    const char *folder = HostSettingsDir();
    return folder && host_snprintf(path, HOST_MAX_PATH, "%s" HOST_SEP "settings.json%s", folder, suffix) >= 0;
}

/* value text -> our value, or -1 when it does not fit the key */
static int read_option(int i, const char *text)
{
    if (option_keys[i].kind == KIND_BOOL) {
        if (!strcmp(text, "true")) return 1;
        if (!strcmp(text, "false")) return 0;
        return -1;
    }
    if (option_keys[i].kind == KIND_ANIM) {   /* the old switch is still accepted */
        if (!strcmp(text, "true")) return 10;
        if (!strcmp(text, "false")) return 1;
    }
    char *end;
    long v = strtol(text, &end, 10);
    if (*end || end == text) return -1;
    if (option_keys[i].kind == KIND_STEP) return v < 0 ? 0 : v > 10 ? 10 : (int)v;
    if (option_keys[i].kind == KIND_ANIM) return v < 1 ? 1 : v > 10 ? 10 : (int)v;
    return v < 1 ? 1 : v > 5 ? 5 : (int)v;
}

static void load_file(void)
{
    if (loaded) return;
    loaded = 1;
    char path[HOST_MAX_PATH];
    if (!settings_path(path, "")) { fprintf(stderr, "Options: no data folder, settings.json not used\n"); return; }
    FILE *file;
    if ((file = host_fopen(path, "rb")) == NULL) { fprintf(stderr, "Options: no %s, game defaults\n", path); return; }
    int parsed = read_settings_object(file, entries, &entry_count);
    fclose(file);
    if (!parsed) {
        malformed = 1;
        fprintf(stderr, "Options: %s is not a readable JSON object, game defaults (the file is kept until an option is changed)\n", path);
        return;
    }
    int known = 0;
    for (int e = 0; e < entry_count; ++e) {
        int i = option_index(entries[e].key);
        if (i < 0) continue;
        int v = read_option(i, entries[e].value);
        if (v < 0) { fprintf(stderr, "Options: \"%s\": %s ignored (wrong kind of value)\n", entries[e].key, entries[e].value); continue; }
        if (i == BloodStainsOption) guest_blood_stains = (unsigned char)v;
        else {
            file_value[i] = v;
            file_has[i] = 1;
        }
        ++known;
    }
    fprintf(stderr, "Options: %d settings from %s (%d keys in the file)\n", known, path, entry_count);
}

void HostModsLoadOptions(void)
{
    load_file();
}

/* ---- game memory ---- */
static int read_game(int i)
{
    unsigned char b = OPTION_BYTES[i];
    if (option_keys[i].kind == KIND_STEP) {
        if (!b) return 0;
        int volume = GS32(option_volume_address(i));
        int step = (volume + 5) / 10;
        return step < 1 ? 1 : step > 10 ? 10 : step;
    }
    if (option_keys[i].kind == KIND_SPEED) return b <= 4 ? byte_speed[b] : 1;
    if (option_keys[i].kind == KIND_ANIM) return b <= 9 ? byte_anim[b] : 1;
    return b != 0;
}

static void write_game(int i, int v)
{
    if (option_keys[i].kind == KIND_STEP) {
        OPTION_BYTES[i] = v > 0;
        GS32(option_volume_address(i)) = v > 0 ? v * 10 : 100; /* off keeps "full" for switching on again */
    } else if (option_keys[i].kind == KIND_SPEED) OPTION_BYTES[i] = speed_byte[v];
    else if (option_keys[i].kind == KIND_ANIM) OPTION_BYTES[i] = anim_byte[v];
    else OPTION_BYTES[i] = (unsigned char)(v != 0);
}

/* Called by the game after its own defaults (start, new game) and after the sound start-up. */
void HostAudioSetVoiceVolume(int step); /* host-audio.c */

void HostOptionsApply(void)
{
    load_file();
    for (int e = 0; e < entry_count; ++e)
        if (!strcmp(entries[e].key, "voiceVolume")) HostAudioSetVoiceVolume(atoi(entries[e].value));
    for (int i = 0; i < OPTIONS; ++i) {
        if (file_has[i]) write_game(i, file_value[i]);
        else if (option_keys[i].kind == KIND_STEP) write_game(i, 10);
    }
    if (getenv("JA_OPTIONS_TRACE")) fprintf(stderr, "Options: applied to the game (sound %d, music %d)\n", read_game(0), read_game(1));
}

/* ---- writing ---- */
static void format_value(int i, int v, char *out, size_t size)
{
    if (option_keys[i].kind == KIND_BOOL) host_strcpy(out, size, v ? "true" : "false");
    else host_snprintf(out, size, "%d", v);
}

/* a value into the entries: in place when the key is there, else appended */
static int set_entry(const char *key, const char *text)
{
    int e;
    for (e = 0; e < entry_count; ++e) if (!strcmp(entries[e].key, key)) break;
    if (e == MAX_KEYS) return 0;
    if (e < entry_count && !strcmp(entries[e].value, text)) return 1;
    char *value = host_strdup(text);
    if (!value) return 0;
    if (e == entry_count) {
        char *name = host_strdup(key);
        if (!name) { free(value); return 0; }
        entries[entry_count++] = (Entry){ name, value };
    } else {
        free(entries[e].value);
        entries[e].value = value;
    }
    settings_dirty = 1;
    return 1;
}

static int save_entries(void);

static int write_file(const int values[OPTIONS])
{
    /* our values into the entries, in our order */
    for (int i = 0; i < OPTIONS; ++i) {
        char text[16];
        format_value(i, values[i], text, sizeof text);
        if (!set_entry(option_keys[i].key, text)) return 0;
    }
    return save_entries();
}

static int save_entries(void)
{
    char path[HOST_MAX_PATH], temp[HOST_MAX_PATH], bad[HOST_MAX_PATH];
    if (!settings_path(path, "") || !settings_path(temp, ".tmp") || !settings_path(bad, ".bad")) return 0;
    if (malformed) {
        if (!host_copy_file(path, bad)) return 0;
        fprintf(stderr, "Options: the unreadable settings.json was kept as %s\n", bad);
        malformed = 0;
    }
    FILE *file;
    if ((file = host_fopen(temp, "wb")) == NULL) { fprintf(stderr, "Options: cannot write %s\n", temp); return 0; }
    int ok = write_settings_object(file, entries, entry_count);
    if (fclose(file) != 0) ok = 0;
    if (ok && !host_replace_file(temp, path)) ok = 0;
    if (ok) settings_dirty = 0;
    if (!ok) fprintf(stderr, "Options: cannot replace %s\n", path);
    return ok;
}

/* Called by the game after the player changed an option (menus, volume keys). */
void HostOptionsChanged(void)
{
    load_file();
    int values[OPTIONS], differs = 0;
    for (int i = 0; i < OPTIONS; ++i) {
        values[i] = read_game(i);
        if (!file_has[i] || file_value[i] != values[i]) differs = 1;
    }
    if (!differs) return;
    if (!write_file(values)) return;
    for (int i = 0; i < OPTIONS; ++i) { file_value[i] = values[i]; file_has[i] = 1; }
    fprintf(stderr, "Options: settings.json written (sound %d, music %d, scroll %d)\n", values[0], values[1], values[2]);
}

/* ---- the hooks (patch-options.ps1, once also patch-options2.ps1) ------------------------------
 *
 * Volume steps. Sound FX and Music show a step 0..10 in place of ON/OFF. Step 0 = the option
 * byte 0 (exactly OFF), steps 1..10 = byte 1 and a driver master volume from opt_volume_table (10 =
 * 127 = today's volume, 3 dB per step below it). The step is kept in the game's own variables as
 * step * 10 (loc_963A8 effects, loc_963A0 music). A left click goes one step up (10 -> 0), a right
 * click one step down (0 -> 10; also for Scroll Speed).
 * The volume keys move one step (no wrap) and apply at once. The office options switch shows
 * on/off of the same value; switching on brings back the last step.
 *
 * Fast Anims as a step 1..10 (once patch-options2.ps1). What Fast Anims does: one test in the whole
 * game, at loc_1C2F6, where a soldier's animation takes its next frame. The pause before the frame
 * after ([esi+0xb0], ms, counted down by the timer loc_5EE98) is the animation's frame time
 * ([esi+0xd2]); with Fast Anims on it is halved, but only for the animations whose entry in the
 * table at loc_93160 (8 bytes each, byte +5) is 0. During the enemies' turn (side byte [esi+0xb7]
 * = 1 and loc_92DCB set) it is halved anyway, whatever the option says. The other places that set
 * the pause (loc_1B781, loc_397DF, loc_28C7A: start of an animation) do not look at the option.
 * Bullets, thrown objects and explosions are not soldier animations and are not affected. The
 * option byte (loc_1163C1) is 0 for step 1 (= OFF), 1 for step 10 (= ON) and 2..9 for steps 2..9;
 * the frame time at step s is time * (19 - s) / 18: step 1 = the full time (that path is
 * untouched), step 10 = time / 2 rounded as before, steps in between 17/18 .. 10/18 of it. Left
 * click one step up (10 -> 1), right click one step down (1 -> 10). The office options switch shows
 * on for steps 2..10; switching on brings back the last step (10 if none). Step Sounds (option byte
 * 11) stays a switch: footsteps are played through loc_5CB34 like every effect, so the Sound FX step
 * scales them.
 *
 * Game routines are called through host_guest_call with the registers the former assembly gave
 * them (it made no timer checkpoints of its own). */

GUEST_LABEL(loc_1163C1);   /* option: Fast Anims */
GUEST_LABEL(loc_96399);    /* a digital driver exists */
GUEST_LABEL(loc_9639A);    /* a music driver exists */
GUEST_LABEL(loc_337780);   /* the digital driver */
GUEST_LABEL(loc_337790);   /* the music driver */
GUEST_LABEL(loc_9635E);
GUEST_LABEL(loc_96360);
GUEST_LABEL(loc_229CF4);   /* mouse buttons */
GUEST_LABEL(loc_78DB4);    /* AIL_set_digital_master_volume (cdecl: driver, volume) */
GUEST_LABEL(loc_7A524);    /* AIL_set_XMIDI_master_volume (cdecl: driver, volume) */
GUEST_LABEL(loc_5C5EC);    /* music start */
GUEST_LABEL(loc_5C82C);    /* music stop */
extern unsigned char guest_opt_scroll_entry[];   /* patch-options.ps1: scroll_entry of patch-scroll.ps1 */

/* driver master volume (0..127) per step 0..10: 10 = 127, the drivers' full volume the game starts
 * with; 3 dB per step below it */
static const uint32_t opt_volume_table[11] = { 0, 6, 8, 11, 16, 23, 32, 45, 64, 90, 127 };
static const char opt_names[11][4] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10" };
/* scroll speed one step down: option byte -> previous (patch-scroll.ps1 order 0, 2, 3, 4, 1) */
static const uint8_t opt_speed_prev[5] = { 1, 4, 0, 2, 3 };
/* Fast Anims: option byte -> step and back (0 = step 1, 1 = step 10, 2..9 = steps 2..9) */
static const uint8_t opt_anim_steps[10] = { 1, 10, 2, 3, 4, 5, 6, 7, 8, 9 };
static const uint8_t opt_anim_bytes[11] = { 0, 0, 2, 3, 4, 5, 6, 7, 8, 9, 1 };
static uint8_t opt_anim_last = 1;
static int32_t opt_dir = 1;
static uint8_t opt_right_held, opt_right_new;
unsigned char guest_opt_was_on;          /* the listing tests it (music restart on the options screen) */
unsigned char guest_opt_discard[0x14];   /* loading a save reads the options block and the volumes into it */

/* option 0 effects / 1 music -> its step 0..10 */
static uint32_t opt_step(uint32_t which)
{
    uint32_t step = OPTION_BYTES[which];
    if (!step) return 0;
    step = (G32(option_volume_address((int)which)) + 5u) / 10u;
    if ((int32_t)step < 1) step = 1;
    if ((int32_t)step > 10) step = 10;
    return step;
}

/* the steps to the drivers (when they exist); keeps every register */
static void opt_volumes(const HookRegs *g)
{
    HookRegs v = *g;
    if (G8(GL(loc_96399))) {
        v.ecx = 0;
        v.eax = opt_step(0);
        uint32_t args[2] = { G32(GL(loc_337780)), opt_volume_table[v.eax] };
        host_guest_call(&v, GL(loc_78DB4), 2, args);
    }
    if (G8(GL(loc_9639A))) {
        v.ecx = 1;
        v.eax = opt_step(1);
        uint32_t args[2] = { G32(GL(loc_337790)), opt_volume_table[v.eax] };
        host_guest_call(&v, GL(loc_7A524), 2, args);
    }
}

static void opt_changed(const HookRegs *g)
{
    opt_volumes(g);
    HostOptionsChanged();
}

/* Fast Anims: the step 1..10 of the option byte */
static uint32_t opt_anim_step(void)
{
    uint32_t b = G8(GL(loc_1163C1));
    if (b > 9) b = 1;
    return opt_anim_steps[b];
}

/* After the game's option defaults (loc_37A0C: start and new game) and after the sound start-up
 * (loc_5C4C0): the file's values into the game, the steps to the drivers. */
void HookOptStartup(HookRegs *r)
{
    HOOK_COUNT();
    HostOptionsApply();
    opt_volumes(r);
}

/* After every change in either options screen. */
void HookOptChanged(HookRegs *r)
{
    HOOK_COUNT();
    opt_changed(r);
}

static void opt_set_step(HookRegs *k);

/* Volume key (loc_13CE8 / loc_13D0A music, loc_13D2E / loc_13D54 effects): ecx = 0 effects / 1
 * music, eax = +1 / -1. Keeps every register. */
void HookOptKey(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs k = *r;
    k.edx = k.eax;
    k.eax = opt_step(k.ecx);
    k.edi = k.eax;
    k.eax += k.edx;
    if ((int32_t)k.eax < 0) k.eax = 0;
    if ((int32_t)k.eax > 10) k.eax = 10;
    if (k.eax == k.edi) return;
    opt_set_step(&k);
}

/* ecx = 0 effects / 1 music, eax = the new step 0..10 (not the present one): the step into the game,
 * music started or stopped, the drivers and settings.json told. */
static void opt_set_step(HookRegs *regs)
{
    HookRegs k = *regs;
    k.esi = k.eax;
    k.edi = OPTION_BYTES[k.ecx];
    if (k.esi) {
        k.ebx = option_volume_address((int)k.ecx);
        k.eax = k.esi * 10;
        G32(k.ebx) = k.eax;
        OPTION_BYTES[k.ecx] = 1;
    } else {
        OPTION_BYTES[k.ecx] = 0;
    }
    if (k.ecx == 1) {
        if (!k.edi) {
            if (k.esi && GS16(GL(loc_96360)) > 0) {
                k.eax = (uint32_t)(GS32(GL(loc_9635E)) >> 16);
                k.edx = 0;
                host_guest_call(&k, GL(loc_5C5EC), 0, NULL);
            }
        } else if (!k.esi && GS16(GL(loc_9635E)) > 0) {
            host_guest_call(&k, GL(loc_5C82C), 0, NULL);
        }
    }
    opt_changed(&k);
}

/* ---- for the settings screen (host-options-screen.c) ------------------------------------------ */
GUEST_LABEL(loc_1D8A4);    /* takes the shown path off the map */

/* The value of option i (0..15) as settings.json has it: volume step, scroll step, Fast Anims step
 * or 0/1. */
int HostOptionValue(int i)
{
    return i >= 0 && i < OPTIONS ? read_game(i) : 0;
}

/* Option i to value v, with what the game's own options screen does on a change. */
void HostOptionSet(int i, int v)
{
    if (i < 0 || i >= OPTIONS || read_game(i) == v) return;
    HookRegs k = { 0 };
    k.eflags = 0x202;
    if (option_keys[i].kind == KIND_STEP) {
        k.ecx = (uint32_t)i;
        k.eax = (uint32_t)(v < 0 ? 0 : v > 10 ? 10 : v);
        opt_set_step(&k);
        return;
    }
    if (i == 7 && OPTION_BYTES[7] && !v) host_guest_call(&k, GL(loc_1D8A4), 0, NULL); /* Show Paths off */
    write_game(i, v);
    opt_changed(&k);
}

/* ---- fade speed (patch-options-screen.ps1) ------------------------------------------------------
 *
 *     "fadeSpeed": 1..5    1 = the game's own fades, 2..4 = 2, 4, 8 times fewer steps, 5 = no fade
 *
 * Every screen fade goes through loc_52908 (eax palette, edx copy of the result or 0, ebx the
 * divisor D (0x18 or 0x38), ecx the level from 0..0x100, [esp+4] the level to): one step of the
 * level per vertical retrace (about 14 ms), D * |to - from| / 0x100 + 1 steps. HookFadeSpeed at its
 * entry divides D (the levels are scaled by D in the routine itself, so the colours stay right)
 * or, for 5, starts at the level to: one step, the final palette. The fades of the animation
 * player loc_5D2D4 (intro, end of the day; their divisor comes from the script) keep their pace. */
GUEST_LABEL(loc_5D2D4);
GUEST_LABEL(loc_5E018);
const char *HostSettingText(const char *key);

void HookFadeSpeed(HookRegs *r)
{
    HOOK_COUNT();
    const char *text = HostSettingText("fadeSpeed");
    int speed = text ? atoi(text) : 1;
    if (speed <= 1) return;
    uint32_t back = HOOK_STACK(r, 0);
    if (back >= GL(loc_5D2D4) && back < GL(loc_5E018)) return;
    if (speed >= 5) r->ecx = HOOK_STACK(r, 1);
    else {
        uint32_t d = r->ebx >> (speed - 1);
        r->ebx = d ? d : 1;
    }
}

/* The top panel's flips of the preparation and island map screens (opening loc_47962, switching
 * loc_51264, closing loc_4A325) play a whoosh (sounds 4 and 5) that lasts as long as the original
 * animation. With a fade speed above 1 the screen changes sooner, so the whoosh is stopped when its
 * animation ends: HookPanelSound after the sound is started (eax = the channel or -1), and
 * HookPanelSoundEnd at the end of each animation (loc_786F6 = end the channel's sample, as
 * loc_5CE60 does). Closing stops the whoosh at the last flip frame at every speed. */
GUEST_LABEL(loc_32EEB8);   /* the effect channels' samples */
GUEST_LABEL(loc_786F6);    /* end a sample (cdecl: the sample) */
static int32_t panel_channel = -1;

void HookPanelSound(HookRegs *r)
{
    HOOK_COUNT();
    panel_channel = (int32_t)r->eax;
}

static void stop_panel_sound(HookRegs *r)
{
    int32_t channel = panel_channel;
    panel_channel = -1;
    if (channel < 0 || channel >= 16) return;
    HookRegs g = *r;
    uint32_t args[1] = { G32(GL(loc_32EEB8) + (uint32_t)channel * 4u) };
    if (args[0]) host_guest_call(&g, GL(loc_786F6), 1, args);
}

void HookPanelSoundEnd(HookRegs *r)
{
    HOOK_COUNT();
    const char *text = HostSettingText("fadeSpeed");
    if (text && atoi(text) > 1) stop_panel_sound(r);
    else panel_channel = -1;
}

void HookPanelSoundClose(HookRegs *r)
{
    HOOK_COUNT();
    stop_panel_sound(r);
}

/* ---- the door and lock videos (patch-options-screen.ps1) --------------------------------------
 *
 *     "doorVideos": 1      the small video of a key or lock pick at a door or padlock (default);
 *                          0 = none (the result, the unlock and its sound are the same)
 *
 * loc_3B03C (a key or lock pick used on a lock) decides the result first and then plays two FLC
 * clips with loc_5BFF8 in an 80 x 50 box: the attempt, then success or failure. HookDoorVideoFirst
 * and HookDoorVideoSecond before them: ZF = 0 skips the clip (setting off, or the first clip was
 * clicked away). HookFlicSkip in the player's frame callback loc_5BE18 while a door clip plays:
 * ZF = 0 ends it (the callback returns 0, as it does for a key) on a new press of a mouse button
 * A fresh press is recorded by the host input queue even while the tactical loop is paused.
 * HookDoorVideoDone after each clip: after a click the game waits for the button to be released, so
 * the click does not become an order on the map. Other users of the player (the intro, the title,
 * scripted scenes) are not touched. */
GUEST_LABEL(loc_67C54);    /* wait for the button to be released */
GUEST_LABEL(loc_67C68);    /* wait for the right button to be released */
static int door_clip, door_skip_rest;
static unsigned door_click;

static int door_videos_on(void)
{
    const char *text = HostSettingText("doorVideos");
    return !text || !(*text == '0' || *text == 'f');
}

static void door_clip_start(HookRegs *r, int skip)
{
    hook_set_flag(r, HOOK_ZF, !skip);
    door_clip = !skip;
    door_click = 0;
}

void HostDoorVideoMouse(unsigned event)
{
    if (door_clip && !door_click && (event == 2 || event == 8))
        door_click = event;
}

void HookDoorVideoFirst(HookRegs *r)
{
    HOOK_COUNT();
    door_skip_rest = 0;
    door_clip_start(r, !door_videos_on());
}

void HookDoorVideoSecond(HookRegs *r)
{
    HOOK_COUNT();
    door_clip_start(r, !door_videos_on() || door_skip_rest);
}

void HookFlicSkip(HookRegs *r)
{
    HOOK_COUNT();
    int skip = door_clip && door_click;
    if (skip) {
        door_skip_rest = 1;
        door_clip = 0;
    }
    hook_set_flag(r, HOOK_ZF, !skip);
}

void HookDoorVideoDone(HookRegs *r)
{
    HOOK_COUNT();
    door_clip = 0;
    if (!door_click) return;
    unsigned click = door_click;
    door_click = 0;
    HookRegs g = *r;
    host_guest_call(&g, click == 2 ? GL(loc_67C54) : GL(loc_67C68), 0, NULL);
}

/* The raw JSON text of a key of settings.json (NULL when the file does not have it). */
const char *HostSettingText(const char *key)
{
    load_file();
    for (int e = 0; e < entry_count; ++e)
        if (!strcmp(entries[e].key, key)) return entries[e].value;
    return NULL;
}

/* A key of settings.json to the raw JSON text value; the file is written at once (other keys keep
 * their text and place). bloodStains also goes into the game. */
int HostSettingWrite(const char *key, const char *text)
{
    load_file();
    const char *now = HostSettingText(key);
    if (now && !strcmp(now, text) && !settings_dirty) return 1;
    if (!set_entry(key, text)) return 0;
    if (!strcmp(key, "bloodStains")) guest_blood_stains = (unsigned char)(!strcmp(text, "true") || !strcmp(text, "1"));
    int ok = save_entries();
    if (ok) fprintf(stderr, "Options: settings.json written (%s: %s)\n", key, text);
    return ok;
}

/* Options screen loop (loc_4BAC4, after the input poll): the right button acts once per press
 * (the left one is debounced by the game). */
void HookOptButtons(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    uint8_t now = G8(GL(loc_229CF4)) & 2, before = opt_right_held;
    opt_right_held = now;
    opt_right_new = now & (uint8_t)~before;
}

/* Options screen, entry esi: ZF = 0 for a click with the left button, or with the right one on the
 * entries 0..2 and 9 (then opt_dir = -1); ZF = 1 no click (jz loc_4BFC5). */
void HookOptClickTest(HookRegs *r)
{
    HOOK_COUNT();
    int click = 1;
    opt_dir = 1;
    if (!(G8(GL(loc_229CF4)) & 1)) {
        if (!opt_right_new) click = 0;
        else if (r->esi != 9 && r->esi > 2) click = 0;
        else opt_dir = -1;
    }
    hook_set_flag(r, HOOK_ZF, !click);
}

/* Options screen click (scroll_click of patch-scroll.ps1): ch = the option byte of entry esi. The
 * entries 0, 1 (volume steps) and 9 (Fast Anims) are handled here: ch = the new byte, ZF = 0
 * (the listing returns); other entries ZF = 1 (scroll_click goes on). */
void HookOptClick(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t step;
    uint8_t ch;
    if (r->esi == 9) {
        step = opt_anim_step() + (uint32_t)opt_dir;
        if ((int32_t)step > 10) step = 1;
        if ((int32_t)step < 1) step = 10;
        ch = opt_anim_bytes[step];
    } else if (r->esi <= 1) {
        guest_opt_was_on = (uint8_t)(r->ecx >> 8);
        step = opt_step(r->esi) + (uint32_t)opt_dir;
        if ((int32_t)step > 10) step = 0;
        if ((int32_t)step < 0) step = 10;
        ch = 0;
        if (step) {
            G32(option_volume_address((int)r->esi)) = step * 10;
            ch = 1;
        }
    } else {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    r->ecx = (r->ecx & 0xffff00ffu) | ((uint32_t)ch << 8);
    hook_set_flag(r, HOOK_ZF, 0);
}

/* Scroll Speed (after "mov ch, [scroll_next+eax]"): the right button takes the previous step. */
void HookOptSpeedBack(HookRegs *r)
{
    HOOK_COUNT();
    if (opt_dir < 0) r->ecx = (r->ecx & 0xffff00ffu) | ((uint32_t)opt_speed_prev[r->eax] << 8);
}

/* Text of an option value (scroll_value_text, eax = the text): the entries 0/1 show the volume
 * step, entry 9 the Fast Anims step. */
void HookOptValueText(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t entry = G32(guest_addr(guest_opt_scroll_entry));
    if (entry == 9) r->eax = guest_addr(opt_names[opt_anim_step()]);
    else if (entry <= 1) r->eax = guest_addr(opt_names[opt_step(entry)]);
}

/* Office options switch (scroll_office_click of patch-scroll.ps1): ah = the option byte of entry
 * esi. Entries 0/1: on again = the last step; entry 9: off = step 1, on = the last step. Handled:
 * ah = the new byte, ZF = 0 (the listing returns); other entries ZF = 1. */
void HookOptOfficeClick(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t ah = (uint8_t)(r->eax >> 8);
    if (r->esi == 9) {
        if (ah) {
            opt_anim_last = ah;
            ah = 0;
        } else {
            ah = opt_anim_last;
            if (!ah) ah = 1;
        }
    } else if (r->esi <= 1) {
        ah = !ah;
        if (ah && GS32(option_volume_address((int)r->esi)) <= 0) G32(option_volume_address((int)r->esi)) = 100;
    } else {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    r->eax = (r->eax & 0xffff00ffu) | ((uint32_t)ah << 8);
    hook_set_flag(r, HOOK_ZF, 0);
}

/* Frame time of a sped-up animation (loc_1C2F6, option byte not 0, the animation may be sped up):
 * eax = the time for loc_1C33B. */
void HookOptAnimTime(HookRegs *r)
{
    HOOK_COUNT();
    int32_t time = GS32(r->esi + 0xd0) >> 16;
    uint32_t b = G8(GL(loc_1163C1));
    if (b >= 2 && b <= 9) time = (int32_t)((uint32_t)time * (19u - b)) / 18;
    else time = time / 2;
    r->eax = (uint32_t)time;
}
