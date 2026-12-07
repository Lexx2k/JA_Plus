/* Tactical acknowledgements use the speaker's battle-sound bank. The face and
 * voice can have different donors, so resolve the soldier before its portrait.
 *
 * settings.json "tacticalMouth": 0 turns all of this off (the portraits keep only the game's own
 * blink, and the large dialogue portrait blinks while it talks, as in the original); default on.
 * JA_TACTICAL_MOUTH=0/1 overrides the file. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-custom-merc.h"
#include "host-merc-packs.h"
#include "host-hook.h"
#include "host-sys.h"

GUEST_LABEL(loc_FA958);
GUEST_LABEL(loc_100958);
GUEST_LABEL(loc_93428);
GUEST_LABEL(loc_93E60);
GUEST_LABEL(loc_92DDF);
GUEST_LABEL(loc_284F0E);
GUEST_LABEL(loc_31C98);
GUEST_LABEL(loc_320A0);
extern unsigned char guest_zoom_pic[];
unsigned HostCustomMercPortraitAlias(unsigned merc);
int HostSpeechMouthFrame(void *sample);
const unsigned char *HostTacticalFacePalette(const unsigned char **allowed);
const char *HostModsDataDir(void);
int HostModsReadPng(const char *, unsigned char *, unsigned, unsigned *, unsigned *);
unsigned char HostModsNearestColour(const unsigned char *, const unsigned char *, const unsigned char *);

enum { Width = 28, Height = 25, Pixels = Width * Height, Slots = 8 };
typedef struct MouthArt {
    int loaded;
    unsigned portrait;
    unsigned char neutral[Pixels], poses[3][Pixels];
} MouthArt;
static MouthArt art[Slots];

void HostTacticalMouthResetArt(void)
{
    memset(art, 0, sizeof art);
}
static struct {
    void *sample;
    unsigned frame, sound;
    int speaking;
} voice[Slots];
static int trace;
int HostTacticalMouthEnabled(void); /* host-mods-window.c */
/* Read by the dialogue portrait swap of patch-portraitoverlay.ps1: 0 = the original blink while
 * talking. */
uint8_t guest_tactical_mouth = 1;

/* HostModsApply(): before the game runs, so the dialogue portraits of the office and the map
 * follow the setting too. */
void HostModsLoadTacticalMouth(void)
{
    guest_tactical_mouth = (uint8_t)HostTacticalMouthEnabled();
}

/* For host-detailed-portraits.c: the mouth frame (0 closed .. 3) the soldier shows now, or -1
 * while he does not speak (always -1 with the setting off). */
int HostTacticalMouthFrame(uint32_t soldier)
{
    uint32_t offset = soldier - GL(loc_FA958);
    if (!guest_tactical_mouth || offset >= Slots * 512u || offset % 512u) return -1;
    return voice[offset / 512u].sample ? (int)voice[offset / 512u].frame : -1;
}

static int luma(uint32_t rgb)
{
    return (int)(((rgb >> 16) * 3 + ((rgb >> 8) & 255) * 6 + (rgb & 255)) / 10);
}

/* The small JA1 heads are individually cropped. Match nose, eyes and cheeks
 * on the neutral paintings before projecting motion from the hiring sheet. */
static void register_face(const MouthArt *face, const uint32_t *sheet, const unsigned char *palette,
                          int *scale, int *left, int *top)
{
    int small[Pixels], large[56*50], best = 0x7fffffff;
    for (int i = 0; i < Pixels; ++i) {
        const unsigned char *p = palette + face->neutral[i]*3;
        small[i] = (3*p[0] + 6*p[1] + p[2])/10;
    }
    for (int y = 0; y < 50; ++y)
        for (int x = 0; x < 56; ++x) large[y*56+x] = luma(sheet[y*MercSheetWidth+x]);
    /* Quarter-pixel source scale, integer offsets. Compare local contrast
     * so palette or lighting differences between these paintings cancel. */
    for (int s = 4; s <= 10; ++s) {
        int center_x = 28 - (14*s)/4, center_y = 25 - (12*s)/4;
        for (int oy = center_y-8; oy <= center_y+8; ++oy)
            for (int ox = center_x-6; ox <= center_x+6; ++ox) {
                int error = 0;
                for (int y = 4; y <= 20; y += 2) {
                    int sy = oy + (y*s)/4, sy2 = oy + ((y+2)*s)/4;
                    for (int x = 5; x <= 21; x += 2) {
                        int sx = ox + (x*s)/4, sx2 = ox + ((x+2)*s)/4;
                        if (sx < 0 || sx2 >= 56 || sy < 0 || sy2 >= 50) { error += 150; continue; }
                        int a = small[y*Width+x], b = large[sy*56+sx];
                        error += abs(a-small[y*Width+x+2] - (b-large[sy*56+sx2]));
                        error += abs(a-small[(y+2)*Width+x] - (b-large[sy2*56+sx]));
                    }
                }
                if (error < best) { best=error; *scale=s; *left=ox; *top=oy; }
            }
    }
}

