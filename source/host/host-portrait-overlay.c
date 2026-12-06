/* Floating portraits on the tactical screen (game part: patch-portraitoverlay.ps1).
 *
 *     "portraitOverlay": 1          settings.json: the map fills the whole width between the top
 *                                   bar and the bottom bar and the eight portrait boxes float over
 *                                   it at half size, one column, merc 1 at the top (default 0: the
 *                                   game's own layout, four boxes on either side of the map)
 *     "portraitOverlaySide": "left" the edge the column stands at ("left", default, or "right")
 *
 * How it works. The game stays in its normal view, with two things moved (HostPortraitSync):
 * the map area of that view is the one of the wide view (0,14 320 x 168; the zoom patch's table of
 * each view's own size, so every zoom level follows), and the places of the eight portrait boxes
 * (loc_93686) lie on a "portrait page" below the visible frame, lines 200.. of the frame memory
 * and of the back buffer (which is moved to pov_back for that; the game's own one has 200 lines).
 * The game draws, animates and blits its boxes there with its own routines and at their own size.
 * HostPortraitPaint composes the window picture: what the window would show anyway (the frame, or
 * host-zoom.c's zoomed-out picture), then each box of a merc on the team read from the page and
 * drawn at half size at window resolution (every window pixel the average of the box pixels it
 * covers), then the pointer over it. HostPortraitMouse gives a pointer position over a floating
 * box to the game as the matching position on the page, so the game's hit tests, the pointer
 * limits it sets and its own pointer drawing all work in one coordinate space.
 *
 * The floating layout is only for the plain tactical view. Whatever is laid out for the game's own
 * layout gets that layout back while it is open (HostPortraitSync, by the game's own state):
 *     the inventory (loc_54D50) and the island map (loc_1328C)         hooks at entry and exit
 *     a merc speaks: large face over his box, text beside it
 *       (loc_299B8, loc_297D4, loc_288DC)                              hooks at entry and exit
 *     a merc's figures, shown beside his box while the button is held
 *       on his bars (loc_3FF3C)                                        hooks at entry and exit
 *     a menu over the darkened map: options, save slots (loc_93DBE)    seen at the tactical redraw
 *     another view: overview, wide (Tab) and full view (loc_248E4)     hook before the change
 * Not among them, because they lie inside a box or inside the middle of the map: the turned-over
 * box with its three switches (right click), question and message boxes. The watch the game shows
 * in the map's top left corner while it is paused is moved right of a left column (pov_watch).
 * A switch rewrites the tables and has the game draw its eight boxes at the new places at once;
 * the centre of the view stays, so the map between the side portraits of the normal layout is the
 * same map the floating layout showed there. The floating boxes appear with the first tactical
 * redraw that was made in the floating layout and disappear with the switch itself, so the window
 * never shows a mix. The pointer keeps its place in the window across a switch.
 *
 * With the setting off nothing here does anything: HostPortraitSync and HostPortraitMouse return
 * at once and HostPortraitPaint returns NULL.
 *
 * Test aids: JA_PORTRAIT_OVERLAY=1 / 0 and JA_PORTRAIT_OVERLAY_SIDE=left / right override the file;
 * JA_PORTRAIT_LOG=1 writes every switch of the layout to the log.
 */
#include "host-hook.h"
#include "host-platform.h"
#include "host-sys.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-zoom.h"
#include "host-sneak.h"

enum { FrameWidth = 320, FrameHeight = 200, FrameBytes = FrameWidth * FrameHeight,
       PageLines = 416,              /* lines of the enlarged back buffer (the frame memory has 409) */
       PageLimit = 400,              /* the pointer picture is cut off here while the page is in use */
       BoxWidth = 48, BoxHeight = 42, /* a portrait box as the game draws it */
       Slots = 8,
       ShownWidth = BoxWidth / 2, ShownHeight = BoxHeight / 2, /* a floating box, in frame pixels */
       ColumnTop = 14,               /* the map area's first line; 8 x 21 lines end at the bottom bar */
       PageLeft = 16, PageTop = 224, PageStepX = 76, PageStepY = 64, /* boxes on the page, 4 per line */
       SaveStride = 42 };            /* the game's pointer buffers have 42 bytes per line */

/* The game's variables, in the order of guest_pov_vars below. */
enum Var { VLeft, VTop, VWidth, VHeight, VColumns, VRows, /* zoom_n_*: dd per view mode 0..3 */
           VPlaces,       /* loc_93686: per slot word x, word y of its portrait box */
           VMode,         /* loc_92DDF: view mode (byte), 1 = normal */
           VViewLeft,     /* loc_229CB8: first frame column of the map area */
           VDarkMenu,     /* loc_93DBE: a menu over the darkened map is being drawn (byte) */
           VModal,        /* loc_92E4F: a panel or dialog has the pointer (byte) */
           VBack,         /* loc_93E60: pointer to the back buffer */
           VSurface,      /* loc_93E80: the same buffer as drawing surface 0 */
           VScreen,       /* loc_95678: pointer to the frame */
           VMouseMaxY,    /* loc_337CD0: lowest line the game's mouse handler allows */
           VPointerX, VPointerY, /* loc_229D00, loc_229D04: the pointer the game works with */
           VHandlerX, VHandlerY, /* loc_337CB0, loc_337CB4: the pointer its mouse handler keeps */
           VLimit,        /* guest_pov_limit */
           VPointerHidden, /* loc_284F0B: the pointer picture is taken off the frame (byte) */
           VPointerOff,   /* loc_92E70: the pointer is not drawn where it is, top bar (byte) */
           VSave,         /* loc_93E7C: pointer to what the pointer picture covers */
           VSaveX, VSaveY, VSaveWidth, VSaveHeight, /* loc_229DE4, loc_229DE8, loc_229C28, loc_229C50 */
           VSoldiers,     /* loc_100958: pointers to the eight soldiers of the team */
           VViewWidth,    /* loc_229CBC: width of the view in map pixels (320 at 1x in the floating layout) */
           VWatch,        /* guest_pov_watch: map pixels the watch of a paused game is moved right */
           VarCount };
enum { SoldierActive = 0x182 };

/* the zoom patch's labels (exported by patch-portraitoverlay.ps1) */
extern unsigned char guest_pov_zoom_n_left[], guest_pov_zoom_n_top[], guest_pov_zoom_n_w[], guest_pov_zoom_n_h[];
extern unsigned char guest_pov_zoom_n_cols[], guest_pov_zoom_n_rows[], guest_pov_zoom_eff[], guest_pov_zoom_resize[];
GUEST_LABEL(loc_93686);
GUEST_LABEL(loc_92DDF);
GUEST_LABEL(loc_229CB8);
GUEST_LABEL(loc_93DBE);
GUEST_LABEL(loc_92E4F);
GUEST_LABEL(loc_93E60);
GUEST_LABEL(loc_93E80);
GUEST_LABEL(loc_95678);
GUEST_LABEL(loc_337CD0);
GUEST_LABEL(loc_229D00);
GUEST_LABEL(loc_229D04);
GUEST_LABEL(loc_337CB0);
GUEST_LABEL(loc_337CB4);
GUEST_LABEL(loc_284F0B);
GUEST_LABEL(loc_92E70);
GUEST_LABEL(loc_93E7C);
GUEST_LABEL(loc_229DE4);
GUEST_LABEL(loc_229DE8);
GUEST_LABEL(loc_229C28);
GUEST_LABEL(loc_229C50);
GUEST_LABEL(loc_100958);
GUEST_LABEL(loc_229CBC);
GUEST_LABEL(loc_284F1D);
GUEST_LABEL(loc_331A4);
GUEST_LABEL(loc_11714);
/* the first line the pointer picture may not reach: 200, or 400 while the portrait page is in use
 * (the listing reads it at loc_67A83) */
