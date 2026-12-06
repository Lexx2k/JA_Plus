/* The settings screen of the tactical map (patch-options-screen.ps1): F10, O or the OPT button.
 *
 * It takes the place of the game's own options screen (loc_4B788 draws sixteen lines of text over
 * the darkened map and runs its loop loc_4BAA4). The game still darkens the map and keeps its own
 * prologue and epilogue; HookOptionsScreen runs this modal screen in between and gives the game the
 * result its loop would have given: -1 done, 100 save, 101 load (the save and load lists of
 * host-mods-saves.c open as before). The office and tactical screens share the campaign picker below.
 *
 * The native 320 x 200 panel in data\menu\options.png includes its original title plate and frame.
 * Everything is drawn at the game's own resolution, with the game's lettering
 * (loc_358D0) and its option click sound, and scaled to the window like the rest of the game.
 * Inside the panel: one tab per group of settings, a list of the group's settings (as long as it
 * needs; it scrolls with the wheel, the scroll bar or the keys), and a strip at the bottom that
 * explains the setting (or button) under the pointer.
 *
 * Every entry is a key of settings.json. The game's sixteen options go through host-mods-options.c
 * (HostOptionSet: as the old screen did, with music started and stopped, volumes to the drivers,
 * the file written). The host's own settings are written with HostSettingWrite and take effect at
 * once where the host can do that (setters in their modules).
 *
 * Input: left click on a setting = next value, right click = previous; keys Up / Down choose, Left /
 * Right / Enter change, Page Up / Page Down, Home / End, Tab / Shift+Tab change the group, Escape, O
 * or F10 = DONE. QUIT asks about leaving and saving, then ends the day as "Abort this day" does, and
 * HookOptionsQuitCheck sends the day loop to the main menu instead of the office.
 */
#define _CRT_SECURE_NO_WARNINGS
#include "host-keybindings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-text.h"
#include "host-hook.h"
#include "host-platform.h"
#include "host-sys.h"
#include "host-png.h"
#include "host-options-screen.h"
#include "host-expanded-roster.h"

GUEST_LABEL(loc_358D0);   /* draw a string into an indexed picture */
GUEST_LABEL(loc_35880);   /* width of a string in a font */
GUEST_LABEL(loc_278A0);   /* original No / OK dialog */
GUEST_LABEL(loc_229D00);  /* native pointer x */
GUEST_LABEL(loc_229D04);  /* native pointer y */
GUEST_LABEL(loc_5CB34);   /* play a sound (the options screen's click) */
GUEST_LABEL(loc_96399);   /* a digital (effects) driver exists */
GUEST_LABEL(loc_9639A);   /* a music driver exists */
GUEST_LABEL(loc_92E74);   /* "abort this day" (byte; loc_92E75: restart the day) */
GUEST_LABEL(loc_92E75);
GUEST_LABEL(loc_9AE39);   /* Alt-X exit question */
GUEST_LABEL(loc_908E4);   /* Alt-X question artwork */
GUEST_LABEL(loc_9A09D);   /* Save day in progress? */
GUEST_LABEL(loc_9074C);   /* save question artwork */

const char *HostModsDataDir(void);
unsigned char *HostModsInstalledEntry(const char *name, size_t *size);
void HostCustomMercPump(void);                       /* host.c: one pass of the modal loop */
int HostOptionValue(int option);                     /* host-mods-options.c */
void HostOptionSet(int option, int value);
const char *HostSettingText(const char *key);
int HostSettingWrite(const char *key, const char *text);
void HostMickySetEnabled(int on);                    /* host-mods-micky.c */
void HostWindowSettingsChanged(void);                /* host-mods-window.c */
int HostTacticalMouthEnabled(void);
int HostSavesWriteOnQuit(const HookRegs *r);
void HostAudioSetHdMusic(int on);                    /* host-audio.c */
void HostAudioSetVoiceVolume(int step);
void HostSetTreeStumps(int enabled);                 /* host-tree-visibility.c */
extern unsigned char guest_tree_stumps;
extern int guest_bullet_speed_pct, guest_bul_tracer;
extern unsigned char guest_rt_enabled;               /* host-mods-realtime.c */
extern uint8_t guest_tactical_mouth;                 /* host-tactical-mouth.c */

/* The panel and controls use native game pixels. */
enum { Width = 320, Height = 200,
       PanelX = 0, PanelY = 0, PanelW = Width, PanelH = Height,
       PlateW = 78, PlateBandH = 24,   /* includes the right and bottom highlights */
       PlateX = PanelX + (PanelW - PlateW) / 2,
       TabY = PanelY + PlateBandH + 5, TabH = 13, TabW = 58,
       ListY = TabY + TabH + 4, RowH = 10, RowGap = 1, Rows = 9,
       ListH = Rows * RowH + (Rows - 1) * RowGap,
       SaveRows = 8, SaveRowH = 11, SaveRowGap = 3,
       SaveListH = SaveRows * SaveRowH + (SaveRows - 1) * SaveRowGap,
       SaveHeaderH = 11, SaveFooterH = 12, ButtonBarY = 171,
       SaveBlockH = SaveHeaderH + 2 + SaveListH + 1 + SaveFooterH,
       SaveListY = PlateBandH + (ButtonBarY - PlateBandH - SaveBlockH) / 2 + SaveHeaderH + 2,
       LabelX = PanelX + 16, RowX = PanelX + 10, RowRight = PanelX + 296,
       ValueX = PanelX + 196, ValueW = 96,
       BarX = PanelX + 299, BarW = 9, BarH = Rows * RowH, BarY = ListY + (ListH - BarH) / 2,
       HelpX = PanelX + 10, HelpY = ListY + ListH + 3, HelpW = 298, HelpH = 21,
       ButtonY = PanelY + PanelH - 24, ButtonH = 15, ButtonW = 64 };
static const int button_x[4] = { PanelX + 16, PanelX + 91, PanelX + 166, PanelX + 241 };
static const char *const button_keys[4] = { "SAVE", "LOAD", "QUIT", "DONE" };

/* colours of options.png */
enum { Face = 0x8f7b53, Light = 0xcdb38f, Light2 = 0xb99f7b, Dark = 0x302307, Dark2 = 0x584423,
       Parchment = 0x826947, Ink = 0x3a2b10, InkLight = 0xa89370, Faded = 0x6f5a3c,
       Slot = 0x3d2d1d, SlotInk = 0xf4deba, SlotShadow = 0x140c04, SlotFace = 0xd7bd9e, SlotFaded = 0x9c8a6c,
       Track = 0x6c5638 };

enum Tab { TabGame, TabCombat, TabDisplay, TabSound, TabControls, Tabs };
static const char *const tab_keys[Tabs] = { "GAME", "COMBAT", "DISPLAY", "SOUND", "CONTROLS" };

enum Kind { Option, Toggle, Choice, WindowSize };
typedef struct Setting {
    unsigned char tab, kind;
    const char *label, *key;       /* Stringtable key and settings.json key */
    int option, lo, hi;            /* Option: the game's option and its range (0..1 a switch) */
    int fallback, words;           /* Toggle / Choice: value when the file lacks the key; true/false */
    const int *values;             /* Choice: the values in order */
    int count;
    const char *format;            /* Choice: printf format of a value */
    const char *const *names;      /* Choice: a name per value (instead of the format) */
    const char *zero;              /* Option / Choice: name of the value 0 */
    const char *help;
} Setting;