static void build_art(MouthArt *face, unsigned portrait, const uint8_t *native)
{
    face->loaded = 1;
    face->portrait = portrait;
    for (int y = 0; y < Height; ++y) memcpy(face->neutral+y*Width, native+y*32, Width);
    for (int frame = 0; frame < 3; ++frame) memcpy(face->poses[frame], face->neutral, Pixels);
    const unsigned char *allowed, *palette = HostTacticalFacePalette(&allowed);
    if (!palette) return;

    char path[HOST_MAX_PATH];
    const char *dir = HostModsDataDir();
    unsigned char rgba[3*Pixels*4];
    unsigned width, height;
    const char *pack = HostMercPackFolder(portrait);
    int have_path = pack ? host_snprintf(path, sizeof path, "%s" HOST_SEP "portrait-mouth.png", pack) >= 0
                        : HostIsCustomPortrait(portrait) ? HostCustomPortraitPath(path, sizeof path, portrait, "-mouth")
                        : dir && host_snprintf(path, sizeof path, "%s" HOST_SEP "portraits" HOST_SEP "%u-mouth.png", dir, portrait) >= 0;
    if (have_path &&
        host_path_exists(path) && HostModsReadPng(path, rgba, 3*Pixels, &width, &height) == 1 &&
        width == 3*Width && height == Height) {
        for (int f = 0; f < 3; ++f)
            for (int y = 12; y < Height; ++y)
                for (int x = 0; x < Width; ++x)
                    face->poses[f][y*Width+x] = HostModsNearestColour(palette, allowed, rgba+4*((3*y+f)*Width+x));
        return;
    }

    uint32_t sheet[MercSheetWidth*MercSheetHeight];
    if (!HostModsPortraitSheet((int)portrait, sheet)) return;
    int scale = 8, left = 0, top = 0;
    register_face(face, sheet, palette, &scale, &left, &top);
    for (int y = 12; y < Height; ++y)
        for (int x = 0; x < Width; ++x) {
            int sx = left + x*scale/4, sy = top + y*scale/4, pixel = y*Width+x;
            if (sx < 5 || sx >= 50 || sy < 30 || sy >= 49) continue;
            for (int f = 0; f < 3; ++f) {
                unsigned char rgb[3];
                for (int c = 0; c < 3; ++c) {
                    int delta = 0, shift = (2-c)*8;
                    for (int dy = 0; dy <= 1; ++dy)
                        for (int dx = 0; dx <= 1; ++dx) {
                            uint32_t rest = sheet[(sy+dy)*MercSheetWidth+sx+dx];
                            uint32_t moved = sheet[(sy-30+20*f+dy)*MercSheetWidth+102+sx-5+dx];
                            delta += (int)((moved >> shift)&255) - (int)((rest >> shift)&255);
                        }
                    int value = palette[3*face->neutral[pixel]+c] + delta/4;
                    rgb[c] = (unsigned char)(value < 0 ? 0 : value > 255 ? 255 : value);
                }
                face->poses[f][pixel] = HostModsNearestColour(palette, allowed, rgb);
            }
        }
}

static int soldier_index(uint32_t soldier)
{
    uint32_t offset = soldier - GL(loc_FA958);
    return offset < Slots*512 && offset%512 == 0 ? (int)(offset/512) : -1;
}

/* After the mixer has actually started this effect. ATT and OK are selected
 * and ordered acknowledgements; HIT and DIE belong to the damage animation. */
