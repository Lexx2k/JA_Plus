#include "host-text.h"
/* The A.I.M. application is modal to the guest. It draws at DOS resolution with the guest
 * lettering and existing button art, then uses the host's normal picture and input path. */
#define _CRT_SECURE_NO_WARNINGS
#include "host-keybindings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-custom-merc.h"
#include "host-hook.h"
#include "host-platform.h"
#include "host-png.h"

GUEST_LABEL(loc_35880); /* measure a string in the guest font */
GUEST_LABEL(loc_358D0); /* draw a string into an indexed picture */
GUEST_LABEL(loc_5C8A0); /* button sound */
const char *HostModsDataDir(void);
void HostCustomMercPump(void);
void HostDetailedPortraitContrast(uint32_t *pixels, int stride);

enum { Width = 320, Height = 200, ButtonHeight = 16, FooterCenterY = 181 };
enum { BioWidth = 228, BioHeight = 80, QuirkBoxHeight = 68, StatsWidth = 158, StatsHeight = 74 };
enum { Identity = 1, Attributes, Quirks, Appearance, Confirm };
enum { QuirksPageEnabled = 0 };
enum { Cancel = 1, Continue, Name, Nickname, Male, Female, Back,
       QuirkPrev, QuirkNext, PortraitPrev, PortraitNext, VoicePrev, VoiceNext,
       Preview, Minus = 30, Plus = 40, Slider = 50, HairColour = 60 };
enum { Ink = 0xf4deba, Dim = 0xd0b894, Dark = 0x302019, Accent = 0xffd484 };

typedef struct Control { int id, x, y, w, h; } Control;
typedef struct Sprite { int width, height; uint32_t colors[256]; unsigned char indices[44 * 15]; } Sprite;
typedef struct ButtonArt { Sprite normal, pressed; } ButtonArt;
static struct {
    CustomMercDraft draft;
    int visible, page, accepted, focus, pressed, drag, mx, my, dirty;
    int play_click, preview_request;
    unsigned eye, mouth, animation_seed;
    uint64_t next_eye, next_mouth;
    const char *notice;
} form;
static Control controls[36];
static int control_count, controls_page;
static uint32_t paper[Width * Height], picture[Width * Height], portrait[MercSheetWidth * MercSheetHeight];
static uint32_t biography_panel[BioWidth * BioHeight];
static uint32_t statistics_panel[StatsWidth * StatsHeight];
static int biography_panel_ready, statistics_panel_ready;
static unsigned picture_revision;
static unsigned char letters[Width * Height];
static Sprite button_up, button_down, arrow_left, arrow_right;
static ButtonArt exit_art, back_art, next_art, no_art, aim_button_art;
static int portrait_id = -1, portrait_ready;
static const char *const stat_names[] = { "Health", "Agility", "Dexterity", "Wisdom",
    "Marksmanship", "Medical", "Explosives", "Mechanical" };
static const char *const stat_keys[] = {
    "STR_JAP_MERCCREATOR_HEALTH", "STR_JAP_MERCCREATOR_AGILITY", "STR_JAP_MERCCREATOR_DEXTERITY",
    "STR_JAP_MERCCREATOR_WISDOM", "STR_JAP_MERCCREATOR_MARKSMANSHIP", "STR_JAP_MERCCREATOR_MEDICAL",
    "STR_JAP_MERCCREATOR_EXPLOSIVES", "STR_JAP_MERCCREATOR_MECHANICAL"
};
static const struct { int id; const char *name; const char *lines[3]; } quirks[] = {
    { 0, "None", { "You have no special quirk." } },
    { 2, "Has Fits", { "You sometimes suffer a fit during", "combat, leaving you less time to", "act that turn." } },
    { 3, "Psycho", { "You tend to keep firing and make", "more noise. A grudge against a", "teammate can turn deadly." } },
    { 5, "Poor Swimmer", { "You swim slowly and suffer more", "if you start to drown." } },
    { 7, "Jungle Native", { "You move easily through some", "rough terrain and are less likely", "to complain about the team." } },
    { 8, "Pacifist", { "You will leave the team after", "making a kill." } },
    { 9, "Quiet Mover", { "You move quietly, making it harder", "for enemies to hear you." } },
};
enum { QuirkCount = sizeof quirks / sizeof quirks[0] };

static void fill(int x, int y, int w, int h, uint32_t color)
{
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i)
            picture[j * Width + i] = color;
}