static const int language_values[] = { 0, 1 };
static const char *const language_names[] = { "ENGLISH", "GERMAN" };
static const char *const language_settings[] = { "\"English\"", "\"German\"" };
static const int hired_merc_limits[] = { RosterFieldSlots, RosterTotalSlots };
static const int bullet_speeds[] = { 50, 75, 100, 125, 150, 200, 250, 300 };
static const int voice_steps[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
static const int fade_speeds[] = { 1, 2, 3, 4, 5 };
static const char *const fade_names[] = { "NORMAL", "FAST", "FASTER", "FASTEST", "NO_FADE" };
static const int window_modes[] = { 0, 1 };
static const char *const window_mode_names[] = { "WINDOW", "FULL_SCREEN" };
static const int window_sizes[][2] = { { 640, 400 }, { 960, 600 }, { 1280, 800 }, { 1600, 1000 },
                                       { 1920, 1200 }, { 2560, 1600 } };
enum { WindowSizes = sizeof window_sizes / sizeof window_sizes[0] };

#define OPT(t, l, k, o, lo_, hi_, z, h) { t, Option, l, k, o, lo_, hi_, 0, 0, NULL, 0, NULL, NULL, z, h }
#define TOG(t, l, k, f, w, h) { t, Toggle, l, k, -1, 0, 1, f, w, NULL, 0, NULL, NULL, NULL, h }
#define CHO(t, l, k, f, v, fmt, n, z, h) { t, Choice, l, k, -1, 0, 0, f, 0, v, (int)(sizeof v / sizeof v[0]), fmt, n, z, h }
static const Setting settings[] = {
    CHO(TabGame, "LANGUAGE", "language", 0, language_values, NULL, language_names, NULL,
        "LANGUAGE_HELP"),
    TOG(TabGame, "REAL_TIME", "realTimeUntilContact", 1, 0,
        "REAL_TIME_HELP"),
    TOG(TabGame, "MICKY", "micky", 1, 0,
        "MICKY_HELP"),
    TOG(TabGame, "MICKY_HAGGLING", "mickyHaggling", 0, 0,
        "MICKY_HAGGLING_HELP"),
    TOG(TabGame, "REPAIR_BASE_STOCK", "repairBaseStock", 0, 0,
        "REPAIR_BASE_STOCK_HELP"),
    CHO(TabGame, "MAX_HIRED_MERCS", "maxHiredMercs", RosterFieldSlots, hired_merc_limits, "%d", NULL, NULL,
        "MAX_HIRED_MERCS_HELP"),
    OPT(TabGame, "SCROLL_SPEED", "scrollSpeed", 2, 1, 5, NULL,
        "SCROLL_SPEED_HELP"),
    OPT(TabGame, "ALT_SCROLL", "altScroll", 3, 0, 1, NULL, "ALT_SCROLL_HELP"),
    TOG(TabGame, "QUICK_SELECT", "quickSelect", 0, 0,
        "QUICK_SELECT_HELP"),
    TOG(TabGame, "AUTO_SWAP", "autoSwap", 1, 0,
        "AUTO_SWAP_HELP"),
    OPT(TabGame, "SAFETY_MOVE", "safetyMove", 14, 0, 1, NULL, "SAFETY_MOVE_HELP"),
    OPT(TabGame, "FOLLOW_MOVE", "followMove", 10, 0, 1, NULL, "FOLLOW_MOVE_HELP"),
    OPT(TabGame, "DAY_REPLAYS", "dayReplays", 12, 0, 1, NULL, "DAY_REPLAYS_HELP"),
    TOG(TabGame, "DOOR_VIDEOS", "doorVideos", 1, 0,
        "DOOR_VIDEOS_HELP"),
    TOG(TabGame, "SKIP_INTROS", "skipintros", 0, 1,
        "SKIP_INTROS_HELP"),

    CHO(TabCombat, "BULLET_SPEED", "bulletSpeedPercent", 150, bullet_speeds, "%d%%", NULL, NULL,
        "BULLET_SPEED_HELP"),
    TOG(TabCombat, "BULLET_TRACER", "bulletTracer", 0, 0,
        "BULLET_TRACER_HELP"),
    OPT(TabCombat, "FAST_ANIMS", "fastAnims", 9, 1, 10, NULL,
        "FAST_ANIMS_HELP"),
    OPT(TabCombat, "FAST_FIRING", "fastFiring", 13, 0, 1, NULL, "FAST_FIRING_HELP"),
    OPT(TabCombat, "SHOW_PATHS", "showPaths", 7, 0, 1, NULL, "SHOW_PATHS_HELP"),
    OPT(TabCombat, "ITEM_INFO", "itemInfo", 6, 0, 1, NULL, "ITEM_INFO_HELP"),
    TOG(TabCombat, "AUTO_BANDAGE", "autoBandage", 1, 0,
        "AUTO_BANDAGE_HELP"),
    TOG(TabCombat, "BLOOD_STAINS", "bloodStains", 0, 1,
        "BLOOD_STAINS_HELP"),

    { TabDisplay, Choice, "WINDOW_MODE", "windowMode", -1, 0, 0, 0, 0, window_modes, 2, NULL,
      window_mode_names, NULL, "WINDOW_MODE_HELP" },
    { TabDisplay, WindowSize, "WINDOW_SIZE", "windowWidth", -1, 0, 0, 0, 0, NULL, 0, NULL, NULL, NULL,
      "WINDOW_SIZE_HELP" },
    TOG(TabDisplay, "KEEP_ASPECT", "keepAspect", 1, 0,
        "KEEP_ASPECT_HELP"),
    TOG(TabDisplay, "DETAILED_FACES", "detailedPortraits", 0, 0,
        "DETAILED_FACES_HELP"),
    TOG(TabDisplay, "TALKING_FACES", "tacticalMouth", 1, 0,
        "TALKING_FACES_HELP"),
    TOG(TabDisplay, "SHOW_THROUGH", "showThrough", 0, 0,
        "SHOW_THROUGH_HELP"),
    TOG(TabDisplay, "TREE_STUMPS", "treeStumps", 0, 1,
        "TREE_STUMPS_HELP"),
    CHO(TabDisplay, "FADE_SPEED", "fadeSpeed", 1, fade_speeds, NULL, fade_names, NULL,
        "FADE_SPEED_HELP"),
    OPT(TabDisplay, "SHADOWS", "shadows", 4, 0, 1, NULL, "SHADOWS_HELP"),
    OPT(TabDisplay, "PAL_CYCLING", "palCycling", 8, 0, 1, NULL, "PAL_CYCLING_HELP"),

    OPT(TabSound, "SOUND_FX", "soundVolume", 0, 0, 10, "OFF",
        "SOUND_FX_HELP"),
    OPT(TabSound, "MUSIC", "musicVolume", 1, 0, 10, "OFF", "MUSIC_HELP"),
    CHO(TabSound, "VOICES", "voiceVolume", 10, voice_steps, "%d", NULL, "OFF",
        "VOICES_HELP"),
    TOG(TabSound, "HD_MUSIC", "hdMusic", 0, 0,
        "HD_MUSIC_HELP"),
    TOG(TabSound, "QUIET_TURN_SOUND", "quietTurnSound", 0, 1, "QUIET_TURN_SOUND_HELP"),
    OPT(TabSound, "STEP_SOUNDS", "stepSounds", 11, 0, 1, NULL, "STEP_SOUNDS_HELP"),
    OPT(TabSound, "MERC_OKS", "mercOks", 15, 0, 1, NULL, "MERC_OKS_HELP"),
    OPT(TabSound, "SUBTITLES", "subtitles", 5, 0, 1, NULL, "SUBTITLES_HELP"),

};
enum { SettingCount = sizeof settings / sizeof settings[0] };

static const char *option_text(const char *key, int label)
{
    if (!key || !*key) return "";
    char id[96];
    snprintf(id, sizeof id, "STR_JAP_OPTIONS_%s", key);
    const char *text = HostText(id, NULL);
    if (text) return text;
    if (!label) return "";
    /* Leave buttons recognisable if the data file or a key is missing. */
    static char fallback[64];
    snprintf(fallback, sizeof fallback, "%s", key);
    for (char *p = fallback; *p; ++p)
        if (*p == '_') *p = ' ';
    return fallback;
}

/* controls */
enum { NoControl, TabFirst = 1, RowFirst = 10, ArrowUp = 30, ArrowDown, Thumb, TrackUp, TrackDown,
       ButtonSave = 40, ButtonLoad, ButtonQuit, ButtonDone };

typedef struct Control { int id, x, y, w, h; } Control;
static Control controls[48];
static int control_count;

enum { ActStep = 1, ActButton, ActChoose, ActDelete, ActBindingMove, ActBindingRestore, ActBindingReset };
typedef struct Action { int type, a, b; } Action;

/* the slot list (HostSlotScreenRun) */
enum { ModeOptions, ModeSlots, SlotCancel = 75, SlotBack, SlotOpen, SlotDelete, SlotGoBack = -2, SlotDeleteConfirmed = -3 };
static HostSlotGroup *slot_groups;
static HostSlotRow *slot_rows;
static int slot_save, slot_groups_page, slot_group_count, slot_initial;
static unsigned slot_campaign;
static int slot_edit_index = -1, slot_caret;
static char slot_draft[HostSaveNameCapacity];

static const char *slot_edit_text(int index)
{
    return index == slot_edit_index ? slot_draft : NULL;
}

static void edit_slot(int index)
{
    if (slot_edit_index == index) return;
    slot_edit_index = index;
    snprintf(slot_draft, sizeof slot_draft, "%s", slot_rows[index].name);
    slot_caret = (int)strlen(slot_draft);
}
static const char *slot_notice;
static int native_question_visible;
static HostSlotGroup slot_active_info;
static struct { int active, tab, focus, scroll; } settings_parent;

static struct {
    int mode;
    int visible, running, result, save_allowed, load_allowed;
    int tab, focus, scroll;
    int mx, my, pressed, pressed_index, drag, drag_offset, hover;
    int last_clicked_row, last_click_x, last_click_y; /* one-based picker row, zero when unarmed */
    uint64_t last_click_time;
    int dirty, click;
    Action queue[32];
    int queued;
} screen;

static uint32_t picture[Width * Height], panel_art[PanelW * PanelH];
static unsigned char letters[Width * Height];
static unsigned picture_revision;
static int art_ready;
static int list[SettingCount], list_count;
enum BindingPage { BindingList, BindingDetail };
enum { PrimaryFirst = 100, SecondaryFirst = 110 };
static int listening;
static enum BindingPage binding_page;
static const int *binding_rows;
static int binding_row, binding_action, binding_index, pending_key, binding_owner;
static const char *binding_notice;

int HostControlsCapturing(void)
{
    return screen.visible && screen.mode == ModeOptions && screen.tab == TabControls && listening;
}

/* ---- drawing ------------------------------------------------------------------------------- */

static void fill(int x, int y, int w, int h, uint32_t color)
{
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i)
            if (i >= 0 && i < Width && j >= 0 && j < Height) picture[j * Width + i] = color;
}

/* raised (inset 0) or sunk (inset 1) edge of two pixels, as the panel's buttons have it */
static void bevel(int x, int y, int w, int h, int inset)
{
    uint32_t light = inset ? Dark : Light2, light2 = inset ? Dark2 : Light;
    uint32_t dark = inset ? Light2 : Dark, dark2 = inset ? Light : Dark2;
    fill(x, y, w, 1, light);
    fill(x, y, 1, h, light);
    fill(x + 1, y + 1, w - 2, 1, light2);
    fill(x + 1, y + 1, 1, h - 2, light2);
    fill(x + 1, y + h - 1, w - 1, 1, dark);
    fill(x + w - 1, y + 1, 1, h - 1, dark);
    fill(x + 2, y + h - 2, w - 3, 1, dark2);
    fill(x + w - 2, y + 2, 1, h - 3, dark2);
}

/* a thin sunk line around a field (the recess of options.png) */
static void groove(int x, int y, int w, int h)
{
    fill(x, y, w, 1, Dark2);
    fill(x, y, 1, h, Dark2);
    fill(x + 1, y + h - 1, w - 1, 1, Light2);
    fill(x + w - 1, y + 1, 1, h - 1, Light2);
}

static void text_at(int x, int y, int centered, int font, uint32_t color, uint32_t shadow, const char *text)
{
    if (y < 0 || y + 14 > Height) return;
    uint32_t args[] = { (uint32_t)y, (uint32_t)centered, 1, 2, (uint32_t)font, 300 };
    HookRegs r = { 0 };
    r.eax = guest_addr(text); r.edx = guest_addr(letters); r.ebx = Width; r.ecx = (uint32_t)x;
    r.eflags = 0x202;
    memset(letters + y * Width, 0, 14 * Width);
    host_guest_call(&r, GL(loc_358D0), 6, args);
    for (int j = y; j < y + 14; ++j)
        for (int i = 0; i < Width; ++i) {
            const unsigned char pixel = letters[j * Width + i];
            if (pixel == 1) picture[j * Width + i] = color;
            else if (pixel && shadow) picture[j * Width + i] = shadow;
        }
}

static int text_width(const char *text, unsigned font)
{
    HookRegs r = { 0 };
    r.eax = guest_addr(text);
    r.edx = font;
    r.eflags = 0x202;
    host_guest_call(&r, GL(loc_35880), 0, NULL);
    return (int)r.eax;
}

static void control(int id, int x, int y, int w, int h)
{
    if (control_count < (int)(sizeof controls / sizeof controls[0])) controls[control_count++] = (Control){ id, x, y, w, h };
}

static int hit(int x, int y)
{
    for (int i = control_count - 1; i >= 0; --i) {
        const Control *c = &controls[i];
        if (x >= c->x && x < c->x + c->w && y >= c->y && y < c->y + c->h) return c->id;
    }
    return NoControl;
}

