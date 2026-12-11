/* Map zoom on the tactical screen: the display half, and the game half as hooks (the Hook*
 * functions at the end of this file; sites in patch-zoom.ps1, patch-zoomflicker.ps1 and
 * patch-scroll.ps1).
 *
 * Zoomed out, the game draws a larger, logical view of the map (up to 56x56 tiles) into its map
 * picture (guest_zoom_pic, which the game uses instead of its own 384-wide picture) and puts it
 * into the map area of the frame scaled down (nearest pixel). The map area is the frame
 * rectangle of the view mode (normal view 48,14 224x168; wide view 0,14 320x168; full view
 * 0,0 320x196 or 320x182), so the interface around it stays as it is and the game converts the
 * mouse itself. Here the map area is drawn again from the logical view in true colour, each
 * window pixel the average of the view pixels it covers (box filter).
 *
 * After every redraw the game leaves the logical view in guest_zoom_full, the map area as its
 * scaled copy drew it in guest_zoom_snap, the frame lines just above and below the map area in
 * guest_zoom_border and the view's size and placement in guest_zoom_info. Whatever else the game
 * draws into the map area of the frame (message boxes, texts and portraits drawn after the map,
 * its mouse pointer, a pop-up) differs from the copy and is shown where it is, unscaled, over the
 * map. When neither line above nor below the map area is what it was, another screen is up
 * (inventory) and the frame is shown as it is.
 *
 * What part of the logical view is shown where is one description, MapPresentation: the map area
 * in the frame, the place of the picture inside it (bars around it when the aspect differs) and
 * the part of the logical view shown there. A larger map area later (more map around the
 * interface in a bigger window) is a change of that description and of the window layout.
 */

#define _CRT_SECURE_NO_WARNINGS
#include "host-bullets.h"
#include "host-platform.h"
#include "host-sys.h"
#include <math.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-zoom.h"
#include "host-hook.h"

enum { FrameWidth = 320, FrameHeight = 200,
       SolidRun = 8 /* a line of a box drawn over the map is at least this wide */,
       PictureStride = HostZoomPictureStride, PictureRows = HostZoomPictureRows,
       FullWidth = 896, FullHeight = 784 /* the complete 56 x 56 sector */,
       MaxTaps = 8 /* view pixels averaged per window pixel and direction */ };

enum { KindNone, KindIn, KindOut };
enum { InfoRedraws, InfoColumns, InfoRows, InfoLevel, InfoKind, InfoWidth, InfoHeight, InfoShowX, InfoShowY,
       InfoShowWidth, InfoShowHeight, InfoLeft, InfoTop, InfoAreaWidth, InfoAreaHeight, InfoMode, InfoAbove,
       InfoBelow, InfoScrollX, InfoScrollY, InfoCount = 20 };

/* Written by the game (patch-zoom.ps1 and the hooks below). */
HOST_ALIGN16 unsigned char guest_zoom_pic[PictureStride * (PictureRows + HostZoomSpillRows)]; /* the map picture */
HOST_ALIGN16 unsigned char guest_zoom_full[FullWidth * FullHeight]; /* the logical view */
unsigned char guest_zoom_snap[FrameWidth * FrameHeight]; /* the map area as the last redraw drew it */
unsigned char guest_zoom_border[2 * FrameWidth]; /* frame lines above and below the map area */
uint32_t guest_zoom_info[InfoCount];
/* set by the game from the first scaled copy of a redraw pass to its end: the frame is incomplete */
volatile uint32_t guest_zoom_busy;
/* Native button tracking temporarily sets the same pointer flag used by dialogs. */
uint32_t guest_zoom_button_capture;
/* the game's view number, columns, rows, pointer x and y, and the zoom level the player chose */
extern uint32_t guest_zoom_vars[6];   /* game addresses (dd lines of the listing) */
#define ZOOM_VAR(i) ((unsigned char *)guest_ptr(guest_zoom_vars[i]))

typedef struct MapPresentation {
    HostRect area;                 /* the map area in the frame */
    HostRect shown;                /* where the picture is shown inside the area (frame pixels) */
    double source_x, source_y, source_width, source_height; /* the part of the logical view shown there */
    int view_width, view_height; /* size of the logical view */
} MapPresentation;

typedef struct Taps {
    int first, count;           /* first view pixel, number of view pixels; count 0 = bar */
    uint16_t weight[MaxTaps];   /* out of 256 */
} Taps;

static unsigned char drawn_over[FrameWidth * FrameHeight];
static HostRect confirmation_panel, notice_shade;
static unsigned char notice_shaded_index[FrameWidth * FrameHeight];
static unsigned char notice_shade_mask[FrameWidth * FrameHeight];
static unsigned char notice_shade_table[256];
static uint32_t *pixels;
static int *columns, *rows;
static unsigned *row_revisions;
static unsigned zoom_revision, zoom_parent;
static Taps *column_taps, *row_taps;
static int pixels_width, pixels_height;
static double snapshot_x, snapshot_y, snapshot_width, snapshot_height;
static int snapshot_native_pixels;

static uint32_t game_value(int index)
{
    uint32_t value;
    memcpy(&value, ZOOM_VAR(index), sizeof value);
    return value;
}

/* Is the zoomed-out map on screen? Fills in the presentation and marks what the game drew over
   the map area. */
static int zoom_view(const unsigned char *frame, MapPresentation *map)
{
    const uint32_t *info = guest_zoom_info;
    if (!frame || info[InfoKind] != KindOut || *ZOOM_VAR(0) != info[InfoMode] ||
        game_value(1) != info[InfoColumns] || game_value(2) != info[InfoRows])
        return 0;
    int left = (int)info[InfoLeft], top = (int)info[InfoTop];
    int width = (int)info[InfoAreaWidth], height = (int)info[InfoAreaHeight];
    int view_width = (int)info[InfoWidth], view_height = (int)info[InfoHeight];
    int show_x = (int)info[InfoShowX], show_y = (int)info[InfoShowY];
    int show_width = (int)info[InfoShowWidth], show_height = (int)info[InfoShowHeight];
    if (left < 0 || top < 0 || width <= 0 || height <= 0 || left + width > FrameWidth || top + height > FrameHeight ||
        view_width <= 0 || view_width > FullWidth || view_height <= 0 || view_height > FullHeight ||
        show_width <= 0 || show_height <= 0 || show_x < 0 || show_y < 0 ||
        show_x + show_width > width || show_y + show_height > height)
        return 0;
    map->area = (HostRect){ left, top, left + width, top + height };
    map->shown = (HostRect){ left + show_x, top + show_y, left + show_x + show_width, top + show_y + show_height };
    map->source_x = snapshot_x;
    map->source_y = snapshot_y;
    map->source_width = snapshot_width;
    map->source_height = snapshot_height;
    map->view_width = view_width;
    map->view_height = view_height;

    /* The panels around the map: if neither the line above nor the line below the map area is
       what it was at the last map redraw, this is not the tactical screen any more. */
    int above = info[InfoAbove] != 0, below = info[InfoBelow] != 0;
    if (above || below) {
        int same_above = 0, same_below = 0;
        const unsigned char *line_above = frame + (top - 1) * FrameWidth;
        const unsigned char *line_below = frame + (top + height) * FrameWidth;
        for (int x = 0; x < FrameWidth; ++x) {
            if (above) same_above += line_above[x] == guest_zoom_border[x];
            if (below) same_below += line_below[x] == guest_zoom_border[FrameWidth + x];
        }
        if ((!above || same_above * 2 < FrameWidth) && (!below || same_below * 2 < FrameWidth)) return 0;
    }

    for (int y = top; y < top + height; ++y) {
        const unsigned char *shown = frame + y * FrameWidth;
        const unsigned char *copy = guest_zoom_snap + y * FrameWidth;
        unsigned char *mark = drawn_over + y * FrameWidth;
        int first = -1, last = -1, count = 0;
        for (int x = left; x < left + width; ++x) {
            mark[x] = shown[x] != copy[x];
            if (!mark[x]) continue;
            if (first < 0) first = x;
            last = x;
            ++count;
        }
        /* A box drawn over the map may have pixels that happen to equal the copy; a line that
           is mostly drawn over counts as drawn over from end to end. */
        int run = last - first + 1;
        if (first >= 0 && run >= SolidRun && count * 4 >= run * 3) memset(mark + first, 1, (size_t)run);
        if (y >= notice_shade.top && y < notice_shade.bottom) {
            int start = left > notice_shade.left ? left : notice_shade.left;
            int end = left + width < notice_shade.right ? left + width : notice_shade.right;
            for (int x = start; x < end; ++x) {
                int place = y * FrameWidth + x;
                if (notice_shade_mask[place]) mark[x] = shown[x] != notice_shaded_index[place];
            }
        }
        if (y >= confirmation_panel.top && y < confirmation_panel.bottom) {
            int start = left > confirmation_panel.left ? left : confirmation_panel.left;
            int end = left + width < confirmation_panel.right ? left + width : confirmation_panel.right;
            if (start < end) memset(mark + start, 1, (size_t)(end - start));
        }
    }
    return 1;
}

static int size_pixels(int width, int height)
{
    if (width == pixels_width && height == pixels_height) return 1;
    free(pixels);
    free(columns);
    free(column_taps);
    pixels = malloc((size_t)width * height * sizeof *pixels);
    columns = malloc(((size_t)width + 2u*(size_t)height) * sizeof *columns);
    column_taps = malloc(((size_t)width + height) * sizeof *column_taps);
    if (!pixels || !columns || !column_taps) {
        free(pixels);
        free(columns);
        free(column_taps);
        pixels = NULL;
        columns = NULL;
        column_taps = NULL;
        pixels_width = pixels_height = 0;
        return 0;
    }
    rows = columns + width;
    row_revisions = (unsigned *)(rows+height);
    row_taps = column_taps + width;
    pixels_width = width;
    pixels_height = height;
    return 1;
}

/* The game still has the mouse position that belonged to the previous view size; without a new
   one it takes the pointer to have left the map. Report the pointer again. */
static void refresh_pointer(int view_width, int view_height)
{
    static int shown_width, shown_height;
    static int scripted = -1; /* scripted test runs (JA_PROBE_EVENTS) move the pointer themselves */
    if (scripted < 0) scripted = getenv("JA_PROBE_EVENTS") != NULL;
    if (scripted || (view_width == shown_width && view_height == shown_height)) return;
    shown_width = view_width;
    shown_height = view_height;
    HostDisplayReportPointer(); /* a mouse move at the real pointer, when it is over the window */
}

/* Window pixel `index` of `count` covers frame pixels [index, index + 1) * frame / count. Which
   pixels of the logical view does it cover, and how much of each? The picture is shown on frame
   pixels [shown_start, shown_end) and shows view pixels [source_start, source_start + source_size). */
static void make_taps(Taps *taps, int index, int count, int frame, int shown_start, int shown_end,
                      double source_start, double source_size, int view_size, int nearest)
{
    double per = source_size / (shown_end - shown_start);
    double from = ((double)index * frame / count - shown_start) * per + source_start;
    double to = ((double)(index + 1) * frame / count - shown_start) * per + source_start;
    double centre = (from + to) / 2;
    taps->count = 0;
    taps->first = 0;
    if (centre < source_start || centre >= source_start + source_size || centre < 0 || centre >= view_size)
        return; /* bar beside the picture */
    from = fmax(from, 0.0);
    to = fmin(to, (double)view_size);
    int first = (int)from, last = (int)ceil(to) - 1;
    if (last < first) last = first;
    if (nearest || last - first + 1 > MaxTaps) {
        taps->first = (int)centre;
        taps->count = 1;
        taps->weight[0] = 256;
        return;
    }
    double span = to - from;
    int total = 0;
    taps->first = first;
    taps->count = last - first + 1;
    for (int i = 0; i < taps->count; ++i) {
        double a = fmax(from, (double)(first + i)), b = fmin(to, (double)(first + i + 1));
        int w = span > 0 ? (int)((b - a) / span * 256 + 0.5) : 256 / taps->count;
        taps->weight[i] = (uint16_t)w;
        total += w;
    }
    taps->weight[taps->count - 1] = (uint16_t)(taps->weight[taps->count - 1] + 256 - total);
}

/* Show Through (host-show-through.c): covered soldier pixels blended half and half */
const unsigned char *HostShowThroughMarks(void);
const void *HostShowThroughSnapshot(size_t *bytes);
uint32_t HostShowThroughBlend(size_t at, unsigned char index, const uint32_t *palette);
int HostShowThroughPlainReady(const unsigned char *frame);
void HostShowThroughPlain(uint32_t *pixels, int width, int height, const unsigned char *frame, const uint32_t *palette);

static int paint_map(int width, int height, const unsigned char *frame, const uint32_t *palette,
                     const MapPresentation *map, int geometry, int all,
                     const unsigned char *frame_dirty, const unsigned char *source_dirty)
{
    const unsigned char *shine = HostShowThroughMarks();
    for (int x = 0; geometry && x < width; ++x) {
        columns[x] = (int)((int64_t)x * FrameWidth / width);
        make_taps(column_taps + x, x, width, FrameWidth, map->shown.left, map->shown.right,
                  map->source_x, map->source_width, map->view_width, snapshot_native_pixels);
    }
    for (int y = 0; geometry && y < height; ++y) {
        rows[y] = (int)((int64_t)y * FrameHeight / height);
        make_taps(row_taps + y, y, height, FrameHeight, map->shown.top, map->shown.bottom,
                  map->source_y, map->source_height, map->view_height, snapshot_native_pixels);
    }
    int painted = 0;
    for (int y = 0; y < height; ++y) {
        uint32_t *out = pixels + (size_t)y * width;
        int frame_y = rows[y];
        const Taps *down = row_taps + y;
        if (!all && !frame_dirty[frame_y]) {
            int dirty = 0;
            if (frame_y >= map->area.top && frame_y < map->area.bottom)
                for (int i=0; i<down->count; ++i) dirty |= source_dirty[down->first+i];
            if (!dirty) continue;
        }
        painted = 1;
        row_revisions[y] = zoom_revision == UINT_MAX ? 1 : zoom_revision+1;
        if (y && rows[y-1] == frame_y && down->first == down[-1].first &&
            down->count == down[-1].count && !memcmp(down->weight,down[-1].weight,down->count*sizeof down->weight[0])) {
            memcpy(out,out-width,(size_t)width*sizeof *out);
            continue;
        }
        const unsigned char *line = frame + frame_y * FrameWidth;
        if (frame_y < map->area.top || frame_y >= map->area.bottom) {
            for (int x = 0; x < width; ++x) out[x] = palette[line[columns[x]]];
            continue;
        }
        const unsigned char *mark = drawn_over + frame_y * FrameWidth;
        int shaded_row = frame_y >= notice_shade.top && frame_y < notice_shade.bottom;
        for (int x = 0; x < width; ++x) {
            int frame_x = columns[x];
            const Taps *across = column_taps + x;
            if (frame_x < map->area.left || frame_x >= map->area.right || mark[frame_x]) {
                out[x] = palette[line[frame_x]];
                continue;
            }
            int shaded = shaded_row && notice_shade_mask[frame_y * FrameWidth + frame_x];
            if (!down->count || !across->count) {
                out[x] = 0;
                continue;
            }
            if (down->count == 1 && across->count == 1) {
                unsigned char value = guest_zoom_full[(size_t)down->first*FullWidth+across->first];
                size_t place = (size_t)(down->first+28)*PictureStride+32+across->first;
                out[x] = shaded ? palette[notice_shade_table[value]] :
                         shine && shine[place] ? HostShowThroughBlend(place,value,palette) : palette[value];
                continue;
            }
            uint32_t red = 0, green = 0, blue = 0;
            for (int j = 0; j < down->count; ++j) {
                const unsigned char *source = guest_zoom_full + (size_t)(down->first + j) * FullWidth + across->first;
                /* Show Through (host-show-through.c): view pixel x, y is picture pixel x + 32, y + 28 */
                size_t place = (size_t)(down->first + j + 28) * PictureStride + 32 + across->first;
                uint32_t r = 0, g = 0, b = 0;
                for (int i = 0; i < across->count; ++i) {
                    uint32_t colour = shaded ? palette[notice_shade_table[source[i]]] :
                                      shine && shine[place + i] ? HostShowThroughBlend(place + i, source[i], palette)
                                                                : palette[source[i]];
                    uint32_t w = across->weight[i];
                    r += (colour >> 16 & 0xff) * w;
                    g += (colour >> 8 & 0xff) * w;
                    b += (colour & 0xff) * w;
                }
                uint32_t w = down->weight[j];
                red += r * w;
                green += g * w;
                blue += b * w;
            }
            out[x] = (red + 32768) >> 16 << 16 | (green + 32768) >> 16 << 8 | (blue + 32768) >> 16;
        }
    }
    return painted;
}