static void border(int x, int y, int w, int h, int inset)
{
    uint32_t light = inset ? 0x453023 : 0xc4a477;
    uint32_t shadow = inset ? 0xc4a477 : 0x453023;
    fill(x, y, w, 1, light);
    fill(x, y, 1, h, light);
    fill(x + 1, y + h - 1, w - 1, 1, shadow);
    fill(x + w - 1, y + 1, 1, h - 1, shadow);
}

static void panel_frame(int x, int y, int w, int h)
{
    border(x, y, w, h, 1);
    border(x + 2, y + 2, w - 4, h - 4, 0);
}

static void panel(int x, int y, int w, int h)
{
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i) {
            uint32_t color = picture[j * Width + i];
            picture[j * Width + i] = ((color & 0xfefefe) >> 1) + ((color & 0xfcfcfc) >> 2);
        }
    panel_frame(x, y, w, h);
}

static void styled_text_at(int x, int y, int centered, int font, uint32_t color, uint32_t shadow, const char *text)
{
    uint32_t args[] = { (uint32_t)y, (uint32_t)centered, 1, 2, (uint32_t)font, 300 };
    HookRegs r = { 0 };
    r.eax = guest_addr(text); r.edx = guest_addr(letters); r.ebx = Width; r.ecx = (uint32_t)x;
    r.eflags = 0x202;
    memset(letters + y * Width, 0, 14 * Width);
    host_guest_call(&r, GL(loc_358D0), 6, args);
    for (int j = y; j < y + 14; ++j)
        for (int i = 0; i < Width; ++i) {
            const unsigned char pixel = letters[j * Width + i];
            if (pixel) picture[j * Width + i] = pixel == 1 ? color : shadow;
        }
}

static void text_at(int x, int y, int centered, int font, uint32_t color, const char *text)
{
    styled_text_at(x, y, centered, font, color, Dark, text);
}

static void load_sprite(const char *directory, const char *name, Sprite *sprite)
{
    char path[HOST_PATH], folder[HOST_PATH];
    HostPngInfo info;
    const char *data = HostModsDataDir();
    if (!data || !HostPathJoin(folder, sizeof folder, data, directory) ||
        !HostPathJoin(path, sizeof path, folder, name) ||
        !HostInterfacePngDecode(path, HOST_PNG_INDEX8, sprite->indices, sizeof sprite->indices, &info))
        return;
    sprite->width = (int)info.width;
    sprite->height = (int)info.height;
    for (unsigned i = 0; i < info.palette_count; ++i)
        sprite->colors[i] = (uint32_t)info.palette[i][0] << 16 |
                            (uint32_t)info.palette[i][1] << 8 | info.palette[i][2];
}

static int load_panel(const char *folder, const char *name, int width, int height,
                      uint32_t *pixels, unsigned char *rgba)
{
    char path[HOST_PATH];
    HostPngInfo info;
    if (!HostPathJoin(path, sizeof path, folder, name) ||
        !HostInterfacePngDecode(path, HOST_PNG_RGBA, rgba, Width * Height * 4, &info) ||
        info.width != (unsigned)width || info.height != (unsigned)height) return 0;
    for (int i = 0; i < width * height; ++i) {
        const unsigned char *p = rgba + 4 * i;
        pixels[i] = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    }
    return 1;
}

static void load_art(void)
{
    static int loaded;
    if (loaded) return;
    loaded = 1;
    const char *data = HostModsDataDir();
    char folder[HOST_PATH], path[HOST_PATH];
    HostPngInfo info;
    unsigned char *rgba = malloc(Width * Height * 4);
    int menu_ready = data && HostPathJoin(folder, sizeof folder, data, "menu");
    int ok = rgba && menu_ready &&
             HostPathJoin(path, sizeof path, folder, "dossier.png") &&
             HostInterfacePngDecode(path, HOST_PNG_RGBA, rgba, Width * Height * 4, &info) &&
             info.width == Width && info.height == Height;
    for (int i = 0; i < Width * Height; ++i) {
        const unsigned char *p = rgba ? rgba + 4 * i : NULL;
        paper[i] = ok ? (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2] : 0x82694e;
    }
    if (rgba && menu_ready) {
        biography_panel_ready = load_panel(folder, "aim-biography.png", BioWidth, BioHeight,
                                           biography_panel, rgba);
        statistics_panel_ready = load_panel(folder, "aim-statistics.png", StatsWidth, StatsHeight,
                                            statistics_panel, rgba);
    }
    free(rgba);
    load_sprite("micky", "arrow-button.png", &button_up);
    load_sprite("micky", "arrow-button-pressed.png", &button_down);
    load_sprite("micky", "arrow-left.png", &arrow_left);
    load_sprite("micky", "arrow-right.png", &arrow_right);
    load_sprite("menu", "aim-exit.png", &exit_art.normal);
    load_sprite("menu", "aim-exit-pressed.png", &exit_art.pressed);
    load_sprite("menu", "aim-left.png", &back_art.normal);
    load_sprite("menu", "aim-left-pressed.png", &back_art.pressed);
    load_sprite("menu", "aim-right.png", &next_art.normal);
    load_sprite("menu", "aim-right-pressed.png", &next_art.pressed);
    load_sprite("menu", "aim-no.png", &no_art.normal);
    load_sprite("menu", "aim-no-pressed.png", &no_art.pressed);
    load_sprite("menu", "aim-button.png", &aim_button_art.normal);
    load_sprite("menu", "aim-button-pressed.png", &aim_button_art.pressed);
}