/* ---- the art ------------------------------------------------------------------------------- */

static void load_art(void)
{
    static int tried;
    if (tried) return;
    tried = 1;
    const char *data = HostModsDataDir();
    char folder[HOST_PATH], path[HOST_PATH];
    HostPngInfo info;
    unsigned char *rgba = malloc(PanelW * PanelH * 4);
    art_ready = rgba && data && HostPathJoin(folder, sizeof folder, data, "menu") &&
                HostPathJoin(path, sizeof path, folder, "options.png") &&
                HostInterfacePngDecode(path, HOST_PNG_RGBA, rgba, PanelW * PanelH * 4, &info) &&
                info.width == PanelW && info.height == PanelH;
    if (art_ready)
        for (int i = 0; i < PanelW * PanelH; ++i)
            panel_art[i] = (uint32_t)rgba[4 * i] << 16 | (uint32_t)rgba[4 * i + 1] << 8 | rgba[4 * i + 2];
    else fprintf(stderr, "Settings screen: data\\menu\\options.png (320 x 200) missing, a plain panel is drawn\n");
    free(rgba);
}

/* a button in the style of the art's buttons */
static void draw_button(int x, int y, int w, const char *label, int pressed, int dim)
{
    fill(x, y, w, ButtonH, Face);
    bevel(x, y, w, ButtonH, pressed);
    text_at(x + w / 2 + pressed, y + 2 + pressed, 1, 2, dim ? 0x7d6a48 : Ink, dim ? 0 : InkLight, label);
}

/* the panel without anything on it, with the title on its plate */
static void draw_panel(const char *title)
{
    if (art_ready) {
        for (int j = 0; j < PanelH; ++j)
            memcpy(picture + (PanelY + j) * Width + PanelX, panel_art + j * PanelW, PanelW * sizeof *picture);
        if (title) {
            /* the plate's inside (x 2..75, y 11..21 of the plate) takes the parchment beside it */
            for (int j = 11; j <= 21; ++j)
                for (int i = 2; i <= 75; ++i)
                    picture[(PanelY + j) * Width + PlateX + i] = panel_art[j * PanelW + 20 + i];
            text_at(PlateX + PlateW / 2, PanelY + 12, 1, 2, Ink, InkLight, title);
        }
        return;
    }
    fill(PanelX, PanelY, PanelW, PanelH, Parchment);
    bevel(PanelX, PanelY, PanelW, PanelH, 0);
    groove(PanelX + 6, PanelY + 23, PanelW - 12, PanelH - 52);
    fill(PlateX, PanelY + 9, PlateW, 14, Dark);
    text_at(PlateX + PlateW / 2, PanelY + 12, 1, 2, SlotInk, SlotShadow, title ? title : "OPTIONS");
}

/* ---- values -------------------------------------------------------------------------------- */

static int parse_int(const char *text, int fallback)
{
    if (!text) return fallback;
    if (*text == 't' || !strncmp(text, "\"full", 5)) return 1;
    if (*text == 'f' || !strncmp(text, "\"win", 4) || *text == 'n') return 0;
    char *end;
    long v = strtol(text, &end, 10);
    return end == text ? fallback : (int)v;
}

static int window_size_index(void)
{
    int w = parse_int(HostSettingText("windowWidth"), 0), h = parse_int(HostSettingText("windowHeight"), 0);
    if (w <= 0 || h <= 0) {
        HostDisplayClient(&w, &h);
        HostRect client = { 0, 0, w, h }, shown;
        HostWindowPicture(&client, &shown);
        w = shown.right - shown.left;
        h = shown.bottom - shown.top;
    }
    int best = 0;
    for (int i = 0; i < WindowSizes; ++i) if (window_sizes[i][0] <= w) best = i;
    return best;
}

static int value_of(const Setting *s)
{
    if (!strcmp(s->key, "language")) {
        const char *value = HostSettingText(s->key);
        const char *active = getenv("JA_LANGUAGE");
        return value ? !host_stricmp(value, language_settings[1])
                     : active && !host_stricmp(active, "German");
    }
    if (!strcmp(s->key, "maxHiredMercs")) return HostRosterCapacity();
    if (!strcmp(s->key, "treeStumps")) return guest_tree_stumps != 0;
    switch (s->kind) {
    case Option: return HostOptionValue(s->option);
    case Toggle: return parse_int(HostSettingText(s->key), s->fallback) != 0;
    case Choice: return parse_int(HostSettingText(s->key), s->fallback);
    default: return window_size_index();
    }
}

static int enabled(const Setting *s)
{
    if (!strcmp(s->key, "maxHiredMercs")) return !HostRosterHasReserves();
    if (s->kind == Option) {
        if (s->option == 0) return G8(GL(loc_96399)) != 0;
        if (s->option == 1) return G8(GL(loc_9639A)) != 0;
    }
    if (s->kind == WindowSize) return parse_int(HostSettingText("windowMode"), 0) == 0;
    return 1;
}

static void value_text(const Setting *s, int v, char *out, size_t size)
{
    if (s->kind == WindowSize) { snprintf(out, size, "%dx%d", window_sizes[v][0], window_sizes[v][1]); return; }
    if (!v && s->zero) { snprintf(out, size, "%s", option_text(s->zero, 1)); return; }
    if (s->kind == Toggle || (s->kind == Option && s->hi == 1)) {
        snprintf(out, size, "%s", option_text(v ? "ON" : "OFF", 1));
        return;
    }
    if (s->kind == Choice && s->names) {
        for (int i = 0; i < s->count; ++i)
            if (s->values[i] == v) { snprintf(out, size, "%s", option_text(s->names[i], 1)); return; }
    }
    snprintf(out, size, s->kind == Choice && s->format ? s->format : "%d", v);
}

/* the value after v in direction dir (wraps round) */
static int next_value(const Setting *s, int v, int dir)
{
    if (s->kind == Choice) {
        if (dir > 0) {
            for (int i = 0; i < s->count; ++i) if (s->values[i] > v) return s->values[i];
            return s->values[0];
        }
        for (int i = s->count - 1; i >= 0; --i) if (s->values[i] < v) return s->values[i];
        return s->values[s->count - 1];
    }
    int lo = s->lo, hi = s->kind == WindowSize ? WindowSizes - 1 : s->hi;
    v += dir;
    if (v > hi) v = lo;
    if (v < lo) v = hi;
    return v;
}

static void write_switch(const Setting *s, int on)
{
    const char *now = HostSettingText(s->key);
    int words = now ? (*now == 't' || *now == 'f') : s->words;
    HostSettingWrite(s->key, words ? (on ? "true" : "false") : (on ? "1" : "0"));
}

/* the new value into settings.json and into the running game */
static void set_value(const Setting *s, int v)
{
    char text[16];
    if (!strcmp(s->key, "language")) {
        HostSettingWrite(s->key, language_settings[v]);
        return;
    }
    if (!strcmp(s->key, "treeStumps")) {
        HostSetTreeStumps(v);
        return;
    }
    if (s->kind == Option) {
        HostOptionSet(s->option, v);
        return;
    }
    if (s->kind == WindowSize) {
        snprintf(text, sizeof text, "%d", window_sizes[v][0]);
        HostSettingWrite("windowWidth", text);
        snprintf(text, sizeof text, "%d", window_sizes[v][1]);
        HostSettingWrite("windowHeight", text);
        HostDisplayApplySettings();
        return;
    }
    if (s->kind == Toggle) write_switch(s, v);
    else {
        snprintf(text, sizeof text, "%d", v);
        HostSettingWrite(s->key, text);
    }
    const char *k = s->key;
    if (!strcmp(k, "realTimeUntilContact")) guest_rt_enabled = (unsigned char)v;
    else if (!strcmp(k, "micky")) HostMickySetEnabled(v);
    else if (!strcmp(k, "bulletSpeedPercent")) guest_bullet_speed_pct = v;
    else if (!strcmp(k, "bulletTracer")) guest_bul_tracer = v;
    else if (!strcmp(k, "hdMusic")) HostAudioSetHdMusic(v);
    else if (!strcmp(k, "voiceVolume")) HostAudioSetVoiceVolume(v);
    else if (!strcmp(k, "quickSelect") || !strcmp(k, "detailedPortraits") || !strcmp(k, "tacticalMouth") ||
             !strcmp(k, "showThrough")) {
        HostWindowSettingsChanged();
        guest_tactical_mouth = (uint8_t)HostTacticalMouthEnabled();
    } else if (!strcmp(k, "windowMode") || !strcmp(k, "keepAspect")) HostDisplayApplySettings();
}

/* ---- the screen ---------------------------------------------------------------------------- */

static int binding_section_row(int row)
{
    return screen.mode == ModeOptions && screen.tab == TabControls && binding_page == BindingList &&
           binding_rows && row >= 0 && row < list_count && binding_rows[row] < 0;
}

static void build_list(void)
{
    list_count = 0;
    for (int i = 0; i < SettingCount; ++i) if (settings[i].tab == screen.tab) list[list_count++] = i;
    if (screen.tab == TabControls) {
        if (binding_page == BindingList) binding_rows = KeyOverviewRows(&list_count);
        else {
            list_count = KeyCount(binding_action);
            if (list_count < KeyBindingSlots) ++list_count; /* Add binding row */
        }
    }
    if (screen.focus >= list_count) screen.focus = list_count - 1;
    if (screen.focus < 0) screen.focus = 0;
    while (binding_section_row(screen.focus)) ++screen.focus;
    int rows = screen.tab == TabControls ? Rows - 1 : Rows;
    int most = list_count > rows ? list_count - rows : 0;
    if (screen.scroll > most) screen.scroll = most;
    if (screen.scroll < 0) screen.scroll = 0;
}

static int page_rows(void)
{
    return screen.mode == ModeSlots ? SaveRows : screen.tab == TabControls ? Rows - 1 : Rows;
}

static void keep_focus_visible(void)
{
    int rows = page_rows();
    if (screen.focus < screen.scroll) screen.scroll = screen.focus;
    if (screen.focus - screen.scroll >= rows) screen.scroll = screen.focus - rows + 1;
    if (screen.focus == screen.scroll) {
        while (binding_section_row(screen.scroll - 1)) --screen.scroll;
    }
}

static void focus_option_row(int direction)
{
    if (screen.focus <= 1) direction = 1; /* The first section starts with two non-selectable rows. */
    while (binding_section_row(screen.focus)) screen.focus += direction;
    keep_focus_visible();
}

