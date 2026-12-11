/* Show Through: mercs and seen enemies shine through the scenery drawn over them (settings.json
 * "showThrough", off by default; patch-show-through.ps1, docs\show-through.md).
 *
 * The tactical redraw (loc_176C8) draws the map into the map picture guest_zoom_pic (PIC_STRIDE
 * bytes per row) in passes: the ground (loc_169E8), the multi-tile pieces (loc_16C48), then
 * loc_17028, which walks the tiles from the top row down and on each tile draws the soldier
 * standing there (loc_16E3C -> loc_165E8) and then the tall object of that tile (trees, walls), so
 * that objects further down cover soldiers further up; then loc_17098, the overhead layer (tree
 * tops, roofs, the path marks). Bullets, explosions (loc_17548) and the tile cursor, labels and
 * texts (loc_171E8) come after.
 *
 *   HookShowThroughSoldier  right before the soldier's blit (call loc_52425 in loc_165E8): the
 *                           blit's ten arguments are on the stack. Every opaque pixel of a
 *                           merc (slots 0-7) or of a seen enemy (slots 40-47 with +0x9C above 0,
 *                           the byte the drawing routine itself tests) goes into the soldier layer
 *                           with its colour; the pixels of any other soldier clear it there (he
 *                           stands in front); shadow pixels shade the layer colour as the blit
 *                           shades the picture. A copy of the picture around him as the blit will
 *                           leave it is kept.
 *   HookShowThroughTexts    at the end of loc_165E8 (loc_1697F): the texts loc_165E8 draws after
 *                           the sprite (name, hit numbers; at 1x they go into the picture) are not
 *                           scenery: layer pixels they changed are dropped.
 *   HookShowThroughApply    after loc_17098: where the picture no longer shows the layer colour,
 *                           scenery was drawn over the soldier. Those pixels (place, soldier
 *                           colour, scenery colour) are collected; the layer is cleared. It also
 *                           reads the setting (once, again after the settings screen wrote it).
 *   HookShowThroughPublish  at the end of every redraw pass (loc_17B22): the collected pixels
 *                           become the ones the window shows.
 * Tactical camouflage uses the same layer to tint uniform pixels in the true-color window.
 * The indexed picture supplies the skin shading and an olive vest ramp for popup backgrounds.
 * The window blends a covered soldier over the scenery
 * half and half in true colour (host-zoom.c): at 1x each covered frame pixel (the frame shows the
 * view 1:1 at the view's place), zoomed out each covered view pixel inside the box filter. A pixel
 * is blended only while it still shows the scenery colour it was covered by (a bullet, the cursor
 * or a text drawn over it later stays as it is); at 1x nothing is blended when fewer than three in
 * four still do (another screen is up, or the frame is from another pass). Enemies that the game
 * does not draw (not seen) never reach the layer. The sector overview (loc_23A80) draws no soldier
 * sprites.
 */
#include "host-hook.h"
#include "host-zoom.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

GUEST_LABEL(loc_229CB8);   /* the view in the frame: left */
GUEST_LABEL(loc_229CC4);   /* top */
GUEST_LABEL(loc_229CBC);   /* width (pixels) */
GUEST_LABEL(loc_229CC0);   /* height */
GUEST_LABEL(loc_E8C48);   /* pointers to the native color tables */

int HostShowThroughEnabled(void);   /* host-mods-window.c */

enum { PicStride = HostZoomPictureStride, PicRows = HostZoomPictureRows + HostZoomSpillRows,
       ViewLeft = 32, ViewTop = 28, MaxRects = 160, MaxSprite = 64,
       TextLeft = 56, TextRight = 56, TextUp = 24, TextDown = 28,
       SaveWidth = MaxSprite + TextLeft + TextRight, SaveHeight = MaxSprite + TextUp + TextDown,
       Merc = 8, FirstEnemy = 40, EnemyEnd = 48, Seen = 0x09c, Slot = 0x17a };