static void sprite_at(const Sprite *sprite, int x, int y, int width)
{
    if (sprite->width <= 0) return;
    for (int j = 0; j < sprite->height; ++j)
        for (int i = 0; i < width; ++i) {
            int src = i;
            if (width != sprite->width)
                src = i < 5 ? i : i >= width - 5 ? sprite->width - width + i :
                      5 + (i - 5) * (sprite->width - 10) / (width - 10);
            unsigned char index = sprite->indices[j * sprite->width + src];
            if (index) picture[(y + j) * Width + x + i] = sprite->colors[index];
        }
}

static void control(int id, int x, int y, int w, int h)
{
    controls[control_count++] = (Control){ id, x, y, w, h };
}

static void button(int id, int x, int y, int w, const char *label)
{
    int pressed = form.pressed == id;
    control(id, x, y, w, ButtonHeight);
    const Sprite *surface = pressed ? &button_down : &button_up;
    int price_button = id == Continue && form.page == Confirm;
    int aim_label = id == Preview || price_button;
    if (aim_label) {
        const Sprite *aim = pressed ? &aim_button_art.pressed : &aim_button_art.normal;
        if (aim->width) surface = aim;
    }
    if (surface->width) sprite_at(surface, x, y, w);
    else {
        fill(x, y, w, ButtonHeight, pressed ? 0x655036 : 0x91724f);
        border(x, y, w, ButtonHeight, pressed);
    }
    const Sprite *arrow = !strcmp(label, "<") ? &arrow_left : !strcmp(label, ">") ? &arrow_right : NULL;
    if (arrow && arrow->width)
        sprite_at(arrow, x + (w - arrow->width) / 2 + pressed,
                  y + (ButtonHeight - arrow->height) / 2 + pressed, arrow->width);
    else if (aim_label)
        styled_text_at(x + w / 2 - pressed, y + (price_button ? 3 : 5) - pressed, 1,
                       price_button ? 2 : 1, pressed ? 0xa58d65 : 0xba9d79,
                       pressed ? 0x1c0400 : 0x301000, label);
    else if (!label[1] && (*label == '+' || *label == '-'))
        styled_text_at(x + w / 2 + pressed - (*label == '-'), y + 4 + pressed, 1, 1,
                       0xba9d79, 0x301000, label);
    else text_at(x + w / 2 + pressed, y + 4 + pressed, 1, 2, Ink, label);
}

static void navigation_button(int id, int x, int y, const ButtonArt *art, int fallback_width, const char *fallback)
{
    const Sprite *sprite = &art->normal;
    if (!sprite->width) {
        button(id, x, y, fallback_width, fallback);
        return;
    }
    control(id, x, y, sprite->width, sprite->height);
    if (form.pressed == id && art->pressed.width) sprite = &art->pressed;
    sprite_at(sprite, x, y, sprite->width);
}

static void input_field(int id, int x, int y, int w, const char *value)
{
    char text[32];
    snprintf(text, sizeof text, "%s%s", value, form.focus == id ? "_" : "");
    fill(x, y, w, 17, 0x392a22);
    border(x, y, w, 17, 1);
    if (form.focus == id) fill(x + 3, y + 15, w - 6, 1, 0xb89a66);
    text_at(x + 6, y + 4, 0, 2, Ink, text);
    control(id, x, y, w, 17);
}

static void checkbox(int id, int x, int y, int checked, const char *label)
{
    fill(x, y, 12, 12, 0x3d2d23);
    border(x, y, 12, 12, 1);
    if (checked) {
        fill(x + 3, y + 5, 2, 2, Accent);
        fill(x + 4, y + 7, 2, 2, Accent);
        fill(x + 6, y + 3, 2, 4, Accent);
        fill(x + 8, y + 2, 1, 3, Accent);
    }
    text_at(x + 17, y + 2, 0, 2, Ink, label);
    control(id, x, y - 2, 70, 16);
}