/* the help text, broken into at most two lines of the strip */
enum { HelpLines = 2, HelpLineH = 9 };
static void draw_help(const char *text)
{
    if (!text || !*text) return;
    char line[160], word[48];
    int y = HelpY + 2, lines = 0;
    line[0] = '\0';
    const char *p = text;
    while (*p && lines < HelpLines) {
        size_t n = strcspn(p, " ");
        if (n >= sizeof word) n = sizeof word - 1;
        memcpy(word, p, n);
        word[n] = '\0';
        char trial[220];
        snprintf(trial, sizeof trial, "%s%s%s", line, line[0] ? " " : "", word);
        if (line[0] && text_width(trial, 1) > HelpW - 8) {
            text_at(HelpX + 4, y, 0, 1, Ink, InkLight, line);
            y += HelpLineH;
            ++lines;
            snprintf(line, sizeof line, "%s", word);
        } else snprintf(line, sizeof line, "%s", trial);
        p += n;
        while (*p == ' ') ++p;
    }
    if (line[0] && lines < HelpLines) text_at(HelpX + 4, y, 0, 1, Ink, InkLight, line);
}

static void draw_tabs(void)
{
    for (int t = 0; t < Tabs; ++t) {
        int x = (Width - (Tabs * TabW + (Tabs - 1) * 2)) / 2 + t * (TabW + 2), active = t == screen.tab;
        fill(x, TabY, TabW, TabH, active ? 0x6e5838 : Face);
        bevel(x, TabY, TabW, TabH, active);
        text_at(x + TabW / 2 + active, TabY + 3 + active, 1, 1, active ? SlotInk : Ink,
                active ? SlotShadow : InkLight, option_text(tab_keys[t], 1));
        control(TabFirst + t, x, TabY, TabW, TabH);
    }
}

static void draw_arrow(int x, int y, int up, int pressed)
{
    fill(x, y, BarW, BarW, Face);
    bevel(x, y, BarW, BarW, pressed);
    int cx = x + BarW / 2 + pressed, cy = y + 3 + pressed;
    for (int i = 0; i < 3; ++i) {
        int row = up ? cy + i : cy + 2 - i;
        fill(cx - i, row, 2 * i + 1, 1, Dark);
    }
}

static void draw_scroll_bar(void)
{
    int top = screen.mode == ModeSlots ? SaveListY : BarY;
    int height = screen.mode == ModeSlots ? SaveListH : BarH;
    int rows = page_rows();
    if (screen.mode == ModeSlots && list_count <= rows) return;
    fill(BarX, top, BarW, height, Track);
    groove(BarX, top, BarW, height);
    if (list_count <= rows) return;
    draw_arrow(BarX, top, 1, screen.pressed == ArrowUp);
    draw_arrow(BarX, top + height - BarW, 0, screen.pressed == ArrowDown);
    control(ArrowUp, BarX, top, BarW, BarW);
    control(ArrowDown, BarX, top + height - BarW, BarW, BarW);
    int track_top = top + BarW, track_h = height - 2 * BarW;
    int thumb_h = track_h * rows / list_count;
    if (thumb_h < 6) thumb_h = 6;
    int span = list_count - rows;
    int thumb_y = track_top + (int)((long long)(track_h - thumb_h) * screen.scroll / span);
    fill(BarX + 1, thumb_y, BarW - 2, thumb_h, Face);
    bevel(BarX + 1, thumb_y, BarW - 2, thumb_h, 0);
    control(TrackUp, BarX, track_top, BarW, thumb_y - track_top);
    control(TrackDown, BarX, thumb_y + thumb_h, BarW, track_top + track_h - thumb_y - thumb_h);
    control(Thumb, BarX, thumb_y, BarW, thumb_h);
}

static void binding_help(char *out, size_t size)
{
    int action = binding_page == BindingDetail ? binding_action : binding_rows[screen.focus];
    const char *help = action >= 0 && action < KeyActionCount() ? KeyActionHelp(action) : NULL;
    if (binding_notice) snprintf(out,size,"%s",binding_notice);
    else if (listening) snprintf(out,size,HostTextFormat("STR_JAP_BIND_UI_CAPTURE","Press a new key for %s."),KeyActionLabel(binding_action));
    else if (help) snprintf(out,size,"%s",help);
    else if (binding_page == BindingList && binding_rows[screen.focus] >= 0 && binding_rows[screen.focus] < KeyActionCount())
        snprintf(out,size,HostTextFormat("STR_JAP_BIND_UI_BROWSE","%s: %s"),KeyActionContext(binding_rows[screen.focus]),KeyActionLabel(binding_rows[screen.focus]));
    else if (binding_page == BindingDetail)
        snprintf(out,size,HostTextFormat("STR_JAP_BIND_UI_EDIT","%s: %s. Select a key to replace it."),KeyActionContext(binding_action),KeyActionLabel(binding_action));
    else out[0] = 0;
}

static void draw_option_buttons(void)
{
    for (int b = 0; b < 4; ++b) {
        int dim = (b == 0 && !screen.save_allowed) || (b == 1 && !screen.load_allowed);
        draw_button(button_x[b], ButtonY, ButtonW, option_text(button_keys[b], 1),
                    !dim && screen.pressed == ButtonSave + b, dim);
        control(ButtonSave + b, button_x[b], ButtonY, ButtonW, ButtonH);
    }
}

static void binding_button(int column, const char *label)
{
    draw_button(button_x[column],ButtonY,ButtonW,label,screen.pressed == ButtonSave + column,0);
    control(ButtonSave + column,button_x[column],ButtonY,ButtonW,ButtonH);
}

static void fit_binding_text(char *s, int width)
{
    size_t n = strlen(s);
    if (text_width(s,1) <= width) return;
    while (n && text_width(s,1) > width - 7) s[--n] = 0;
    if (n) strcat(s,".");
}

static void render_bindings(void)
{
    char label[144], first[48], second[48];
    if (binding_page == BindingList) {
        text_at(LabelX,ListY,0,1,Ink,InkLight,HostText("STR_JAP_BIND_UI_ACTION","ACTION"));
        text_at(151,ListY,0,1,Ink,InkLight,HostText("STR_JAP_BIND_UI_PRIMARY","PRIMARY"));
        text_at(221,ListY,0,1,Ink,InkLight,HostText("STR_JAP_BIND_UI_SECONDARY","SECONDARY"));
    } else text_at(LabelX,ListY,0,1,Ink,InkLight,KeyActionLabel(binding_action));
    for (int row = 0; row < page_rows() && screen.scroll + row < list_count; ++row) {
        int index = screen.scroll + row, y = ListY + (row + 1) * (RowH + RowGap);
        int action = binding_page == BindingList ? binding_rows[index] : -1;
        if (action == KeyOverviewSpacer) continue;
        if (binding_section_row(index)) {
            const char *title = KeyOverviewTitle(action);
            text_at(LabelX,y + 2,0,1,Ink,InkLight,title);
            int start = LabelX + text_width(title,1) + 4;
            if (start < RowRight) fill(start,y + RowH / 2,RowRight - start,1,InkLight);
            continue;
        }
        int overview_row = action >= 0 && action < KeyActionCount();
        if (binding_page == BindingDetail) {
            if (index == KeyCount(binding_action)) snprintf(label,sizeof label,"%s",HostText("STR_JAP_BIND_UI_ADD_BINDING","Add binding"));
            else KeyBindingLabel(binding_action,index,label,sizeof label);
        } else if (action == KeyActionCount()) snprintf(label,sizeof label,"%s",HostText("STR_JAP_BIND_UI_RESTORE_ALL","Restore all defaults"));
        else {
            snprintf(label,sizeof label,"%s",KeyActionLabel(action));
            int n = KeyCount(action);
            if (n) KeyBindingLabel(action,0,first,sizeof first);
            if (n > 1) KeyBindingLabel(action,1,second,sizeof second);
        }
        if (index == screen.focus) fill(RowX,y,RowRight - RowX,RowH,Face);
        control(RowFirst + row,RowX,y,RowRight - RowX,RowH);
        if (overview_row) {
            int n = KeyCount(action);
            fit_binding_text(label,136);
            if (n) fit_binding_text(first,60);
            if (n > 1) fit_binding_text(second,RowRight - 224);
            fill(149,y + 1,68,RowH - 1,Slot);
            fill(219,y + 1,RowRight - 220,RowH - 1,Slot);
            text_at(151,y + 2,0,1,SlotInk,SlotShadow,n ? first : "-");
            text_at(221,y + 2,0,1,SlotInk,SlotShadow,n > 1 ? second : "-");
            control(PrimaryFirst + row,149,y,68,RowH);
            control(SecondaryFirst + row,219,y,RowRight - 220,RowH);
        }
        text_at(LabelX,y + 2,0,1,Ink,InkLight,label);
    }
    draw_scroll_bar();
    if (listening) binding_button(3,HostText("STR_JAP_BIND_UI_CANCEL","CANCEL"));
    else if (binding_page == BindingDetail) {
        if (KeyCount(binding_action) < KeyBindingSlots) binding_button(0,HostText("STR_JAP_BIND_UI_ADD","ADD"));
        if (screen.focus < KeyCount(binding_action)) binding_button(1,HostText("STR_JAP_BIND_UI_CLEAR","CLEAR"));
        binding_button(2,HostText("STR_JAP_BIND_UI_RESET","RESET"));
        binding_button(3,HostText("STR_JAP_BIND_UI_BACK","BACK"));
    } else draw_option_buttons();
    binding_help(label,sizeof label);
    fill(HelpX,HelpY,HelpW,HelpH,Parchment);
    groove(HelpX,HelpY,HelpW,HelpH);
    draw_help(label);
}

static void draw_list(void)
{
    for (int row = 0; row < Rows; ++row) {
        int index = screen.scroll + row;
        if (index >= list_count) break;
        const Setting *s = &settings[list[index]];
        int y = ListY + row * (RowH + RowGap), on = enabled(s);
        if (index == screen.focus) fill(RowX, y, RowRight - RowX, RowH, Face);
        text_at(LabelX, y + 2, 0, 1, on ? Ink : Faded, on ? InkLight : 0, option_text(s->label, 1));
        char value[24];
        value_text(s, value_of(s), value, sizeof value);
        fill(ValueX, y + 1, ValueW, RowH - 1, on ? Slot : 0x5a4630);
        groove(ValueX, y + 1, ValueW, RowH - 1);
        text_at(ValueX + ValueW / 2, y + 2, 1, 1, on ? SlotInk : SlotFaded, on ? SlotShadow : 0, value);
        control(RowFirst + row, RowX, y, RowRight - RowX, RowH);
    }
}

static void render_slots(void);