/* Bullets keep at least one window pixel (patch-bullets3.ps1, host-mods-ai.c). The box filter
   averages a one-pixel bullet into its surroundings when one window pixel covers more than one
   view pixel; put each pixel of the bullet's picture back at full colour into the window pixel
   that covers it, darker pixels first so the white dot wins over its shadow. Where a view pixel
   already covers a window pixel or more, the scaled map shows the bullet as it is. */
static uint32_t brightness(uint32_t colour)
{
    return (colour >> 16 & 0xff) * 3 + (colour >> 8 & 0xff) * 6 + (colour & 0xff);
}

static void bullet_minimum(int width, int height, const uint32_t *palette, const MapPresentation *map)
{
    const HostBulletPixel *list;
    int count = HostBulletPixels(guest_zoom_info[InfoRedraws] - 1, &list, NULL);
    if (count <= 0) return;
    ++host_bul_counts[1];
    double per_x = map->source_width / (map->shown.right - map->shown.left); /* view pixels per frame pixel */
    double per_y = map->source_height / (map->shown.bottom - map->shown.top);
    if (per_x * FrameWidth / width <= 1.0 && per_y * FrameHeight / height <= 1.0) return;
    int order[64];
    if (count > 64) count = 64;
    for (int i = 0; i < count; ++i) order[i] = i;
    for (int i = 1; i < count; ++i)
        for (int j = i; j > 0 && brightness(palette[list[order[j]].colour]) < brightness(palette[list[order[j - 1]].colour]); --j) {
            int swap = order[j];
            order[j] = order[j - 1];
            order[j - 1] = swap;
        }
    for (int i = 0; i < count; ++i) {
        const HostBulletPixel *p = &list[order[i]];
        if (p->x < map->source_x || p->y < map->source_y || p->x >= map->source_x + map->source_width ||
            p->y >= map->source_y + map->source_height)
            continue;
        double frame_x = map->shown.left + (p->x + 0.5 - map->source_x) / per_x;
        double frame_y = map->shown.top + (p->y + 0.5 - map->source_y) / per_y;
        int fx = (int)frame_x, fy = (int)frame_y;
        if (fx < map->area.left || fx >= map->area.right || fy < map->area.top || fy >= map->area.bottom ||
            drawn_over[fy * FrameWidth + fx])
            continue; /* outside the map area, or under something the game drew over the map */
        int x = (int)(frame_x * width / FrameWidth), y = (int)(frame_y * height / FrameHeight);
        if (x >= 0 && x < width && y >= 0 && y < height) pixels[(size_t)y * width + x] = palette[p->colour];
    }
}

/* Bullet tracer (settings.json "bulletTracer", patch-bullets4.ps1, host-mods-ai.c): a line from the
   bullet back along its path, in the bullet's own colour (its brightest pixel), fading towards the
   tail (full colour at the bullet, a quarter at the end). Only for bullets the shown redraw drew,
   only over the map area and never over what the game drew over the map. Zoomed out it is drawn
   into the composed window image, one window pixel wide; at 1x (plain frame) one game pixel wide,
   the size of the bullet's own dot there. */

typedef struct TracerLine {
    double head_x, head_y, tail_x, tail_y; /* logical view pixels (pixel centres) */
    uint32_t colour;
} TracerLine;

/* The tracers of the redraw `redraw` (one per bullet that has a tail), at most `max`. */
static int tracer_lines(unsigned int redraw, const uint32_t *palette, TracerLine *lines, int max, HostBulletView *view)
{
    const HostBulletPixel *list;
    int count = HostBulletPixels(redraw, &list, view), found = 0;
    unsigned char done[256] = { 0 };
    for (int i = 0; i < count && found < max; ++i) {
        int soldier = list[i].soldier;
        if (done[soldier]) continue;
        done[soldier] = 1;
        const HostBulletPixel *head = &list[i];
        for (int j = i + 1; j < count; ++j)
            if (list[j].soldier == soldier && brightness(palette[list[j].colour]) > brightness(palette[head->colour])) head = &list[j];
        double dx, dy;
        if (!HostBulletTracer(redraw, soldier, &dx, &dy)) continue;
        lines[found].head_x = head->x + 0.5;
        lines[found].head_y = head->y + 0.5;
        lines[found].tail_x = head->x + 0.5 + dx;
        lines[found].tail_y = head->y + 0.5 + dy;
        lines[found].colour = palette[head->colour];
        ++found;
    }
    return found;
}
static uint32_t blend(uint32_t over, uint32_t under, int alpha /* of 256 */)
{
    uint32_t r = ((over >> 16 & 0xff) * alpha + (under >> 16 & 0xff) * (256 - alpha)) >> 8;
    uint32_t g = ((over >> 8 & 0xff) * alpha + (under >> 8 & 0xff) * (256 - alpha)) >> 8;
    uint32_t b = ((over & 0xff) * alpha + (under & 0xff) * (256 - alpha)) >> 8;
    return r << 16 | g << 8 | b;
}

/* Zoomed out: into the composed window image. */
static void bullet_tracer(int width, int height, const uint32_t *palette, const MapPresentation *map)
{
    TracerLine lines[32];
    HostBulletView view;
    int count = tracer_lines(guest_zoom_info[InfoRedraws] - 1, palette, lines, 32, &view);
    if (count > 0) ++host_bul_counts[2];
    double per_x = map->source_width / (map->shown.right - map->shown.left);
    double per_y = map->source_height / (map->shown.bottom - map->shown.top);
    for (int n = 0; n < count; ++n) {
        const TracerLine *line = &lines[n];
        /* window coordinates of head and tail */
        double hx = (map->shown.left + (line->head_x - map->source_x) / per_x) * width / FrameWidth;
        double hy = (map->shown.top + (line->head_y - map->source_y) / per_y) * height / FrameHeight;
        double tx = (map->shown.left + (line->tail_x - map->source_x) / per_x) * width / FrameWidth;
        double ty = (map->shown.top + (line->tail_y - map->source_y) / per_y) * height / FrameHeight;
        int steps = (int)ceil(fmax(fabs(tx - hx), fabs(ty - hy)));
        int head_x = (int)hx, head_y = (int)hy, last_x = head_x, last_y = head_y;
        for (int i = 1; i <= steps; ++i) {
            double t = (double)i / steps;
            int x = (int)(hx + (tx - hx) * t), y = (int)(hy + (ty - hy) * t);
            if ((x == last_x && y == last_y) || (x == head_x && y == head_y)) continue;
            last_x = x;
            last_y = y;
            if (x < 0 || x >= width || y < 0 || y >= height) continue;
            int fx = (int)((int64_t)x * FrameWidth / width), fy = (int)((int64_t)y * FrameHeight / height);
            if (fx < map->shown.left || fx >= map->shown.right || fy < map->shown.top || fy >= map->shown.bottom ||
                drawn_over[fy * FrameWidth + fx])
                continue;
            uint32_t *out = pixels + (size_t)y * width + x;
            *out = blend(line->colour, *out, (int)(256 - 192 * t));
        }
    }
}

/* 1x: the host shows the game's frame as it is. With a tracer or Show Through pixels to show, draw
   the frame here and them over it, one game pixel each; otherwise leave the frame to the caller. */
static uint32_t *plain_pixels;
static int plain_width, plain_height;

static const uint32_t *tracer_plain(int width, int height, const unsigned char *frame, const uint32_t *palette)
{
    TracerLine lines[32];
    HostBulletView view;
    int count = tracer_lines(guest_zoom_info[InfoRedraws] - 1, palette, lines, 32, &view);
    if (count && (view.width <= 0 || view.height <= 0)) count = 0;
    int shine = HostShowThroughPlainReady(frame);
    if (!count && !shine) return NULL;
    if (count) ++host_bul_counts[3];
    if (width != plain_width || height != plain_height) {
        free(plain_pixels);
        plain_pixels = malloc((size_t)width * height * sizeof *plain_pixels);
        plain_width = plain_pixels ? width : 0;
        plain_height = plain_pixels ? height : 0;
        if (!plain_pixels) return NULL;
    }
    HostScaleFrame(plain_pixels, width, width, height, frame, palette); /* as StretchDIBits did */
    if (shine) HostShowThroughPlain(plain_pixels, width, height, frame, palette);
    for (int n = 0; n < count; ++n) {
        const TracerLine *line = &lines[n];
        /* frame pixels: the map area shows the view 1:1 at (left, top) */
        double hx = view.left + line->head_x, hy = view.top + line->head_y;
        double tx = view.left + line->tail_x, ty = view.top + line->tail_y;
        int steps = (int)ceil(fmax(fabs(tx - hx), fabs(ty - hy)));
        int head_x = (int)hx, head_y = (int)hy, last_x = head_x, last_y = head_y;
        for (int i = 1; i <= steps; ++i) {
            double t = (double)i / steps;
            int x = (int)(hx + (tx - hx) * t), y = (int)(hy + (ty - hy) * t);
            if ((x == last_x && y == last_y) || (x == head_x && y == head_y)) continue;
            last_x = x;
            last_y = y;
            if (x < view.left || x >= view.left + view.width || y < view.top || y >= view.top + view.height ||
                x >= FrameWidth || y >= FrameHeight)
                continue;
            uint32_t colour = blend(line->colour, palette[frame[y * FrameWidth + x]], (int)(256 - 192 * t));
            /* the window pixels of game pixel (x, y), as FillRect covered them */
            int left = (int)((int64_t)x * width / FrameWidth), top = (int)((int64_t)y * height / FrameHeight);
            int right = (int)((int64_t)(x + 1) * width / FrameWidth), bottom = (int)((int64_t)(y + 1) * height / FrameHeight);
            for (int py = top; py < bottom && py < height; ++py)
                for (int px = left; px < right && px < width; ++px) plain_pixels[(size_t)py * width + px] = colour;
        }
    }
    return plain_pixels;
}

/* JA_ZOOM_STATS set: every two seconds the map redraws per second and the paint time. */
static void report(int zoomed, double paint_ms)
{
    static int enabled = -1;
    static uint64_t since;
    static uint32_t redraws_then;
    static double paint_total;
    static int paints;
    if (enabled < 0) enabled = getenv("JA_ZOOM_STATS") != NULL;
    if (!enabled) return;
    uint64_t now = HostOsTicks();
    paint_total += paint_ms;
    ++paints;
    if (!since) {
        since = now;
        redraws_then = guest_zoom_info[InfoRedraws];
        return;
    }
    if (now - since < 2000) return;
    uint32_t redraws = guest_zoom_info[InfoRedraws];
    fprintf(stderr, "zoom stats: mode %u level %u view %ux%u scroll %u,%u %s: %.1f redraws/s, %.1f paints/s, paint %.2f ms\n",
            (unsigned)*ZOOM_VAR(0), (unsigned)guest_zoom_info[InfoLevel], (unsigned)game_value(1),
            (unsigned)game_value(2), (unsigned)guest_zoom_info[InfoScrollX], (unsigned)guest_zoom_info[InfoScrollY], zoomed ? "zoomed" : "plain", (redraws - redraws_then) * 1000.0 / (double)(now - since),
            paints * 1000.0 / (double)(now - since), paint_total / paints);
    since = now;
    redraws_then = redraws;
    paint_total = 0;
    paints = 0;
}

/* The zoom level the player chose is kept across program starts in ja-zoom.txt in the write folder
   (JA_WRITE_ROOT): read once at the first presentation, written when the level changes. Saves do
   not carry it; the game keeps it across sectors, screens and loaded games. */
enum { ZoomLevels = 8 };
static void keep_level(void)
{
    static int known = -1;
    char path[HOST_PATH];
    const char *root = getenv("JA_WRITE_ROOT");
    int have_path = root && *root && strlen(root) < HOST_PATH - 16;
    if (have_path) snprintf(path, sizeof path, "%s" HOST_SLASH_TEXT "ja-zoom.txt", root);
    if (known < 0) {
        uint32_t level = 0;
        int clamp_saved = 0;
        FILE *file = NULL;
        if (have_path && (file = fopen(path, "r")) != NULL) {
            unsigned int value;
            if (fscanf(file, "%u", &value) == 1) {
                clamp_saved = value >= ZoomLevels;
                level = clamp_saved ? ZoomLevels - 1 : value;
            }
            fclose(file);
        }
        memcpy(ZOOM_VAR(5), &level, sizeof level);
        guest_zoom_info[InfoLevel] = level;
        known = clamp_saved ? ZoomLevels : (int)level;
        return;
    }
    int level = (int)game_value(5);
    if (level == known || level < 0 || level >= ZoomLevels) return;
    known = level;
    FILE *file = NULL;
    if (have_path && (file = fopen(path, "w")) != NULL) {
        fprintf(file, "%d\n", level);
        fclose(file);
    }
}