uint32_t guest_pov_limit = 0xc8;
/* map pixels by which the watch of a paused game stands right of the view's corner (read by the listing) */
uint32_t guest_pov_watch;
/* The game's variables, in the order of enum Var (once the table _guest_pov_vars of the patch). */
static unsigned char *const guest_pov_vars[VarCount] = {
    guest_pov_zoom_n_left, guest_pov_zoom_n_top, guest_pov_zoom_n_w, guest_pov_zoom_n_h,
    guest_pov_zoom_n_cols, guest_pov_zoom_n_rows,
    gl_loc_93686, gl_loc_92DDF, gl_loc_229CB8, gl_loc_93DBE, gl_loc_92E4F, gl_loc_93E60, gl_loc_93E80,
    gl_loc_95678, gl_loc_337CD0, gl_loc_229D00, gl_loc_229D04, gl_loc_337CB0, gl_loc_337CB4,
    (unsigned char *)&guest_pov_limit, gl_loc_284F0B, gl_loc_92E70, gl_loc_93E7C,
    gl_loc_229DE4, gl_loc_229DE8, gl_loc_229C28, gl_loc_229C50, gl_loc_100958, gl_loc_229CBC,
    (unsigned char *)&guest_pov_watch,
};extern uint32_t guest_zoom_info[]; /* host-zoom.c: [0] counts the tactical redraws, [5] the view's width, [4] the kind */
const char *HostSettingsDir(void); /* host-mods-window.c */
int HostDetailedPortraitsEnabled(void); /* host-mods-window.c */
void HostDetailedPortraitsDraw(uint32_t *pixels, int width, int height, const unsigned char *frame, const uint32_t *palette);
void HostMouseSet(unsigned int x, unsigned int y); /* host.c: the pointer the DOS mouse driver reports */

static unsigned char pov_back[FrameWidth * PageLines]; /* the game's back buffer while the setting is on */
static unsigned char art[FrameBytes];  /* the interface picture as loaded: the empty portrait boxes */
static int have_art;
static int floating;                   /* the game is in the floating layout */
static int modal;                      /* something laid out for the normal layout is open */
static int moved;                      /* the back buffer is pov_back */
static int16_t own_places[Slots][2];   /* the game's own portrait places */
static int have_places;
static uint32_t redraw_at_switch;      /* tactical redraws when the floating layout began */
static double last_x = -1, last_y = -1; /* the pointer in the picture, in frame pixels */
static int side_right;

static uint32_t get32(int var) { uint32_t value; memcpy(&value, guest_pov_vars[var], sizeof value); return value; }
static void put32(int var, uint32_t value) { memcpy(guest_pov_vars[var], &value, sizeof value); }
static unsigned char *get_pointer(int var) { unsigned char *value; memcpy(&value, guest_pov_vars[var], sizeof value); return value; }
static void put_table(int var, int mode, uint32_t value) { memcpy(guest_pov_vars[var] + 4 * mode, &value, sizeof value); }
static uint32_t get_table(int var, int mode) { uint32_t value; memcpy(&value, guest_pov_vars[var] + 4 * mode, sizeof value); return value; }

static const char *setting(const char *text, const char *key)
{
    char quoted[64];
    host_snprintf(quoted, sizeof quoted, "\"%s\"", key);
    const char *at = strstr(text, quoted);
    if (!at) return NULL;
    at += strlen(quoted);
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
    if (*at != ':') return NULL;
    ++at;
    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') ++at;
    return at;
}

static int logging(void)
{
    static int known = -1;
    char value[8];
    if (known < 0) known = host_getenv("JA_PORTRAIT_LOG", value, sizeof value) > 0;
    return known;
}

/* Is the setting on? Read once. */
static int enabled(void)
{
    static int known = -1;
    if (known >= 0) return known;
    known = 0;
    const char *dir = HostSettingsDir();
    char path[HOST_MAX_PATH];
    FILE *file;
    if (dir && host_snprintf(path, sizeof path, "%s" HOST_SEP "settings.json", dir) >= 0 && (file = host_fopen(path, "rb")) != NULL) {
        static char text[16384];
        size_t length = fread(text, 1, sizeof text - 1, file);
        fclose(file);
        text[length] = '\0';
        const char *at = setting(text, "portraitOverlay");
        if (at && (*at == '1' || *at == 't')) known = 1;
        at = setting(text, "portraitOverlaySide");
        if (at && host_strnicmp(at, "\"right\"", 7) == 0) side_right = 1;
    }
    char value[16];
    if (host_getenv("JA_PORTRAIT_OVERLAY", value, sizeof value) > 0) known = value[0] == '1';
    if (host_getenv("JA_PORTRAIT_OVERLAY_SIDE", value, sizeof value) > 0) side_right = host_stricmp(value, "right") == 0;
    fprintf(stderr, "Portrait overlay (floating portraits): %s%s\n", known ? "on, " : "off", known ? (side_right ? "right" : "left") : "");
    return known;
}

/* Where slot's box lies on the page, and where it floats in the frame. */
static void page_place(int slot, int *x, int *y)
{
    *x = PageLeft + slot % 4 * PageStepX;
    *y = PageTop + slot / 4 * PageStepY;
}
static void shown_place(int slot, int *x, int *y)
{
    *x = side_right ? FrameWidth - ShownWidth : 0;
    *y = ColumnTop + slot * ShownHeight;
}

/* The game draws slots 0..3 with the bars left of the face, slots 4..7 with the face left of the
   bars. In the column every box gets the layout of the column's side (left: bars left), built
   from the box's own columns: a box is border 0..2, then (left layout) bars 3..13, face 14..44,
   background 45, or (right layout) face 3..33, background 34, bars 35..45, then border 46..47;
   rows 3..30 hold face and bars, the rows above and the name below are the same in both. */
enum { SwapTop = 3, SwapBottom = 30 };
static int box_swapped(int slot) { return side_right ? slot < 4 : slot >= 4; }
/* the page column shown at column col of a floating box */
static int box_source(int slot, int row, int col)
{
    if (!box_swapped(slot) || row < SwapTop || row > SwapBottom) return col;
    if (!side_right) return col >= 3 && col <= 13 ? col + 32 : col >= 14 && col <= 44 ? col - 11 : col == 45 ? 34 : col;
    return col >= 3 && col <= 33 ? col + 11 : col == 34 ? 45 : col >= 35 && col <= 45 ? col - 32 : col;
}
/* the column of a floating box that shows page column col */
static int box_shown(int slot, int row, int col)
{
    if (!box_swapped(slot) || row < SwapTop || row > SwapBottom) return col;
    if (!side_right) return col >= 35 && col <= 45 ? col - 32 : col >= 3 && col <= 33 ? col + 11 : col == 34 ? 45 : col;
    return col >= 14 && col <= 44 ? col - 11 : col == 45 ? 34 : col >= 3 && col <= 13 ? col + 32 : col;
}