static void render(void)
{
    if (screen.mode == ModeSlots) {
        render_slots();
        return;
    }
    control_count = 0;
    build_list();
    draw_panel(NULL);
    if (screen.tab == TabControls) {
        draw_tabs();
        render_bindings();
        screen.dirty = 0;
        ++picture_revision;
        return;
    }
    draw_option_buttons();
    draw_tabs();
    draw_list();
    draw_scroll_bar();
    fill(HelpX, HelpY, HelpW, HelpH, 0x7a6143);
    groove(HelpX, HelpY, HelpW, HelpH);
    if ((screen.hover < ButtonSave || screen.hover > ButtonDone) && screen.focus < list_count)
        draw_help(option_text(settings[list[screen.focus]].help, 0));
    screen.dirty = 0;
    ++picture_revision;
}

/* ---- input (from the window's message handling: no guest calls here, the loop does them) ---- */

static void queue(int type, int a, int b)
{
    if (screen.queued < (int)(sizeof screen.queue / sizeof screen.queue[0]))
        screen.queue[screen.queued++] = (Action){ type, a, b };
}

/* ---- the slot list ------------------------------------------------------------------------- */

static int slot_usable(int index)
{
    return index >= 0 && index < list_count && (slot_groups_page || slot_rows[index].usable);
}

static void game_label(char out[48], const HostSlotGroup *group)
{
    if (!group->campaign) snprintf(out, 48, "%s", HostText("STR_JAP_SAVES_LEGACY_GAMES", "Legacy Games"));
    else if (!group->year) snprintf(out, 48, HostTextFormat("STR_JAP_SAVES_UNDATED", "Undated #%u"), group->campaign);
    else snprintf(out, 48, "%04u-%02u-%02u %02u:%02u #%u", group->year, group->month,
                  group->date, group->hour, group->minute, group->campaign);
}

static void slot_focus(int index, int dir)
{
    for (; index >= 0 && index < list_count; index += dir) {
        if (slot_usable(index)) {
            if (index != screen.focus) slot_edit_index = -1;
            screen.focus = index;
            keep_focus_visible();
            return;
        }
    }
}

static int selected_slot_visible(void)
{
    return slot_usable(screen.focus) && screen.focus >= screen.scroll && screen.focus - screen.scroll < SaveRows;
}

static void slot_button(int id, int x, const char *label, int enabled)
{
    draw_button(x, ButtonY, ButtonW, label, enabled && screen.pressed == id, !enabled);
    if (enabled) control(id, x, ButtonY, ButtonW, ButtonH);
}

/* Each DG save field reveals the texture of the panel through a one-pixel
 * inset frame. Keep the texture tied to the panel, including during scrolling. */
static void draw_save_field(int y, int selected)
{
    uint32_t wash = selected ? 0x291e16 : 0x896e49;
    for (int j = y; j < y + SaveRowH; ++j) {
        for (int x = RowX; x < RowRight; ++x) {
            uint32_t *p = &picture[j * Width + x];
            *p = ((*p & 0xfefefe) >> 1) + ((wash & 0xfefefe) >> 1);
        }
    }
    uint32_t top = selected ? 0xcdcdcd : 0x584423;
    uint32_t bottom = selected ? 0x232323 : 0xa48f67;
    fill(RowX, y, RowRight - RowX, 1, top);
    fill(RowX, y + 1, 1, SaveRowH - 1, top);
    fill(RowX + 1, y + SaveRowH - 1, RowRight - RowX - 1, 1, bottom);
    fill(RowRight - 1, y + 1, 1, SaveRowH - 2, bottom);
}

/* Bound the proportional name to its column. During editing slide it just
 * far enough to keep the insertion point visible. Offsets are game-font bytes. */
static void draw_save_name(int y, int width, const char *name, int caret, uint32_t ink, uint32_t shadow)
{
    char buffer[96];
    snprintf(buffer, sizeof buffer, "%s", name);
    char *start = buffer;
    int caret_width = 0;
    if (caret >= 0) {
        if ((size_t)caret > strlen(buffer)) caret = (int)strlen(buffer);
        char tail = buffer[caret];
        buffer[caret] = 0;
        while (*start && text_width(start, 1) >= width - 1) ++start;
        caret_width = text_width(start, 1);
        buffer[caret] = tail;
    }
    size_t length = strlen(start);
    while (length && text_width(start, 1) > width) start[--length] = 0;
    text_at(LabelX, y + 2, 0, 1, ink, shadow, start);
    if (caret >= 0) fill(LabelX + caret_width, y + 2, 1, SaveRowH - 4, SlotInk);
}

static void render_slots(void)
{
    const int right = RowRight - 4;
    int rows = list_count > SaveRows ? SaveRows : list_count;
    int header_y = SaveListY - SaveHeaderH - 2;
    int footer_y = SaveListY + SaveListH + 1;
    char label[96], side[64], detail[96] = "";
    control_count = 0;
    draw_panel(slot_save ? HostText("STR_JAP_SAVES_SAVE_GAME", "SAVE GAME") : HostText("STR_JAP_SAVES_LOAD_GAME", "LOAD GAME"));
    if (slot_groups_page) snprintf(label, sizeof label, "%s", HostText("STR_JAP_SAVES_CAMPAIGNS", "Campaigns"));
    else game_label(label, &slot_active_info);
    text_at(LabelX, header_y + 1, 0, 1, SlotInk, SlotShadow, label);
    if (!list_count) {
        draw_save_field(SaveListY, 0);
        text_at(LabelX, SaveListY + 2, 0, 1, SlotFace, SlotShadow, HostText("STR_JAP_SAVES_NO_SAVED_GAMES", "No saved games."));
    }
    for (int row = 0; row < SaveRows && row < list_count - screen.scroll; ++row) {
        int index = screen.scroll + row, y = SaveListY + row * (SaveRowH + SaveRowGap);
        int usable = slot_usable(index), selected = usable && index == screen.focus;
        uint32_t ink = selected ? 0xffffed : usable ? SlotFace : SlotFaded;
        uint32_t shadow = SlotShadow;
        draw_save_field(y, selected);
        side[0] = 0;
        const char *editing = NULL;
        if (slot_groups_page) {
            const HostSlotGroup *g = &slot_groups[index];
            game_label(label, g);
            snprintf(side, sizeof side, HostTextFormat(g->count == 1 ? "STR_JAP_SAVES_ONE_SAVE" : "STR_JAP_SAVES_MANY_SAVES",
                     g->count == 1 ? "%u save" : "%u saves"), g->count);
            if (selected) snprintf(detail, sizeof detail, HostTextFormat("STR_JAP_SAVES_LATEST_DAY_U", "Latest day %u"), g->latest);
        } else {
            const HostSlotRow *s = &slot_rows[index];
            editing = slot_edit_text(index);
            if (s->quicksave) snprintf(label, sizeof label, HostTextFormat("STR_JAP_SAVES_QUICKSAVE_U", "Quicksave %u"), s->quicksave);
            else if (!s->filled) snprintf(label, sizeof label, "%s", HostText("STR_JAP_SAVES_NEW_SAVE", "New Save"));
            else if (s->name[0]) snprintf(label, sizeof label, "%s", s->name);
            else snprintf(label, sizeof label, HostTextFormat("STR_JAP_SAVES_SAVE_U", "Save %u"), s->slot);
            if (s->filled) {
                if (s->office) snprintf(side, sizeof side, HostTextFormat("STR_JAP_SAVES_DAY_U_OFFICE", "Day %u  -  Office"), s->day);
                else snprintf(side, sizeof side, HostTextFormat("STR_JAP_SAVES_DAY_U_SECTOR_U", "Day %u  -  Sector %u"), s->day, s->sector + 1);
                if (selected && s->has_time)
                    snprintf(detail, sizeof detail, "%02u.%02u. %02u:%02u", s->date, s->month, s->hour, s->minute);
            } else if (s->quicksave) snprintf(side, sizeof side, "%s", HostText("STR_JAP_SAVES_EMPTY", "Empty"));
            if (selected && slot_save && !s->quicksave && !detail[0])
                snprintf(detail, sizeof detail, "%s", HostText("STR_JAP_SAVES_TYPE_A_NAME", "Type a save name"));
        }
        int side_x = right - text_width(side, 1);
        draw_save_name(y, side_x - LabelX - 4, editing ? editing : label,
                       editing ? slot_caret : -1, ink, shadow);
        if (side[0]) text_at(side_x, y + 2, 0, 1, ink, shadow, side);
        if (usable) control(RowFirst + row, RowX, y, RowRight - RowX, SaveRowH);
    }
    draw_scroll_bar();
    if (!slot_save && screen.hover == SlotDelete && selected_slot_visible())
        snprintf(detail, sizeof detail, "%s", slot_groups_page ? HostText("STR_JAP_SAVES_DELETE_THE_SELECTED_GAME_AND_ITS_SAVES", "Delete the selected game and its saves") : HostText("STR_JAP_SAVES_DELETE_THE_SELECTED_SAVE", "Delete the selected save"));
    const char *hint = slot_notice ? slot_notice : detail;
    text_at(LabelX, footer_y + 2, 0, 1, SlotInk, SlotShadow, hint);
    if (!slot_notice && screen.hover != SlotDelete && list_count) {
        snprintf(label, sizeof label, "%d-%d / %d", screen.scroll + 1, screen.scroll + rows, list_count);
        text_at(right - text_width(label, 1), footer_y + 2, 0, 1, SlotInk, SlotShadow, label);
    }
    if (slot_save) {
        slot_button(SlotOpen, button_x[1], HostText("STR_JAP_OPTIONS_SAVE", "SAVE"), selected_slot_visible());
        slot_button(SlotCancel, button_x[2], HostText("STR_JAP_SAVES_CANCEL", "CANCEL"), 1);
    } else {
        int selected = selected_slot_visible();
        if (!slot_groups_page) slot_button(SlotBack, button_x[0], HostText("STR_JAP_SAVES_GAMES", "GAMES"), 1);
        slot_button(SlotOpen, button_x[slot_groups_page ? 0 : 1], slot_groups_page ? HostText("STR_JAP_SAVES_OPEN", "OPEN") : HostText("STR_JAP_OPTIONS_LOAD", "LOAD"), selected);
        slot_button(SlotCancel, slot_groups_page ? (PanelW - ButtonW) / 2 : button_x[2], HostText("STR_JAP_SAVES_CANCEL", "CANCEL"), 1);
        slot_button(SlotDelete, button_x[3], HostText("STR_JAP_SAVES_DELETE", "DELETE"), selected);
    }
    screen.dirty = 0;
    ++picture_revision;
}

static void scroll_by(int rows);

