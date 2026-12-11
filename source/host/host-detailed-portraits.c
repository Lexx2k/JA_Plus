/* Detailed portraits on the tactical screen.
 *
 *     "detailedPortraits": 1     settings.json: the face in each tactical portrait box is the big
 *                                A.I.M. portrait (56 x 50) scaled into the 28 x 25 face at window
 *                                resolution, instead of the small tactical face (default 0)
 *
 * The game keeps drawing its own small face (loc_31C98: the face, the blink strip, then
 * host-tactical-mouth.c's mouth). HookDetailedPortraitPanel, right after that, notes where the
 * face went in the back buffer and which pixels it got. When the window picture is composed,
 * every face whose pixels are still on the frame is drawn again from the big portrait over the
 * scaled frame: a window pixel whose frame pixel is the noted face pixel (or that pixel shaded
 * by the game's remap table, a merc without action points) shows the big portrait; any other
 * (the pointer, the bleeding and status icons, the action point digits, a menu) stays as the
 * frame has it. A face the frame no longer shows at all is left alone, so nothing can stick.
 *
 * Colours: the big portrait keeps its own colours, true colour from the PNG of the data folder
 * for added and custom mercs (portraits\<id>.png, portraits\custom\<id>.png), and the game's
 * PCX with the palette stored in it for the others (HostModsPortraitTrueColour). The game's
 * shading and palette fades still reach it: each colour channel is scaled by how much darker
 * the frame shows the face pixels than the small face's own palette (FACES.PCX) has them.
 *
 * Animation: the blink of the small face (soldier byte 0x1ac below 2) shows the big portrait's
 * eye frames, and while the merc speaks (host-tactical-mouth.c) its mouth frames; with
 * "tacticalMouth" off the mouth stays closed. Dying mercs (life below 15) keep the game's face
 * and its skull. The wide view (Tab) keeps the small faces.
 *
 * Both layouts: the boxes beside the map (HostDetailedPortraitsPaint, host.c) and the floating
 * column (HostDetailedPortraitsDraw from host-portrait-overlay.c, which maps the face onto its
 * half-size box; there the window has about one pixel per portrait pixel).
 *
 * Every other screen that shows the small faces (the team list, mission preparation, the
 * equipment screen, ...) copies them out of the merc's face cache (loc_93428, filled by
 * loc_286C4) with loc_52AE0 or loc_52C98. HookDetailedPortraitBlit notes each such copy into the
 * frame or the back buffer, and those faces are drawn from the big portraits the same way (no
 * blinking there). A cache the game draws a dying frame into is left alone until it is filled
 * with a face again (HookDetailedPortraitFill).
 *
 * The detailed face uses its camo colours while the soldier's original camo counter exceeds 1.
 * JA_DETAILED_PORTRAITS=1 / 0 overrides the setting.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-custom-merc.h"
#include "host-hook.h"
#include "host-expanded-roster.h"
#include "host-merc-packs.h"
#include "host-platform.h"
#include "host-sys.h"
#include "host-zoom.h"

GUEST_LABEL(loc_93E60);   /* the back buffer */
GUEST_LABEL(loc_93E70);   /* the decoded large dialogue portrait */
GUEST_LABEL(loc_92DDF);   /* tactical view mode, also valid during modal dialogue */
GUEST_LABEL(loc_E8CBC);   /* the remap table loc_52481 shades a face with */
GUEST_LABEL(loc_100958);  /* the eight soldiers of the team */
GUEST_LABEL(loc_93428);   /* the eight face caches: 32 x 32, the small face at row 2, column 2 */
GUEST_LABEL(loc_95678);   /* the frame */
GUEST_LABEL(loc_284F0B);  /* the mouse pointer is off */
GUEST_LABEL(loc_229D00);  /* the pointer x, y (frame) */
GUEST_LABEL(loc_229D04);
GUEST_LABEL(loc_229C30);  /* the pointer picture's width, height and its x, y offset from the pointer */
GUEST_LABEL(loc_229C58);
GUEST_LABEL(loc_229C70);
GUEST_LABEL(loc_229C48);

int HostDetailedPortraitsEnabled(void);                                        /* host-mods-window.c */
int HostTacticalMouthFrame(uint32_t soldier);                                  /* host-tactical-mouth.c */
unsigned HostCustomMercPortraitAlias(unsigned merc);                           /* host-custom-merc-appearance.c */
const char *HostModsDataDir(void);                                             /* host-mods-data.c */
int HostModsPortraitTrueColour(int id, uint32_t rgb[MercSheetWidth * MercSheetHeight]); /* host-mods-data.c */
int HostModsReadPng(const char *path, unsigned char *rgba, unsigned room, unsigned *width, unsigned *height);
const unsigned char *HostTacticalFacePalette(const unsigned char **allowed);   /* host-mods-data.c */
unsigned char HostModsNearestColour(const unsigned char *palette, const unsigned char *allowed, const unsigned char *rgb);
int HostPortraitFaceRect(int x, int y, int w, int h, int width, int height, double rect[4]); /* host-portrait-overlay.c */

enum { FrameWidth = 320, FrameHeight = 200, Slots = 8,
       FaceWidth = 28, FaceHeight = 25, FacePixels = FaceWidth * FaceHeight,
       BigWidth = 56, BigHeight = 50,
       EyesX = 56, EyesW = 46, EyesH = 23, EyesAtX = 5, EyesAtY = 5,
       MouthX = 102, MouthW = 46, MouthH = 20, MouthAtX = 5, MouthAtY = 30,
       GalleryFaces = 60, Cached = GalleryFaces + 12, SoldierCamo = 0x1b1 };