int HostCustomMercPointsUsed(const CustomMercDraft *draft)
{
    int used = 0;
    for (int i = 0; i < MercStatCount; ++i) {
        int value = draft->stats[i];
        /* JA2 refunds 15 points for giving up the last 35 skill levels. Keep that
         * exchange at the endpoints and allow the values in between. */
        used += i >= MercMarksmanship && value < 35 ? 20 + (value * 15 + 34) / 35 : value;
    }
    return used;
}

static void draw_attributes(void)
{
    char buf[40];
    int remaining = CustomMercBudget - HostCustomMercPointsUsed(&form.draft);
    snprintf(buf, sizeof buf, HostTextFormat("STR_JAP_MERCCREATOR_POINTS_LEFT_D", "POINTS LEFT  %d"), remaining);
    text_at(160, 38, 1, 2, Accent, buf);
    for (int i = 0; i < MercStatCount; ++i) {
        int x = i < 4 ? 24 : 169;
        int y = 47 + (i % 4) * 27;
        int button_y = y + 12;
        int value = form.draft.stats[i];
        text_at(x, y, 0, 2, Ink, HostText(stat_keys[i], stat_names[i]));
        snprintf(buf, sizeof buf, "%02d", value);
        text_at(x + 124, y, 1, 2, Ink, buf);
        button(Minus + i, x, button_y, 18, "-");
        button(Plus + i, x + 113, button_y, 18, "+");
        int track = x + 22, top = button_y + 4, length = 87;
        int position = value * (length - 3) / CustomMercStatMax;
        fill(track, top, length, 7, Dark);
        fill(track + 1, top + 2, position + 1, 3, 0xb49b71);
        fill(track + position, top + 1, 3, 5, Accent);
        control(Slider + i, track, button_y, length, ButtonHeight);
    }
}

static int selected_quirk(void)
{
    for (int q = 0; q < QuirkCount; ++q)
        if (quirks[q].id == form.draft.quirk) return q;
    return 0;
}

static void draw_quirks(void)
{
    const int q = selected_quirk();
    const int x = (Width - BioWidth) / 2, y = 77;
    text_at(160, 41, 1, 2, Dim, HostText("STR_JAP_MERCCREATOR_QUIRK", "QUIRK"));
    navigation_button(QuirkPrev, 57, 55, &back_art, 25, "<");
    char key[48];
    snprintf(key, sizeof key, "STR_JAP_MERCCREATOR_QUIRK_%d_NAME", quirks[q].id);
    text_at(160, 59, 1, 2, Ink, HostText(key, quirks[q].name));
    navigation_button(QuirkNext, 238, 55, &next_art, 25, ">");
    if (biography_panel_ready) {
        for (int row = 0; row < QuirkBoxHeight; ++row) {
            int source_row = row == QuirkBoxHeight - 1 ? BioHeight - 1 : row;
            memcpy(picture + (y + row) * Width + x, biography_panel + source_row * BioWidth,
                   BioWidth * sizeof *biography_panel);
        }
    } else panel(x, y, BioWidth, QuirkBoxHeight);
    for (int line = 0; line < 3 && quirks[q].lines[line]; ++line) {
        snprintf(key, sizeof key, "STR_JAP_MERCCREATOR_QUIRK_%d_LINE_%d", quirks[q].id, line + 1);
        styled_text_at(x + 5, y + 3 + line * 9, 0, 2, 0xceb28d, 0x0c1000,
                       HostText(key, quirks[q].lines[line]));
    }
}

/* A separate generator keeps cosmetic animation out of the combat random sequence. */
static unsigned animation_random(unsigned limit)
{
    form.animation_seed = form.animation_seed * 1664525u + 1013904223u;
    return (form.animation_seed >> 8) % limit;
}