static void slot_key(unsigned scan, unsigned character, int editing_name)
{
    if (editing_name) {
        int printable = character >= 32 && character <= 126;
        if (printable || slot_edit_index == screen.focus) {
            edit_slot(screen.focus);
            int length = (int)strlen(slot_draft);
            if (printable && length < HostSaveNameCapacity - 1) {
                memmove(slot_draft + slot_caret + 1, slot_draft + slot_caret, length - slot_caret + 1);
                slot_draft[slot_caret++] = (char)character;
            } else if (scan == 0x0e && slot_caret > 0) {
                --slot_caret;
                memmove(slot_draft + slot_caret, slot_draft + slot_caret + 1, length - slot_caret);
            } else if (scan == 0x53 && slot_caret < length) {
                memmove(slot_draft + slot_caret, slot_draft + slot_caret + 1, length - slot_caret);
            } else if (scan == 0x4b && slot_caret > 0) --slot_caret;
            else if (scan == 0x4d && slot_caret < length) ++slot_caret;
            else if (scan == 0x47) slot_caret = 0;
            else if (scan == 0x4f) slot_caret = length;
            if (printable || scan == 0x0e || scan == 0x53 || scan == 0x4b ||
                scan == 0x4d || scan == 0x47 || scan == 0x4f) {
                screen.dirty = 1;
                return;
            }
        }
    }
    int can_go_back = !slot_save && !slot_groups_page &&
                      (scan != 0x01 || (!settings_parent.active && slot_group_count > 1));
    if (scan == 0x01 || scan == 0x0e || scan == 0x4b) {
        if (can_go_back || scan == 0x01) queue(ActChoose, can_go_back ? SlotGoBack : 0, 0);
    } else if (scan == 0x53 && !slot_save && selected_slot_visible()) {
        queue(ActDelete, screen.focus + 1, 0);
    } else if (character >= '0' && character <= '9' && !slot_groups_page) {
        unsigned slot = character == '0' ? 10 : character - '0';
        for (int i = 0; i < list_count; ++i) {
            if (slot_rows[i].slot == slot && slot_usable(i)) {
                queue(ActChoose, i + 1, 0);
                break;
            }
        }
    } else if (scan == 0x48) slot_focus(screen.focus - 1, -1);
    else if (scan == 0x50) slot_focus(screen.focus + 1, 1);
    else if (scan == 0x47) slot_focus(0, 1);
    else if (scan == 0x4f) slot_focus(list_count - 1, -1);
    else if ((scan == 0x49 || scan == 0x51) && list_count) {
        int down = scan == 0x51;
        int next = down ? (screen.focus < list_count - SaveRows ? screen.focus + SaveRows : list_count - 1)
                        : (screen.focus > SaveRows ? screen.focus - SaveRows : 0);
        scroll_by(down ? SaveRows : -SaveRows);
        slot_focus(next, down ? -1 : 1);
    }
    else if ((scan == 0x1c || scan == 0x39 || (slot_groups_page && scan == 0x4d)) && selected_slot_visible())
        queue(ActChoose, screen.focus + 1, 0);
    screen.dirty = 1;
}


/* ---- input (from the window's message handling: no guest calls here, the loop does them) ---- */
static void scroll_by(int rows)
{
    int previous_focus = screen.focus;
    screen.scroll += rows;
    int rows_per_page = page_rows();
    int most = list_count > rows_per_page ? list_count - rows_per_page : 0;
    if (screen.scroll > most) screen.scroll = most;
    if (screen.scroll < 0) screen.scroll = 0;
    if (screen.mode != ModeSlots || slot_save) {
        if (screen.focus < screen.scroll) screen.focus = screen.scroll;
        if (screen.focus - screen.scroll >= rows_per_page) screen.focus = screen.scroll + rows_per_page - 1;
        int direction = screen.focus == screen.scroll ? 1 : -1;
        while (binding_section_row(screen.focus)) screen.focus += direction;
        if (previous_focus != screen.focus) slot_edit_index = -1;
    }
    screen.dirty = 1;
}

static void drag_thumb(int y)
{
    int track_top = (screen.mode == ModeSlots ? SaveListY : BarY) + BarW;
    int track_h = (screen.mode == ModeSlots ? SaveListH : BarH) - 2 * BarW;
    int rows = page_rows();
    int thumb_h = track_h * rows / list_count;
    if (thumb_h < 6) thumb_h = 6;
    int span = list_count - rows, room = track_h - thumb_h;
    if (span <= 0 || room <= 0) return;
    int at = y - screen.drag_offset - track_top;
    if (at < 0) at = 0;
    if (at > room) at = room;
    screen.scroll = (int)(((long long)at * span + room / 2) / room);
    scroll_by(0);
}

static void choose_tab(int tab)
{
    listening = 0;
    binding_page = BindingList;
    binding_notice = NULL;
    screen.tab = (tab + Tabs) % Tabs;
    screen.focus = 0;
    screen.scroll = 0;
    screen.click = 1;
    screen.dirty = 1;
}

static void binding_open(enum BindingPage page, int focus)
{
    listening = 0;
    binding_page = page;
    binding_notice = NULL;
    screen.focus = focus;
    screen.scroll = 0;
    screen.hover = NoControl;
    build_list();
    keep_focus_visible();
    screen.dirty = 1;
}

static void binding_commit(int key)
{
    int ok = KeyChange(binding_action,binding_index,key);
    binding_open(binding_page,binding_page == BindingDetail ? binding_index : binding_row);
    if (!ok) binding_notice = HostText("STR_JAP_BIND_UI_WRITE_FAILED","Could not save keybindings.json.");
}

static void binding_select(void)
{
    if (binding_page == BindingList) {
        if (binding_section_row(screen.focus)) return;
        if (binding_rows[screen.focus] == KeyActionCount()) queue(ActBindingReset,0,0);
        else {
            binding_row = screen.focus;
            binding_action = binding_rows[binding_row];
            binding_open(BindingDetail,0);
        }
    } else if (binding_page == BindingDetail) {
        binding_index = screen.focus;
        listening = screen.dirty = 1;
    }
}

static void binding_press(int id)
{
    if (listening) { if (id == ButtonDone) listening = 0; return; }
    if (binding_page == BindingList) {
        queue(ActButton,id,0);
    } else if (binding_page == BindingDetail) {
        if (id == ButtonDone) binding_open(BindingList,binding_row);
        else if (id == ButtonQuit) queue(ActBindingRestore,0,0);
        else if (id == ButtonSave && KeyCount(binding_action) < KeyBindingSlots) {
            binding_index = KeyCount(binding_action);
            listening = screen.dirty = 1;
        } else if (id == ButtonLoad && screen.focus < KeyCount(binding_action)) {
            binding_index = screen.focus;
            binding_commit(0);
        }
    }
}

/* a press of the left (dir 1) or right (dir -1) button on control id */
static void press(int id, int dir)
{
    if (id >= TabFirst && id < TabFirst + Tabs) choose_tab(id - TabFirst);
    else if (listening) return;
    else if ((id >= PrimaryFirst && id < PrimaryFirst + Rows) || (id >= SecondaryFirst && id < SecondaryFirst + Rows)) {
        int secondary = id >= SecondaryFirst;
        binding_row = screen.focus = screen.scroll + id - (secondary ? SecondaryFirst : PrimaryFirst);
        binding_action = binding_rows[binding_row];
        binding_index = secondary && KeyCount(binding_action) ? 1 : 0;
        listening = 1;
    } else if (id >= RowFirst && id < RowFirst + Rows) {
        if (screen.mode != ModeSlots || slot_save) {
            screen.focus = screen.scroll + id - RowFirst;
            if (screen.mode == ModeOptions && screen.tab == TabControls) binding_select();
            else if (screen.mode != ModeSlots) queue(ActStep, list[screen.focus], dir);
        }
    } else if (id == ArrowUp) scroll_by(-1);
    else if (id == ArrowDown) scroll_by(1);
    else if (id == TrackUp) scroll_by(-page_rows());
    else if (id == TrackDown) scroll_by(page_rows());
    screen.dirty = 1;
}

static void moved(int x, int y)
{
    if (screen.mode == ModeOptions && screen.tab == TabControls && x == screen.mx && y == screen.my) return;
    screen.mx = x;
    screen.my = y;
    int id = hit(x, y);
    if (id != screen.hover) {
        screen.hover = id;
        screen.dirty = 1;
    }
    if (!listening && screen.mode == ModeOptions && id >= PrimaryFirst && id < SecondaryFirst + Rows) {
        screen.focus = screen.scroll + id - (id >= SecondaryFirst ? SecondaryFirst : PrimaryFirst);
        screen.dirty = 1;
    }
    if (!listening && screen.mode != ModeSlots && id >= RowFirst && id < RowFirst + Rows &&
        screen.focus != screen.scroll + id - RowFirst) {
        screen.focus = screen.scroll + id - RowFirst;
        screen.dirty = 1;
    }
}

void HostOptionsScreenMouse(unsigned event, int x, int y)
{
    if (!screen.running) return;
    if (screen.drag && event == 1) {
        screen.mx = x;
        screen.my = y;
        drag_thumb(y);
        return;
    }
    moved(x, y);
    int id = hit(x, y);
    if (event == 2 || event == 8) {               /* left / right button down */
        screen.pressed = id;
        if (event != 2 || id < RowFirst || id >= RowFirst + SaveRows)
            screen.last_clicked_row = 0;
        if (id >= RowFirst && id < RowFirst + Rows) screen.pressed_index = screen.scroll + id - RowFirst;
        else screen.pressed_index = screen.focus;
        if (id == Thumb && event == 2) {
            screen.drag = 1;
            for (int i = 0; i < control_count; ++i) if (controls[i].id == Thumb) screen.drag_offset = y - controls[i].y;
        } else press(id, event == 2 ? 1 : -1);
        screen.dirty = 1;
    } else if (event == 4 || event == 16) {       /* released: the buttons act now */
        int was = screen.pressed;
        screen.pressed = NoControl;
        screen.drag = 0;
        if (was != id) screen.last_clicked_row = 0;
        if (was && was == id && event == 4) {
            if (screen.mode == ModeSlots) {
                if (was == SlotBack || was == SlotCancel) queue(ActChoose, was == SlotBack ? SlotGoBack : 0, 0);
                else if ((was == SlotOpen || was == SlotDelete) && screen.pressed_index == screen.focus &&
                         selected_slot_visible())
                    queue(was == SlotDelete ? ActDelete : ActChoose, screen.focus + 1, 0);
                else if (was >= RowFirst && was < RowFirst + SaveRows && screen.pressed_index == screen.scroll + was - RowFirst &&
                         slot_usable(screen.pressed_index)) {
                    screen.focus = screen.pressed_index;
                    if (slot_save) edit_slot(screen.focus);
                    int row = screen.focus + 1;
                    uint64_t now = HostOsTicks();
                    if (row == screen.last_clicked_row && now - screen.last_click_time <= HostOsDoubleClickMs() &&
                        abs(x - screen.last_click_x) <= 3 && abs(y - screen.last_click_y) <= 3) {
                        screen.last_clicked_row = 0;
                        queue(ActChoose, row, 0);
                    } else {
                        screen.last_clicked_row = row;
                        screen.last_click_time = now;
                        screen.last_click_x = x;
                        screen.last_click_y = y;
                    }
                }
            } else if (was >= ButtonSave && was <= ButtonDone) {
                if (screen.tab == TabControls) binding_press(was);
                else queue(ActButton, was, 0);
            }
        }
        screen.dirty = 1;
    }
}