/* A floating box is shown for every merc on the team. */
static int slot_shown(int slot)
{
    unsigned char *soldier;
    memcpy(&soldier, guest_pov_vars[VSoldiers] + 4 * slot, sizeof soldier);
    return soldier && soldier[SoldierActive] != 0;
}

/* The slot whose floating box holds the frame point, or -1; the point on the page if asked. The
   outermost frame column is left to the map: a pointer pushed against that edge of the window
   scrolls the map as before, also where the column of boxes stands. */
static int shown_slot_at(double x, double y, double *page_x, double *page_y)
{
    if (side_right ? x >= FrameWidth - 1 : x < 1) return -1;
    for (int slot = 0; slot < Slots; ++slot) {
        int left, top, px, py;
        shown_place(slot, &left, &top);
        if (x < left || x >= left + ShownWidth || y < top || y >= top + ShownHeight || !slot_shown(slot)) continue;
        page_place(slot, &px, &py);
        double bx = (x - left) * BoxWidth / ShownWidth, by = (y - top) * BoxHeight / ShownHeight;
        int col = (int)bx, row = (int)by;
        if (page_x) *page_x = px + box_source(slot, row, col) + (bx - col);
        if (page_y) *page_y = py + by;
        return slot;
    }
    return -1;
}

/* The slot whose box on the page holds the point, or -1. */
static int page_slot_at(int x, int y)
{
    for (int slot = 0; slot < Slots; ++slot) {
        int px, py;
        page_place(slot, &px, &py);
        if (x >= px && x < px + BoxWidth && y >= py && y < py + BoxHeight) return slot;
    }
    return -1;
}

/* The pointer stays where it is in the window: give the game its position in the layout that is
   now in use (a point over a floating box is a point on the page, and back). */
static void place_pointer(void)
{
    int x = (int)get32(VPointerX), y = (int)get32(VPointerY);
    if (last_x >= 0) {
        double page_x, page_y;
        if (floating && shown_slot_at(last_x, last_y, &page_x, &page_y) >= 0) {
            x = (int)page_x;
            y = (int)page_y;
        } else {
            x = (int)last_x;
            y = (int)last_y;
        }
    } else if (!floating && y >= FrameHeight) {
        y = FrameHeight - 1;
    } else {
        return;
    }
    put32(VPointerX, (uint32_t)x);
    put32(VPointerY, (uint32_t)y);
    put32(VHandlerX, (uint32_t)x);
    put32(VHandlerY, (uint32_t)y);
    HostMouseSet((unsigned int)x * 2, (unsigned int)y);
}

static void write_layout(void)
{
    if (floating) {
        put_table(VLeft, 1, 0);
        put_table(VTop, 1, ColumnTop);
        put_table(VWidth, 1, FrameWidth);
        put_table(VHeight, 1, 168);
        put_table(VColumns, 1, 20);
        put_table(VRows, 1, 12);
    } else {
        put_table(VLeft, 1, 48);
        put_table(VTop, 1, ColumnTop);
        put_table(VWidth, 1, 224);
        put_table(VHeight, 1, 168);
        put_table(VColumns, 1, 14);
        put_table(VRows, 1, 12);
    }
    for (int slot = 0; slot < Slots; ++slot) {
        int16_t place[2] = { own_places[slot][0], own_places[slot][1] };
        if (floating) {
            int x, y;
            page_place(slot, &x, &y);
            place[0] = (int16_t)x;
            place[1] = (int16_t)y;
        }
        memcpy(guest_pov_vars[VPlaces] + 4 * slot, place, sizeof place);
    }
    put32(VLimit, floating ? PageLimit : FrameHeight);
    uint32_t max_y = get32(VMouseMaxY);
    if (floating && max_y == FrameHeight - 1) put32(VMouseMaxY, PageLimit - 1);
    if (!floating && max_y == PageLimit - 1) put32(VMouseMaxY, FrameHeight - 1);
}

static void switch_layout(int to_floating, int reason)
{
    if (!have_places) {
        memcpy(own_places, guest_pov_vars[VPlaces], sizeof own_places);
        have_places = 1;
    }
    if (to_floating && !moved) {
        /* The back buffer gets room for the page. Every use of it goes through these two pointers. */
        unsigned char *old = get_pointer(VBack);
        memcpy(pov_back, old, FrameBytes);
        unsigned char *new_back = pov_back;
        memcpy(guest_pov_vars[VBack], &new_back, sizeof new_back);
        if (get_pointer(VSurface) == old) memcpy(guest_pov_vars[VSurface], &new_back, sizeof new_back);
        moved = 1;
    }
    floating = to_floating;
    write_layout();
    if (floating) {
        redraw_at_switch = guest_zoom_info[0];
    } else if (have_art) {
        /* The side panels as the interface picture has them; the game then draws the boxes of the
           mercs over them. */
        unsigned char *back = get_pointer(VBack), *screen = get_pointer(VScreen);
        for (int slot = 0; slot < Slots; ++slot) {
            int x = own_places[slot][0], y = own_places[slot][1];
            if (x < 0 || y < 0 || x + BoxWidth > FrameWidth || y + BoxHeight > FrameHeight) continue;
            for (int line = 0; line < BoxHeight; ++line) {
                size_t at = (size_t)(y + line) * FrameWidth + x;
                memcpy(back + at, art + at, BoxWidth);
                memcpy(screen + at, art + at, BoxWidth);
            }
        }
    }
    place_pointer();
    if (logging()) fprintf(stderr, "Portrait overlay: %s layout (reason %d, view %u, redraw %u)\n",
                           floating ? "floating" : "normal", reason, (unsigned)*guest_pov_vars[VMode], (unsigned)guest_zoom_info[0]);
}

/* The floating boxes belong to the tactical screen. Its end is a hook (reason 5); as a second
   safeguard against a screen that opens without one, the frame lines just above and below the map
   area are kept at every tactical redraw, and the boxes are only drawn while at least one of them
   is still mostly what it was (the same test host-zoom.c makes for its zoomed-out picture). */
static unsigned char border[2][FrameWidth];
enum { LineAbove = ColumnTop - 1, LineBelow = ColumnTop + Slots * ShownHeight };

static void keep_border(void)
{
    const unsigned char *screen = get_pointer(VScreen);
    memcpy(border[0], screen + LineAbove * FrameWidth, FrameWidth);
    memcpy(border[1], screen + LineBelow * FrameWidth, FrameWidth);
}