/* Eye states and mouth transitions follow JA1 loc_27E38 and loc_27FB8. */
static int advance_portrait(void)
{
    uint64_t now = HostOsTicks();
    if (portrait_id != form.draft.portrait) {
        portrait_id = form.draft.portrait;
        portrait_ready = HostModsHasCustomPortrait(portrait_id) && HostModsPortraitSheet(portrait_id, portrait);
        form.eye = form.mouth = 0;
        form.next_eye = now + 500 + animation_random(1000);
        form.next_mouth = 0;
    }
    if (!portrait_ready) return 0;
    unsigned old_eye = form.eye, old_mouth = form.mouth;
    int talking = form.page == Appearance && HostPreviewPcmPlaying();
    if (talking) {
        form.eye = 0;
    } else if (form.next_mouth) {
        form.next_eye = now + 1000 + animation_random(2000);
    } else if (now >= form.next_eye) {
        form.eye = (form.eye + 1) % 3;
        form.next_eye = now + (form.eye ? 100 + animation_random(300) : 1000 + animation_random(2000));
    }
    if (!talking) {
        form.mouth = 0;
        form.next_mouth = 0;
    } else if (!form.next_mouth) {
        form.next_mouth = now + 25 + animation_random(150);
    } else if (now >= form.next_mouth) {
        static const unsigned char next[][3] = {{1}, {0,2,3}, {1,3}, {1,2}};
        static const unsigned char counts[] = {1,3,2,2};
        form.mouth = next[form.mouth][animation_random(counts[form.mouth])];
        form.next_mouth = now + 50 + animation_random(100);
    }
    return old_eye != form.eye || old_mouth != form.mouth;
}

static void portrait_region(int x, int y, int sx, int sy, int w, int h)
{
    for (int row = 0; row < h; ++row)
        memcpy(picture + (y + row) * Width + x, portrait + (sy + row) * MercSheetWidth + sx, w * sizeof *portrait);
}

static void draw_portrait(int x, int y)
{
    if (!portrait_ready) {
        fill(x, y, 56, 50, Dark);
        return;
    }
    portrait_region(x, y, 0, 0, 56, 50);
    if (form.eye) portrait_region(x + 5, y + 5, 56, (form.eye > 3 ? 2 : (int)form.eye - 1) * 23, 46, 23);
    if (form.mouth) portrait_region(x + 5, y + 30, 102, ((int)form.mouth - 1) * 20, 46, 20);
    HostDetailedPortraitContrast(picture + y * Width + x, Width);
}

static int text_width(const char *text, unsigned font);

static void draw_appearance(void)
{
    char caption[8];
    snprintf(caption, sizeof caption, "%d",
             HostCustomMercPortraitNumber(form.draft.gender, form.draft.portrait));
    panel(47, 55, 64, 58);
    draw_portrait(51, 59);
    navigation_button(PortraitPrev, 28, 119, &back_art, 25, "<");
    navigation_button(PortraitNext, 105, 119, &next_art, 25, ">");
    styled_text_at(79, 122, 1, 2, 0xe2ceaa, 0x1c1400, caption);
    text_at(226, 55, 1, 2, Dim, HostText("STR_JAP_MERCCREATOR_VOICE", "VOICE"));
    navigation_button(VoicePrev, 171, 66, &back_art, 25, "<");
    navigation_button(VoiceNext, 256, 66, &next_art, 25, ">");
    char label[CustomVoiceKeySize + 3];
    snprintf(label, sizeof label, "%s", HostCustomMercVoiceName(form.draft.voice));
    size_t length = strlen(label);
    while (length && text_width(label, 2) > 58)
        memcpy(label + --length, "...", 4);
    text_at(226, 69, 1, 2, Ink, label);
    button(Preview, 207, 88, 38, HostText("STR_JAP_MERCCREATOR_PLAY", "PLAY"));
    text_at(226, 115, 1, 2, Dim, HostText("STR_JAP_MERCCREATOR_HAIR_COLOR", "HAIR COLOR"));
    const int left = 226 - ((CustomMercHairColourCount - 1) * 14 + 12) / 2;
    for (int i = 0; i < CustomMercHairColourCount; ++i) {
        const int x = left + i * 14, y = 129;
        const int selected = form.draft.map_colour == i + 1;
        fill(x, y, 12, 12, selected ? Accent : Dark);
        fill(x + 1, y + 1, 10, 10, Dark);
        fill(x + 2, y + 2, 8, 8, HostCustomMercMapColour(i + 1));
        control(HairColour + i, x, y, 12, 12);
    }
}

static int text_width(const char *text, unsigned font)
{
    HookRegs r = {0};
    r.eax = guest_addr(text);
    r.edx = font;
    r.eflags = 0x202;
    host_guest_call(&r, GL(loc_35880), 0, NULL);
    return (int)r.eax;
}