/* What the game last drew into a box. */
typedef struct Face {
    int valid;
    uint32_t soldier;
    int x, y;                        /* the face's top left in the frame */
    unsigned portrait;
    int eyes;                        /* -1 open, else the eye frame of the big portrait */
    int mouth;                       /* 0 closed, else the mouth frame 1..3 */
    unsigned char pixels[FacePixels];
    unsigned char shade[256];
    int has_shade;
} Face;
static Face faces[Slots];

/* Every other screen (the team list, mission preparation, the equipment screen, ...) copies the
 * small face straight out of the merc's face cache with the game's blit routines. Those copies are
 * noted here, by the place they went to; the same test as for the tactical boxes decides whether
 * one is still on the frame. */
enum { Others = 24, CacheBytes = 32 * 32, CacheFace = 2 * 32 + 2 };
static Face others[Others], gallery_faces[GalleryFaces], pending_gallery[GalleryFaces];
static int gallery_active;
static int next_other;
typedef struct { unsigned portrait; uint8_t known, dying; } CachedFace;

/* Dying frames the game has put into the cache since it was filled: a dying merc's face keeps the
 * game's own morph and skull (the 28 x 25 frames of MORF<merc>.PCC), on every screen. */
static CachedFace cached_faces[RosterTotalSlots];
enum { DyingFrames = 10 };
static int expect_fill = -1;         /* loc_286C4 is about to fill this cache */

/* Big portrait sheets, by portrait number (loaded on the game's thread, by the hook). */
typedef struct Sheet {
    int used, valid, camo_checked, camo_available;
    unsigned portrait;
    uint32_t rgb[MercSheetWidth * MercSheetHeight];
    uint32_t camo[MercSheetWidth * MercSheetHeight];
} Sheet;
static Sheet sheets[Cached];
static int next_sheet;

void HostDetailedPortraitsResetArt(void)
{
    memset(sheets, 0, sizeof sheets);
    memset(faces, 0, sizeof faces);
    memset(others, 0, sizeof others);
    memset(gallery_faces, 0, sizeof gallery_faces);
    gallery_active = 0;
    memset(cached_faces, 0, sizeof cached_faces);
    expect_fill = -1;
}

void HostDetailedPortraitSwapCaches(unsigned field, unsigned reserve)
{
    CachedFace previous = cached_faces[field];
    cached_faces[field] = cached_faces[reserve];
    cached_faces[reserve] = previous;
}

static Sheet *sheet_for(unsigned portrait)
{
    for (int i = 0; i < Cached; ++i)
        if (sheets[i].used && sheets[i].portrait == portrait) return &sheets[i];
    Sheet *sheet = &sheets[next_sheet];
    next_sheet = (next_sheet + 1) % Cached;
    sheet->used = 1;
    sheet->portrait = portrait;
    sheet->camo_checked = 0;
    sheet->valid = HostModsPortraitTrueColour((int)portrait, sheet->rgb);
    if (!sheet->valid) fprintf(stderr, "Detailed portraits: no big portrait for %u, its small face stays\n", portrait);
    return sheet;
}

/* At loc_31DE8 (after the blink and the mouth, before the status icons): esi the soldier, the
 * face box at ebp, edi in the back buffer, the face itself at +2, +2. Keeps every register. */
void HookDetailedPortraitPanel(HookRegs *r)
{
    HOOK_COUNT();
    if (!HostDetailedPortraitsEnabled()) return;
    uint32_t soldier = r->esi;
    unsigned slot = G8(soldier + 0x17a);
    if (slot >= Slots) return;
    Face *face = &faces[slot];
    face->valid = 0;
    if (G32(GL(loc_100958) + 4 * slot) != soldier || !G8(soldier + 0x182) || GS8(soldier + 0x183) < 15 || cached_faces[slot].dying) return;
    face->portrait = HostCustomMercPortraitAlias(G8(soldier + 0x179));
    if (!sheet_for(face->portrait)->valid) return;
    face->soldier = soldier;
    face->x = (int)r->ebp + 2;
    face->y = (int)r->edi + 2;
    if (face->x < 0 || face->y < 0 || face->x + FaceWidth > FrameWidth || face->y + FaceHeight > 409) return;
    const unsigned char *back = guest_ptr(G32(GL(loc_93E60)));
    for (int y = 0; y < FaceHeight; ++y) memcpy(face->pixels + y * FaceWidth, back + (face->y + y) * FrameWidth + face->x, FaceWidth);
    uint32_t shade = G32(GL(loc_E8CBC));
    face->has_shade = shade != 0;
    if (shade) memcpy(face->shade, guest_ptr(shade), sizeof face->shade);
    int mouth = HostTacticalMouthFrame(soldier);
    int blink = GS8(soldier + 0x1ac);
    /* the small face's two blink strips: 0 the closed eyes (also a merc out cold), 1 half closed;
       the big sheet's eye frames are closed, half closed, nearly open. A merc who speaks keeps
       his eyes open (as host-tactical-mouth.c draws it). */
    face->eyes = mouth >= 0 || blink >= 2 ? -1 : blink <= 0 ? 0 : 1;
    face->mouth = mouth > 0 ? mouth : 0;
    face->valid = 1;
}

/* In loc_28721, before loc_286C4 copies merc [esp+4]'s small face into the face cache of slot
 * [esp+8] (after the roster patch's own hook). Keeps every register. */