static int zoom_picture_valid;
unsigned HostZoomPaintRevision(void) { return zoom_picture_valid ? zoom_revision : 0; }
const unsigned *HostZoomRowRevisions(unsigned parent)
{
    return zoom_picture_valid && parent == zoom_parent ? row_revisions : NULL;
}

static int changed_shadows(void)
{
    static unsigned char *previous;
    static size_t length, capacity;
    static int unknown;
    size_t size;
    const void *snapshot = HostShowThroughSnapshot(&size);
    if (!unknown && size == length && (!size || !memcmp(previous,snapshot,size))) return 0;
    if (size > capacity) {
        unsigned char *next = realloc(previous,size);
        if (!next) { unknown=1; return 1; }
        previous=next; capacity=size;
    }
    if (size) memcpy(previous,snapshot,size);
    length=size;
    unknown=0;
    return 1;
}

const uint32_t *HostZoomPaint(int width, int height, const unsigned char *frame, const uint32_t *colors)
{
    keep_level();
    /* While a redraw pass is between its scaled map copy and its last overlay, the frame shows the
       map without the texts and the pointer drawn over it: show the last complete image again. */
    static int shown_zoomed;
    if (guest_zoom_busy && shown_zoomed && width == pixels_width && height == pixels_height && pixels)
        return pixels;
    uint64_t start = HostOsCounter();
    uint32_t palette[256];
    for (int i = 0; i < 256; ++i) palette[i] = colors[i] & 0xffffff;
    MapPresentation map = { 0 };
    int zoomed = width > 0 && height > 0 && zoom_view(frame, &map);
    refresh_pointer(zoomed ? map.view_width : 0, zoomed ? map.view_height : 0);
    int fresh = !shown_zoomed || width != pixels_width || height != pixels_height;
    if (!zoomed || !size_pixels(width, height)) {
        shown_zoomed = 0;
        zoom_picture_valid = 0;
        report(0, 0);
        if (zoomed || width <= 0 || height <= 0) return NULL;
        return tracer_plain(width, height, frame, palette);
    }
    shown_zoomed = 1;
    zoom_picture_valid = 1;
    /* The map changes with the game's redraws; between them (the window is presented at 60 Hz)
       the same picture is shown again unless the frame or its colours changed. */
    static uint32_t painted_redraw;
    static unsigned char painted_frame[FrameWidth * FrameHeight];
    static uint32_t painted_palette[256];
    static MapPresentation previous_map;
    static HostRect previous_shade;
    int shade_changed = memcmp(&previous_shade, &notice_shade, sizeof notice_shade) != 0;
    static int previous_native, previous_bullets;
    static unsigned char old_source[FullHeight*FullWidth], old_marks[FrameWidth*FrameHeight];
    if (fresh || shade_changed || painted_redraw != guest_zoom_info[InfoRedraws] || memcmp(painted_frame, frame, sizeof painted_frame) ||
        memcmp(painted_palette, palette, sizeof palette)) {
        const HostBulletPixel *bullets;
        int bullet_count = HostBulletPixels(guest_zoom_info[InfoRedraws]-1,&bullets,NULL);
        int geometry = fresh || previous_native != snapshot_native_pixels || memcmp(&previous_map,&map,sizeof map);
        int shadows = changed_shadows();
        int all = geometry || shadows || shade_changed || previous_bullets || bullet_count ||
                  memcmp(painted_palette,palette,sizeof painted_palette);
        unsigned char frame_dirty[FrameHeight], source_dirty[FullHeight];
        for (int y=0; y<FrameHeight; ++y) {
            int offset=y*FrameWidth;
            frame_dirty[y] = all || memcmp(painted_frame+offset,frame+offset,FrameWidth) ||
                             memcmp(old_marks+offset,drawn_over+offset,FrameWidth);
        }
        for (int y=0; y<map.view_height; ++y) {
            int offset=y*FullWidth;
            source_dirty[y] = all || memcmp(old_source+offset,guest_zoom_full+offset,(size_t)map.view_width);
            if (source_dirty[y]) memcpy(old_source+offset,guest_zoom_full+offset,(size_t)map.view_width);
        }
        if (paint_map(width,height,frame,palette,&map,geometry,all,frame_dirty,source_dirty)) {
            bullet_minimum(width, height, palette, &map);
            bullet_tracer(width, height, palette, &map);
            zoom_parent=zoom_revision;
            if (!++zoom_revision) ++zoom_revision;
        }
        previous_map=map;
        previous_shade = notice_shade;
        previous_native=snapshot_native_pixels;
        previous_bullets=bullet_count;
        painted_redraw = guest_zoom_info[InfoRedraws];
        memcpy(painted_frame, frame, sizeof painted_frame);
        memcpy(old_marks,drawn_over,sizeof old_marks);
        memcpy(painted_palette, palette, sizeof palette);
    }
    report(1, (double)(HostOsCounter() - start) * 1000.0 / (double)HostOsCounterFrequency());
    return pixels;
}


/* ---- the game half: hooks (patch-zoom.ps1, patch-zoomflicker.ps1) ---------------------------------
 *
 * The zoom patch's routines, once assembly in the listing (patch-zoom.ps1, patch-zoomout.ps1,
 * patch-zoomfar.ps1, patch-zoomfix.ps1, patch-zoomstay.ps1, patch-zoomflicker.ps1,
 * patch-zoompointer.ps1; their description is in the header of patch-zoom.ps1). Each is a Hook*
 * function here; the listing keeps the sites and, where other patches call a routine by name
 * (zoom_tick, zoom_menu, zoom_snapshot, zoom_unzoom, zoom_unscale, zoom_out_test, zoom_geometry,
 * zoom_scale, zoom_eff, zoom_resize), a label with the HOST_HOOK line. Game routines are called
 * through host_guest_call with the registers the assembly gave them.
 *
 * The game's view variables (loc_24880 fills them in for eax = top line, edx = columns, ebx =
 * rows): loc_229CC8 columns, loc_229CD0 rows (tiles of 16 x 14 pixels), loc_229CBC width,
 * loc_229CC0 height (pixels); the frame rectangle loc_229CB8 left, loc_229CC4 top, loc_229CD8
 * right, loc_229CDC bottom; loc_229CF8 / loc_229CFC the scroll position in map pixels (the map is
 * 56 x 56 tiles). loc_92DDF is the view mode (0 sector overview, 1 normal 14x12 at 48,14, 2 wide
 * 20x12 at 0,14, 3 full 20x14). Zoomed out, columns, rows, width and height describe the larger,
 * logical view the game draws into the map picture, while the frame rectangle stays the mode's
 * own map area: the panels, hit tests, mouse limits and menus work as at 1x, and the view is drawn
 * scaled into that area (zoom_copy) and repainted in true colour by the display half above.
 *
 * Data the listing keeps because other patches' listing code reads it: zoom_fw .. zoom_oh
 * (guest_zoom_geo, patch-itemlook.ps1) and zoom_n_left .. zoom_n_rows (guest_zoom_normal,
 * patch-portraitoverlay.ps1 hands their addresses to the host). */

GUEST_LABEL(loc_92DDF);    /* view mode (byte) */
GUEST_LABEL(loc_100A18);   /* tactical tiles, eight bytes each */
GUEST_LABEL(loc_100958);   /* tactical actor addresses, indexed by actor slot */
GUEST_LABEL(loc_92DC6);    /* tactical viewer, or 64 when the squad has a shared view */
GUEST_LABEL(loc_93458);    /* show hidden actors */
GUEST_LABEL(loc_22A039);   /* current sector */
GUEST_LABEL(loc_22A035);   /* byte +3: the sector's tile set (DAT\TILESn.DAT, n = value % 10) */
GUEST_LABEL(loc_284E58);   /* a class per terrain type (157 bytes from JAGGED.DAT) */
GUEST_LABEL(loc_92DB9);    /* the view mode before the sector overview (byte) */
GUEST_LABEL(loc_229CB8);   /* frame rectangle left */
GUEST_LABEL(loc_229CBC);   /* view width (pixels) */
GUEST_LABEL(loc_229CC0);   /* view height */
GUEST_LABEL(loc_229CC4);   /* frame rectangle top */
GUEST_LABEL(loc_229CC8);   /* columns */
GUEST_LABEL(loc_229CD0);   /* rows */
GUEST_LABEL(loc_229CD8);   /* frame rectangle right */
GUEST_LABEL(loc_229CDC);   /* frame rectangle bottom */

/* Blood stains are part of the logical map, so both the normal and zoomed views draw them
 * behind items and figures. They stay for several tactical rounds and fade in place. */
extern unsigned char guest_blood_stains; /* host-mods-options.c */
/* strength 1-4: the four stain sizes, 5: a death (the large picture); shape 0-3: which of the four
 * pictures of a size, chosen when the stain is made; turns: tactical rounds until it shrinks. */
enum { BloodTiles = HostBloodTiles, BloodTileBytes = 8, BloodSectors = 60, BloodDeath = 5 };
typedef struct BloodStain { unsigned char strength, turns, shape; } BloodStain;
static BloodStain blood[BloodTiles];
static unsigned int blood_sector = BloodSectors;
static uint32_t blood_random = 0x9e3779b9u;
/* Saved one byte per tile: version 2 = strength << 5 | shape << 3 | turns; version 1 (no shape)
 * = strength << 4 | turns, still read. */
static const unsigned char blood_mark[4] = { 'B', 'L', 'D', 2 };

static int blood_current_sector(void)
{
    unsigned int sector = G8(GL(loc_22A039));
    if (sector >= BloodSectors) {
        blood_sector = BloodSectors;
        return 0;
    }
    if (sector != blood_sector) {
        memset(blood, 0, sizeof blood);
        blood_sector = sector;
    }
    return 1;
}

void HookBloodReset(HookRegs *r)
{
    /* Tactical entry also runs when continuing a save from the main menu. */
    if (!r->eax) blood_sector = BloodSectors;
}

size_t HostBloodSave(unsigned char data[HostBloodSaveBytes])
{
    if (blood_sector >= BloodSectors || blood_sector != G8(GL(loc_22A039))) return 0;
    int any = 0;
    for (unsigned int tile = 0; tile < BloodTiles; ++tile) {
        const BloodStain *stain = &blood[tile];
        data[5 + tile] = (unsigned char)((stain->strength << 5) | (stain->shape << 3) | stain->turns);
        any |= stain->strength;
    }
    if (!any) return 0;
    memcpy(data, blood_mark, sizeof blood_mark);
    data[4] = (unsigned char)blood_sector;
    return HostBloodSaveBytes;
}

void HostBloodLoad(const unsigned char *data, size_t size)
{
    blood_sector = BloodSectors;
    if (size < HostBloodSaveBytes || memcmp(data, blood_mark, 3) || (data[3] != 1 && data[3] != 2) ||
        data[4] >= BloodSectors) return;
    static BloodStain read[BloodTiles];
    for (unsigned int tile = 0; tile < BloodTiles; ++tile) {
        unsigned int byte = data[5 + tile], strength, turns, shape;
        if (data[3] == 1) strength = byte >> 4, turns = byte & 15, shape = (tile * 7u + (tile >> 6)) & 3u;
        else strength = byte >> 5, turns = byte & 7, shape = (byte >> 3) & 3;
        if (strength > BloodDeath || turns > 4 || !!strength != !!turns) return;
        read[tile] = (BloodStain){ (unsigned char)strength, (unsigned char)turns, (unsigned char)shape };
    }
    memcpy(blood, read, sizeof blood);
    blood_sector = data[4];
}

void HookBloodAge(HookRegs *r)
{
    (void)r;
    if (!guest_blood_stains || !blood_current_sector()) return;
    for (unsigned int tile = 0; tile < BloodTiles; ++tile) {
        BloodStain *stain = &blood[tile];
        if (stain->turns && --stain->turns == 0 && --stain->strength)
            stain->turns = (unsigned char)(2 + (tile + stain->strength) % 3);
    }
}

static void blood_deposit(uint32_t soldier, unsigned int strength)
{
    if (!guest_blood_stains || !G8(soldier + 0x138) || !blood_current_sector()) return;
    unsigned int tile = G16(soldier + 0x114);
    if (tile >= BloodTiles) return;
    /* As in Deadly Games (loc_44224): no stain on terrain 0x6C and up (water) without a second layer. */
    uint32_t ground = GL(loc_100A18) + tile * BloodTileBytes;
    if (G8(ground) >= 0x6c && !G8(ground + 1)) return;
    unsigned int actor = G8(soldier + 0x17a);
    if (actor >= 40) {
        if (GS8(soldier + 0x9c) <= 0 && !G8(GL(loc_93458))) return;
        unsigned int viewer = G8(GL(loc_92DC6));
        if (viewer < 64) {
            uint32_t seeing = G32(GL(loc_100958) + viewer * 4u);
            if (!seeing || G8(seeing + 0x13a + (actor - 40)) != 1) return;
        }
    }
    BloodStain *stain = &blood[tile];
    if (strength > stain->strength) stain->strength = (unsigned char)strength;
    stain->turns = (unsigned char)(2 + (tile + stain->strength) % 3);
    /* A new shape with each hit, as Deadly Games picks one at random (its own generator, so the
       game's random numbers stay as they were). */
    blood_random = blood_random * 1664525u + 1013904223u + tile;
    stain->shape = (unsigned char)(blood_random >> 30);
}

void HookBloodWound(HookRegs *r)
{
    int32_t damage = (int32_t)HOOK_STACK(r, 2);
    if (damage > 0) blood_deposit(r->esi, damage >= 24 ? 3u : damage >= 10 ? 2u : 1u);
}

void HookBloodDeath(HookRegs *r)
{
    blood_deposit(r->esi, BloodDeath);
}

/* Deadly Games' stain pictures (data\blood-stains.bin, editor\tools\build-blood-data.js): per tile
 * set 0-9, the 40 drawing programs of its stain table. Strengths 1-4 are its four sizes (pictures
 * 0-3, 4-7, 8-11, 12-15, picture 0 empty) in the stain's shape; a death is the large picture 16,
 * which Deadly Games has but never places. Terrain of class 3 takes the dark-rimmed twin 20
 * pictures later, as in Deadly Games (loc_44224). Pictures 17-19 are markers Deadly Games never draws; 20 (a ring) is skipped like 0. */
const char *HostModsDataDir(void);   /* host-mods-data.c */
enum { BloodSets = 10, BloodPictures = 40, BloodArtMax = 256 * 1024 };
static unsigned char blood_art[BloodArtMax];
static uint32_t blood_program[BloodSets][BloodPictures], blood_program_length[BloodSets][BloodPictures];
static int blood_art_loaded;

static uint32_t blood_dword(const unsigned char *at)
{
    return at[0] | ((uint32_t)at[1] << 8) | ((uint32_t)at[2] << 16) | ((uint32_t)at[3] << 24);
}