static int tactical_shown(const unsigned char *frame)
{
    int above = 0, below = 0;
    for (int x = 0; x < FrameWidth; ++x) {
        above += frame[LineAbove * FrameWidth + x] == border[0][x];
        below += frame[LineBelow * FrameWidth + x] == border[1][x];
    }
    return above * 2 >= FrameWidth || below * 2 >= FrameWidth;
}

/* Called by the game (pov_sync). reason: 0 a pass of the tactical main loop, 1 the start of a
   tactical redraw, 2 something laid out for the normal layout opens (inventory, island map, speech,
   figures), 4 it has closed, 5 the tactical screen ends, 3 the view changes to
   `value` (low byte). Returns 1 when the layout tables were rewritten: the game then resizes its
   view and draws the portrait boxes at their new places. */
int HostPortraitSync(int reason, unsigned int value)
{
    if (!enabled()) return 0;
    int mode = *guest_pov_vars[VMode];
    int dark = *guest_pov_vars[VDarkMenu] != 0;
    int want;
    switch (reason) {
    case 0:
        modal = 0;
        want = mode == 1 && !dark;
        break;
    case 1:
        want = mode == 1 && !dark && !modal && (floating || !*guest_pov_vars[VModal]);
        break;
    case 2:
        ++modal;
        want = 0;
        break;
    case 3:
        if ((int)(signed char)value == mode) return 0;
        want = 0;
        break;
    case 5:
        /* The tactical screen is over: the game's own tables, nothing to draw. */
        modal = 0;
        if (floating) switch_layout(0, reason);
        return 0;
    default:
        if (modal > 0) --modal;
        return 0;
    }
    /* The watch the game shows in the map's top left corner while it is paused stands beside a
       left column, not under it (in map pixels: more of them when the map is zoomed out). */
    uint32_t view_width = get32(VViewWidth);
    if (want != floating) view_width = want ? view_width * FrameWidth / 224 : 0;
    put32(VWatch, want && !side_right ? ShownWidth * view_width / FrameWidth : 0);
    if (want != floating) {
        switch_layout(want, reason);
        return 1;
    }
    if (floating && reason == 1) keep_border();
    if (floating && (get32(VViewLeft) != 0 || get_table(VLeft, 1) != 0 || get_table(VColumns, 1) != 20)) {
        /* The game gave the normal view its own size again (a new sector, a loaded game) and the
           zoom patch may have noted that size: the floating layout's again. */
        write_layout();
        redraw_at_switch = guest_zoom_info[0];
        if (logging()) fprintf(stderr, "Portrait overlay: floating layout again after the game reset its view (reason %d)\n", reason);
        return 1;
    }
    return 0;
}

/* Called by the game after it has loaded the interface picture into the back buffer. */
void HostPortraitArt(void)
{
    if (!enabled()) return;
    memcpy(art, get_pointer(VBack), FrameBytes);
    have_art = 1;
}

/* Bounds of an occupied floating box on this native scanline. */
int HostPortraitWideBox(int y, int *left, int *right)
{
    if (!floating || y < ColumnTop || y >= ColumnTop + Slots * ShownHeight) return 0;
    int slot = (y - ColumnTop) / ShownHeight;
    if (!slot_shown(slot)) return 0;
    *left = side_right ? FrameWidth - ShownWidth : 0;
    *right = *left + ShownWidth;
    return 1;
}

/* Called by the game's mouse dispatcher while the page is in use: the slot whose box is under the
   game's pointer, or -1. */
int HostPortraitSlot(void)
{
    if (!floating) return -1;
    int slot = page_slot_at((int)get32(VPointerX), (int)get32(VPointerY));
    return slot >= 0 && slot_shown(slot) ? slot : -1;
}

/* host.c, for every mouse message: (x, y) is the pointer inside the picture of width x height
   window pixels; *mouse_x (0..639) and *mouse_y hold the DOS position host.c worked out. Over a
   floating box they become the matching position on the portrait page. */
void HostPortraitMouse(int x, int y, int width, int height, int allow_box,
                       unsigned int *mouse_x, unsigned int *mouse_y)
{
    if (width <= 0 || height <= 0) return;
    last_x = (x + 0.5) * FrameWidth / width;
    last_y = (y + 0.5) * FrameHeight / height;
    if (!floating || !allow_box) return;
    double page_x, page_y;
    if (shown_slot_at(last_x, last_y, &page_x, &page_y) < 0) return;
    *mouse_x = (unsigned int)(page_x * 2);
    *mouse_y = (unsigned int)page_y;
}

int HostPortraitDisplayPoint(unsigned int mouse_x, unsigned int mouse_y, int *x, int *y)
{
    if (!floating || mouse_y < FrameHeight) return 0;
    int sx = (int)mouse_x / 2, sy = (int)mouse_y;
    int slot = page_slot_at(sx,sy);
    if (slot < 0 || !slot_shown(slot)) return 0;
    int px, py;
    page_place(slot,&px,&py);
    shown_place(slot,x,y);
    *x += box_shown(slot,sy-py,sx-px)*ShownWidth/BoxWidth;
    *y += (sy-py)*ShownHeight/BoxHeight;
    return 1;
}

/* host-detailed-portraits.c: where the frame rectangle (x, y, w x h) on the portrait page is shown
   in the window picture of width x height (rect: left, top, right, bottom), when it lies inside
   the face and bars part of a floating box. 0 = not on a shown box. */
int HostPortraitFaceRect(int x, int y, int w, int h, int width, int height, double rect[4])
{
    int slot = page_slot_at(x, y), page_x, page_y, left, top;
    if (!floating || slot < 0 || !slot_shown(slot)) return 0;
    page_place(slot, &page_x, &page_y);
    shown_place(slot, &left, &top);
    int row = y - page_y, col = box_shown(slot, row, x - page_x);
    rect[0] = (left + (double)col * ShownWidth / BoxWidth) * width / FrameWidth;
    rect[1] = (top + (double)row * ShownHeight / BoxHeight) * height / FrameHeight;
    rect[2] = rect[0] + (double)w * ShownWidth / BoxWidth * width / FrameWidth;
    rect[3] = rect[1] + (double)h * ShownHeight / BoxHeight * height / FrameHeight;
    return 1;
}

/* host.c: the lowest line the pointer may reach when the game's limit is max_y. The whole frame
   includes the portrait page while it is in use. */
unsigned int HostPortraitMaxY(unsigned int max_y)
{
    return floating && max_y == FrameHeight - 1 ? PageLimit - 1 : max_y;
}

/* ---- the window picture ---- */

#undef min /* the Windows C library has its own */
#undef max
#define min(a, b) HOST_MIN(a, b)
#define max(a, b) HOST_MAX(a, b)

/* The composed picture, width x height pixels 0x00RRGGBB (what the memory bitmap of the GDI
   version held). */
static uint32_t *memory_pixels;
static int memory_width, memory_height;

static int size_memory(int width, int height)
{
    if (memory_pixels && width == memory_width && height == memory_height) return 1;
    free(memory_pixels);
    memory_pixels = malloc((size_t)width * height * sizeof *memory_pixels);
    memory_width = memory_pixels ? width : 0;
    memory_height = memory_pixels ? height : 0;
    return memory_pixels != NULL;
}