extern unsigned char guest_zoom_pic[];   /* host-zoom.c */
static int show_through;

enum { LayerShine = 1, LayerVest = 2, LayerCovered = 4 };
enum { VestFirst = 245, VestLast = 254, WhiteFirst = 103, WhiteLast = 112 };
static unsigned char camo_storage[511];

typedef struct Rect { int left, top, right, bottom; } Rect;

static unsigned char layer_mark[PicStride * PicRows], layer_colour[PicStride * PicRows],
                     layer_tint[PicStride * PicRows];
static Rect rects[MaxRects];
static unsigned char rect_slots[MaxRects];   /* for JA_SHOW_THROUGH_LOG */
static signed char rect_seen[MaxRects];
static int rect_count, rects_lost;
/* the picture around the last soldier right after his blit (HookShowThroughTexts) */
static unsigned char saved[SaveWidth * SaveHeight];
static Rect saved_rect;
static int saved_valid;

static void clip(Rect *r)
{
    if (r->left < 0) r->left = 0;
    if (r->top < 0) r->top = 0;
    if (r->right > PicStride) r->right = PicStride;
    if (r->bottom > PicRows) r->bottom = PicRows;
}

static int white_vest(uint32_t colours)
{
    return G8(colours + VestFirst) == WhiteFirst && G8(colours + VestLast) == WhiteLast;
}

/* Use a private, aligned palette for each camouflaged soldier's native blit. */
void HookTacticalCamo(HookRegs *r)
{
    enum { SoldierColourEffect = 0x1ad, SoldierCamo = 0x1b1, SkinPalette = 7 };
    unsigned slot = G8(r->esi + Slot);
    int enemy = slot >= FirstEnemy && slot < EnemyEnd;
    /* Enemies can spawn with one day of camo. Mercs use the portrait threshold. */
    if (!enemy && G8(r->esi + SoldierCamo) <= 1) return;
    /* Death changes the sprite frame, while the body keeps its camo value. */
    if (G8(r->esi + SoldierColourEffect)) return;
    uint32_t normal = HOOK_STACK(r, 6) & ~0xffu;
    uint32_t dark = G32(GL(loc_E8C48) + SkinPalette * 4u) & ~0xffu;
    if (!normal || !dark) return;

    unsigned char *map = guest_ptr((guest_addr(camo_storage) + 255u) & ~0xffu);
    memcpy(map, guest_ptr(normal), 256);
    /* Bright skin ramps. Keep the shared dark browns and the red-brown
       clothing shades (including 98 and 159) in the original palette. */
    memcpy(map + 61, guest_ptr(dark + 61), 14);
    memcpy(map + 87, guest_ptr(dark + 87), 11);
    memcpy(map + 99, guest_ptr(dark + 99), 3);
    /* All hair colors and bare scalps use source shades 1 through 10. */
    static const unsigned char olive_ramp[] = {248, 250, 250, 251, 252, 252, 253, 253, 254, 0};
    memcpy(map + 1, olive_ramp, sizeof olive_ramp);
    /* Dialogue, notices and other popups can copy the indexed field without
       the window's true-color pass. Bake the vest into that field as well. */
    if (!white_vest(normal)) {
        memcpy(map + VestFirst, olive_ramp, sizeof olive_ramp);
    }
    HOOK_STACK(r, 6) = guest_addr(map);
    HOOK_COUNT();
}