void HostModsLoadBlood(void)
{
    char path[HOST_MAX_PATH + 32];
    const char *data = HostModsDataDir();
    blood_art_loaded = 0;
    if (!data || host_snprintf(path, sizeof path, "%s" HOST_SEP "blood-stains.bin", data) < 0) return;
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "Blood stains: no %s, plain stains\n", path);
        return;
    }
    size_t size = fread(blood_art, 1, sizeof blood_art, file);
    fclose(file);
    enum { Head = 16 + BloodSets * BloodPictures * 8 };
    int good = size > Head && size < sizeof blood_art && !memcmp(blood_art, "JA1BLD01", 8) &&
               blood_dword(blood_art + 8) == BloodSets && blood_dword(blood_art + 12) == BloodPictures;
    for (unsigned int i = 0; good && i < BloodSets * BloodPictures; ++i) {
        uint32_t at = blood_dword(blood_art + 16 + i * 8), length = blood_dword(blood_art + 20 + i * 8);
        good = at >= Head && length && at + length <= size && blood_art[at + length - 1] == 0xc3;
        blood_program[i / BloodPictures][i % BloodPictures] = at;
        blood_program_length[i / BloodPictures][i % BloodPictures] = length;
    }
    if (!good) {
        fprintf(stderr, "Blood stains: %s is not a stain file of this version, plain stains\n", path);
        return;
    }
    blood_art_loaded = 1;
    fprintf(stderr, "Blood stains: Deadly Games pictures (%s)\n", path);
}

/* Runs one drawing program (the tile program format, see host-llasm.c) with its top left at x, y
 * of the map picture. Stores outside the tile's own 16 x 14 cell are dropped: the stain is drawn
 * just before the tile's item, and the tiles after it must not paint over the items of tiles
 * drawn before (items on furniture come later, in the object pass, and stay on top anyway). */
static void blood_run_program(const unsigned char *p, uint32_t length, int x, int y)
{
    const unsigned char *end = p + length;
    const int left = x, top = y;
    while (p < end && *p != 0xc3) {
        unsigned int size;
        if (p[0] == 0x03 && p[1] == 0xfb) { ++y; p += 2; continue; }
        if (p[0] == 0xc6) { size = 1; p += 1; }
        else if (p[0] == 0xc7) { size = 4; p += 1; }
        else if (p[0] == 0x66 && p[1] == 0xc7) { size = 2; p += 2; }
        else return;
        if (p[0] != 0x47 || p + 2 + size > end) return;
        int at = x + (int8_t)p[1];
        for (unsigned int i = 0; i < size; ++i) {
            int column = at + (int)i;
            if (y >= top && y < top + 14 && y < PictureRows && column >= left && column < left + 16 &&
                column >= 0 && column < PictureStride && y >= 0)
                guest_zoom_pic[y * PictureStride + column] = p[2 + i];
        }
        p += 2 + size;
    }
}

/* Without the stain file: an irregular nine-by-five stain. The grid position determines which
 * direction it spreads. */
void HookBloodDraw(HookRegs *r)
{
    static const uint16_t pattern[4][5] = {
        {0x000, 0x000, 0x010, 0x004, 0x000},
        {0x000, 0x030, 0x059, 0x014, 0x000},
        {0x004, 0x078, 0x0fd, 0x03c, 0x040},
        {0x044, 0x0fc, 0x1fd, 0x0fe, 0x058},
    };
    if (!blood_current_sector() || HOOK_STACK(r, 2) == 0x73) return;
    unsigned int tile = (r->edi - GL(loc_100A18)) / BloodTileBytes;
    if (tile >= BloodTiles) return;
    unsigned int strength = blood[tile].strength;
    if (!strength) return;
    if (blood_art_loaded) {
        unsigned int set = G8(GL(loc_22A035) + 3) % BloodSets;
        unsigned int shape = blood[tile].shape & 3u;
        if (strength == 1 && shape == 0) shape = 1 + tile % 3u; /* picture 0 is empty */
        unsigned int picture = strength == BloodDeath ? 16u : (strength - 1u) * 4u + shape;
        if (G8(GL(loc_284E58) + G8(r->edi)) == 3) picture += 20;
        blood_run_program(blood_art + blood_program[set][picture], blood_program_length[set][picture],
                          (int)r->esi, (int)r->ebp);
        return;
    }
    if (r->esi > PictureStride - 14 || r->ebp > PictureRows - 12) return;
    unsigned char *row = guest_zoom_pic + (r->ebp + 7) * PictureStride + r->esi + 3 + (tile & 1);
    for (unsigned int y = 0; y < 5; ++y, row += PictureStride) {
        unsigned int bits = pattern[(strength > 4 ? 4 : strength) - 1][y];
        for (unsigned int x = 0; x < 9; ++x) {
            if (bits & (1u << x))
                row[(tile & 2) ? 8 - x : x] = (unsigned char)(122u - strength + ((x + y) & 1u));
        }
    }
}
GUEST_LABEL(loc_229CF8);   /* scroll x (map pixels) */
GUEST_LABEL(loc_229CFC);   /* scroll y */
GUEST_LABEL(loc_229D00);   /* the game's pointer x (frame pixels) */
GUEST_LABEL(loc_229D04);   /* pointer y */
GUEST_LABEL(loc_229DE4);   /* left edge of the software cursor's saved background */
GUEST_LABEL(loc_229DE8);   /* top edge */
GUEST_LABEL(loc_229C28);   /* width */
GUEST_LABEL(loc_229C50);   /* height */
GUEST_LABEL(loc_284F0B);   /* software cursor hidden */
GUEST_LABEL(loc_92E70);    /* software cursor suppressed over the toolbar */
GUEST_LABEL(loc_67BF0);    /* hide software cursor */
GUEST_LABEL(loc_673AC);    /* show software cursor */
GUEST_LABEL(loc_284F14);   /* redraw the map (byte) */
GUEST_LABEL(loc_95678);    /* the frame (pointer, 320 bytes per row) */
GUEST_LABEL(loc_1163BA);   /* option byte 2: Fast Scroll / scroll speed */
GUEST_LABEL(loc_92EFC);    /* the game's millisecond counter */
GUEST_LABEL(loc_9344C);    /* scroll direction down (byte) */
GUEST_LABEL(loc_9344D);    /* scroll direction across (byte) */
GUEST_LABEL(loc_1D8B8);    /* routines */
GUEST_LABEL(loc_1EDAC);    /* one scroll step */
GUEST_LABEL(loc_24830);    /* keeps the scroll position inside the sector */
GUEST_LABEL(loc_24880);    /* sets the view */
GUEST_LABEL(loc_248E4);    /* changes the view mode (al) */
GUEST_LABEL(loc_320A0);    /* a portrait */
GUEST_LABEL(loc_35880);    /* width of a text */
GUEST_LABEL(loc_358D0);    /* draws a text */
GUEST_LABEL(loc_92DE5);    /* show the pause watch */
GUEST_LABEL(loc_284F06);   /* watch blink */
GUEST_LABEL(loc_22A0F5);   /* minutes */
GUEST_LABEL(loc_22A0F6);   /* hours */
GUEST_LABEL(loc_A92BC);    /* drawing programs by shape */
GUEST_LABEL(loc_52DC8);    /* run a drawing program */

#define ZV(name) G32(GL(name))
#define ZMODE() ((uint32_t)G8(GL(loc_92DDF)))
#define PIC_VIEW (guest_addr(guest_zoom_pic) + 28u * PictureStride + 32u) /* the view's top left in the map picture */

enum { ZoomMap = 56, ZoomTexts = 16, ZoomTextLen = 80, ZoomPortraits = 12 };

/* where the logical view is shown in the frame rectangle (relative to it): listing zoom_fw .. zoom_oh */
typedef struct ZoomGeo { uint32_t fw, fh, lw, lh, ox, oy, ow, oh; } ZoomGeo;
extern ZoomGeo guest_zoom_geo;
/* the game's own (1x) view of each mode 0..3, as last seen (zoom_tick): frame rectangle left, top,
   width, height, and columns, rows; listing zoom_n_left .. zoom_n_rows */
typedef struct ZoomNormal { uint32_t left[4], top[4], w[4], h[4], cols[4], rows[4]; } ZoomNormal;
extern ZoomNormal guest_zoom_normal;
#define NORMAL(field, index) G32(guest_addr(guest_zoom_normal.field) + 4u * (index))

uint32_t guest_zoom_level;             /* level the player chose (0 = 1x); guest_zoom_vars[5] */
uint32_t guest_zoom_px, guest_zoom_py; /* the pointer converted by zoom_unscale (zoom_pointer) */

/* per level: factor * 1000 by which the view is wider than at 1x (0.25^(-k/6)) */
static const uint32_t zoom_factors[ZoomLevels] = { 1000, 1260, 1587, 2000, 2520, 3175, 4000, 5040 };
static uint32_t zoom_want_cx, zoom_want_cy, zoom_got_cx = 0xffffffffu, zoom_got_cy = 0xffffffffu;
static int32_t zoom_xtab[0x140];
/* texts and portraits of a zoomed-out redraw, drawn into the frame after the map */
typedef struct ZoomText {
    uint32_t kind;    /* 1 at the scaled place (labels), 0 at the same distance from the nearer edge (messages) */
    uint32_t x;       /* ecx of loc_358D0 */
    uint32_t args[6]; /* its stack arguments, the first the y */
    char text[ZoomTextLen];
} ZoomText;
static ZoomText zoom_texts[ZoomTexts];
static uint32_t zoom_text_count, zoom_portrait_count;
static uint8_t zoom_portraits[ZoomPortraits];

static int wide_request, wide_client_width, wide_client_height, wide_size_changed;
static int field_active, field_modal, island_modal_depth, inventory_depth;
static unsigned notice_depth;
static int notice_on_field;
static unsigned snap_surplus;
/* Loading and closing Settings both expose JA's native frame before its next
 * tactical tick. Retain the previous presentation through the first complete
 * map redraw at the restored geometry. The simulation and input keep running. */
static int waiting_for_field, field_geometry_set;
static unsigned geometry_redraw;

void HostWaitForTacticalFrame(void)
{
    if (!HostWindowFullscreen()) return;
    keep_level();
    if (!wide_request && !guest_zoom_level) return;
    waiting_for_field = 1;
    field_geometry_set = 0;
}

int HostOptionsScreenVisible(void);
int HostOptionsQuestionVisible(void);
int HostCustomMercVisible(void);

int HostTacticalFramePending(void)
{
    if (!waiting_for_field) return 0;
    /* A settings screen opened before the first map frame is drawn by the host itself: show it now,
     * and go on waiting for the map when it closes. */
    if (HostOptionsScreenVisible() || HostOptionsQuestionVisible() || HostCustomMercVisible()) return 0;
    if (!HostWindowFullscreen()) {
        waiting_for_field = 0;
        return 0;
    }
    if (!field_geometry_set || guest_zoom_busy || guest_zoom_info[InfoRedraws] == geometry_redraw)
        return 1;
    const unsigned char *frame = HostFrame();
    if (HostZoomTacticalMode(frame) <= 0) return 1;
    if (wide_request || guest_zoom_level) {
        MapPresentation map;
        if ((wide_request && !snap_surplus) || !zoom_view(frame, &map)) return 1;
    }
    waiting_for_field = 0;
    if (getenv("JA_ZOOM_STATS"))
        fprintf(stderr, "Tactical frame ready: level %u, %u x %u tiles, extra width %u\n",
                guest_zoom_level,ZV(loc_229CC8),ZV(loc_229CD0),snap_surplus);
    return 0;
}
static double source_x, source_y, source_width, source_height;
GUEST_LABEL(loc_93DBE);    /* a menu over the darkened map */
GUEST_LABEL(loc_92E4F);    /* a native dialog owns the pointer */

void HostZoomTacticalLifecycle(int reason)
{
    switch (reason) {
    case 0: field_active = 1; field_modal = island_modal_depth = inventory_depth = 0; break; /* tactical key loop */
    case 2: waiting_for_field = 0; ++field_modal; break;                     /* inventory, speech, island map */
    case 4:
        if (inventory_depth == field_modal) inventory_depth = 0;
        if (island_modal_depth == field_modal) island_modal_depth = 0;
        if (field_modal) --field_modal;
        break;
    case 5: waiting_for_field = 0; field_active = field_modal = island_modal_depth = inventory_depth = 0; break;
    case 6: waiting_for_field = 0; island_modal_depth = ++field_modal; break;
    case 7:
        waiting_for_field = 0;
        ++field_modal;
        if (!inventory_depth) inventory_depth = field_modal;
        break;
    }
}

int HostZoomInventoryActive(void) { return field_active && inventory_depth && !island_modal_depth; }

int HostZoomTacticalMode(const unsigned char *frame)
{
    if (!frame || !field_active) return -1;
    if (island_modal_depth) return 0;
    if (field_modal || G8(GL(loc_93DBE)) ||
        (G8(GL(loc_92E4F)) && !guest_zoom_button_capture && !notice_on_field)) return -1;
    unsigned mode = ZMODE();
    return mode <= 3 ? (int)mode : -1;
}

/* A translucent text notice owns the native pointer but leaves the tactical picture live. */
void HookZoomNoticeOpen(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (notice_depth++ == 0) notice_on_field = HostZoomTacticalMode(HostFrame()) > 0;
}

void HookZoomNoticeClose(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (notice_depth && --notice_depth == 0) {
        notice_on_field = 0;
        confirmation_panel = (HostRect){0};
        notice_shade = (HostRect){0};
        memset(notice_shade_mask, 0, sizeof notice_shade_mask);
    }
}

/* The confirmation is opaque. Its pixels can equal the old map indices,
 * which makes them indistinguishable from the map in the snapshot comparison. */
void HookZoomConfirmationPaint(HookRegs *r)
{
    if (!notice_on_field || HOOK_STACK(r, 0) != FrameWidth) return;
    uint32_t offset = r->eax - guest_addr(HostFrame());
    if (offset >= FrameWidth * FrameHeight || !r->ebx || !r->ecx) return;
    unsigned x = offset % FrameWidth, y = offset / FrameWidth;
    if (r->ebx > FrameWidth - x || r->ecx > FrameHeight - y) return;
    confirmation_panel = (HostRect){ (int)x, (int)y, (int)(x + r->ebx), (int)(y + r->ecx) };
}

/* The native shadow remaps the VGA pixels under a text notice. Save the
 * expected result so only the border and text are treated as foreground.
 * The compositor applies the same remap to the actual zoomed map samples. */