void HookDetailedPortraitFill(HookRegs *r)
{
    HOOK_COUNT();
    if (!HostDetailedPortraitsEnabled()) return;
    unsigned slot = HOOK_STACK(r, 2) & 0xffu, merc = HOOK_STACK(r, 1) & 0xffu;
    if (slot >= RosterFieldSlots) {
        if (slot < RosterFirstReserve || slot >= RosterFirstReserve + RosterReserveSlots) return;
        slot = RosterFieldSlots + slot - RosterFirstReserve;
    }
    cached_faces[slot].portrait = HostCustomMercPortraitAlias(merc);
    cached_faces[slot].known = 0;
    cached_faces[slot].dying = 0;
    expect_fill = (int)slot;
}

static int cache_of(uint32_t address, uint32_t *offset)
{
    for (int slot = 0; slot < RosterTotalSlots; ++slot) {
        uint32_t base = G32(GL(loc_93428) + 4u * HostRosterActorSlot((unsigned)slot));
        if (base && address - base < CacheBytes) { *offset = address - base; return slot; }
    }
    return -1;
}

/* Where address lies in the frame or the back buffer (both 320 bytes a line), or 0. */
static int frame_place(uint32_t address, int *x, int *y)
{
    const uint32_t buffers[2] = { G32(GL(loc_95678)), G32(GL(loc_93E60)) };
    const uint32_t lines[2] = { 409, FrameHeight };
    for (int i = 0; i < 2; ++i) {
        uint32_t offset = address - buffers[i];
        if (!buffers[i] || offset >= lines[i] * FrameWidth) continue;
        *x = (int)(offset % FrameWidth);
        *y = (int)(offset / FrameWidth);
        return *x + FaceWidth <= FrameWidth && *y + FaceHeight <= (int)lines[i];
    }
    return 0;
}

static void set_static_face(Face *face, unsigned portrait, uint32_t soldier, int x, int y,
                            const unsigned char *source, int stride, uint32_t shade)
{
    face->soldier = soldier;
    face->x = x;
    face->y = y;
    face->portrait = portrait;
    face->eyes = -1;
    face->mouth = 0;
    for (int row = 0; row < FaceHeight; ++row)
        memcpy(face->pixels + row * FaceWidth, source + row * stride, FaceWidth);
    face->has_shade = shade != 0;
    if (shade) memcpy(face->shade, guest_ptr(shade), sizeof face->shade);
    face->valid = 1;
}

static void remember_other(unsigned portrait, uint32_t soldier, int x, int y, const unsigned char *source,
                           int stride, uint32_t shade)
{
    if (!sheet_for(portrait)->valid) return;
    Face *face = NULL;
    for (int i = 0; i < Others && !face; ++i)
        if (others[i].valid && others[i].x == x && others[i].y == y) face = &others[i];
    if (!face) { face = &others[next_other]; next_other = (next_other + 1) % Others; }
    set_static_face(face, portrait, soldier, x, y, source, stride, shade);
}

void HostDetailedPortraitGalleryReset(int active)
{
    gallery_active = active;
    if (active) memcpy(gallery_faces, pending_gallery, sizeof gallery_faces);
    memset(pending_gallery, 0, sizeof pending_gallery);
}

void HostDetailedPortraitGalleryFace(unsigned cell, unsigned portrait, int x, int y,
                                     const unsigned char *source, int stride, uint32_t shade)
{
    if (cell >= GalleryFaces) return;
    set_static_face(&pending_gallery[cell], HostCustomMercPortraitAlias(portrait), 0,
                    x, y, source, stride, shade);
}

/* A host-drawn personnel page copies its cache pixels without a guest blit. */
void HostDetailedPortraitRemember(uint32_t soldier, const unsigned char *frame, int x, int y, uint32_t shade)
{
    if (!HostDetailedPortraitsEnabled() || GS8(soldier + 0x183) <= 0 ||
        x < 0 || y < 0 || x + FaceWidth > FrameWidth || y + FaceHeight > FrameHeight) return;
    remember_other(HostCustomMercPortraitAlias(G8(soldier + 0x179)), soldier, x, y,
                   frame + y * FrameWidth + x, FrameWidth, shade);
}

/* At the start of loc_52AE0 (copy) and loc_52C98 (copy without colour 0): eax the destination,
 * edx the source, ebx x ecx pixels, the destination's and the source's bytes per line on the
 * stack. Notes face copies out of a cache, and keeps track of what each cache holds. Keeps every
 * register. */
void HookDetailedPortraitBlit(HookRegs *r)
{
    HOOK_COUNT();
    if (!HostDetailedPortraitsEnabled()) return;
    uint32_t dest = r->eax, source = r->edx, at_dest, at_source;
    int into = cache_of(dest, &at_dest), from = cache_of(source, &at_source);
    if (into >= 0) {
        if (into == expect_fill && at_dest == CacheFace) {
            cached_faces[into].known = 1;            /* loc_286C4: the merc's own small face */
            expect_fill = -1;
        } else if (from >= 0 && at_source == at_dest) {
            cached_faces[into].portrait = cached_faces[from].portrait;   /* a whole cache moved (mercs swapped) */
            cached_faces[into].known = cached_faces[from].known;
            cached_faces[into].dying = cached_faces[from].dying;
        } else if (at_dest == CacheFace && from < 0 && r->ebx == FaceWidth && r->ecx == FaceHeight) {
            /* loc_3A5D7: the next of the ten dying frames (MORF<merc>.PCC) over the face */
            if (cached_faces[into].dying < DyingFrames) ++cached_faces[into].dying;
        } else if (at_dest < CacheFace + 25 * 32 && from != into && into != expect_fill) {
            cached_faces[into].known = 0;            /* something else drawn into the face */
        }
        return;
    }
    int x, y;
    if (from < 0 || at_source != CacheFace || r->ebx != FaceWidth || r->ecx != FaceHeight ||
        HOOK_STACK(r, 1) != FrameWidth || HOOK_STACK(r, 2) != 32 || !cached_faces[from].known || !frame_place(dest, &x, &y))
        return;
    if (cached_faces[from].dying) return;
    remember_other(cached_faces[from].portrait, HostRosterRecord((unsigned)from), x, y,
                   guest_ptr(source), 32, G32(GL(loc_E8CBC)));
}