/* The pointer picture as it is in the frame now: where, how large, and what it covers. */
typedef struct Pointer {
    int shown, x, y, width, height;
    const unsigned char *under; /* SaveStride bytes per line */
} Pointer;

static void read_pointer(Pointer *pointer, int include_toolbar)
{
    pointer->x = (int)get32(VSaveX);
    pointer->y = (int)get32(VSaveY);
    pointer->width = (int)get32(VSaveWidth);
    pointer->height = (int)get32(VSaveHeight);
    pointer->under = get_pointer(VSave);
    /* On the toolbar, JA draws the cursor into the back buffer, copies it to VGA
     * and restores the back buffer. VPointerOff is set throughout that path. */
    pointer->shown = !*guest_pov_vars[VPointerHidden] &&
                     (!*guest_pov_vars[VPointerOff] || (include_toolbar && pointer->y < 16));
    if (!pointer->under || pointer->width <= 0 || pointer->width > SaveStride || pointer->height <= 0 || pointer->height > 64 ||
        pointer->x < 0 || pointer->y < 0 || pointer->x >= FrameWidth || pointer->y >= PageLimit)
        pointer->shown = 0;
    else {
        /* loc_67BAC saves the nominal size even when JA clipped the drawn sprite. */
        pointer->width = min(pointer->width,FrameWidth-pointer->x);
        pointer->height = min(pointer->height,PageLimit-pointer->y);
    }
}

const unsigned char *HostPortraitPointerBackground(HostRect *bounds, int *stride)
{
    Pointer p;
    read_pointer(&p,1);
    if (!p.shown || p.y >= FrameHeight) return NULL;
    p.height = min(p.height,FrameHeight-p.y);
    *bounds = (HostRect){p.x,p.y,p.x+p.width,p.y+p.height};
    *stride = SaveStride;
    return p.under;
}

/* One box, read from the page without the pointer picture, drawn into the window picture at
   (left, top) .. (right, bottom): every window pixel is the average of the box pixels it covers. */
static void draw_box(const unsigned char *frame, const uint32_t *palette, const Pointer *pointer, int slot,
                     int left, int top, int right, int bottom, int width, int height)
{
    int page_x, page_y;
    uint32_t box[BoxWidth * BoxHeight];
    page_place(slot, &page_x, &page_y);
    for (int y = 0; y < BoxHeight; ++y)
        for (int x = 0; x < BoxWidth; ++x) {
            int fx = page_x + box_source(slot, y, x), fy = page_y + y;
            unsigned char colour = frame[fy * FrameWidth + fx];
            if (pointer->shown && fx >= pointer->x && fx < pointer->x + pointer->width && fy >= pointer->y && fy < pointer->y + pointer->height)
                colour = pointer->under[(fy - pointer->y) * SaveStride + fx - pointer->x];
            box[y * BoxWidth + x] = palette[colour];
        }
    int shown_w = right - left, shown_h = bottom - top;
    if (shown_w <= 0 || shown_h <= 0) return;
    for (int y = max(top, 0); y < min(bottom, height); ++y) {
        double y0 = (double)(y - top) * BoxHeight / shown_h, y1 = (double)(y - top + 1) * BoxHeight / shown_h;
        int row0 = (int)y0, row1 = min(BoxHeight - 1, (int)(y1 - 1e-9));
        for (int x = max(left, 0); x < min(right, width); ++x) {
            double x0 = (double)(x - left) * BoxWidth / shown_w, x1 = (double)(x - left + 1) * BoxWidth / shown_w;
            int col0 = (int)x0, col1 = min(BoxWidth - 1, (int)(x1 - 1e-9));
            double red = 0, green = 0, blue = 0, total = 0;
            for (int row = row0; row <= row1; ++row) {
                double wy = min(y1, row + 1.0) - max(y0, (double)row);
                for (int col = col0; col <= col1; ++col) {
                    double w = wy * (min(x1, col + 1.0) - max(x0, (double)col));
                    uint32_t colour = box[row * BoxWidth + col];
                    red += (colour >> 16 & 0xff) * w;
                    green += (colour >> 8 & 0xff) * w;
                    blue += (colour & 0xff) * w;
                    total += w;
                }
            }
            if (total <= 0) continue;
            memory_pixels[(size_t)y * width + x] = (uint32_t)(red / total + 0.5) << 16 | (uint32_t)(green / total + 0.5) << 8 |
                                                   (uint32_t)(blue / total + 0.5);
        }
    }
}

/* The pointer picture over the boxes, at the size it has everywhere else. Its pixels are those
   of the frame that differ from what it covers. A pointer on the page is drawn where it points in
   the window; a pointer in the frame is drawn again where it is, over the box it reaches into. */
static void draw_pointer(const unsigned char *frame, const uint32_t *palette, const Pointer *pointer, int width, int height)
{
    if (!pointer->shown) return;
    double shift_x = 0, shift_y = 0; /* from the frame position of the picture to where it is shown */
    if (pointer->y >= FrameHeight) {
        int hot_x = (int)get32(VPointerX), hot_y = (int)get32(VPointerY);
        int slot = page_slot_at(hot_x, hot_y), page_x, page_y, left, top;
        if (slot < 0) return;
        page_place(slot, &page_x, &page_y);
        shown_place(slot, &left, &top);
        shift_x = left + (box_shown(slot, hot_y - page_y, hot_x - page_x) + 0.5) * ShownWidth / BoxWidth - (hot_x + 0.5);
        shift_y = top + (hot_y + 0.5 - page_y) * ShownHeight / BoxHeight - (hot_y + 0.5);
    } else {
        int reaches = 0;
        for (int slot = 0; slot < Slots && !reaches; ++slot) {
            int left, top;
            shown_place(slot, &left, &top);
            reaches = slot_shown(slot) && pointer->x < left + ShownWidth && pointer->x + pointer->width > left &&
                      pointer->y < top + ShownHeight && pointer->y + pointer->height > top;
        }
        if (!reaches) return;
    }
    for (int j = 0; j < pointer->height; ++j)
        for (int i = 0; i < pointer->width; ++i) {
            unsigned char colour = frame[(pointer->y + j) * FrameWidth + pointer->x + i];
            if (colour == pointer->under[j * SaveStride + i]) continue;
            double fx = pointer->x + i + shift_x, fy = pointer->y + j + shift_y;
            int x0 = (int)(fx * width / FrameWidth + 0.5), x1 = (int)((fx + 1) * width / FrameWidth + 0.5);
            int y0 = (int)(fy * height / FrameHeight + 0.5), y1 = (int)((fy + 1) * height / FrameHeight + 0.5);
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            for (int y = max(y0, 0); y < min(y1, height); ++y)
                for (int x = max(x0, 0); x < min(x1, width); ++x) memory_pixels[(size_t)y * width + x] = palette[colour];
        }
}

/* The whole picture (width x height pixels, 0x00RRGGBB) while the floating portraits are shown,
   otherwise NULL (show the picture as before). frame is the game's frame memory (320 bytes per
   line, the portrait page below line 200), colors its palette (0x00RRGGBB). The picture stays
   valid until the next call. host-zoom.c reports the pointer again itself when the size of the
   zoomed-out view changes (the GDI version had to do that here). */