void HookShowThroughSoldier(HookRegs *r)
{
    saved_valid = 0;
    uint32_t colours = HOOK_STACK(r, 6) & ~0xffu;
    int camo = colours == ((guest_addr(camo_storage) + 255u) & ~0xffu);
    /* The native selected palette maps the vest to the white ramp. Keep
       that highlight for both single and group selection. */
    int tint_vest = camo && !white_vest(colours);
    if (!show_through && !tint_vest && !rect_count) return;
    HOOK_COUNT();
    /* loc_52425's arguments, before the call (the routine changes the strides and counts the
       height down in place): dest, source, width, height, dest stride, source stride, colour
       table, transparent colour, shade table, shadow colour. The tables are 256-aligned: the
       routine replaces their low byte by the pixel. */
    uint32_t dest = HOOK_STACK(r, 0), source = HOOK_STACK(r, 1);
    int width = (int)HOOK_STACK(r, 2), height = (int)HOOK_STACK(r, 3);
    int dest_stride = (int)HOOK_STACK(r, 4), source_stride = (int)HOOK_STACK(r, 5);
    uint32_t shades = HOOK_STACK(r, 8) & ~0xffu;
    unsigned transparent = HOOK_STACK(r, 7) & 0xff, shadow = HOOK_STACK(r, 9) & 0xff;
    uint32_t pic = guest_addr(guest_zoom_pic);
    if (dest_stride != PicStride || width <= 0 || height <= 0 || width > MaxSprite || height > MaxSprite ||
        dest < pic || dest - pic >= (uint32_t)(PicStride * PicRows)) return;
    int x0 = (int)((dest - pic) % PicStride), y0 = (int)((dest - pic) / PicStride);
    if (x0 + width > PicStride || y0 + height > PicRows) return;

    /* the picture around him as it will be right after the blit, before loc_165E8 writes its
       texts (HookShowThroughTexts): a copy now, with the blit done on the copy below */
    saved_rect = (Rect){ x0 - TextLeft, y0 - TextUp, x0 + width + TextRight, y0 + height + TextDown };
    clip(&saved_rect);
    int w = saved_rect.right - saved_rect.left;
    for (int y = saved_rect.top; y < saved_rect.bottom; ++y)
        memcpy(saved + (y - saved_rect.top) * SaveWidth, guest_zoom_pic + y * PicStride + saved_rect.left, (size_t)w);
    saved_valid = 1;

    unsigned slot = G8(r->esi + Slot);
    int shine = show_through && (slot < Merc || (slot >= FirstEnemy && slot < EnemyEnd && GS8(r->esi + Seen) > 0));
    for (int y = 0; y < height; ++y) {
        const unsigned char *in = guest_ptr(source + (uint32_t)(y * source_stride));
        int at = (y0 + y) * PicStride + x0;
        unsigned char *copy = saved + (y0 + y - saved_rect.top) * SaveWidth + (x0 - saved_rect.left);
        for (int x = 0; x < width; ++x, ++at) {
            unsigned pixel = in[x];
            if (pixel == transparent) continue;
            if (pixel == shadow) {
                copy[x] = G8(shades + copy[x]);
                if (layer_mark[at]) {
                    layer_colour[at] = G8(shades + layer_colour[at]);
                    layer_tint[at] = G8(shades + layer_tint[at]);
                }
                continue;
            }
            copy[x] = G8(colours + pixel);
            int vest = tint_vest && pixel >= VestFirst && pixel <= VestLast;
            layer_mark[at] = (shine ? LayerShine : 0) | (vest ? LayerVest : 0);
            if (layer_mark[at]) {
                layer_colour[at] = copy[x];
                /* Sample the same reference ramp for both teams' vests.
                   The live palette keeps the tint in step with scene lighting. */
                layer_tint[at] = (unsigned char)(vest ? (pixel < VestLast ? pixel - 131 : VestLast) : copy[x]);
            }
        }
    }
    if (shine || tint_vest) {
        if (rect_count < MaxRects) {
            rect_slots[rect_count] = (unsigned char)slot;
            rect_seen[rect_count] = GS8(r->esi + Seen);
            rects[rect_count++] = (Rect){ x0, y0, x0 + width, y0 + height };
        }
        else rects_lost = 1;
    }
}