/* The big face as shown now: the face, eye and mouth frames pasted over it. */
static void compose_big(const Face *face, const uint32_t *sheet, uint32_t big[BigWidth * BigHeight])
{
    for (int y = 0; y < BigHeight; ++y) memcpy(big + y * BigWidth, sheet + y * MercSheetWidth, BigWidth * sizeof *big);
    if (face->eyes >= 0)
        for (int y = 0; y < EyesH; ++y)
            memcpy(big + (EyesAtY + y) * BigWidth + EyesAtX, sheet + (face->eyes * EyesH + y) * MercSheetWidth + EyesX, EyesW * sizeof *big);
    if (face->mouth > 0)
        for (int y = 0; y < MouthH; ++y)
            memcpy(big + (MouthAtY + y) * BigWidth + MouthAtX, sheet + ((face->mouth - 1) * MouthH + y) * MercSheetWidth + MouthX, MouthW * sizeof *big);
}

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

/* The big face at (u, v) in its own pixels, footprint fu x fv: averaged over the footprint when
   that is larger than a pixel, bilinear otherwise. Channels in rgb[3]. */
static void sample(const uint32_t *big, double u, double v, double fu, double fv, double rgb[3])
{
    rgb[0] = rgb[1] = rgb[2] = 0;
    if (fu <= 1.0 && fv <= 1.0) {
        double x = clampd(u - 0.5, 0, BigWidth - 1), y = clampd(v - 0.5, 0, BigHeight - 1);
        int x0 = (int)x, y0 = (int)y, x1 = x0 + 1 < BigWidth ? x0 + 1 : x0, y1 = y0 + 1 < BigHeight ? y0 + 1 : y0;
        double ax = x - x0, ay = y - y0;
        const uint32_t c[4] = { big[y0 * BigWidth + x0], big[y0 * BigWidth + x1], big[y1 * BigWidth + x0], big[y1 * BigWidth + x1] };
        const double w[4] = { (1 - ax) * (1 - ay), ax * (1 - ay), (1 - ax) * ay, ax * ay };
        for (int i = 0; i < 4; ++i) {
            rgb[0] += (c[i] >> 16 & 0xff) * w[i];
            rgb[1] += (c[i] >> 8 & 0xff) * w[i];
            rgb[2] += (c[i] & 0xff) * w[i];
        }
        return;
    }
    double x0 = clampd(u - fu / 2, 0, BigWidth), x1 = clampd(u + fu / 2, 0, BigWidth);
    double y0 = clampd(v - fv / 2, 0, BigHeight), y1 = clampd(v + fv / 2, 0, BigHeight);
    double total = 0;
    for (int row = (int)y0; row < BigHeight && row < y1; ++row) {
        double wy = (y1 < row + 1.0 ? y1 : row + 1.0) - (y0 > row ? y0 : (double)row);
        for (int col = (int)x0; col < BigWidth && col < x1; ++col) {
            double w = wy * ((x1 < col + 1.0 ? x1 : col + 1.0) - (x0 > col ? x0 : (double)col));
            if (w <= 0) continue;
            uint32_t c = big[row * BigWidth + col];
            rgb[0] += (c >> 16 & 0xff) * w;
            rgb[1] += (c >> 8 & 0xff) * w;
            rgb[2] += (c & 0xff) * w;
            total += w;
        }
    }
    if (total > 0) for (int i = 0; i < 3; ++i) rgb[i] /= total;
}

static double luma(uint32_t c) { return 0.299 * (c >> 16 & 0xff) + 0.587 * (c >> 8 & 0xff) + 0.114 * (c & 0xff); }

static int face_has_camo(const Face *face)
{
    uint32_t soldier = face->soldier;
    return soldier && GS8(soldier + 0x183) > 0 && G8(soldier + SoldierCamo) > 1 &&
           HostCustomMercPortraitAlias(G8(soldier + 0x179)) == face->portrait;
}

static int camo_filename(const char *name, int is_dir, void *out)
{
    if (!is_dir) host_strcpy(out, HOST_MAX_PATH, name);
    return 0;
}

/* The suffix identifies the source RGB sheet, including the animation strips. Replacing
 * the original with differently animated artwork requires a matching camo sheet. */