static void draw_enlistment(void)
{
    const int left = 109, top = 55;
    const char *question = HostText("STR_JAP_MERCCREATOR_ENLIST_THIS_MERC", "ENLIST THIS MERC?");
    int name_fits = text_width(form.draft.name, 2) <= StatsWidth - 12;
    text_at(160, 39, 1, 2, Dim, name_fits ? question : form.draft.name);
    panel(34, 58, 64, 58);
    draw_portrait(38, 62);
    if (statistics_panel_ready) {
        for (int row = 0; row < StatsHeight; ++row)
            memcpy(picture + (top + row) * Width + left, statistics_panel + row * StatsWidth,
                   StatsWidth * sizeof *picture);
    } else panel(left, top, StatsWidth, StatsHeight);
    text_at(left + StatsWidth / 2, top + 6, 1, 2, Ink, name_fits ? form.draft.name : question);
    text_at(66, 117, 1, 2, Ink, form.draft.nickname);

    /* The two columns follow the labels painted onto the original A.I.M. bio card. */
    const unsigned char *s = form.draft.stats;
    const int values[2][5] = {
        {0, s[MercHealth], s[MercAgility], s[MercDexterity], s[MercWisdom]},
        {s[MercMedical], s[MercExplosives], s[MercMechanical], s[MercMarksmanship], CustomMercStartingClass}
    };
    const char *const labels[2][5] = {
        {HostText("STR_JAP_MERCCREATOR_SALARY", "Salary"), HostText("STR_JAP_MERCCREATOR_HEALTH", "Health"), HostText("STR_JAP_MERCCREATOR_AGILITY", "Agility"), HostText("STR_JAP_MERCCREATOR_DEXTERITY", "Dexterity"), HostText("STR_JAP_MERCCREATOR_WISDOM", "Wisdom")},
        {HostText("STR_JAP_MERCCREATOR_MEDICAL", "Medical"), HostText("STR_JAP_MERCCREATOR_EXPLOSIVES", "Explosives"), HostText("STR_JAP_MERCCREATOR_MECHANICAL", "Mechanical"), HostText("STR_JAP_MERCCREATOR_MRKSMNSHIP", "Mrksmnship"), HostText("STR_JAP_MERCCREATOR_EXP_CLASS", "Exp. Class")}
    };
    for (int col = 0; col < 2; ++col) {
        int x = left + 7 + 75 * col;
        for (int row = 0; row < 5; ++row) {
            char value[12];
            int y = top + 19 + row * 9;
            snprintf(value, sizeof value, "%d", values[col][row]);
            if (!statistics_panel_ready) text_at(x, y, 0, 1, Dim, labels[col][row]);
            text_at(x + 68 - text_width(value, 2), y, 0, 2, Ink, value);
        }
    }
}

static void render(void)
{
    control_count = 0;
    controls_page = form.page;
    memcpy(picture, paper, sizeof picture);
    panel_frame(14, 34, 292, 128);
    if (form.page == Identity) {
        text_at(36, 45, 0, 2, Dim, HostText("STR_JAP_MERCCREATOR_FULL_NAME", "FULL NAME"));
        input_field(Name, 36, 56, 248, form.draft.name);
        text_at(36, 82, 0, 2, Dim, HostText("STR_JAP_MERCCREATOR_NICKNAME", "NICKNAME"));
        input_field(Nickname, 36, 93, 128, form.draft.nickname);
        text_at(36, 117, 0, 2, Dim, HostText("STR_JAP_MERCCREATOR_GENDER", "GENDER"));
        checkbox(Male, 37, 128, !form.draft.gender, HostText("STR_JAP_MERCCREATOR_MALE", "Male"));
        checkbox(Female, 126, 128, form.draft.gender, HostText("STR_JAP_MERCCREATOR_FEMALE", "Female"));
    } else if (form.page == Attributes) draw_attributes();
    else if (form.page == Quirks) draw_quirks();
    else if (form.page == Appearance) draw_appearance();
    else draw_enlistment();
    const int button_y = FooterCenterY + 1 - ButtonHeight / 2;
    const int arrow_y = button_y - 1;
    const int left = 22, right = Width - left;
    if (form.notice) text_at(160, FooterCenterY - 5, 1, 2, Accent, form.notice);
    if (form.page == Confirm) {
        navigation_button(Cancel, left, button_y, &no_art, 38, HostText("STR_JAP_MERCCREATOR_NO", "NO"));
        navigation_button(Back, 147, arrow_y, &back_art, 25, "<");
        char price[16];
        if (CustomMercFee >= 1000)
            snprintf(price, sizeof price, "$%d,%03d", CustomMercFee / 1000, CustomMercFee % 1000);
        else snprintf(price, sizeof price, "$%d", CustomMercFee);
        int width = text_width(price, 2) + 10;
        if (width < 38) width = 38;
        button(Continue, right - width, button_y, width, price);
    } else {
        navigation_button(Cancel, left, button_y, &exit_art, 38, HostText("STR_JAP_MERCCREATOR_EXIT", "EXIT"));
        if (form.page > Identity) navigation_button(Back, right - 57, arrow_y, &back_art, 25, "<");
        navigation_button(Continue, right - 25, arrow_y, &next_art, 25, ">");
    }
    form.dirty = 0;
    ++picture_revision;
}