void HookShowThroughTexts(HookRegs *r)
{
    (void)r;
    if (!saved_valid) return;
    HOOK_COUNT();
    saved_valid = 0;
    for (int y = saved_rect.top; y < saved_rect.bottom; ++y) {
        const unsigned char *now = guest_zoom_pic + y * PicStride;
        const unsigned char *before = saved + (y - saved_rect.top) * SaveWidth - saved_rect.left;
        for (int x = saved_rect.left; x < saved_rect.right; ++x)
            if (now[x] != before[x]) layer_mark[y * PicStride + x] = 0;
    }
}

/* Soldier pixels that need true-color tinting or blending. */
typedef struct Covered { uint16_t x, y; unsigned char colour, scene, flags, padding; } Covered;
enum { MaxCovered = 65536 };
static Covered building[MaxCovered], shown[MaxCovered];
static int building_count, shown_count;
/* the shown ones by picture place, for the zoomed-out box filter */
static unsigned char shown_mark[PicStride * PicRows], shown_colour[PicStride * PicRows],
                     shown_scene[PicStride * PicRows];
static int shown_left, shown_top, shown_width, shown_height;   /* the view in the frame at 1x */

void HookShowThroughApply(HookRegs *r)
{
    (void)r;
    HOOK_COUNT();
    int on = HostShowThroughEnabled();
    building_count = 0;
    if (rect_count || rects_lost) {
        if (rects_lost) {
            rects[0] = (Rect){ 0, 0, PicStride, PicRows };
            rect_count = 1;
        }
        /* JA_SHOW_THROUGH_LOG=1: each covered soldier (slot, seen byte, picture place, covered
           pixels), at most 40 lines per slot */
        static int trace = -1;
        static unsigned char lines[256];
        if (trace < 0) {
            const char *v = getenv("JA_SHOW_THROUGH_LOG");
            trace = v && *v && *v != '0';
        }
        for (int i = 0; i < rect_count; ++i) {
            const Rect *b = &rects[i];
            int covered = 0;
            for (int y = b->top; y < b->bottom; ++y) {
                int at = y * PicStride + b->left;
                for (int x = b->left; x < b->right; ++x, ++at) {
                    unsigned char flags = layer_mark[at];
                    if (!flags) continue;
                    layer_mark[at] = 0;
                    if (guest_zoom_pic[at] != layer_colour[at]) {
                        if (!(flags & LayerShine)) continue;
                        flags |= LayerCovered;
                        ++covered;
                    } else if (!(flags & LayerVest)) {
                        continue;
                    }
                    if (building_count < MaxCovered)
                        building[building_count++] = (Covered){ (uint16_t)x, (uint16_t)y, layer_tint[at], guest_zoom_pic[at], flags, 0 };
                }
            }
            if (trace && !rects_lost && covered && lines[rect_slots[i]] < 40) {
                ++lines[rect_slots[i]];
                fprintf(stderr, "Show through: slot %u (seen %d) at %d,%d: %d pixels covered\n", rect_slots[i],
                        rect_seen[i], b->left - ViewLeft, b->top - ViewTop, covered);
            }
        }
    }
    rect_count = rects_lost = 0;
    saved_valid = 0;
    show_through = on;
}

/* At the end of every redraw pass (loc_17B22, after the frame copy, zoom_snapshot and the overlays
   when the pass copies the map into the frame): what this pass found becomes what the window shows. */
void HookShowThroughPublish(HookRegs *r)
{
    (void)r;
    HOOK_COUNT();
    for (int i = 0; i < shown_count; ++i) shown_mark[shown[i].y * PicStride + shown[i].x] = 0;
    memcpy(shown, building, (size_t)building_count * sizeof *shown);
    shown_count = building_count;
    building_count = 0;
    for (int i = 0; i < shown_count; ++i) {
        int at = shown[i].y * PicStride + shown[i].x;
        shown_mark[at] = shown[i].flags;
        shown_colour[at] = shown[i].colour;
        shown_scene[at] = shown[i].scene;
    }
    shown_left = GS32(GL(loc_229CB8));
    shown_top = GS32(GL(loc_229CC4));
    shown_width = GS32(GL(loc_229CBC));
    shown_height = GS32(GL(loc_229CC0));
}