const uint32_t *HostPortraitPaint(int width, int height, const unsigned char *frame, const uint32_t *colors,
                                  const uint32_t *under)
{
    if (!floating || !frame || width <= 0 || height <= 0 || *guest_pov_vars[VMode] != 1 ||
        guest_zoom_info[0] == redraw_at_switch || !tactical_shown(frame) || !size_memory(width, height))
        return NULL;
    uint32_t palette[256];
    for (int i = 0; i < 256; ++i) palette[i] = colors[i] & 0xffffff;
    if (under) {
        memcpy(memory_pixels, under, (size_t)width * height * sizeof *memory_pixels);
    } else {
        /* the frame scaled to the nearest pixel, as the core shows it */
        for (int y = 0; y < height; ++y) {
            const unsigned char *line = frame + (int)((int64_t)y * FrameHeight / height) * FrameWidth;
            uint32_t *out = memory_pixels + (size_t)y * width;
            for (int x = 0; x < width; ++x) out[x] = palette[line[(int64_t)x * FrameWidth / width]];
        }
    }
    Pointer pointer;
    read_pointer(&pointer,0);
    for (int slot = 0; slot < Slots; ++slot) {
        if (!slot_shown(slot)) continue;
        int left, top;
        shown_place(slot, &left, &top);
        draw_box(frame, palette, &pointer, slot,
                 (int)((int64_t)left * width / FrameWidth), (int)((int64_t)top * height / FrameHeight),
                 (int)((int64_t)(left + ShownWidth) * width / FrameWidth), (int)((int64_t)(top + ShownHeight) * height / FrameHeight),
                 width, height);
    }
    if (HostDetailedPortraitsEnabled()) {
        /* the faces from the big portraits, read from the page without the pointer picture */
        static unsigned char clean[FrameWidth * PageLimit];
        memcpy(clean, frame, sizeof clean);
        if (pointer.shown)
            for (int j = 0; j < pointer.height; ++j)
                memcpy(clean + (pointer.y + j) * FrameWidth + pointer.x, pointer.under + j * SaveStride, (size_t)pointer.width);
        HostDetailedPortraitsDraw(memory_pixels, width, height, clean, palette);
    }
    draw_pointer(frame, palette, &pointer, width, height);
    return memory_pixels;
}

GUEST_LABEL(loc_92DCC);    /* the player's turn */
GUEST_LABEL(loc_229CF4);   /* mouse buttons */
GUEST_LABEL(loc_93684);    /* portrait places, x in the high word */
GUEST_LABEL(loc_936A3);
GUEST_LABEL(loc_936A4);
GUEST_LABEL(loc_92E52);
GUEST_LABEL(loc_229CF8);   /* scroll x */
GUEST_LABEL(loc_229CFC);   /* scroll y */
GUEST_LABEL(loc_229CC4);
GUEST_LABEL(loc_36090);    /* routines */
GUEST_LABEL(loc_31C98);
GUEST_LABEL(loc_3F724);
GUEST_LABEL(loc_67C54);
extern unsigned char guest_zoom_pic[], guest_zoom_full[], guest_zoom_snap[];   /* host-zoom.c */
extern volatile unsigned char guest_group_rctrl;                               /* host-mods-group.c */
int HostPortraitSlot(void);
/* ---- the hooks (patch-portraitoverlay.ps1) ----------------------------------------------------
 *
 * Each place in the listing is one HOST_HOOK line; game routines and the zoom patch's routines
 * are called through host_guest_call with the registers the former assembly (pov_*) gave them. */

/* The portrait loop at the end of loc_2F928. */
static void pov_draw_portraits(HookRegs *g)
{
    for (g->esi = 0; g->esi != 0x20; g->esi += 4) {
        g->eax = G32(GL(loc_100958) + g->esi);
        g->eax = G8(g->eax + 0x17a);
        g->edx = 1;
        host_guest_call(g, GL(loc_331A4), 0, NULL);
    }
}

/* Resize the view after changing the layout and redraw the relocated portraits. */
static void pov_apply(HookRegs *g)
{
    g->ecx = G8(GL(loc_92DDF));
    if (g->ecx != 1) return;
    host_guest_call(g, guest_addr(guest_pov_zoom_eff), 0, NULL);
    host_guest_call(g, guest_addr(guest_pov_zoom_resize), 0, NULL);
    pov_draw_portraits(g);
}

/* HostPortraitSync(reason, eax); keeps every register and the flags. */
static void pov_sync(const HookRegs *r, int reason)
{
    HostZoomTacticalLifecycle(reason);
    int changed = HostPortraitSync((reason == 6 || reason == 7) ? 2 : reason, r->eax);
    if (!changed) return;
    HookRegs g = *r;
    g.eax = (uint32_t)changed;
    pov_apply(&g);
}

/* every pass of the tactical main loop (before zoom_tick, start of loc_13490) */
void HookPovTick(HookRegs *r) { HOOK_COUNT(); pov_sync(r, 0); }
/* the start of every tactical redraw (loc_176C8) */
void HookPovRedraw(HookRegs *r) { HOOK_COUNT(); pov_sync(r, 1); }
/* entering what is laid out beside the side portraits (inventory, island map, speech, figures) */
void HookPovModal(HookRegs *r) { HOOK_COUNT(); pov_sync(r, 2); }
void HostCaptureInventoryField(const HookRegs *r);
void HookPovInventory(HookRegs *r)
{
    HOOK_COUNT();
    HostCaptureInventoryField(r);
    pov_sync(r,7);
}

void HookPovInventoryEnd(HookRegs *r)
{
    HOOK_COUNT();
    pov_sync(r, 4);
    if (HostZoomInventoryActive() || G8(GL(loc_92DDF)) >= 2) return;

    /* The game restored the bottom bar. Replace the side portraits still
     * shaded by the inventory with the normal tactical portraits. */
    HookRegs g = *r;
    pov_draw_portraits(&g);
}

/* loc_555DC marks mercs outside the item exchange range. That filter belongs
 * to the tactical inventory. Old quicksaves can also contain the marks. */
void HookPovClearInventoryReach(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    for (unsigned slot = 0; slot < Slots; ++slot) {
        uint32_t soldier = G32(GL(loc_100958) + 4 * slot);
        G8(soldier + 0x1bb) = 0;
    }
}

void HookPovIslandMap(HookRegs *r) { HOOK_COUNT(); pov_sync(r, 6); }
/* a change of view (loc_248E4, al = the new view) */
void HookPovMode(HookRegs *r) { HOOK_COUNT(); pov_sync(r, 3); }
/* leaving it again (eax = what the routine returned) */
void HookPovModalEnd(HookRegs *r) { HOOK_COUNT(); pov_sync(r, 4); }
/* the tactical screen ends (loc_107BC returns) */
void HookPovLeft(HookRegs *r) { HOOK_COUNT(); pov_sync(r, 5); }

/* After loc_2F928 has loaded the interface picture into the back buffer. */
void HookPovArt(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    HostPortraitArt();
}