static void click_sound(void)
{
    HookRegs r = { 0 };
    r.eflags = 0x202;
    host_guest_call(&r, GL(loc_5C8A0), 0, NULL);
}

static int clean_name(char *name)
{
    size_t n = strlen(name);
    while (n && name[n - 1] == ' ') name[--n] = 0;
    size_t start = strspn(name, " ");
    if (start) memmove(name, name + start, n - start + 1);
    return name[0] != 0;
}

static void set_stat(int stat, int value)
{
    int old = form.draft.stats[stat];
    if (value < 0) value = 0;
    if (value > CustomMercStatMax) value = CustomMercStatMax;
    do {
        form.draft.stats[stat] = (unsigned char)value;
        if (HostCustomMercPointsUsed(&form.draft) <= CustomMercBudget) break;
    } while (value-- > old);
}

static void change_gender(int gender)
{
    if (form.draft.gender != gender) {
        form.draft.gender = (unsigned char)gender;
        form.draft.voice = (unsigned char)HostCustomMercVoiceStep(gender, -1, 1);
        form.draft.portrait = (unsigned char)HostCustomMercPortraitStep(gender, -1, 1);
    }
}

static void move_page(int direction)
{
    form.page += direction;
    if (!QuirksPageEnabled && form.page == Quirks) form.page += direction;
}

static void activate(int id)
{
    if (!id) return;
    form.play_click = 1;
    form.notice = NULL;
    if (form.page == Appearance && (id == Cancel || id == Back || id == Continue))
        form.preview_request = -1;
    if (id == Cancel) form.page = 0;
    else if (id == Back) move_page(-1);
    else if (id == Continue) {
        if (form.page == Identity && (!clean_name(form.draft.name) || !clean_name(form.draft.nickname)))
            form.notice = HostText("STR_JAP_MERCCREATOR_ENTER_A_NAME_AND_NICKNAME", "Enter a name and nickname.");
        else if (form.page == Attributes && !form.draft.stats[MercHealth])
            form.notice = HostText("STR_JAP_MERCCREATOR_HEALTH_MUST_BE_AT_LEAST_1_TO_ENLIST", "Health must be at least 1 to enlist.");
        else if (form.page == Appearance && !HostModsHasCustomPortrait(form.draft.portrait))
            form.notice = HostText("STR_JAP_MERCCREATOR_NO_PORTRAIT_AVAILABLE", "No portrait available.");
        else if (form.page == Confirm) {
            form.draft.body_picture = (unsigned char)HostCustomMercBodyPicture(form.draft.gender,
                                                                               form.draft.stats[MercHealth]);
            form.accepted = 1;
            form.page = 0;
        } else move_page(1);
    } else if (id == Name || id == Nickname) form.focus = id;
    else if (id == Male || id == Female) change_gender(id == Female);
    else if (id == QuirkPrev || id == QuirkNext) {
        int q = selected_quirk();
        form.draft.quirk = (unsigned char)quirks[(q + QuirkCount + (id == QuirkNext ? 1 : -1)) % QuirkCount].id;
    } else if (id == PortraitPrev || id == PortraitNext)
        form.draft.portrait = (unsigned char)HostCustomMercPortraitStep(form.draft.gender, form.draft.portrait,
                                                                         id == PortraitNext ? 1 : -1);
    else if (id == VoicePrev || id == VoiceNext) {
        form.draft.voice = (unsigned char)HostCustomMercVoiceStep(form.draft.gender, form.draft.voice,
                                                                       id == VoiceNext ? 1 : -1);
        form.preview_request = form.draft.voice;
    } else if (id == Preview) form.preview_request = form.draft.voice;
    else if (id >= HairColour && id < HairColour + CustomMercHairColourCount)
        form.draft.map_colour = (unsigned char)(1 + id - HairColour);
    else if (id >= Plus && id < Plus + MercStatCount)
        set_stat(id - Plus, form.draft.stats[id - Plus] + 1);
    else if (id >= Minus && id < Minus + MercStatCount)
        set_stat(id - Minus, form.draft.stats[id - Minus] - 1);
    form.dirty = 1;
}