static void record_notice_shade(unsigned x, unsigned y, unsigned width, unsigned height,
                                const unsigned char *source, unsigned stride, const unsigned char *table)
{
    /* One notice can apply the shadow in several horizontal bands. */
    if (notice_shade.bottom == 0) notice_shade = (HostRect){ (int)x, (int)y, (int)(x + width), (int)(y + height) };
    else {
        if ((int)y < notice_shade.top) notice_shade.top = (int)y;
        if ((int)(y + height) > notice_shade.bottom) notice_shade.bottom = (int)(y + height);
        if ((int)x < notice_shade.left) notice_shade.left = (int)x;
        if ((int)(x + width) > notice_shade.right) notice_shade.right = (int)(x + width);
    }
    memcpy(notice_shade_table, table, sizeof notice_shade_table);
    for (unsigned row = 0; row < height; ++row)
        for (unsigned col = 0; col < width; ++col) {
            unsigned place = (y + row) * FrameWidth + x + col;
            notice_shaded_index[place] = table[source[row * stride + col]];
            notice_shade_mask[place] = 1;
        }
}

void HookZoomNoticeShade(HookRegs *r)
{
    if (!notice_depth || HOOK_STACK(r, 3) != FrameWidth) return;
    const unsigned char *frame = HostFrame();
    /* A notice can be raised from a modal handler while its backdrop is still
       the tactical field. Use the actual zoom snapshot in that case. */
    if (!notice_on_field) {
        MapPresentation map;
        if (!field_active || island_modal_depth || inventory_depth ||
            G8(GL(loc_93DBE)) || !zoom_view(frame, &map)) return;
    }
    uint32_t offset = HOOK_STACK(r, 0) - guest_addr(frame);
    unsigned width = HOOK_STACK(r, 1), height = HOOK_STACK(r, 2);
    if (offset >= FrameWidth * FrameHeight || !width || !height) return;
    unsigned x = offset % FrameWidth, y = offset / FrameWidth;
    if (width > FrameWidth - x || height > FrameHeight - y) return;
    record_notice_shade(x, y, width, height, frame + offset, FrameWidth, guest_ptr(HOOK_STACK(r, 4)));
}

/* JA shades the sector report in a 228-byte-pitch scratch picture before
 * drawing its text and copying the inner rectangle to the tactical frame. */
static int zoom_out_test(void);

void HookZoomSectorReportShade(HookRegs *r)
{
    if (!notice_depth || !zoom_out_test() || !field_active || island_modal_depth || inventory_depth) return;
    const unsigned char *source = guest_ptr(HOOK_STACK(r, 0));
    record_notice_shade(63, 42, 195, 70, source + 5 * 228 + 11, 228, guest_ptr(HOOK_STACK(r, 4)));
}
int HostZoomWideExtent(int extra_native_pixels, int client_width, int client_height)
{
    int extra = client_height > 0 && extra_native_pixels > 0 ? extra_native_pixels : 0;
    if (extra > FullWidth) extra = FullWidth;
    if (extra != wide_request || (extra && (client_width != wide_client_width || client_height != wide_client_height)))
        wide_size_changed = 1;
    wide_request = extra;
    wide_client_width = client_width;
    wide_client_height = client_height;
    return wide_request < (int)snap_surplus ? wide_request : (int)snap_surplus;
}

int HostZoomWideMap(const unsigned char *frame, HostRect *area)
{
    int mode = HostZoomTacticalMode(frame);
    if (mode <= 0 || !area || guest_zoom_info[InfoMode] != (unsigned)mode) return 0;
    area->left = NORMAL(left, mode);
    area->top = NORMAL(top, mode);
    area->right = area->left + NORMAL(w, mode);
    area->bottom = area->top + NORMAL(h, mode);
    return wide_request < (int)snap_surplus ? wide_request : (int)snap_surplus;
}

/* Match the compositor's panel boundaries. At 1x a world texel has the same physical
   scale as one native vertical VGA pixel, even at a fractional desktop scale. */
static double native_field_width(uint32_t mode)
{
    unsigned width = NORMAL(w, mode);
    if (!wide_request) return width;
    int64_t core = ((int64_t)wide_client_height * FrameWidth + FrameHeight / 2) / FrameHeight;
    uint32_t left = NORMAL(left, mode);
    int64_t panel_left = (left * core + FrameWidth - 1) / FrameWidth;
    int64_t panel_right = ((left + width) * core + FrameWidth - 1) / FrameWidth;
    double visible = (wide_client_width - core + panel_right - panel_left) * (double)FrameHeight / wide_client_height;
    /* A 56-column canvas has no native scroll room. Below that last full tile, cap
       at 55 columns so panning can still expose both outermost sector pixels. */
    if (visible > FullWidth - 16 && visible < FullWidth) return FullWidth - 16;
    return fmin(FullWidth, fmax(width, visible));
}

typedef struct ZoomStep {
    double width, height;         /* visible source pixels */
    uint32_t cols, rows;          /* whole tiles drawn by the game */
} ZoomStep;

typedef struct ZoomLadder {
    uint32_t left, width, height, last;
    int extra, client_width, client_height;
    unsigned surplus;
    ZoomStep steps[ZoomLevels];
} ZoomLadder;

static const ZoomLadder *zoom_ladder(uint32_t mode)
{
    static ZoomLadder views[4];
    ZoomLadder *v = &views[mode];
    uint32_t left = NORMAL(left, mode), width = NORMAL(w, mode), height = NORMAL(h, mode);
    if (v->left == left && v->width == width && v->height == height && v->extra == wide_request &&
        (!wide_request || (v->client_width == wide_client_width && v->client_height == wide_client_height)))
        return v;
    v->left = left;
    v->width = width;
    v->height = height;
    v->extra = wide_request;
    v->client_width = wide_client_width;
    v->client_height = wide_client_height;
    double base = native_field_width(mode);
    v->surplus = wide_request;
    if (base >= FullWidth - 16 && v->surplus > (unsigned)(base - width))
        v->surplus = (unsigned)(base - width);
    double limit = fmin(FullWidth / base, (double)FullHeight / height);
    for (unsigned level = 0; level < ZoomLevels; ++level) {
        double scale = zoom_factors[level] / 1000.0;
        /* A full last tile leaves the native camera no scroll range on that axis.
           Make it the exact fitting step, including the fractional tile on the other axis. */
        double extent_x = base * scale, extent_y = height * scale;
        int last = extent_x > FullWidth - 16 || extent_y > FullHeight - 14 || level == ZoomLevels - 1;
        if (last) {
            extent_x = fmin(FullWidth, base * limit);
            extent_y = fmin(FullHeight, height * limit);
        }
        v->steps[level] = (ZoomStep){extent_x, extent_y, (uint32_t)ceil(extent_x / 16), (uint32_t)ceil(extent_y / 14)};
        if (last) {
            v->last = level;
            break;
        }
    }
    return v;
}

static uint32_t zoom_max(uint32_t mode) { return zoom_ladder(mode)->last; }

static const ZoomStep *zoom_step(uint32_t mode, uint32_t level)
{
    const ZoomLadder *v = zoom_ladder(mode);
    return &v->steps[level < v->last ? level : v->last];
}

static void zoom_size(uint32_t mode, uint32_t level, uint32_t *cols, uint32_t *tile_rows)
{
    const ZoomStep *step = zoom_step(mode, level);
    *cols = step->cols;
    *tile_rows = step->rows;
}

/* mode 1..3 -> the level shown in that mode (the player's, at most the mode's last) */
static uint32_t zoom_eff(uint32_t mode)
{
    uint32_t max = zoom_max(mode);
    return max <= guest_zoom_level ? max : guest_zoom_level;
}

/* Is the view a zoom-out view: a map view mode with a logical view larger than its frame rectangle? */
static int zoom_out_test(void)
{
    uint32_t mode = ZMODE();
    if (mode < 1 || mode > 3) return 0;
    if ((int32_t)(ZV(loc_229CD8) - ZV(loc_229CB8) + 1) < (int32_t)ZV(loc_229CBC)) return 1;
    return (int32_t)(ZV(loc_229CDC) - ZV(loc_229CC4) + 1) < (int32_t)ZV(loc_229CC0);
}

static double crop_offset(uint32_t full, uint32_t canvas, double visible, uint32_t scroll)
{
    uint32_t travel = full - canvas;
    return travel ? (canvas - visible) * fmin(scroll, travel) / travel : 0;
}

/* Use the entire displayed field at every level. The surplus tiles allow native
   blits to stay tile aligned while presentation and picking share the exact crop. */
static void zoom_geometry(void)
{
    ZoomGeo *z = &guest_zoom_geo;
    z->fw = ZV(loc_229CD8) - ZV(loc_229CB8) + 1;
    z->fh = ZV(loc_229CDC) - ZV(loc_229CC4) + 1;
    z->lw = ZV(loc_229CBC);
    z->lh = ZV(loc_229CC0);
    const ZoomStep *step = zoom_step(ZMODE(), guest_zoom_level);
    source_width = fmin(z->lw, step->width);
    source_height = fmin(z->lh, step->height);
    source_x = crop_offset(FullWidth, z->lw, source_width, ZV(loc_229CF8));
    source_y = crop_offset(FullHeight, z->lh, source_height, ZV(loc_229CFC));
    z->ox = z->oy = 0;
    z->ow = z->fw;
    z->oh = z->fh;
}

/* Each half-pixel x passed by the guest and each map overlay use the same visible
   interval as the host renderer. The original tile canvas remains intact for blits. */
static double view_x_at(double frame_x)
{
    return source_x + frame_x * source_width / guest_zoom_geo.ow;
}

static double view_y_at(double frame_y)
{
    return source_y + frame_y * source_height / guest_zoom_geo.oh;
}

int HostZoomMapFrameX(int logical_x)
{
    return (int)((logical_x - source_x) * guest_zoom_geo.ow / source_width) + (int)guest_zoom_geo.ox;
}

int HostZoomMapFrameY(int logical_y)
{
    return (int)((logical_y - source_y) * guest_zoom_geo.oh / source_height) + (int)guest_zoom_geo.oy;
}

/* Draws the logical view scaled into a picture of the frame rectangle (nearest pixel, pixel
   centres; bars black): out = top left of the rectangle, stride = bytes per row, rows `row` up to
   `end` (exclusive) of the rectangle. zoom_geometry must have run. */
static void zoom_scale(uint32_t out, uint32_t stride, uint32_t row, uint32_t end)
{
    const ZoomGeo *z = &guest_zoom_geo;
    if ((int32_t)end > (int32_t)z->fh) end = z->fh;
    uint32_t x = 0;
    do {
        uint32_t place = x - z->ox;
        if ((int32_t)place < 0 || (int32_t)place >= (int32_t)z->ow) zoom_xtab[x] = -1;
        else zoom_xtab[x] = (int32_t)view_x_at(place + 0.5);
    } while (++x < z->fw);
    for (; (int32_t)row < (int32_t)end; ++row) {
        uint8_t *line = guest_ptr(row * stride + out);
        uint32_t place = row - z->oy;
        if ((int32_t)place < 0 || (int32_t)place >= (int32_t)z->oh) {
            memset(line, 0, z->fw);
            continue;
        }
        const uint8_t *in = guest_ptr((uint32_t)view_y_at(place + 0.5) * PictureStride + PIC_VIEW);
        uint32_t i = 0;
        do {
            int32_t from = zoom_xtab[i];
            line[i] = from < 0 ? 0 : in[from];
        } while (++i < z->fw);
    }
}

/* place in the rectangle (of `size`), shown size, bar before it -> 2 * place in the shown view + 1 */
static uint32_t zoom_unscale_place(uint32_t place, uint32_t size, uint32_t shown, uint32_t bar)
{
    if ((int32_t)place < 0 || (int32_t)place >= (int32_t)size) {
        place -= bar;
    } else {
        place -= bar;
        if ((int32_t)place < 0) place = 0;
        if ((int32_t)place >= (int32_t)shown) place = shown - 1;
    }
    return place * 2 + 1;
}

/* x, y in the frame -> the same point of the logical view, given as if the logical view were drawn
   at the frame rectangle's top left without scaling (what the conversions to map places expect).
   Inside the rectangle the point is limited to the shown view (bars). */
static void zoom_unscale(uint32_t *x, uint32_t *y)
{
    if (!zoom_out_test()) return;
    zoom_geometry();
    const ZoomGeo *z = &guest_zoom_geo;
    uint32_t across = zoom_unscale_place(*x - ZV(loc_229CB8), z->fw, z->ow, z->ox);
    across = (uint32_t)(int32_t)view_x_at((int32_t)across * 0.5) + ZV(loc_229CB8);
    uint32_t down = zoom_unscale_place(*y - ZV(loc_229CC4), z->fh, z->oh, z->oy);
    down = (uint32_t)(int32_t)view_y_at((int32_t)down * 0.5) + ZV(loc_229CC4);
    *x = across;
    *y = down;
}

/* mode: the view keeps the mode's own map area as its frame rectangle */
static void zoom_frame_rect(uint32_t mode)
{
    uint32_t left = NORMAL(left, mode), top = NORMAL(top, mode);
    ZV(loc_229CB8) = left;
    ZV(loc_229CD8) = left + NORMAL(w, mode) - 1;
    ZV(loc_229CC4) = top;
    ZV(loc_229CDC) = top + NORMAL(h, mode) - 1;
}

/* Is mode, columns, rows the game's own view of that mode? */
static int zoom_is_normal(uint32_t mode, uint32_t cols, uint32_t tile_rows)
{
    if (mode == 1) return cols == 14 && tile_rows == 12;
    if (cols != 20) return 0;
    if (mode == 2) return tile_rows == 12;
    return tile_rows == 14 || tile_rows == 13;
}

/* The view of the current mode gets the size of `level`; it keeps its centre (it moves by half the
   difference, so that zooming out and in again ends where it began): the view's centre, or, when
   the view is still where the last resize left it, the centre the player had before (a view held
   back at the sector edge comes back to it). ebp: the caller's, as the assembly passed it on. */