/* ---- the window (host-zoom.c) ---------------------------------------------------------------- */

static uint32_t half(uint32_t a, uint32_t b)
{
    return ((a & 0xfefefe) >> 1) + ((b & 0xfefefe) >> 1) + (a & b & 0x010101);
}

static uint32_t soldier_rgb(uint32_t rgb, unsigned flags)
{
    if (!(flags & LayerVest)) return rgb;
    unsigned r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    unsigned peak = r > g ? r : g;
    if (b > peak) peak = b;
    return (34 * peak / 100) << 16 | (39 * peak / 100) << 8 | (17 * peak / 100);
}

/* Zoomed out: the box filter reads the logical view (guest_zoom_full, view pixel x, y = picture
   pixel x + 32, y + 28). NULL when nothing shines through. */
const unsigned char *HostShowThroughMarks(void)
{
    return shown_count ? shown_mark : NULL;
}

/* The window can reuse filtered map rows when this list of positions and both
 * source colors is unchanged since its last presentation. */
const void *HostShowThroughSnapshot(size_t *bytes)
{
    *bytes = (size_t)shown_count * sizeof *shown;
    return shown;
}

/* The colour of view pixel `index` (picture place `at`, marked): half the soldier, half the
   scenery, while that place still shows the scenery the soldier was covered by. */
uint32_t HostShowThroughBlend(size_t at, unsigned char index, const uint32_t *palette)
{
    if (shown_scene[at] != index) return palette[index];
    unsigned flags = shown_mark[at];
    uint32_t rgb = soldier_rgb(palette[shown_colour[at]], flags);
    return flags & LayerCovered ? half(rgb, palette[index]) : rgb;
}

/* 1x: the frame shows the view 1:1 at the view's place. 0: the pixel is outside it. */
static int plain_in_view(const Covered *c, int *fx, int *fy)
{
    *fx = shown_left + c->x - ViewLeft;
    *fy = shown_top + c->y - ViewTop;
    return c->x >= ViewLeft && c->y >= ViewTop && c->x - ViewLeft < shown_width && c->y - ViewTop < shown_height &&
           *fx >= 0 && *fy >= 0 && *fx < 320 && *fy < 200;
}

/* Is the overlay still the frame's? (Most of its pixels in the view still show the scenery it was
   made over; another screen or a stale pass does not. Soldiers outside the view do not count.) */

int HostShowThroughPlainReady(const unsigned char *frame)
{
    if (!shown_count || HostZoomTacticalMode(frame) <= 0) return 0;
    int fitting = 0, visible = 0, fx, fy;
    for (int i = 0; i < shown_count; ++i) {
        if (!plain_in_view(&shown[i], &fx, &fy)) continue;
        ++visible;
        fitting += frame[fy * 320 + fx] == shown[i].scene;
    }
    return visible && fitting * 4 >= visible * 3;
}

/* Over the window picture (the frame scaled to width x height, nearest pixel). */
void HostShowThroughPlain(uint32_t *pixels, int width, int height, const unsigned char *frame, const uint32_t *palette)
{
    int fx, fy;
    for (int i = 0; i < shown_count; ++i) {
        const Covered *c = &shown[i];
        if (!plain_in_view(c, &fx, &fy) || frame[fy * 320 + fx] != c->scene) continue;
        uint32_t colour = soldier_rgb(palette[c->colour], c->flags);
        if (c->flags & LayerCovered) colour = half(colour, palette[c->scene]);
        int left = (int)(((int64_t)fx * width + 319) / 320), top = (int)(((int64_t)fy * height + 199) / 200);
        int right = (int)(((int64_t)(fx + 1) * width + 319) / 320), bottom = (int)(((int64_t)(fy + 1) * height + 199) / 200);
        for (int y = top; y < bottom && y < height; ++y)
            for (int x = left; x < right && x < width; ++x) pixels[(size_t)y * width + x] = colour;
    }
}