static int hit(int x, int y)
{
    if (controls_page != form.page) return 0;
    for (int i = control_count - 1; i >= 0; --i) {
        const Control *c = &controls[i];
        if (x >= c->x && x < c->x + c->w && y >= c->y && y < c->y + c->h)
            return c->id;
    }
    return 0;
}

static void drag_stat(int x)
{
    int stat = form.drag;
    int track = (stat < 4 ? 24 : 169) + 22;
    set_stat(stat, (x - track) * CustomMercStatMax / 84);
    form.notice = NULL;
    form.dirty = 1;
}

void HostCustomMercMouse(unsigned event, int x, int y)
{
    if (!form.page) return;
    form.mx = x; form.my = y;
    if (event == 2) {
        form.pressed = hit(x, y);
        if (form.pressed >= Slider && form.pressed < Slider + MercStatCount) {
            form.drag = form.pressed - Slider;
            drag_stat(x);
        }
        form.dirty = 1;
    } else if (event == 4) {
        if (form.drag >= 0) drag_stat(x);
        else if (form.pressed && form.pressed == hit(x, y)) activate(form.pressed);
        form.pressed = 0;
        form.drag = -1;
        form.dirty = 1;
    } else if (event == 1 && form.drag >= 0) drag_stat(x);
}

void HostCustomMercKey(unsigned scan, unsigned character, unsigned modifiers)
{
    if (!form.page) return;
    if (!KeyTranslate(form.page == Confirm ? KeysWizardConfirm : KeysWizard,&scan,&character,&modifiers)) return;
    if (scan == 1) activate(Cancel);
    else if (scan == 0x1c) {
        if (form.page == Identity && form.focus == Name) {
            form.focus = Nickname;
            form.dirty = 1;
        } else activate(Continue);
    } else if (form.page == Confirm && (character == 'y' || character == 'Y'))
        activate(Continue);
    else if (form.page == Confirm && (character == 'n' || character == 'N'))
        activate(Cancel);
    else if (form.page == Identity && !(modifiers & 12)) {
        if (scan == 0x0f) form.focus = form.focus == Name ? Nickname : Name;
        else {
            char *field = form.focus == Name ? form.draft.name : form.draft.nickname;
            size_t n = strlen(field);
            size_t capacity = form.focus == Name ? sizeof form.draft.name : sizeof form.draft.nickname;
            if (scan == 0x0e && n) field[n - 1] = 0;
            else if (character >= 32 && character <= 126 && n + 1 < capacity) {
                field[n] = (char)character;
                field[n + 1] = 0;
            }
        }
        form.notice = NULL;
        form.dirty = 1;
    }
}

int HostCustomMercVisible(void) { return form.visible; }

const uint32_t *HostCustomMercPicture(int width, int height)
{
    if (!form.visible) return NULL;
    return HostModalPicture(picture, picture_revision, form.mx, form.my, width, height);
}

int HostCustomMercCreate(CustomMercDraft *draft)
{
    if (!HostDisplayActive()) return 0;
    memset(&form, 0, sizeof form);
    memset(form.draft.stats, 50, sizeof form.draft.stats);
    form.draft.voice = (unsigned char)HostCustomMercVoiceStep(0, -1, 1);
    form.draft.portrait = (unsigned char)HostCustomMercPortraitStep(0, -1, 1);
    form.draft.map_colour = 2;
    form.drag = -1;
    form.preview_request = -2;
    form.page = Identity;
    portrait_id = -1;
    form.animation_seed = (unsigned)HostOsTicks();
    form.focus = Name;
    load_art();
    form.visible = 1;
    render();
    HostDisplayReportPointer();
    HostDisplayPresent();
    while (form.page) {
        HostCustomMercPump();
        if (form.play_click) {
            form.play_click = 0;
            click_sound();
        }
        if (form.preview_request != -2) {
            HostCustomMercPreviewVoice(form.preview_request);
            form.preview_request = -2;
        }
        if (form.page) {
            int animate = (form.page == Appearance || form.page == Confirm) && advance_portrait();
            if (form.dirty) render();
            else if (animate) {
                if (form.page == Appearance) draw_portrait(51, 59);
                else draw_portrait(38, 62);
                ++picture_revision;
            }
            HostDisplayPresent();
            HostOsSleep(12);
        }
    }
    form.visible = 0;
    if (form.accepted) *draft = form.draft;
    return form.accepted;
}