static int camo_path(char path[HOST_MAX_PATH], unsigned portrait, unsigned long hash)
{
    const char *pack = HostMercPackFolder(portrait);
    if (pack)
        return host_snprintf(path, HOST_MAX_PATH, "%s" HOST_SEP "portrait-camo-%08lx.png", pack, hash) >= 0;
    const char *data = HostModsDataDir();
    if (!data) return 0;
    if (HostIsCustomPortrait(portrait))
        return HostCustomPortraitPath(path, HOST_MAX_PATH, portrait, "-camo");
    char folder[HOST_MAX_PATH], pattern[32], name[HOST_MAX_PATH] = {0};
    return host_snprintf(folder, sizeof folder, "%s" HOST_SEP "portraits" HOST_SEP "camo", data) >= 0 &&
           host_snprintf(pattern, sizeof pattern, "%02u-*-%08lx.png", portrait, hash) >= 0 &&
           host_list_dir(folder, pattern, camo_filename, name) == 1 && host_wildcard_match(pattern, name) &&
           host_snprintf(path, HOST_MAX_PATH, "%s" HOST_SEP "%s", folder, name) >= 0;
}

static const uint32_t *camo_sheet(Sheet *sheet)
{
    if (sheet->camo_checked) return sheet->camo_available ? sheet->camo : NULL;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof sheet->rgb / sizeof sheet->rgb[0]; ++i)
        hash = (hash ^ sheet->rgb[i]) * 16777619u;
    char path[HOST_MAX_PATH];
    static unsigned char rgba[MercSheetWidth * MercSheetHeight * 4];
    unsigned width, height;
    sheet->camo_checked = 1;
    sheet->camo_available = camo_path(path, sheet->portrait, hash) &&
        HostModsReadPng(path, rgba, MercSheetWidth * MercSheetHeight, &width, &height) == 1 &&
        width == MercSheetWidth && height == MercSheetHeight;
    if (!sheet->camo_available) return NULL;
    const unsigned char *pixel = rgba;
    for (size_t i = 0; i < sizeof sheet->camo / sizeof sheet->camo[0]; ++i, pixel += 4)
        sheet->camo[i] = (uint32_t)pixel[0] << 16 | (uint32_t)pixel[1] << 8 | pixel[2];
    return sheet->camo;
}

/* Field dialogue grows its own 8-bit copy of the large portrait. The painted frames cover that
 * sheet for the duration of the dialogue. Native drawing still handles the grow, blink and
 * mouth copies. The next portrait load and the original tactical face cache use their own art. */
static uint32_t speech_sheet_address;
static unsigned char speech_sheet[MercSheetWidth * MercSheetHeight];

void HookDetailedPortraitSpeechStart(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t soldier = r->esi;
    if (speech_sheet_address || !HostDetailedPortraitsEnabled() ||
        G8(GL(loc_92DDF)) >= 2 || GS8(soldier + 0x183) < 15 || G8(soldier + SoldierCamo) <= 1)
        return;
    unsigned slot = G8(soldier + 0x17a);
    if (slot >= Slots || G32(GL(loc_100958) + 4 * slot) != soldier) return;
    uint32_t address = G32(GL(loc_93E70));
    if (!address) return;
    Sheet *sheet = sheet_for(HostCustomMercPortraitAlias(G8(soldier + 0x179)));
    if (!sheet->valid) return;
    const uint32_t *painted = camo_sheet(sheet);
    if (!painted) return;
    const uint32_t *live = HostPalette();
    unsigned char palette[256 * 3], allowed[256];
    for (int i = 0; i < 256; ++i) {
        palette[i * 3] = (unsigned char)(live[i] >> 16);
        palette[i * 3 + 1] = (unsigned char)(live[i] >> 8);
        palette[i * 3 + 2] = (unsigned char)live[i];
        allowed[i] = i > 0 && i < 255;
    }
    unsigned char *native = guest_ptr(address);
    memcpy(speech_sheet, native, sizeof speech_sheet);
    speech_sheet_address = address;
    for (size_t i = 0; i < sizeof speech_sheet; ++i) {
        if (painted[i] == sheet->rgb[i]) continue;
        const unsigned char rgb[3] = { (unsigned char)(painted[i] >> 16), (unsigned char)(painted[i] >> 8),
                                       (unsigned char)painted[i] };
        native[i] = HostModsNearestColour(palette, allowed, rgb);
    }
}

void HookDetailedPortraitSpeechEnd(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (!speech_sheet_address) return;
    memcpy(guest_ptr(speech_sheet_address), speech_sheet, sizeof speech_sheet);
    speech_sheet_address = 0;
}

/* Extra contrast of the detailed portraits, in percent (0 = the portraits as painted, at most 50).
   Balanced here, not in settings.json; JA_DETAILED_CONTRAST=<percent> overrides it for test runs. */
enum { ContrastPercent = 20 };

static double contrast_amount(void)
{
    static int known = -1;
    if (known < 0) {
        char value[8];
        known = ContrastPercent;
        if (host_getenv("JA_DETAILED_CONTRAST", value, sizeof value) > 0) known = atoi(value);
        if (known < 0) known = 0;
        if (known > 50) known = 50;
    }
    return known / 100.0;
}

/* Worked out in true colour, so no colour of the 256 is lost. The brightness follows an S curve
   around the face's own mean brightness (the darks a little darker, the lights a little lighter,
   the ends eased so nothing clips hard), and the colour moves with it, a quarter as much again in
   saturation. */
static void contrast(double rgb[3], double pivot)
{
    const double amount = contrast_amount();
    if (amount <= 0) return;
    double y = 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2];
    /* distance from the pivot, as a fraction of the room on that side */
    double room = y >= pivot ? 255 - pivot : pivot, t = room > 0 ? (y - pivot) / room : 0;
    double s = t < 0 ? -t : t;
    double curved = s + amount * s * (1 - s) * 2;          /* steeper through the middle, flat at the ends */
    double target = pivot + (t < 0 ? -curved : curved) * room;
    double saturation = 1 + amount / 4;
    for (int k = 0; k < 3; ++k) rgb[k] = clampd(target + (rgb[k] - y) * saturation, 0, 255);
}