static void zoom_resize(uint32_t ebp, uint32_t level)
{
    HookRegs g = { 0 };
    uint32_t mode = ZMODE(), cols, tile_rows;
    zoom_size(mode, level, &cols, &tile_rows);
    uint32_t cx = (ZV(loc_229CBC) >> 1) + ZV(loc_229CF8), cy = (ZV(loc_229CC0) >> 1) + ZV(loc_229CFC);
    if (cx == zoom_got_cx && cy == zoom_got_cy) {
        cx = zoom_want_cx;
        cy = zoom_want_cy;
    } else {
        zoom_want_cx = cx;
        zoom_want_cy = cy;
    }
    ZV(loc_229CF8) = (cx - (cols << 3) + 8) & ~15u;   /* whole tiles across */
    ZV(loc_229CFC) = (uint32_t)((int32_t)(cy - tile_rows * 7 + 7 + 14 * 0x100) / 14 - 0x100) * 14;   /* and down */
    g.eax = 0;
    g.ebx = tile_rows;
    g.ecx = mode;
    g.edx = cols;
    g.esi = 14;
    g.edi = cy;
    g.ebp = ebp;
    host_guest_call(&g, GL(loc_1D8B8), 0, NULL);
    g.ebx = tile_rows;
    g.edx = cols;
    g.eax = NORMAL(top, g.ecx);
    host_guest_call(&g, GL(loc_24880), 0, NULL);
    g.ebx = tile_rows;
    g.edx = cols;
    zoom_frame_rect(g.ecx);
    host_guest_call(&g, GL(loc_24830), 0, NULL);
    zoom_got_cx = (ZV(loc_229CBC) >> 1) + ZV(loc_229CF8);
    zoom_got_cy = (ZV(loc_229CC0) >> 1) + ZV(loc_229CFC);
    G8(GL(loc_284F14)) = 1;
}

/* level chosen by the player */
static void zoom_set(uint32_t ebp, uint32_t level)
{
    guest_zoom_level = level;
    guest_zoom_info[InfoLevel] = level;
    zoom_resize(ebp, level);
}

/* Zooming in keeps the map point under the pointer (once patch-zoompointer.ps1). When the game's
   pointer (frame pixels) is over the shown map picture of the frame rectangle (not over the panels,
   not over a bar beside the picture), the map point under it is taken before the change (in half
   pixels: the scroll position plus the pointer's place in the logical view, as zoom_unscale
   converts it), zoom_set makes the closer view, and the scroll position is then set so that the
   same point is under the pointer again, to the nearest whole tile (16 across, 14 down); the
   game's limit at the sector edges (loc_24830) applies. Otherwise zoom_set as it is (the centre
   stays). r: the registers at the call, eax = the level. */
static void zoom_set_pointer(const HookRegs *r)
{
    const ZoomGeo *z = &guest_zoom_geo;
    zoom_geometry();
    uint32_t across = ZV(loc_229D00) - ZV(loc_229CB8), down = 0;
    int over = 0;
    if (across < z->fw) {
        across -= z->ox;
        if ((int32_t)across >= 0 && (int32_t)across < (int32_t)z->ow) {
            down = ZV(loc_229D04) - ZV(loc_229CC4);
            if (down < z->fh) {
                down -= z->oy;
                over = (int32_t)down >= 0 && (int32_t)down < (int32_t)z->oh;
            }
        }
    }
    if (!over) {
        zoom_set(r->ebp, r->eax);
        return;
    }
    /* the map point under the pointer, in half map pixels: 2 * scroll + (2 * place + 1) * logical / shown */
    uint32_t anchor_x = (uint32_t)(int32_t)(2 * view_x_at(across + 0.5)) + ZV(loc_229CF8) * 2;
    uint32_t anchor_y = (uint32_t)(int32_t)(2 * view_y_at(down + 0.5)) + ZV(loc_229CFC) * 2;
    zoom_set(r->ebp, r->eax);
    zoom_geometry();
    /* the pointer's place in the new view (limited to the shown picture), in half pixels */
    uint32_t place = zoom_unscale_place(ZV(loc_229D00) - ZV(loc_229CB8), z->fw, z->ow, z->ox);
    place = (uint32_t)(int32_t)(2 * view_x_at((int32_t)place * 0.5));
    /* scroll across = (anchor - place) / 2, to the nearest multiple of 16 */
    uint32_t scroll_x = (uint32_t)((int32_t)(anchor_x - place + 0x10) >> 5) << 4;
    place = zoom_unscale_place(ZV(loc_229D04) - ZV(loc_229CC4), z->fh, z->oh, z->oy);
    place = (uint32_t)(int32_t)(2 * view_y_at((int32_t)place * 0.5));
    /* scroll down = (anchor - place) / 2, to the nearest multiple of 14 */
    HookRegs g = *r;
    g.edi = anchor_y - place;
    int32_t steps = (int32_t)(g.edi + 0xe + 0x1c * 0x100);
    g.edx = (uint32_t)(steps % 0x1c);
    g.eax = (uint32_t)(steps / 0x1c - 0x100) * 0xe;
    g.ecx = 0x1c;
    g.ebx = z->oh;
    g.esi = scroll_x;
    ZV(loc_229CFC) = g.eax;
    ZV(loc_229CF8) = scroll_x;
    host_guest_call(&g, GL(loc_24830), 0, NULL);
    G8(GL(loc_284F14)) = 1;
}

/* Key table, '+' and '=' (the listing then goes on at loc_1409B). On the sector overview it goes
   back to the view the player came from (zoom_tick then puts back the level); in a map view one
   level closer, at the pointer (1x is the closest level). */
void HookZoomKeyIn(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t mode = ZMODE();
    r->ecx = mode;
    if (!mode) {
        uint32_t back = G8(GL(loc_92DB9));
        if (back < 1 || back > 3) back = 1;
        HookRegs g = *r;
        g.eax = back;
        host_guest_call(&g, GL(loc_248E4), 0, NULL);
        *r = g;
        return;
    }
    if (mode > 3) return;
    r->eax = zoom_eff(mode);
    if (!r->eax) return;
    --r->eax;
    zoom_set_pointer(r);
}

/* Beyond the last tactical step, use the native Insert handler for the sector overview. */
void HookZoomKeyOut(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t mode = ZMODE();
    r->ecx = mode;
    hook_set_flag(r, HOOK_ZF, 0);
    if (mode < 1 || mode > 3) return;
    r->edx = zoom_eff(mode);
    r->eax = zoom_max(mode);
    if (r->edx >= r->eax) {
        hook_set_flag(r, HOOK_ZF, 1); /* zoom_key_out branches to loc_137C8 */
        return;
    }
    r->eax = r->edx + 1;
    zoom_set(r->ebp, r->eax);
}

/* zoom_eff: ecx = mode 1..3 -> eax = the level shown in that mode (patch-portraitoverlay.ps1) */
void HookZoomEff(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = zoom_eff(r->ecx);
}

/* zoom_resize: eax = level whose size the view of the current mode gets; keeps every register */
void HookZoomResize(HookRegs *r)
{
    HOOK_COUNT();
    zoom_resize(r->ebp, r->eax);
}

/* Start of every tactical redraw (loc_176C8): the frame is not incomplete yet, no texts or
   portraits are kept. (A menu over the darkened map, loc_93DBE, used to get the 1x view here; with
   zoom-out the frame rectangle is always the mode's real map area, so the menus sit where they sit
   at 1x and the view stays: patch-zoomstay.ps1.) */
void HookZoomMenu(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    guest_zoom_busy = 0;
    zoom_text_count = 0;
    zoom_portrait_count = 0;
}

GUEST_LABEL(loc_682AC);
GUEST_LABEL(loc_337CC4);
GUEST_LABEL(loc_337CC8);
GUEST_LABEL(loc_337CCC);

/* The guard map (loc_42A2D and loc_4392F) leaves its inset mouse range in
   both JA and the DOS driver. Restore the field bounds on the first tactical
   input pass, including entry from the morning guard map. */
static void restore_field_mouse_range(const HookRegs *r)
{
    if (GS32(GL(loc_337CCC)) != 3 || GS32(GL(loc_337CC4)) != 3 ||
        GS32(GL(loc_337CC8)) != 312 || HostZoomTacticalMode(HostFrame()) < 0) return;
    HookRegs g = *r;
    g.eax = g.edx = 0;
    g.ebx = 319;
    g.ecx = 199;
    host_guest_call(&g, GL(loc_682AC), 0, NULL);
    HostDisplayReportPointer();
}
/* Start of the tactical key handler (loc_13490), every pass of the main loop. Learns the game's own
   view of each mode when the game sets it, and puts the player's zoom level back on it (after the
   overview, another view, a new sector, a loaded game). When the view changed to another mode, the
   centre stays where it was. Views the game sets elsewhere are left alone. Keeps every register. */
void HookZoomTick(HookRegs *r)
{
    HOOK_COUNT();
    restore_field_mouse_range(r);
    uint32_t mode = ZMODE();
    if (!mode) waiting_for_field = 0;
    if (mode < 1 || mode > 3) return;
    uint32_t cols = ZV(loc_229CC8), tile_rows = ZV(loc_229CD0);
    if (zoom_is_normal(mode, cols, tile_rows)) {
        NORMAL(left, mode) = ZV(loc_229CB8);
        NORMAL(top, mode) = ZV(loc_229CC4);
        NORMAL(w, mode) = ZV(loc_229CBC);
        NORMAL(h, mode) = ZV(loc_229CC0);
        NORMAL(cols, mode) = cols;
        NORMAL(rows, mode) = tile_rows;
    } else if (ZV(loc_229CB8) != NORMAL(left, mode) || ZV(loc_229CC4) != NORMAL(top, mode)) {
        return;
    }
    uint32_t level = zoom_eff(mode);
    if (guest_zoom_level > level) {
        guest_zoom_level = level;
        guest_zoom_info[InfoLevel] = level;
    }
    zoom_size(mode, level, &cols, &tile_rows);
    if (cols != ZV(loc_229CC8) || tile_rows != ZV(loc_229CD0)) zoom_resize(r->ebp, level);
    if (waiting_for_field && !field_geometry_set) {
        field_geometry_set = 1;
        geometry_redraw = guest_zoom_info[InfoRedraws];
        G8(GL(loc_284F14)) = 1;
    }
    if (wide_size_changed) G8(GL(loc_284F14)) = 1;
    wide_size_changed = 0;
}

/* Start of loc_248E4 (al = the view mode to change to): a zoomed-out view first gets the mode's own
   size, keeping its centre, so that the game's change of view (which keeps the centre of its own
   views) keeps the centre too; zoom_tick puts the level back in the new view. */
void HookZoomUnzoom(HookRegs *r)
{
    HOOK_COUNT();
    if ((uint32_t)(int32_t)(int8_t)r->eax == ZMODE() || !zoom_out_test()) return;
    int saved_width = wide_request;
    wide_request = 0;
    zoom_resize(r->ebp, 0);
    wide_request = saved_width;
}

/* zoom_out_test: ZF = 0 (jnz) when the view is a zoom-out view; keeps every register */
void HookZoomOutTest(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_ZF, !zoom_out_test());
}

/* zoom_geometry: zoom_fw .. zoom_oh (patch-itemlook.ps1) */
void HookZoomGeometry(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    zoom_geometry();
}

/* zoom_scale: edi = top left of the rectangle, ebp = bytes per row, rows ebx up to ecx (patch-itemlook.ps1) */
void HookZoomScale(HookRegs *r)
{
    HOOK_COUNT();
    zoom_scale(r->edi, r->ebp, r->ebx, r->ecx);
}

/* Remove the software cursor before the map copy can overwrite it. Otherwise a
   notice opened immediately after the redraw can restore pixels from the old map. */
static int redraw_cursor;

void HookZoomMapCopyBegin(HookRegs *r)
{
    redraw_cursor = 0;
    if (G8(GL(loc_284F0B)) || G8(GL(loc_92E70))) return;
    int x = GS32(GL(loc_229DE4)), y = GS32(GL(loc_229DE8));
    int width = GS32(GL(loc_229C28)), height = GS32(GL(loc_229C50));
    if (x < 0 || y < 0 || x >= FrameWidth || y >= FrameHeight ||
        width <= 0 || width > 42 || height <= 0 || height > 64 ||
        x > GS32(GL(loc_229CD8)) || y > GS32(GL(loc_229CDC)) ||
        x + width <= GS32(GL(loc_229CB8)) || y + height <= GS32(GL(loc_229CC4))) return;

    redraw_cursor = 1;
    HookRegs g = *r;
    host_guest_call(&g, GL(loc_67BF0), 0, NULL);
}

void HookZoomMapCopyEnd(HookRegs *r)
{
    if (!redraw_cursor) return;
    redraw_cursor = 0;
    HookRegs g = *r;
    host_guest_call(&g, GL(loc_673AC), 0, NULL);
}

/* In place of loc_52AE0 (eax = destination, edx = source, ebx = width, ecx = rows, then the
   destination's and the source's bytes per row on the stack) for the frame copies of the tactical
   redraw (the 14 rows into the top-bar buffer and the map copy at loc_17B1D): a zoom-out view is
   drawn scaled into the rows of the frame rectangle that the copy would have written, ZF = 0 (the
   listing returns, ret 8); otherwise ZF = 1 (jz loc_52AE0). From here to the end of the pass the
   frame is incomplete (guest_zoom_busy: the host presents the last complete image meanwhile). */