void HookTacticalVoiceStarted(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_tactical_mouth) return;
    unsigned sound = HOOK_STACK(r, 1);
    void *sample = guest_ptr(r->edi);
    for (int i = 0; i < Slots; ++i)
        if (voice[i].sample == sample) voice[i].sample = NULL;
    unsigned bank = sound - 0x2d;
    if (bank >= Slots*4 || bank%4 >= 2) return;
    voice[bank/4].sound = sound;
    voice[bank/4].sample = sample;
    if (trace) fprintf(stderr, "[tactical-mouth] start soldier=%u sound=%u\n", bank/4, sound);
}

void HookTacticalMouthTick(HookRegs *r)
{
    HOOK_COUNT();
    if (!guest_tactical_mouth) return;
    for (int i = 0; i < Slots; ++i) {
        if (!voice[i].speaking && !voice[i].sample) continue;
        int next = voice[i].sample ? HostSpeechMouthFrame(voice[i].sample) : -1;
        int speaking = next >= 0;
        if (next < 0) { voice[i].sample = NULL; next = 0; }
        if (speaking == voice[i].speaking && (unsigned)next == voice[i].frame) continue;
        voice[i].speaking = speaking;
        voice[i].frame = (unsigned)next;
        uint32_t soldier = GL(loc_FA958) + 512u*i;
        unsigned slot = G8(soldier+0x17a);
        if (slot >= Slots || G32(GL(loc_100958)+4*slot) != soldier || !G8(soldier+0x182)) continue;
        if (trace) fprintf(stderr, "[tactical-mouth] soldier=%d slot=%u merc=%u sound=%u frame=%d\n",
                           i, slot, G8(soldier+0x179), voice[i].sound, next);
        int wide = G8(GL(loc_92DDF)) >= 2;
        /* loc_17760 shows a wide-view face only for the current highlight or
         * while its native status timer is active. Leave the terrain alone otherwise. */
        if (wide && slot != G8(GL(loc_284F0E)) && !G8(soldier+0x189) && GS32(soldier+0x1dc) <= 0) continue;
        HookRegs draw = *r;
        draw.eax = slot;
        draw.edx = 1;
        host_guest_call(&draw, wide ? GL(loc_320A0) : GL(loc_31C98), 0, NULL);
    }
}

static void paint(const HookRegs *r, unsigned char *dest, int stride)
{
    int i = soldier_index(r->esi);
    if (!guest_tactical_mouth || i < 0 || !voice[i].sample || G8(r->esi+0x189) || GS8(r->esi+0x183) < 15) return;
    unsigned slot = G8(r->esi+0x17a), portrait = HostCustomMercPortraitAlias(G8(r->esi+0x179));
    if (slot >= Slots) return;
    MouthArt *face = &art[i];
    if (!face->loaded || face->portrait != portrait) {
        uint32_t cache = G32(GL(loc_93428)+4*slot);
        if (!cache) return;
        build_art(face, portrait, guest_ptr(cache+0x42));
    }
    /* Both HUDs blit a two-row idle blink here. Keep the resting eyes visible
     * throughout the reply, including quiet syllables with a closed mouth. */
    unsigned eye_y = G8(r->esi+0x1aa);
    if (G8(r->esi+0x1ac) < 2 && eye_y + 2 <= Height) {
        for (unsigned y = eye_y; y < eye_y + 2; ++y)
            memcpy(dest + y*stride, face->neutral + y*Width, Width);
    }
    if (!voice[i].frame) return;
    const unsigned char *pose = face->poses[voice[i].frame-1];
    for (int y = 12; y < Height; ++y)
        for (int x = 0; x < Width; ++x)
            if (face->neutral[y*Width+x] != pose[y*Width+x]) dest[y*stride+x] = pose[y*Width+x];
}

/* Immediately after the native blink blit, before injury and status icons. */
void HookTacticalMouthPanel(HookRegs *r)
{
    HOOK_COUNT();
    paint(r, guest_ptr(G32(GL(loc_93E60)) + (r->edi+2)*320 + r->ebp+2), 320);
}

void HookTacticalMouthWide(HookRegs *r)
{
    HOOK_COUNT();
    paint(r, guest_zoom_pic + (r->edi+1)*960 + r->ebp+1, 960);
}

void HookTacticalMouthReset(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    memset(voice, 0, sizeof voice);
    memset(art, 0, sizeof art);
    char value[2];
    trace = host_getenv("JA_TRACE_TACTICAL_MOUTH", value, sizeof value) == 1 && value[0] == '1';
}