static double portrait_pivot(const uint32_t *pixels, int stride)
{
    double sum = 0;
    for (int y = 0; y < BigHeight; ++y)
        for (int x = 0; x < BigWidth; ++x)
            sum += luma(pixels[y * stride + x]);
    return sum / (BigWidth * BigHeight);
}

/* The merc creator draws the same full-size face with no tactical lighting. */
void HostDetailedPortraitContrast(uint32_t *pixels, int stride)
{
    if (contrast_amount() <= 0) return;
    double pivot = portrait_pivot(pixels, stride);
    for (int y = 0; y < BigHeight; ++y) {
        for (int x = 0; x < BigWidth; ++x) {
            uint32_t *pixel = pixels + y * stride + x;
            double rgb[3] = { *pixel >> 16 & 0xff, *pixel >> 8 & 0xff, *pixel & 0xff };
            contrast(rgb, pivot);
            uint32_t out = 0;
            for (int k = 0; k < 3; ++k) out = out << 8 | (uint32_t)(rgb[k] + 0.5);
            *pixel = (*pixel & 0xff000000u) | out;
        }
    }
}

/* Is the frame pixel this face pixel, as drawn or as shaded? */
static int shows(const Face *face, int i, unsigned char pixel)
{
    return pixel == face->pixels[i] || (face->has_shade && pixel == face->shade[face->pixels[i]]);
}

/* One face over the window picture at rect (window pixels: left, top, right, bottom). */
static int draw_face(uint32_t *pixels, int width, int height, const unsigned char *frame, const uint32_t *palette,
                      const Face *face, const double rect[4])
{
    int matched = 0, counted = 0;
    double now[3] = { 0, 0, 0 }, own[3] = { 0, 0, 0 };
    const unsigned char *allowed, *reference = HostTacticalFacePalette(&allowed);
    /* the mouse pointer's picture (an item on the pointer is up to 42 x 16) may lie over the face:
       those pixels say nothing about whether the face is still shown */
    int pl = 0, pt = 0, pr = -1, pb = -1;
    if (!G8(GL(loc_284F0B))) {
        pl = GS32(GL(loc_229D00)) + GS32(GL(loc_229C70));
        pt = GS32(GL(loc_229D04)) + GS32(GL(loc_229C48));
        pr = pl + GS32(GL(loc_229C30)) - 1;
        pb = pt + GS32(GL(loc_229C58)) - 1;
    }
    for (int y = 0; y < FaceHeight; ++y)
        for (int x = 0; x < FaceWidth; ++x) {
            int i = y * FaceWidth + x;
            int fx = face->x + x, fy = face->y + y;
            if (fx >= pl && fx <= pr && fy >= pt && fy <= pb) continue;
            ++counted;
            unsigned char pixel = frame[fy * FrameWidth + fx];
            if (!shows(face, i, pixel)) continue;
            ++matched;
            if (!reference) continue;
            uint32_t c = palette[pixel];
            now[0] += c >> 16 & 0xff; now[1] += c >> 8 & 0xff; now[2] += c & 0xff;
            for (int k = 0; k < 3; ++k) own[k] += reference[face->pixels[i] * 3 + k];
        }
    /* most of the face outside the pointer must be there: otherwise something else is shown in its
       place (and a face the pointer covers almost whole is left as the frame has it) */
    if (counted * 4 < FacePixels || matched * 10 < counted * 6) return 0;
    double factor[3];
    for (int k = 0; k < 3; ++k) {
        factor[k] = own[k] > 0 ? now[k] / own[k] : 1.0;
        if (factor[k] > 0.94) factor[k] = 1.0;   /* the tactical palette's own small differences */
    }
    Sheet *sheet = sheet_for(face->portrait);
    if (!sheet->valid) return 0;
    uint32_t big[BigWidth * BigHeight];
    compose_big(face, sheet->rgb, big);
    /* Keep the same contrast curve with camo, including on the untouched hair and background. */
    double pivot = portrait_pivot(big, BigWidth);
    const uint32_t *painted = face_has_camo(face) ? camo_sheet(sheet) : NULL;
    if (painted) compose_big(face, painted, big);
    double shown_w = rect[2] - rect[0], shown_h = rect[3] - rect[1];
    if (shown_w <= 0 || shown_h <= 0) return 0;
    double fu = BigWidth / shown_w, fv = BigHeight / shown_h;
    int left = (int)(rect[0] + 0.5), top = (int)(rect[1] + 0.5), right = (int)(rect[2] + 0.5), bottom = (int)(rect[3] + 0.5);
    for (int y = top < 0 ? 0 : top; y < bottom && y < height; ++y) {
        double v = (y + 0.5 - rect[1]) / shown_h;   /* 0..1 over the face */
        int fy = (int)(v * FaceHeight);
        if (fy < 0 || fy >= FaceHeight) continue;
        for (int x = left < 0 ? 0 : left; x < right && x < width; ++x) {
            double u = (x + 0.5 - rect[0]) / shown_w;
            int fx = (int)(u * FaceWidth);
            if (fx < 0 || fx >= FaceWidth) continue;
            int i = fy * FaceWidth + fx;
            if (!shows(face, i, frame[(face->y + fy) * FrameWidth + face->x + fx])) continue;
            double rgb[3];
            sample(big, u * BigWidth, v * BigHeight, fu, fv, rgb);
            contrast(rgb, pivot);
            uint32_t out = 0;
            for (int k = 0; k < 3; ++k) out = out << 8 | (uint32_t)clampd(rgb[k] * factor[k] + 0.5, 0, 255);
            pixels[(size_t)y * width + x] = out;
        }
    }
    return 1;
}