void HostOptionsScreenWheel(int notches)
{
    if (!screen.running) return;
    screen.last_clicked_row = 0;
    scroll_by(-notches);
    moved(screen.mx, screen.my);
}

void HostOptionsScreenKey(unsigned scan, unsigned character, unsigned modifiers)
{
    if (!screen.running) return;
    screen.last_clicked_row = 0;
    if (screen.mode == ModeSlots) {
        /* Printable input belongs to the manual save name while it is being edited. */
        int editing_name = slot_save && selected_slot_visible() && !(modifiers & 12) &&
              (slot_edit_index == screen.focus || !KeyOpensSaveSlot(scan,modifiers)) &&
              ((character >= 32 && character <= 126) || (slot_edit_index == screen.focus &&
               (scan == 0x0e || scan == 0x53 || scan == 0x4b || scan == 0x4d || scan == 0x47 || scan == 0x4f)));
        if (!editing_name && !KeyTranslate(slot_groups_page ? KeysCampaigns : KeysSlots,&scan,&character,&modifiers)) return;
        slot_key(scan, character, editing_name);
        return;
    }
    if (screen.tab == TabControls && listening) {
        int key = KeyChord(scan,modifiers);
        if (!key) return;
        listening = 0;
        screen.dirty = 1;
        if (KeyReserved(binding_action,key)) {
            binding_notice = HostText("STR_JAP_BIND_UI_FIXED","This key has a fixed function on this screen.");
            return;
        }
        binding_owner = KeyConflict(binding_action,key);
        if (binding_owner >= 0) {
            pending_key = key;
            queue(ActBindingMove,0,0);
        } else binding_commit(key);
        return;
    }
    if (!KeyTranslate(KeysOptions,&scan,&character,&modifiers)) return;
    if (screen.tab == TabControls) {
        if (scan == 0x1c || scan == 0x39 || scan == 0x4d) { binding_select(); return; }
        if (scan == 0x4b) { if (binding_page == BindingDetail) binding_press(ButtonDone); return; }
        if (scan == 0x53 && binding_page == BindingDetail) { binding_press(ButtonLoad); return; }
        if (scan == 1 && binding_page == BindingDetail) { binding_press(ButtonDone); return; }
    }
    switch (scan) {
    case 0x01: case 0x44: case 0x18: queue(ActButton, ButtonDone, 0); break;      /* Escape, F10, O (O opens it) */
    case 0x0f: choose_tab(screen.tab + ((modifiers & 3) ? -1 : 1)); break;        /* Tab */
    case 0x48: if (screen.focus > 0) --screen.focus; focus_option_row(-1); break; /* Up */
    case 0x50: if (screen.focus < list_count - 1) ++screen.focus; focus_option_row(1); break;
    case 0x49: screen.focus -= page_rows(); if (screen.focus < 0) screen.focus = 0; focus_option_row(-1); break;
    case 0x51: screen.focus += page_rows(); if (screen.focus > list_count - 1) screen.focus = list_count - 1; focus_option_row(1); break;
    case 0x47: screen.focus = 0; focus_option_row(1); break;                      /* Home */
    case 0x4f: screen.focus = list_count - 1; focus_option_row(1); break;         /* End */
    case 0x4b: if (list_count) queue(ActStep, list[screen.focus], -1); break;      /* Left */
    case 0x4d: case 0x1c: case 0x39: if (list_count) queue(ActStep, list[screen.focus], 1); break;
    default: break;
    }
    screen.hover = NoControl;
    screen.dirty = 1;
}

int HostOptionsScreenVisible(void) { return screen.visible; }

/* ---- what the window shows ------------------------------------------------------------------ */

int HostOptionsQuestionVisible(void) { return native_question_visible; }
int HostSlotQuestionActive(void) { return native_question_visible && screen.mode == ModeSlots; }

const uint32_t *HostOptionsScreenPicture(int width, int height, int native_x, int native_y)
{
    int x = native_question_visible ? native_x : screen.mx;
    int y = native_question_visible ? native_y : screen.my;
    return HostModalPicture(picture, picture_revision, x, y, width, height);
}

/* loc_278A0 has finished lettering, painting the icon and drawing the buttons.
 * Its native blit copies a 216 x 80 panel at (52,37) from a 228-byte pitch.
 * The PCX's own palette keeps the panel independent of the scene underneath. */
void HookOptionsQuestionPanel(HookRegs *r)
{
    if (!native_question_visible) return;
    static uint32_t colors[256];
    static int loaded;
    if (!loaded) {
        size_t size = 0;
        unsigned char *pcx = HostModsInstalledEntry("Q_MARK.PCC", &size);
        if (pcx && size >= 769 && pcx[size - 769] == 12) {
            const unsigned char *rgb = pcx + size - 768;
            for (int i = 0; i < 256; ++i) {
                unsigned red = (rgb[i * 3] >> 2) * 255 / 63;
                unsigned green = (rgb[i * 3 + 1] >> 2) * 255 / 63;
                unsigned blue = (rgb[i * 3 + 2] >> 2) * 255 / 63;
                colors[i] = red << 16 | green << 8 | blue;
            }
            loaded = 1;
        }
        free(pcx);
    }
    const uint32_t *palette = loaded ? colors : HostPalette();
    const unsigned char *source = guest_ptr(r->edx);
    for (int y = 0; y < 80; ++y)
        for (int x = 0; x < 216; ++x)
            picture[(37 + y) * Width + 52 + x] = palette[source[y * 228 + x]];
    ++picture_revision;
}

static int options_question(const HookRegs *r, uint32_t text, uint32_t art)
{
    HookRegs dialog = *r;
    const uint32_t args[8] = {0, 0, 0, 0, 0, 1, 1, 0};
    dialog.eax = text;
    dialog.edx = art;
    dialog.ebx = dialog.ecx = 0;
    render();
    native_question_visible = 1;
    screen.visible = 0; /* deliver the answer to JA's dialog input loop */
    host_guest_call(&dialog, GL(loc_278A0), 8, args);
    screen.mx = GS32(GL(loc_229D00));
    screen.my = GS32(GL(loc_229D04));
    screen.visible = 1;
    native_question_visible = 0;
    screen.dirty = 1;
    return dialog.eax != 0;
}

/* ---- the modal loop ------------------------------------------------------------------------ */

static void click_sound(void)
{
    HookRegs r = { 0 };
    r.eflags = 0x202;
    r.eax = 0;
    r.edx = 0x2b11;
    r.ebx = 0x14;
    r.ecx = 1;
    host_guest_call(&r, GL(loc_5CB34), 0, NULL);
}

static int quit_requested;
enum { QuitWithoutSaving = 102, QuitAfterSaving = 103 };

/* The stock text renderer uses a space-delimited 0xB1 for an explicit line break. */
static int confirm_slot_action(const HookRegs *r, int i, int deleting)
{
    char game[48], question[128];
    game_label(game, slot_groups_page ? &slot_groups[i] : &slot_active_info);
    if (slot_groups_page) {
        unsigned count = slot_groups[i].count;
        snprintf(question, sizeof question, HostTextFormat("STR_JAP_SAVEQUESTIONS_DELETE_CAMPAIGN_S_U_SAVE_S", "Delete campaign? \xB1 %s \xB1 %u save%s"), game, count, count == 1 ? "" : "s");
    } else if (deleting && slot_rows[i].quicksave) {
        snprintf(question, sizeof question, HostTextFormat("STR_JAP_SAVEQUESTIONS_DELETE_QUICK_SAVE_U_S", "Delete Quicksave %u? \xB1 %s"), slot_rows[i].quicksave, game);
    } else if (slot_rows[i].name[0]) {
        const char *format = deleting ? HostTextFormat("STR_JAP_SAVES_DELETE_NAMED", "Delete %s? \xB1 %s")
                                      : HostTextFormat("STR_JAP_SAVES_OVERWRITE_NAMED", "Overwrite %s? \xB1 %s");
        snprintf(question, sizeof question, format, slot_rows[i].name, game);
    } else {
        snprintf(question, sizeof question, HostTextFormat("STR_JAP_SAVEQUESTIONS_S_SAVE_U_S", "%s Save %u? \xB1 %s"), deleting ? "Delete" : "Overwrite", slot_rows[i].slot, game);
    }
    return options_question(r, guest_addr(question), GL(loc_908E4));
}