/* At loc_1463A (pointer outside the map area, portraits next). ZF = 1: go on as before. With the
 * portrait page in use and the pointer on it, the slot the host names gets its loc_11714 and the
 * game's own two loops are left out (ZF = 0, jnz loc_146DD; eax with bit 0 set, the registers as
 * loc_11714 returned them). */
void HookPovDispatch(HookRegs *r)
{
    HOOK_COUNT();
    if (guest_pov_limit == 0xc8 || GS32(GL(loc_229D04)) < 0xc8) {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    HookRegs g = *r;
    g.eax = (uint32_t)HostPortraitSlot();
    if ((int32_t)g.eax >= 0) {
        g.edx = (uint32_t)(GS32(GL(loc_284F1D)) >> 24);
        host_guest_call(&g, GL(loc_11714), 0, NULL);
    }
    g.eax |= 1;
    r->edi = g.edi; r->esi = g.esi; r->ebp = g.ebp;
    r->ebx = g.ebx; r->edx = g.edx; r->ecx = g.ecx; r->eax = g.eax;
    hook_set_flag(r, HOOK_ZF, 0);
}

/* In place of "mov [loc_337CD0], ecx" in loc_682AC: the whole frame includes the portrait page. */
void HookPovYmax(HookRegs *r)
{
    HOOK_COUNT();
    G32(GL(loc_337CD0)) = r->ecx;
    if (r->ecx == 0xc7) G32(GL(loc_337CD0)) = guest_pov_limit - 1;
}

/* ---- the F9 sight count on the side portraits (patch-portrait-sight.ps1) ---------------------
 *
 * Shows the original F9 personal sight count (soldier + 0x1D5) on the native tactical portraits,
 * refreshes a portrait whose count changed, and a click on the count cycles the merc's own current
 * contacts (the eight hostile slots and sight state the original F9/Enter code uses), with a cursor
 * per portrait. Game routines: loc_36090 number, loc_31C98 one portrait, loc_3F724 look at a man,
 * loc_67C54 wait for the button to be released. */

static uint8_t psight_last[8], sneak_last[8];

/* Two staggered bootprints. The patient cross also uses a seven-pixel glyph with
 * a one-pixel drop shadow. Draw in native pixels before scaling the portrait. */
static void draw_sneak(uint32_t image, unsigned stride, unsigned x, unsigned y)
{
    static const char *const tracks[8] = {
        ".....ww.", "....wwws", "....wsss", ".ww..ws.",
        "wwws..s.", "wsss....", ".ws.....", "..s....."
    };
    for (unsigned row = 0; row < 8; ++row)
        for (unsigned col = 0; col < 8; ++col) {
            char pixel = tracks[row][col];
            if (pixel != '.') G8(image + (y + row) * stride + x + col) = pixel == 'w' ? 104 : 111;
        }
}
static uint8_t psight_enemy[8] = { 7, 7, 7, 7, 7, 7, 7, 7 };

/* the current personal sight count of the merc (in the sector, alive, conscious) */
static uint32_t psight_count(uint32_t merc)
{
    if (!G8(merc + 0x182) || !G8(merc + 0x138) || GS8(merc + 0x183) < 15) return 0;
    int32_t seen = GS8(merc + 0x1d5);
    return seen > 0 ? (uint32_t)seen : 0;
}

/* the number at x+0x16, y+2 of the box (ebp x, edi y; ebx picture, ecx row); keeps every register */
static void psight_draw(const HookRegs *r, uint32_t count, uint32_t picture, uint32_t row, uint32_t x)
{
    if (!count) return;
    HookRegs g = *r;
    g.eax = count;
    g.ebx = picture;
    g.ecx = row;
    g.ebp = x;
    g.edi += 2;
    uint32_t args[6] = { g.ebp + 0x16, g.edi, 0x72, 0xfe, 0, 0x12c };
    g.edx = 2;
    host_guest_call(&g, GL(loc_36090), 6, args);
}

/* loc_32082: the side portrait of the merc esi is drawn into the back buffer. */
void HookPsightPanel(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t count = psight_count(r->esi), slot = G8(r->esi + 0x17a);
    if (slot >= 8) return;
    psight_last[slot] = (uint8_t)count;
    sneak_last[slot] = (uint8_t)HostSneakIndicator(r->esi);
    if (sneak_last[slot]) draw_sneak(G32(GL(loc_93E60)), 320, r->ebp + 2, r->edi + 2);
    psight_draw(r, count, G32(GL(loc_93E60)), 0x140, r->ebp);
}

/* loc_32359: the portrait in the wide view, into the map picture. */
void HookPsightWide(HookRegs *r)
{
    HOOK_COUNT();
    if (HostSneakIndicator(r->esi))
        draw_sneak(guest_addr(guest_zoom_pic), 960, r->ebp + 1, r->edi + 1);
    psight_draw(r, psight_count(r->esi), guest_addr(guest_zoom_pic), 960 /* PIC_STRIDE */, r->ebp - 1);
}

/* loc_176C8 (after zoom_menu) and loc_23B4C: redraw the side portraits whose count changed (the
 * game's portrait painter clears the old digit). Keeps every register and the flags. */
void HookPsightRefresh(HookRegs *r)
{
    HOOK_COUNT();
    if (G8(GL(loc_92DDF)) >= 2 || !G8(GL(loc_92DCC))) return;
    HookRegs g = *r;
    for (g.edi = 0; g.edi < 8; ++g.edi) {
        g.esi = G32(GL(loc_100958) + 4 * g.edi);
        g.eax = psight_count(g.esi);
        if (psight_last[g.edi] == (uint8_t)g.eax && sneak_last[g.edi] == HostSneakIndicator(g.esi)) continue;
        g.eax = g.edi;
        g.edx = 1;
        host_guest_call(&g, GL(loc_31C98), 0, NULL);
    }
}

/* loc_14201, before the tactical mouse handler routes a click to the map or the portraits: a left
 * click on a count cycles that merc's contacts. CF = 1 handled (jc loc_1479A, after the button is
 * released). */
void HookPsightClick(HookRegs *r)
{
    HOOK_COUNT();
    int handled = 0;
    if ((G8(GL(loc_229CF4)) & 1) && G8(GL(loc_92DDF)) < 2 && !guest_group_rctrl) {
        HookRegs g = *r;
        for (g.ecx = 0; g.ecx < 8 && !handled; ++g.ecx) {
            g.esi = G32(GL(loc_100958) + 4 * g.ecx);
            g.eax = psight_count(g.esi);
            if (!g.eax) continue;
            g.edx = G8(g.esi + 0x180) * 10u;
            g.ebp = (uint32_t)(GS32(GL(loc_93684) + 4 * g.ecx) >> 16);
            g.ebx = (uint32_t)(int32_t)GS8(g.edx + GL(loc_936A3) + 3);
            g.ebp += g.ebx;
            g.edi = (uint32_t)(GS32(GL(loc_93686) + 4 * g.ecx) >> 16);
            g.ebx = (uint32_t)(int32_t)GS8(g.edx + GL(loc_936A4) + 3);
            g.edi += g.ebx;
            g.ebx = G32(GL(loc_229D04)) - g.edi - 1;
            if (g.ebx > 9) continue;
            g.ebx = G32(GL(loc_229D00)) - g.ebp - 0x15;
            if (g.ebx > 10) continue;
            /* the merc's own current contacts, one further each click */
            g.edi = psight_enemy[g.ecx];
            for (g.ebp = 8; g.ebp; --g.ebp) {
                g.edi = (g.edi + 1) & 7;
                if (G8(g.esi + g.edi + 0x13a) != 1) continue;
                g.eax = g.edi + 0x28;
                g.edx = G32(GL(loc_100958) + 4 * g.eax);
                if (!G8(g.edx + 0x182) || !G8(g.edx + 0x138) || GS8(g.edx + 0x183) <= 0) continue;
                g.ebx = g.edi;
                psight_enemy[g.ecx] = (uint8_t)g.ebx;
                G8(GL(loc_92E52)) = (uint8_t)g.eax;
                g.edx = 0;
                host_guest_call(&g, GL(loc_3F724), 0, NULL);
                break;
            }
            host_guest_call(&g, GL(loc_67C54), 0, NULL);
            handled = 1;
        }
    }
    hook_set_flag(r, HOOK_CF, handled);
}

/* ---- item look with the map zoomed out (patch-itemlook.ps1) -----------------------------------
 *
 * loc_26DB0 shows the item's picture growing from the ground icon; it first pastes the tile saved
 * under the tile cursor ([loc_93E78], 16 x 14) back into the frame at the item's place. Zoomed out
 * that tile is unscaled ground in the scaled map; this puts it back where it belongs instead:
 * into the map picture and the host's logical view (guest_zoom_full) at the tile's place in the
 * view, and draws the frame rectangle over it again from the map picture, scaled as zoom_copy draws
 * it, into the frame and into guest_zoom_snap. The routines zoom_geometry and zoom_scale and the
 * variables zoom_* are the zoom patch's (patch-zoomfar.ps1), exported to C by patch-itemlook.ps1. */

extern unsigned char guest_itemlook_zoom_geometry[], guest_itemlook_zoom_scale[];
extern unsigned char guest_itemlook_zoom_lw[], guest_itemlook_zoom_lh[], guest_itemlook_zoom_ow[], guest_itemlook_zoom_oh[];
extern unsigned char guest_itemlook_zoom_ox[], guest_itemlook_zoom_oy[], guest_itemlook_zoom_fw[], guest_itemlook_zoom_fh[];
#define ZOOM_VAR(name) GS32(guest_addr(guest_itemlook_zoom_##name))
enum { ItemLookRows = 0x20, PicStride = 960 /* PIC_STRIDE */, ZoomFullWidth = 896 /* ZOOM_FULL_W */ };
uint32_t guest_itemlook_tile_no;   /* the tile under the item (loc_26DB0 writes it) */
static unsigned char itemlook_buf[0x140 * ItemLookRows];

/* In place of loc_52AE0 (eax = destination, edx = source, ebx = width, ecx = rows, then the
 * destination's and the source's bytes per row on the stack) for loc_26DB0's paste of the tile,
 * zoomed out (the listing has called zoom_out_test and returns with "ret 0x8"). Keeps every
 * register. The tile is the one numbered guest_itemlook_tile_no (col = n mod 56, row = n / 56;
 * place in the view: col * 16 - scroll x, row * 14 - scroll y, as loc_15E8C took it). */
void HookItemLookTile(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    uint32_t source = r->edx;
    int32_t width = (int32_t)r->ebx, height = (int32_t)r->ecx, stride = (int32_t)HOOK_STACK(r, 2);
    g.esi = source;
    g.ebx = 0x38;
    g.edx = (guest_itemlook_tile_no % 0x38u) << 4;
    g.eax = guest_itemlook_tile_no / 0x38u;
    g.edx -= G32(GL(loc_229CF8));
    int32_t lx = (int32_t)g.edx;
    g.eax = g.eax * 0xe - G32(GL(loc_229CFC));
    int32_t ly = (int32_t)g.eax;
    host_guest_call(&g, guest_addr(guest_itemlook_zoom_geometry), 0, NULL);
    /* the tile into the map picture's view and the logical view, inside the view only */
    for (int32_t y = 0; y < height; ++y) {
        int32_t at_y = ly + y;
        if (at_y < 0 || at_y >= ZOOM_VAR(lh)) continue;
        for (int32_t x = 0; x < width; ++x) {
            int32_t at_x = lx + x;
            if (at_x < 0 || at_x >= ZOOM_VAR(lw)) continue;
            uint8_t pixel = G8(source + (uint32_t)(y * stride + x));
            guest_zoom_pic[(uint32_t)(at_y * PicStride + at_x) + 28u * PicStride + 32u] = pixel;   /* PIC_VIEW */
            guest_zoom_full[(uint32_t)(at_y * ZoomFullWidth + at_x)] = pixel;
        }
    }
    /* the frame rectangle over the tile (one pixel more on every side), rows and columns relative to
     * the map area: first = o + l * shown / logical - 1, end = o + (l + size) * shown / logical + 2 */
    int32_t r0 = HostZoomMapFrameY(ly) - 1;
    int32_t r1 = HostZoomMapFrameY(ly + height) + 2;
    if (r0 < 0) r0 = 0;
    if (r1 > ZOOM_VAR(fh)) r1 = ZOOM_VAR(fh);
    int32_t c0 = HostZoomMapFrameX(lx) - 1;
    int32_t c1 = HostZoomMapFrameX(lx + width) + 2;
    if (c0 < 0) c0 = 0;
    if (c1 > ZOOM_VAR(fw)) c1 = ZOOM_VAR(fw);
    if (r1 - r0 <= 0) return;
    if (r1 - r0 > ItemLookRows) r1 = r0 + ItemLookRows;
    if (c1 <= c0) return;
    /* rows r0 .. r1 of the map area scaled into the work rows (row r at itemlook_buf + (r - r0) * 320) */
    g.eax = (uint32_t)c1;
    g.edx = (uint32_t)ZOOM_VAR(ox);
    g.ecx = (uint32_t)r1;
    g.ebx = (uint32_t)r0;
    g.ebp = 0x140;
    g.edi = guest_addr(itemlook_buf) - (uint32_t)r0 * 0x140u;
    host_guest_call(&g, guest_addr(guest_itemlook_zoom_scale), 0, NULL);
    /* and columns c0 .. c1 of them into the frame and into guest_zoom_snap */
    for (int32_t row = r0; row < r1; ++row) {
        const unsigned char *work = itemlook_buf + (row - r0) * 0x140;
        uint32_t at = ((uint32_t)row + G32(GL(loc_229CC4))) * 0x140u + G32(GL(loc_229CB8));
        for (int32_t column = c0; column < c1; ++column) {
            G8(G32(GL(loc_95678)) + at + (uint32_t)column) = work[column];
            guest_zoom_snap[at + (uint32_t)column] = work[column];
        }
    }
}