/* host-portrait-overlay.c, the floating column: each face onto its half-size box, before the
   pointer is drawn. frame holds the page without the pointer picture. */
void HostDetailedPortraitsDraw(uint32_t *pixels, int width, int height, const unsigned char *frame, const uint32_t *palette)
{
    if (!HostDetailedPortraitsEnabled()) return;
    for (int slot = 0; slot < Slots; ++slot) {
        double rect[4];
        if (!faces[slot].valid || faces[slot].y < FrameHeight) continue;
        if (HostPortraitFaceRect(faces[slot].x, faces[slot].y, FaceWidth, FaceHeight, width, height, rect))
            draw_face(pixels, width, height, frame, palette, &faces[slot], rect);
    }
}

/* A transparent layer for the fixed-size HUD. The guest redraws the map and clock
 * frequently while the face rectangles, their pixels, and their lighting stay still. */
static unsigned layer_revision;
enum { LayerFaces = GalleryFaces > Slots + Others ? GalleryFaces : Slots + Others };
static int layer_visible[LayerFaces];
static struct { int x, y; } layer_at[LayerFaces];   /* where a visible face is in the layer (frame pixels) */
static unsigned layer_step;                          /* the revision made from the one before by redrawing ... */
static unsigned char layer_rows[FrameHeight];        /* ... faces in these frame rows only */

/* The frame rows whose faces changed since revision `parent`; NULL: take the whole layer as new. */
const unsigned char *HostDetailedPortraitsRows(unsigned parent)
{
    return parent && layer_step == layer_revision && layer_step == parent + 1 ? layer_rows : NULL;
}

/* The face rectangle in the window, as draw_face rounds it. */
static void face_window(int x, int y, int width, int height, int out[4])
{
    out[0] = (int)((double)x * width / FrameWidth + 0.5);
    out[1] = (int)((double)y * height / FrameHeight + 0.5);
    out[2] = (int)((double)(x + FaceWidth) * width / FrameWidth + 0.5);
    out[3] = (int)((double)(y + FaceHeight) * height / FrameHeight + 0.5);
    if (out[0] < 0) out[0] = 0;
    if (out[1] < 0) out[1] = 0;
    if (out[2] > width) out[2] = width;
    if (out[3] > height) out[3] = height;
}

static int faces_overlap(int ax, int ay, int bx, int by)
{
    return ax < bx + FaceWidth && bx < ax + FaceWidth && ay < by + FaceHeight && by < ay + FaceHeight;
}

/* A window row can round to the frame row above the face's first one. */
static void note_face_rows(int y)
{
    for (int row = y - 1; row <= y + FaceHeight; ++row)
        if (row >= 0 && row < FrameHeight) layer_rows[row] = 1;
}

static const Face *layer_face(int slot)
{
    if (gallery_active) return &gallery_faces[slot];
    return slot < Slots ? &faces[slot] : &others[slot - Slots];
}