static void run_action(const HookRegs *r, const Action *a)
{
    if (a->type == ActBindingMove || a->type == ActBindingReset || a->type == ActBindingRestore) {
        char question[192], key[48];
        if (a->type == ActBindingMove) {
            KeyLabel(pending_key,key,sizeof key);
            int owners = KeyConflictCount(binding_action,pending_key);
            if (owners == 1) snprintf(question,sizeof question,HostTextFormat("STR_JAP_BIND_UI_MOVE","Move %s from %s to %s?"),key,KeyActionLabel(binding_owner),KeyActionLabel(binding_action));
            else snprintf(question,sizeof question,HostTextFormat("STR_JAP_BIND_UI_MOVE_MANY","Move %s from %d actions to %s?"),key,owners,KeyActionLabel(binding_action));
        } else if (a->type == ActBindingReset) snprintf(question,sizeof question,"%s",HostText("STR_JAP_BIND_UI_RESET_ALL","Restore all default bindings?"));
        else snprintf(question,sizeof question,HostTextFormat("STR_JAP_BIND_UI_RESET_ACTION","Restore default keys for %s?"),KeyActionLabel(binding_action));
        if (options_question(r,guest_addr(question),GL(loc_908E4))) {
            if (a->type == ActBindingMove) binding_commit(pending_key);
            else {
                int ok = a->type == ActBindingReset ? KeyResetAll() : KeyRestoreAction(binding_action);
                binding_open(binding_page,0);
                if (!ok) binding_notice = HostText("STR_JAP_BIND_UI_WRITE_FAILED","Could not save keybindings.json.");
            }
        }
        screen.dirty = 1;
    } else if (a->type == ActStep) {
        const Setting *s = &settings[a->a];
        if (!enabled(s)) return;
        int now = value_of(s), next = next_value(s, now, a->b);
        if (next != now) set_value(s, next);
        screen.click = 1;
    } else if (a->type == ActButton) {
        int b = a->a - ButtonSave;
        if ((b == 0 && !screen.save_allowed) || (b == 1 && !screen.load_allowed)) return;
        screen.click = 1;
        if (b == 0) { screen.result = 100; screen.running = 0; }
        else if (b == 1) { screen.result = 101; screen.running = 0; }
        else if (b == 2) {
            if (!options_question(r, GL(loc_9AE39), GL(loc_908E4))) return;
            screen.result = options_question(r, GL(loc_9A09D), GL(loc_9074C))
                          ? QuitAfterSaving : QuitWithoutSaving;
            screen.running = 0;
        }
        else { screen.result = -1; screen.running = 0; }
    } else if (a->type == ActChoose || a->type == ActDelete) {
        int deleting = a->type == ActDelete;
        int i = a->a - 1;
        if (deleting && (slot_save || !slot_usable(i))) return;
        screen.click = 1;
        if (deleting || (slot_save && i >= 0 && slot_rows[i].filled)) {
            screen.focus = i;
            screen.queued = 0;
            if (!confirm_slot_action(r, i, deleting)) return;
        }
        screen.result = deleting ? SlotDeleteConfirmed : a->a;
        screen.running = 0;
    }
    screen.dirty = 1;
}

static int run_modal(const HookRegs *r, int mode, int save_allowed, int load_allowed, int result)
{
    if (!HostDisplayActive()) {
        screen.visible = 0;
        return -1;
    }
    int returning_to_settings = mode == ModeOptions && settings_parent.active && screen.visible;
    binding_page = BindingList;
    binding_notice = NULL;
    listening = 0;
    memset(&screen, 0, sizeof screen);
    screen.visible = returning_to_settings;
    screen.mode = mode;
    screen.save_allowed = save_allowed;
    screen.load_allowed = load_allowed;
    screen.result = result;
    if (mode == ModeSlots) {
        screen.focus = -1;
        slot_focus(slot_initial, 1);
    } else if (settings_parent.active) {
        screen.tab = settings_parent.tab;
        screen.focus = settings_parent.focus;
        screen.scroll = settings_parent.scroll;
        settings_parent.active = 0;
    }
    screen.mx = Width / 2;
    screen.my = Height / 2;
    load_art();
    if (mode == ModeOptions) HostTextReload();
    render();
    screen.running = 1;
    screen.visible = 1;
    HostDisplayReportPointer();
    int shown_x = screen.mx, shown_y = screen.my;
    int shown_width, shown_height;
    HostDisplayClient(&shown_width, &shown_height);
    unsigned shown_revision = picture_revision;
    uint64_t last_present = HostOsTicks();
    HostDisplayPresent();
    while (screen.running) {
        HostCustomMercPump();
        for (int i = 0; i < screen.queued && screen.running; ++i) run_action(r, &screen.queue[i]);
        screen.queued = 0;
        if (screen.click) {
            screen.click = 0;
            click_sound();
        }
        if (screen.dirty) {
            render();
            if (mode == ModeOptions && screen.tab != TabControls) moved(screen.mx, screen.my);
            if (screen.dirty) render();
        }
        int width, height;
        HostDisplayClient(&width, &height);
        uint64_t now = HostOsTicks();
        /* Refresh stationary windows occasionally for backends that lose their contents on exposure. */
        if (shown_revision != picture_revision || shown_x != screen.mx || shown_y != screen.my ||
            width != shown_width || height != shown_height || now - last_present >= 250) {
            HostDisplayPresent();
            shown_revision = picture_revision;
            shown_x = screen.mx;
            shown_y = screen.my;
            shown_width = width;
            shown_height = height;
            last_present = now;
        }
        HostOsSleep(12);
    }
    if (mode == ModeOptions && screen.result == -1) HostWaitForTacticalFrame();
    /* The native picker epilogue restores the tactical framebuffer before re-entering
       Settings. Keep the finished picker on display until Settings has drawn its first frame. */
    screen.visible = mode == ModeSlots && settings_parent.active && screen.result == 0;
    HostDisplayReportPointer();
    return screen.result;
}

int HostSlotScreenRun(const HookRegs *r, int save, unsigned current, unsigned *campaign, unsigned *slot, char name[HostSaveNameCapacity])
{
    if (!HostDisplayActive()) return -1;
    slot_edit_index = -1;
    slot_save = save;
    slot_campaign = current;
    slot_group_count = 0;
    slot_groups = NULL;
    slot_notice = NULL;
    slot_groups_page = !save;
    int group_index = 0, row_index = 0, result = 0;
    slot_active_info = (HostSlotGroup){ .campaign = current };
    if (save) HostSaveGroupInfo(current, &slot_active_info);
    else {
        slot_group_count = HostSaveGroups(&slot_groups);
        if (slot_group_count < 0) return -1;
        for (int i = 0; i < slot_group_count; ++i) {
            if (slot_groups[i].campaign != current) continue;
            group_index = i;
            slot_active_info = slot_groups[i];
            slot_groups_page = 0;
            break;
        }
    }
    unsigned refocus_slot = 0;
    for (;;) {
        slot_rows = NULL;
        list_count = slot_groups_page ? slot_group_count : HostSaveRows(slot_campaign, save, &slot_rows);
        if (list_count < 0) {
            if (!save && !slot_groups_page) {
                slot_notice = HostText("STR_JAP_SAVES_COULD_NOT_READ_THE_SAVED_GAMES", "Could not read the saved games.");
                slot_groups_page = 1;
                free(slot_rows);
                continue;
            }
            result = -1;
            break;
        }
        if (!slot_groups_page && refocus_slot) {
            for (int i = 0; i < list_count; ++i) {
                if (slot_rows[i].slot == refocus_slot) {
                    row_index = i;
                    break;
                }
            }
        }
        refocus_slot = 0;
        slot_initial = slot_groups_page ? group_index : row_index;
        if (list_count && slot_initial >= list_count) slot_initial = list_count - 1;
        int choice = run_modal(r, ModeSlots, 0, 0, 0);
        slot_notice = NULL;
        if (choice == SlotDeleteConfirmed) {
            int i = screen.focus;
            unsigned game = slot_groups_page ? slot_groups[i].campaign : slot_campaign;
            unsigned target = slot_groups_page ? 0 : slot_rows[i].slot;
            unsigned revision = slot_groups_page ? slot_groups[i].revision : slot_rows[i].revision;
            unsigned count = slot_groups_page ? slot_groups[i].count : 0;
            int deleted = HostSaveDelete(game, target, revision, count);
            if (!deleted) {
                slot_notice = target ? HostText("STR_JAP_SAVES_COULD_NOT_DELETE_THE_SAVE", "Could not delete the save.") : HostText("STR_JAP_SAVES_COULD_NOT_DELETE_THE_GAME", "Could not delete the game.");
                refocus_slot = target;
            }
            if (slot_groups_page) group_index = i;
            else row_index = i;
            free(slot_groups);
            slot_groups = NULL;
            slot_group_count = HostSaveGroups(&slot_groups);
            if (slot_group_count < 0) {
                slot_group_count = 0;
                slot_groups_page = 1;
                slot_notice = HostText("STR_JAP_SAVES_COULD_NOT_REFRESH_THE_GAME_LIST", "Could not refresh the game list.");
            } else if (!slot_groups_page || !deleted) {
                int current_index = 0;
                while (current_index < slot_group_count && slot_groups[current_index].campaign != game) ++current_index;
                if (current_index == slot_group_count) slot_groups_page = 1;
                else group_index = current_index;
            }
        } else if (choice == SlotGoBack) slot_groups_page = 1;
        else if (choice > 0 && slot_groups_page) {
            group_index = choice - 1;
            row_index = 0;
            slot_active_info = slot_groups[group_index];
            slot_campaign = slot_active_info.campaign;
            slot_groups_page = 0;
        } else {
            if (choice > 0) {
                if (save) snprintf(name, HostSaveNameCapacity, "%s",
                                   choice - 1 == slot_edit_index ? slot_draft : slot_rows[choice - 1].name);
                *slot = slot_rows[choice - 1].slot;
                *campaign = slot_campaign;
                result = 1;
            } else result = choice;
            free(slot_rows);
            break;
        }
        free(slot_rows);
    }
    free(slot_groups);
    slot_rows = NULL;
    slot_groups = NULL;
    return result;
}

/* ---- hooks of patch-options-screen.ps1 ------------------------------------------------------- */

/* In loc_4B788 after the map was darkened: [esp] = a save exists (LOAD), [esp+4] = saving is allowed
 * (SAVE). eax = -1 (done), 100 (save), 101 (load), or either confirmed Quit result. */
void HookOptionsScreen(HookRegs *r)
{
    HOOK_COUNT();
    int load_allowed = HOOK_STACK(r, 0) != 0, save_allowed = HOOK_STACK(r, 1) != 0;
    r->eax = (uint32_t)run_modal(r, ModeOptions, save_allowed, load_allowed, -1);
}

/* The native Settings epilogue restored the map before entering the child picker. */
void HookOptionsPicker(HookRegs *r)
{
    HOOK_COUNT();
    settings_parent.tab = screen.tab;
    settings_parent.focus = screen.focus;
    settings_parent.scroll = screen.scroll;
    settings_parent.active = 1;
    settings_parent.active = HostSavesTacticalPicker(r);
    r->eax = (uint32_t)settings_parent.active;
}

/* The dialogs ran over Settings. The tactical options epilogue now restored the map for saving. */
void HookOptionsQuit(HookRegs *r)
{
    HOOK_COUNT();
    if (r->edx == QuitAfterSaving && !HostSavesWriteOnQuit(r)) return;
    quit_requested = 1;
    G8(GL(loc_92E75)) = 0;
    G8(GL(loc_92E74)) = 1;
    fprintf(stderr, "Settings screen: quit to the main menu\n");
}

/* The day loop after "abort this day" read OFFICE.SAV (loc_4FD04): ZF = 0 when QUIT was chosen (to
 * loc_4FD2E, which leaves the day loop for the main menu, as the office door does). */
void HookOptionsQuitCheck(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !quit_requested);
    quit_requested = 0;
}