void HookZoomCopy(HookRegs *r)
{
    HOOK_COUNT();
    if (!zoom_out_test()) {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    hook_set_flag(r, HOOK_ZF, 0);
    guest_zoom_busy = 1;
    zoom_geometry();
    uint32_t row = (r->edx - PIC_VIEW) / PictureStride, stride = HOOK_STACK(r, 1);
    zoom_scale(r->eax - row * stride, stride, row, r->ecx + row);
}

/* zoom_unscale and the start of loc_159CC (screen to map): eax = x, edx = y in the frame -> the
   point of the logical view (patch-group.ps1 calls it too) */
void HookZoomUnscale(HookRegs *r)
{
    HOOK_COUNT();
    zoom_unscale(&r->eax, &r->edx);
}

/* The inline screen-to-map copies (loc_1C514, loc_24B06): guest_zoom_px, guest_zoom_py = the
   pointer (loc_229D00, loc_229D04) converted by zoom_unscale */
void HookZoomPointer(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    uint32_t x = ZV(loc_229D00), y = ZV(loc_229D04);
    zoom_unscale(&x, &y);
    guest_zoom_px = x;
    guest_zoom_py = y;
}

/* Map to screen (end of loc_1FB28 / loc_1FB50, pop-ups drawn at a tile): eax = x / y in the frame
   of a logical view drawn without scaling -> where the scaled view shows it */
void HookZoomScaleX(HookRegs *r)
{
    HOOK_COUNT();
    if (!zoom_out_test()) return;
    zoom_geometry();
    r->eax = (uint32_t)HostZoomMapFrameX((int32_t)(r->eax - ZV(loc_229CB8))) + ZV(loc_229CB8);
}
void HookZoomScaleY(HookRegs *r)
{
    HOOK_COUNT();
    if (!zoom_out_test()) return;
    zoom_geometry();
    r->eax = (uint32_t)HostZoomMapFrameY((int32_t)(r->eax - ZV(loc_229CC4))) + ZV(loc_229CC4);
}

/* loc_1259C (curtain opening) after its redraw: for a zoom-out view the redraw shows the view; draw
   it once more into the frame and leave out the curtain, ZF = 0 (jnz loc_12682). */
void HookZoomOpen(HookRegs *r)
{
    HOOK_COUNT();
    if (!zoom_out_test()) {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    zoom_geometry();
    zoom_scale(ZV(loc_229CC4) * 0x140 + ZV(loc_229CB8) + ZV(loc_95678), 0x140, 0, guest_zoom_geo.fh);
    hook_set_flag(r, HOOK_ZF, 0);
}

/* In place of loc_358D0 (text: eax = string, edx = picture, ebx = bytes per row, ecx = x, six
   arguments on the stack, the first the y) for texts the redraw writes over the map. Zoomed out,
   the text is kept (with its place in the picture) and drawn unscaled into the frame after the map
   (zoom_overlays), ZF = 0 (the listing returns, ret 0x18); otherwise ZF = 1 (jz loc_358D0). */
static void zoom_text(HookRegs *r, uint32_t kind)
{
    int out = zoom_out_test();
    hook_set_flag(r, HOOK_ZF, !out);
    if (!out || zoom_text_count >= ZoomTexts) return;
    ZoomText *text = &zoom_texts[zoom_text_count++];
    text->kind = kind;
    text->x = r->ecx;
    for (int i = 0; i < 6; ++i) text->args[i] = HOOK_STACK(r, 1 + i);
    for (int i = 0; i < ZoomTextLen - 1; ++i)
        if ((text->text[i] = (char)G8(r->eax + (uint32_t)i)) == 0) return;
    text->text[ZoomTextLen - 1] = 0;
}
/* labels of soldiers, the text at the pointer tile, the number at the path: at the scaled place */
void HookZoomTextMap(HookRegs *r)
{
    HOOK_COUNT();
    zoom_text(r, 1);
}
/* messages: at the same distance from the nearer edge of the view (across, the centre is kept) */
void HookZoomTextView(HookRegs *r)
{
    HOOK_COUNT();
    zoom_text(r, 0);
}

/* In place of loc_320A0 for the portraits the wide views draw over the map: zoomed out they are
   drawn after the map, straight into the frame (zoom_overlays), ZF = 0 (ret); else ZF = 1 (jz loc_320A0). */
void HookZoomPortrait(HookRegs *r)
{
    HOOK_COUNT();
    int out = zoom_out_test();
    hook_set_flag(r, HOOK_ZF, !out);
    if (out && zoom_portrait_count < ZoomPortraits) zoom_portraits[zoom_portrait_count++] = (uint8_t)r->eax;
}

/* In place of loc_52AE0 where the source is a place of the map picture taken for a frame place
   (picture x = frame x - left + 0x20, y = frame y - top + 0x1c): the 3-option dialog's background
   (loc_3E318) and the map restore in loc_4BEA6. Zoomed out, the frame place shows the scaled view:
   the pixels come from guest_zoom_snap at the frame place (320 bytes per row) instead. The listing
   goes on to loc_52AE0. */
void HookZoomCopyMapArea(HookRegs *r)
{
    HOOK_COUNT();
    if (!zoom_out_test()) return;
    uint32_t offset = r->edx - guest_addr(guest_zoom_pic);
    uint32_t row = offset / PictureStride - 0x1c + ZV(loc_229CC4), col = offset % PictureStride - 0x20 + ZV(loc_229CB8);
    r->edx = row * 0x140 + col + guest_addr(guest_zoom_snap);
    HOOK_STACK(r, 2) = 0x140;
}

static uint32_t zoom_clip(uint32_t value, uint32_t low, uint32_t high)
{
    if ((int32_t)value > (int32_t)high) value = high;
    if ((int32_t)value < (int32_t)low) value = low;
    return value;
}

/* After the map is in the frame: the kept portraits, then the kept texts, unscaled, at the scaled
   place of what they belong to and inside the map area. g: the registers as the assembly had them. */
static void zoom_overlays(HookRegs *g)
{
    const ZoomGeo *z = &guest_zoom_geo;
    for (g->esi = 0; g->esi < zoom_portrait_count; ++g->esi) {
        g->eax = zoom_portraits[g->esi];
        g->edx = 1;
        host_guest_call(g, GL(loc_320A0), 0, NULL);
    }
    zoom_portrait_count = 0;
    zoom_geometry();
    for (g->esi = 0; g->esi < zoom_text_count; ++g->esi) {
        ZoomText *text = &zoom_texts[g->esi];
        uint32_t esi = g->esi, edi = guest_addr(text);
        /* width of the text in its font (the fifth argument), for keeping it inside the map area */
        g->edi = edi;
        g->eax = guest_addr(text->text);
        g->edx = (uint32_t)(int32_t)(int8_t)text->args[4];
        host_guest_call(g, GL(loc_35880), 0, NULL);
        g->edi = edi;
        g->esi = esi;
        g->ebp = g->eax;
        /* across: the place the scaled view shows; a centred text (second argument) needs half its
           width on either side, another its whole width on the right */
        uint32_t x = (uint32_t)HostZoomMapFrameX((int32_t)(text->x - 0x20)) + ZV(loc_229CB8);
        g->edx = ZV(loc_229CB8);
        g->ecx = ZV(loc_229CB8) + z->fw - g->ebp;
        if ((uint8_t)text->args[1]) {
            g->ebx = g->ebp >> 1;
            g->edx += g->ebx;
            g->ecx += g->ebx;
        }
        g->ecx = zoom_clip(x, g->edx, g->ecx);
        /* down */
        uint32_t y = text->args[0];
        if (!text->kind) {
            y -= 0x1c;
            if ((int32_t)y > (int32_t)(z->lh >> 1)) y = y - z->lh + z->oh;
            y += z->oy + ZV(loc_229CC4);
        } else {
            /* the text's lower edge (about 8 pixels below its top) where the scaled view shows it,
               so that a label stays just above the soldier it belongs to */
            y += 8;
            y = (uint32_t)HostZoomMapFrameY((int32_t)(y - 0x1c)) + ZV(loc_229CC4);
            y -= 8;
        }
        y = zoom_clip(y, ZV(loc_229CC4), ZV(loc_229CC4) + z->fh - 9);
        uint32_t args[6] = { y, text->args[1], text->args[2], text->args[3], text->args[4], text->args[5] };
        g->eax = guest_addr(text->text);
        g->edx = ZV(loc_95678);
        g->ebx = 0x140;
        host_guest_call(g, GL(loc_358D0), 6, args);
    }
    zoom_text_count = 0;
}

/* The watch belongs to the tactical HUD. Drawing it on the enlarged tile canvas
 * clips its left edge and scales the artwork separately from its time readout. */
void HookZoomWatchMap(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, !zoom_out_test());
}

static void zoom_draw_watch(const HookRegs *r)
{
    if (!G8(GL(loc_92DE5)) || !G8(GL(loc_284F06))) return;
    extern uint32_t guest_pov_watch;
    const ZoomGeo *z = &guest_zoom_geo;
    uint32_t x = ZV(loc_229CB8) + (guest_pov_watch * z->fw + z->lw / 2) / z->lw;
    uint32_t y = ZV(loc_229CC4);
    uint32_t frame = ZV(loc_95678);
    const unsigned tiles[] = { 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xd1 };
    HookRegs g = *r;
    for (unsigned i = 0; i < sizeof tiles / sizeof tiles[0]; ++i) {
        uint32_t tile_y = y + (i % 4) * 14;
        g.eax = frame;
        g.ebx = FrameWidth;
        g.ecx = x + (i / 4) * 16;
        g.edx = G32(GL(loc_A92BC) + tiles[i] * 4);
        host_guest_call(&g, GL(loc_52DC8), 1, &tile_y);
    }
    char time[16];
    snprintf(time, sizeof time, "%2d:%02d", GS8(GL(loc_22A0F6)), GS8(GL(loc_22A0F5)));
    uint32_t args[6] = { y + 27, 0, 1, 0, 0, 0x12c };
    g.eax = guest_addr(time);
    g.ebx = FrameWidth;
    g.ecx = x + 5;
    g.edx = frame;
    host_guest_call(&g, GL(loc_358D0), 6, args);
}

/* After every tactical redraw that reached the frame (end of loc_17B1D): hands the host what it
   needs to draw the map area in true colour (zoomed out only), then draws the kept overlays.
     guest_zoom_info: +0 redraws, +4 columns, +8 rows, +12 level, +16 kind (2 = zoomed out, else 0),
     +20 logical width, +24 height, +28/+32/+36/+40 where the view is shown in the frame rectangle
     (x, y, width, height), +44/+48/+52/+56 the frame rectangle (left, top, width, height), +60 view
     mode, +64/+68 frame lines above / below the rectangle were saved, +72/+76 scroll position
     guest_zoom_full: the logical view, FullWidth bytes per row
     guest_zoom_snap: the frame as the scaled copy drew it (320 bytes per row, rectangle only)
     guest_zoom_border: the frame line above the rectangle, then the line below it
   The listing saves and restores every register and the flags around the hook. */
void HookZoomSnapshot(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t *info = guest_zoom_info;
    const ZoomGeo *z = &guest_zoom_geo;
    ++info[InfoRedraws];
    snap_surplus = 0;
    info[InfoKind] = 0;
    info[InfoMode] = ZMODE();
    info[InfoScrollX] = ZV(loc_229CF8);
    info[InfoScrollY] = ZV(loc_229CFC);
    if (!zoom_out_test()) return;
    zoom_geometry();
    snap_surplus = zoom_ladder(ZMODE())->surplus;
    info[InfoColumns] = ZV(loc_229CC8);
    info[InfoRows] = ZV(loc_229CD0);
    info[InfoWidth] = z->lw;
    snapshot_x = source_x;
    snapshot_y = source_y;
    snapshot_width = source_width;
    snapshot_height = source_height;
    snapshot_native_pixels = wide_request && !guest_zoom_level;
    info[InfoHeight] = z->lh;
    info[InfoShowX] = z->ox;
    info[InfoShowY] = z->oy;
    info[InfoShowWidth] = z->ow;
    info[InfoShowHeight] = z->oh;
    info[InfoLeft] = ZV(loc_229CB8);
    info[InfoTop] = ZV(loc_229CC4);
    info[InfoAreaWidth] = z->fw;
    info[InfoAreaHeight] = z->fh;
    /* the registers as the assembly left them for the overlays' calls */
    HookRegs g = *r;
    g.esi = PIC_VIEW;
    g.edi = guest_addr(guest_zoom_full);
    g.edx = z->lh;
    do {
        memcpy(guest_ptr(g.edi), guest_ptr(g.esi), (z->lw >> 2) * 4);
        g.esi += PictureStride;
        g.edi += FullWidth;
    } while (--g.edx);
    g.edi = ZV(loc_229CC4) * 0x140 + ZV(loc_229CB8) + guest_addr(guest_zoom_snap);
    g.ebp = 0x140;
    g.ebx = 0;
    g.ecx = z->fh;
    zoom_scale(g.edi, g.ebp, g.ebx, g.ecx);
    info[InfoAbove] = info[InfoBelow] = 0;
    g.eax = ZV(loc_229CC4);
    if (g.eax) {
        g.eax -= 1;
        g.esi = g.eax * 0x140 + ZV(loc_95678);
        memcpy(guest_zoom_border, guest_ptr(g.esi), 0x140);
        g.esi += 0x140;
        g.edi = guest_addr(guest_zoom_border) + 0x140;
        g.ecx = 0;
        info[InfoAbove] = 1;
    }
    g.eax = ZV(loc_229CDC) + 1;
    if (g.eax < 0xc8) {
        g.esi = g.eax * 0x140 + ZV(loc_95678);
        memcpy(guest_zoom_border + 0x140, guest_ptr(g.esi), 0x140);
        g.esi += 0x140;
        g.edi = guest_addr(guest_zoom_border) + 0x280;
        g.ecx = 0;
        info[InfoBelow] = 1;
    }
    info[InfoKind] = KindOut;
    zoom_overlays(&g);
    zoom_draw_watch(&g);
}

/* ---- scroll speed (patch-scroll.ps1) ----------------------------------------------------------
 *
 * Steps of the "Scroll Speed" option (option byte value -> shown step, pause between tiles at 1x):
 * 0 -> 1 70 ms (original OFF), 2 -> 2 50 ms, 3 -> 3 30 ms, 4 -> 4 20 ms, 1 -> 5 no pause, one tile
 * per loop pass (original ON). Zoomed out each scroll step moves view/area tiles on average in each
 * direction (an accumulator keeps the fraction), and for steps 1-4 it also makes up for the time a
 * slow zoomed-out redraw adds to the pause (elapsed / pause, from the game's ms counter, at most
 * pause + 100 ms counted), so a step moves the view about the same distance on the screen per
 * second at every zoom level. At 1x everything takes the original path; step 5 is per loop pass at
 * every level (moves view/area tiles per pass). */
static const uint32_t scroll_pauses[5] = { 0x46, 0x46, 50, 30, 20 }; /* pause after a step (loc_229D44), ms */
static const uint32_t scroll_periods[5] = { 70, 0, 50, 30, 20 };     /* the pause as the 10 ms timer makes it; 0 = none */
static uint32_t scroll_last, scroll_elapsed, scroll_mult, scroll_fx = 1000, scroll_fy = 1000, scroll_accx, scroll_accy;

static uint32_t scroll_value(void)
{
    uint32_t value = G8(GL(loc_1163BA));
    return value > 4 ? 0 : value;
}

/* After a scroll step (loc_1EE56): esi = the pause after it */
void HookScrollPause(HookRegs *r)
{
    HOOK_COUNT();
    r->esi = scroll_pauses[scroll_value()];
}

/* scroll_fx / scroll_fy = logical view / the mode's 1x map area, * 1000 (1000 at 1x) */
static void scroll_factors(HookRegs *g)
{
    scroll_fx = scroll_fy = 1000;
    g->ecx = ZMODE();
    if (!g->ecx || g->ecx > 3) return;
    g->esi = NORMAL(w, g->ecx) + snap_surplus;
    if (g->esi) {
        g->eax = ZV(loc_229CBC) * 1000;
        g->edx = g->eax % g->esi;
        g->eax /= g->esi;
        if (g->eax > 1000) scroll_fx = g->eax;
    }
    g->esi = NORMAL(h, g->ecx);
    if (g->esi) {
        g->eax = ZV(loc_229CC0) * 1000;
        g->edx = g->eax % g->esi;
        g->eax /= g->esi;
        if (g->eax > 1000) scroll_fy = g->eax;
    }
}

/* factor, accumulator -> tiles this step (the accumulator keeps the fraction) */
static uint32_t scroll_tiles(HookRegs *g, uint32_t factor, uint32_t *acc)
{
    g->eax = (factor * scroll_mult) / 1000 + *acc;
    g->ecx = 1000;
    g->edx = g->eax % 1000;
    g->eax /= 1000;
    *acc = g->edx;
    return g->eax;
}

/* One scroll step (loc_14781, was: call loc_1EDAC); loc_9344D / loc_9344C hold the requested
   direction. Keeps every register. */
void HookScrollStep(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    uint32_t now = ZV(loc_92EFC);
    g.eax = now - scroll_last;
    g.ebx = now;
    scroll_last = now;
    scroll_elapsed = g.eax;
    scroll_factors(&g);
    if (scroll_fx == 1000 && scroll_fy == 1000) {
        scroll_accx = scroll_accy = 0;
        host_guest_call(&g, GL(loc_1EDAC), 0, NULL);
        return;
    }
    /* time: elapsed / period (at least 1; a longer gap than period + 100 ms is a new start: 1) */
    g.ecx = scroll_periods[scroll_value()];
    g.eax = 1000;
    if (g.ecx) {
        g.eax = scroll_elapsed;
        if ((int32_t)g.eax < (int32_t)g.ecx) g.eax = g.ecx;
        g.edx = g.ecx + 100;
        if ((int32_t)g.eax > (int32_t)g.edx) g.eax = g.ecx;
        g.eax *= 1000;
        g.edx = g.eax % g.ecx;
        g.eax /= g.ecx;
    }
    scroll_mult = g.eax;
    g.edi = 0;
    if (!G8(GL(loc_9344D))) scroll_accx = 0;
    else g.edi = scroll_tiles(&g, scroll_fx, &scroll_accx);
    g.ebp = 0;
    if (!G8(GL(loc_9344C))) scroll_accy = 0;
    else g.ebp = scroll_tiles(&g, scroll_fy, &scroll_accy);
    g.ebx = (g.ebx & 0xffff0000u) | G8(GL(loc_9344D)) | (uint32_t)G8(GL(loc_9344C)) << 8;
    for (;;) {
        G8(GL(loc_9344D)) = 0;
        G8(GL(loc_9344C)) = 0;
        if (g.edi) {
            G8(GL(loc_9344D)) = (uint8_t)g.ebx;
            --g.edi;
        }
        if (g.ebp) {
            G8(GL(loc_9344C)) = (uint8_t)(g.ebx >> 8);
            --g.ebp;
        }
        if (!G8(GL(loc_9344D)) && !G8(GL(loc_9344C))) break;
        host_guest_call(&g, GL(loc_1EDAC), 0, NULL);
    }
}

/* ---- leaving the sector at the screen edge (patch-edge-travel.ps1) ---------------------------------
 *
 * The game's own way was a drag: in loc_1CFEC (the left button held on the map) a pointer more than
 * 16 pixels from the press made the travel arrow 0xa north, 0xb east, 0xc south, 0xd west if
 * loc_30FA0 (merc, direction) allowed it, and the release called loc_31344 (merc, direction): 1 =
 * the whole team may go (loc_315DC travels), 0 = "Can't traverse here!" (loc_99F4B), -1 = nothing
 * (it has said why). That drag is gone (patch-edge-travel.ps1). Instead, on every pass of the
 * tactical loop (at loc_14201, before the pointer is handed to the map or the panels), the mouse
 * pointer becomes the travel arrow while it is on the outermost pixel of the screen (the pointer
 * limits loc_337CC4 .. loc_337CD0) and
 *   - the view is a map view (mode 1-3) and cannot scroll further that way (loc_24830's limits:
 *     0 .. 0x380 - view width across, 0 .. 0x310 - view height down),
 *   - loc_30FA0 (selected merc, direction) allows it: the merc within 5 tiles of that border and a
 *     neighbouring sector there,
 *   - loc_31344 (merc, direction) returns 1: the whole team qualifies. It is called with its
 *     messages and speech switched off (guest_travel_quiet, the travel_quiet_* wrappers) and the
 *     destination it notes (loc_22A472, loc_22A474, loc_22A47A) put back.
 * The screen edge lies on the panels around the map, so the arrow is drawn in the map: the game's
 * own picture of that direction (the drawing program loc_A92BC[direction], which loc_15E8C draws at
 * the tile cursor), unscaled into the frame after the map (HookEdgeTravelOverlay, after
 * group_overlay in the tactical redraw), in a tile-sized box against that side of the shown map
 * picture at the pointer's position along it. It keeps its full size when zoomed out and is never
 * drawn over the panels. A left click while it is up waits for the release and does what the
 * release of the drag did. While the arrow is up, the rest of the pass skips to loc_14459, so the
 * map pointer and the panel under the pointer do nothing. */


GUEST_LABEL(loc_22A47C);   /* the pointer tile's number (words, cleared with loc_1D8B8) */
GUEST_LABEL(loc_22A47E);
GUEST_LABEL(loc_229CF4);   /* mouse buttons (bit 0 left, bit 1 right) */
GUEST_LABEL(loc_229D2C);   /* tile of the map pointer */
GUEST_LABEL(loc_284F13);   /* the map pointer is up (loc_1D9B8 ran last pass) */
GUEST_LABEL(loc_284F11);   /* selected merc slot */
GUEST_LABEL(loc_92DCC);    /* tactical map active (as loc_1D9B8 tests it) */
GUEST_LABEL(loc_92DCE);
GUEST_LABEL(loc_92DE0);    /* the drag test is off (as loc_1CFEC tests it) */
GUEST_LABEL(loc_30FA0);    /* merc, direction -> may this merc leave that way */
GUEST_LABEL(loc_31344);    /* merc, direction -> 1 the team may leave, 0 not, -1 told why not */
GUEST_LABEL(loc_315DC);    /* merc -> leave the sector */
GUEST_LABEL(loc_27D24);    /* message box */
GUEST_LABEL(loc_99F4B);    /* "Can't traverse here!" */
GUEST_LABEL(loc_67C54);    /* wait for the button to be released */
GUEST_LABEL(loc_22A472);   /* destination sector (word) */
GUEST_LABEL(loc_22A474);   /* entry tile (word) */
GUEST_LABEL(loc_22A47A);   /* entry direction (word) */
GUEST_LABEL(loc_337CD0);

enum { TravelNorth = 0xa, TravelEast = 0xb, TravelSouth = 0xc, TravelWest = 0xd, TravelNoTile = 0xc41,
       TravelBoxW = 16, TravelBoxH = 14 /* one tile at 1x */ };
uint8_t guest_travel_quiet;            /* the travel_quiet_* wrappers skip messages and speech */
static uint32_t travel_dir;            /* the arrow shown: its direction, or 0 */
static int32_t travel_px, travel_py, travel_bx, travel_by;   /* the pointer it was made for, its box */

/* loc_31344 without its messages; the destination it notes is put back */
static uint32_t travel_team_check(const HookRegs *r, uint32_t merc, uint32_t dir)
{
    uint16_t sector = G16(GL(loc_22A472)), tile = G16(GL(loc_22A474)), entry = G16(GL(loc_22A47A));
    HookRegs g = *r;
    g.eax = merc;
    g.edx = dir;
    guest_travel_quiet = 1;
    host_guest_call(&g, GL(loc_31344), 0, NULL);
    guest_travel_quiet = 0;
    G16(GL(loc_22A472)) = sector;
    G16(GL(loc_22A474)) = tile;
    G16(GL(loc_22A47A)) = entry;
    return g.eax;
}

/* the selected merc as loc_1D9B8 takes it, or 0 */
static uint32_t travel_merc(void)
{
    if (G8(GL(loc_92DCE)) || !G8(GL(loc_92DCC)) || G8(GL(loc_284F11)) >= 8) return 0;
    return G32(GL(loc_100958) + 4u * G8(GL(loc_284F11)));
}

/* the direction the arrow points to here, or 0 */
static uint32_t travel_direction(const HookRegs *r, uint32_t merc)
{
    uint32_t mode = ZMODE();
    if (!merc || mode > 3 || G8(GL(loc_92DE0)) || (G8(GL(loc_229CF4)) & 2)) return 0;
    int overview = mode == 0;   /* the sector overview shows the whole sector: nothing to scroll */
    int32_t x = GS32(GL(loc_229D00)), y = GS32(GL(loc_229D04));
    int32_t l = GS32(GL(loc_337CC4)), rt = GS32(GL(loc_337CC8)), t = GS32(GL(loc_337CCC)), b = GS32(GL(loc_337CD0));
    if (x > l && x < rt && y > t && y < b) return 0;
    int32_t sx = GS32(GL(loc_229CF8)), sy = GS32(GL(loc_229CFC));
    uint32_t dirs[4], count = 0;
    if (y <= t && (overview || sy <= 0)) dirs[count++] = TravelNorth;
    if (x >= rt && (overview || sx >= 0x380 - GS32(GL(loc_229CBC)))) dirs[count++] = TravelEast;
    if (y >= b && (overview || sy >= 0x310 - GS32(GL(loc_229CC0)))) dirs[count++] = TravelSouth;
    if (x <= l && (overview || sx <= 0)) dirs[count++] = TravelWest;
    static int log = -1;
    if (log < 0) log = getenv("JA_TRAVEL_LOG") != NULL;
    if (log) {
        static char last_edge[160];
        char line[160];
        snprintf(line, sizeof line, "travel edge: screen %d,%d-%d,%d pointer %d,%d scroll %d,%d view %d,%d tests %u\n",
                 l, t, rt, b, x, y, sx, sy, GS32(GL(loc_229CBC)), GS32(GL(loc_229CC0)), count);
        if (strcmp(line, last_edge)) {
            strcpy(last_edge, line);
            fputs(line, stderr);
            fflush(stderr);
        }
    }
    for (uint32_t i = 0; i < count; ++i) {
        HookRegs g = *r;
        g.eax = merc;
        g.edx = dirs[i];
        host_guest_call(&g, GL(loc_30FA0), 0, NULL);
        uint32_t merc_ok = g.eax, team = merc_ok ? travel_team_check(r, merc, dirs[i]) : 0xffu;
        if (log) {
            /* JA_TRAVEL_LOG: each test at an edge (sector, merc tile, pointer, the two answers) */
            static char last[160];
            char line[160];
            snprintf(line, sizeof line, "travel: sector %u merc tile %d pointer %d,%d dir %#x merc %u team %d\n",
                     G8(GL(loc_22A039)), GS32(merc + 0x112) >> 16, x, y, dirs[i], merc_ok, (int)team);
            if (strcmp(line, last)) {
                strcpy(last, line);
                fputs(line, stderr);
                fflush(stderr);
            }
        }
        if (merc_ok && team == 1) return dirs[i];
    }
    return 0;
}

/* the shown map picture in frame pixels (inclusive) */
static void travel_shown_rect(int32_t *l, int32_t *t, int32_t *r, int32_t *b)
{
    *l = GS32(GL(loc_229CB8));
    *t = GS32(GL(loc_229CC4));
    *r = GS32(GL(loc_229CD8));
    *b = GS32(GL(loc_229CDC));
    if (!zoom_out_test()) return;
    zoom_geometry();
    const ZoomGeo *z = &guest_zoom_geo;
    *l += (int32_t)z->ox;
    *t += (int32_t)z->oy;
    *r = *l + (int32_t)z->ow - 1;
    *b = *t + (int32_t)z->oh - 1;
}

static void travel_hide(void)
{
    if (!travel_dir) return;
    travel_dir = 0;
    G8(GL(loc_284F14)) = 1;   /* redraw: the arrow goes */
}

/* At loc_14201 in the tactical loop, every pass. ZF clear: the arrow handled this pass, the loop
   goes on at loc_14459. */
void HookEdgeTravel(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t merc = travel_merc(), dir = travel_direction(r, merc);
    if (!dir) {
        travel_hide();
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    if (!travel_dir) {
        if (G8(GL(loc_284F13))) {
            /* the map pointer off, as the game clears it when the pointer leaves the map (loc_1432F) */
            HookRegs g = *r;
            g.eax = 0;
            host_guest_call(&g, GL(loc_1D8B8), 0, NULL);
            G16(GL(loc_22A47E)) = 0;
            G16(GL(loc_22A47C)) = 0;
            G32(GL(loc_229D2C)) = TravelNoTile;
            G8(GL(loc_284F13)) = 0;
        }
    }
    /* the box: against that side of the shown map picture, at the pointer's position along it */
    int32_t l, t, rt, b, x = GS32(GL(loc_229D00)), y = GS32(GL(loc_229D04));
    travel_shown_rect(&l, &t, &rt, &b);
    int32_t bx = x - TravelBoxW / 2, by = y - TravelBoxH / 2;
    if (bx > rt + 1 - TravelBoxW) bx = rt + 1 - TravelBoxW;
    if (bx < l) bx = l;
    if (by > b + 1 - TravelBoxH) by = b + 1 - TravelBoxH;
    if (by < t) by = t;
    if (dir == TravelNorth) by = t;
    else if (dir == TravelSouth) by = b + 1 - TravelBoxH;
    else if (dir == TravelWest) bx = l;
    else bx = rt + 1 - TravelBoxW;
    if (dir != travel_dir || bx != travel_bx || by != travel_by) G8(GL(loc_284F14)) = 1;
    travel_dir = dir;
    travel_px = x;
    travel_py = y;
    travel_bx = bx;
    travel_by = by;
    HookRegs on = *r;
    host_guest_call(&on, GL(loc_673AC), 0, NULL);   /* the red pointer stays up beside the arrow */
    if (G8(GL(loc_229CF4)) & 1) {
        /* as the release of the game's drag (loc_1D1D3 ..) */
        HookRegs g = *r;
        host_guest_call(&g, GL(loc_67C54), 0, NULL);
        travel_hide();
        g = *r;
        g.eax = merc;
        g.edx = dir;
        host_guest_call(&g, GL(loc_31344), 0, NULL);
        if (g.eax == 1) {
            g = *r;
            g.eax = merc;
            host_guest_call(&g, GL(loc_315DC), 0, NULL);
        } else if (g.eax == 0) {
            g = *r;
            g.eax = GL(loc_99F4B);
            host_guest_call(&g, GL(loc_27D24), 0, NULL);
        }
    }
    hook_set_flag(r, HOOK_ZF, 0);
}

/* In the tactical redraw, after the map is in the frame (and after group_overlay): the arrow,
   unscaled, in its box. Only while the pointer is still where the arrow was made for. */
void HookEdgeTravelOverlay(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t mode = ZMODE();
    if (!travel_dir || mode > 3 ||
        GS32(GL(loc_229D00)) != travel_px || GS32(GL(loc_229D04)) != travel_py)
        return;
    HookRegs g = *r;
    uint32_t arg = (uint32_t)travel_by;
    g.eax = G32(GL(loc_95678));
    g.edx = G32(GL(loc_A92BC) + 4u * travel_dir);
    g.ebx = FrameWidth;
    g.ecx = (uint32_t)travel_bx;
    host_guest_call(&g, GL(loc_52DC8), 1, &arg);
}