const uint32_t *HostDetailedPortraitsLayer(int width, int height, const unsigned char *frame,
                                           const uint32_t *palette, unsigned *revision)
{
    static uint32_t *layer;
    static int lw, lh, visible, needs_refresh, previous_gallery;
    static uint32_t old_palette[256];
    static int old_pointer[4];
    static Face previous[LayerFaces];
    static unsigned char previous_camo[LayerFaces];
    static unsigned char backing[LayerFaces][FacePixels];
    *revision = 0;
    if (!HostDetailedPortraitsEnabled() || !frame || width <= 0 || height <= 0) return NULL;
    /* Wide tactical views draw the native hover portrait directly on the
     * field. Do not mix its redraws with the detailed HUD from other views. */
    if (HostZoomTacticalMode(frame) >= 2) {
        needs_refresh = 1;
        memset(layer_visible, 0, sizeof layer_visible);
        return NULL;
    }
    int all = needs_refresh || !layer || width != lw || height != lh || gallery_active != previous_gallery ||
              memcmp(old_palette,palette,sizeof old_palette), some = 0;
    unsigned char changed[LayerFaces] = {0}, drawable[LayerFaces] = {0};
    previous_gallery = gallery_active;
    int face_count = gallery_active ? GalleryFaces : Slots + Others;
    int pointer[4] = {0,0,0,0};
    if (!G8(GL(loc_284F0B))) {
        pointer[0] = GS32(GL(loc_229D00)) + GS32(GL(loc_229C70));
        pointer[1] = GS32(GL(loc_229D04)) + GS32(GL(loc_229C48));
        pointer[2] = pointer[0] + GS32(GL(loc_229C30));
        pointer[3] = pointer[1] + GS32(GL(loc_229C58));
    }
    int moved = memcmp(old_pointer,pointer,sizeof pointer) != 0;
    int any = 0;
    for (int i=0; i<face_count; ++i) {
        const Face *f = layer_face(i);
        unsigned char camo = f->valid && face_has_camo(f);
        changed[i] = previous_camo[i] != camo;
        previous_camo[i] = camo;
        if (memcmp(&previous[i],f,sizeof *f)) {
            previous[i] = *f;
            changed[i] = 1;
        }
        drawable[i] = f->valid && f->y+FaceHeight <= FrameHeight;
        if (drawable[i]) {
            any = 1;
            /* the pointer's rectangle says which pixels of the face count (draw_face) */
            for (int k=0; moved && k<2; ++k) {
                const int *p = k ? pointer : old_pointer;
                changed[i] |= p[0] < f->x+FaceWidth && p[2] > f->x && p[1] < f->y+FaceHeight && p[3] > f->y;
            }
            for (int y=0; y<FaceHeight; ++y) {
                unsigned char *old = backing[i]+y*FaceWidth;
                const unsigned char *now = frame+(f->y+y)*FrameWidth+f->x;
                if (memcmp(old,now,FaceWidth)) { memcpy(old,now,FaceWidth); changed[i] = 1; }
            }
        }
        some |= changed[i];
    }
    memcpy(old_pointer,pointer,sizeof pointer);
    if (!any) { visible=0; needs_refresh=1; memset(layer_visible,0,sizeof layer_visible); return NULL; }
    if (all) {
        if (width != lw || height != lh || !layer) {
            if ((size_t)width > SIZE_MAX/sizeof *layer/(size_t)height) return NULL;
            uint32_t *next = realloc(layer,(size_t)width*height*sizeof *layer);
            if (!next) return NULL;
            layer = next; lw = width; lh = height;
        }
        memset(layer,0xff,(size_t)width*height*sizeof *layer);
        memcpy(old_palette,palette,sizeof old_palette);
        memset(changed,1,sizeof changed);
        memset(layer_visible,0,sizeof layer_visible);
        needs_refresh = 0;
    } else if (some) {
        /* A face that shares pixels with a redrawn one is drawn again too, in the same order. */
        for (int again = 1; again;) {
            again = 0;
            for (int i=0; i<face_count; ++i) for (int j=0; changed[i] && j<face_count; ++j) {
                if (changed[j] || !drawable[j]) continue;
                const Face *f = layer_face(i), *g = layer_face(j);
                if ((drawable[i] && faces_overlap(f->x,f->y,g->x,g->y)) ||
                    (layer_visible[i] && faces_overlap(layer_at[i].x,layer_at[i].y,g->x,g->y)))
                    changed[j] = again = 1;
            }
        }
    }
    if (all || some) {
        int shown = all;
        memset(layer_rows,0,sizeof layer_rows);
        for (int i=0; !all && i<face_count; ++i) {
            if (!changed[i] || !layer_visible[i]) continue;
            int box[4];
            face_window(layer_at[i].x,layer_at[i].y,width,height,box);
            for (int y=box[1]; y<box[3]; ++y)
                memset(layer+(size_t)y*width+box[0],0xff,(size_t)(box[2]-box[0])*sizeof *layer);
            note_face_rows(layer_at[i].y);
            layer_visible[i] = 0;
            shown = 1;
        }
        visible = 0;
        for (int i=0; i<face_count; ++i) {
            const Face *f = layer_face(i);
            if (changed[i] && drawable[i]) {
                const double rect[4] = { (double)f->x*width/FrameWidth, (double)f->y*height/FrameHeight,
                    (double)(f->x+FaceWidth)*width/FrameWidth, (double)(f->y+FaceHeight)*height/FrameHeight };
                layer_visible[i] = draw_face(layer,width,height,frame,palette,f,rect);
                if (layer_visible[i]) {
                    layer_at[i].x = f->x;
                    layer_at[i].y = f->y;
                    note_face_rows(f->y);
                    shown = 1;
                }
            }
            visible |= layer_visible[i];
        }
        /* a remembered face that is not on the screen changes nothing */
        if (shown) {
            ++layer_revision;
            layer_step = all ? 0 : layer_revision;
        }
    }
    *revision = layer_revision;
    return visible ? layer : NULL;
}

int HostDetailedPortraitsOverMap(int left,int right)
{
    if (gallery_active) return 0;
    for (int i=0; i<Slots+Others; ++i) if (layer_visible[i]) {
        const Face *f = i<Slots ? &faces[i] : &others[i-Slots];
        if (f->x < right && f->x+FaceWidth > left) return 1;
    }
    return 0;
}

const uint32_t *HostDetailedPortraitsPaint(int width, int height, const unsigned char *frame, const uint32_t *palette,
                                           const uint32_t *composed)
{
    static uint32_t *picture;
    static size_t capacity;
    unsigned revision;
    const uint32_t *layer = HostDetailedPortraitsLayer(width,height,frame,palette,&revision);
    if (!layer) return composed;
    size_t cells=(size_t)width*height;
    if (cells > capacity) {
        uint32_t *next = realloc(picture,cells*sizeof *picture);
        if (!next) return composed;
        picture=next; capacity=cells;
    }
    if (composed) memcpy(picture,composed,cells*sizeof *picture);
    else HostScaleFrame(picture,width,width,height,frame,palette);
    for (int i=0; i<LayerFaces; ++i) if (layer_visible[i]) {   /* nothing else is in the layer */
        int box[4];
        face_window(layer_at[i].x,layer_at[i].y,width,height,box);
        for (int y=box[1]; y<box[3]; ++y) for (int x=box[0]; x<box[2]; ++x) {
            size_t pos=(size_t)y*width+x;
            if (layer[pos] != UINT32_MAX) picture[pos]=layer[pos];
        }
    }
    return picture;
}
