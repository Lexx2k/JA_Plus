/* Expanded-roster scroll windows. The original routines paint each visible card. */
#include "host-hook.h"
#include "host-expanded-roster.h"
#include <string.h>

GUEST_LABEL(loc_93E60);   /* decoded A.I.M. background */
GUEST_LABEL(loc_95678);   /* indexed framebuffer pointer */
GUEST_LABEL(loc_229D00);  /* pointer x */
GUEST_LABEL(loc_229D04);  /* pointer y */
GUEST_LABEL(loc_229CF4);  /* mouse buttons */
GUEST_LABEL(loc_21B3C);   /* repaint A.I.M. roster */
GUEST_LABEL(loc_93EA8);   /* visible A.I.M. hover box */
GUEST_LABEL(loc_23420);   /* clear A.I.M. hover box */
GUEST_LABEL(loc_67BF0);   /* hide pointer */
GUEST_LABEL(loc_673AC);   /* restore pointer */

void HostListScreenSeen(void);
int HostListWheelTake(void);

enum {
    FrameWidth = 320, Columns = 2, Rows = 4, Visible = RosterFieldSlots,
    Active = 0x182, NoSlot = 0xff, RightPortrait = 284, PortraitShift = 8,
    AimX = 236, AimY = 17, AimW = 81, AimH = 160,
    ViewX = 8, ViewY = 19, ViewW = 194, ViewH = 174
};

typedef struct ScrollList {
    int row, ready, dragging, grip;
} ScrollList;

typedef struct ScrollTrack {
    int x, y, width, height, list_left;
} ScrollTrack;

typedef struct ScrollColors {
    unsigned char track_top, track_fill, track_bottom;
    unsigned char thumb_top, thumb_fill, thumb_bottom;
} ScrollColors;

static ScrollList aim, view;
static const ScrollTrack aim_track = {308, 20, 7, 154, AimX};
static const ScrollTrack view_track = {186, 21, 7, 166, ViewX};
static const ScrollColors aim_colors = {49, 190, 42, 42, 45, 49};
/* Pull the rail from the dusk sky and the thumb from the portrait's copper tones. */
static const ScrollColors view_colors = {145, 132, 126, 92, 188, 121};
static unsigned char aim_background[AimW * AimH], view_background[ViewW * ViewH];
static int aim_background_ready, view_redrawing;
uint32_t guest_expanded_aim_right_x = RightPortrait;

static unsigned char *frame(void)
{
    return guest_ptr(G32(GL(loc_95678)));
}

static void region(unsigned char *pixels, unsigned char *background, int x, int y, int width, int height, int restore)
{
    for (int line = 0; line < height; ++line) {
        unsigned char *dest = pixels + (y + line) * FrameWidth + x;
        if (restore) memcpy(dest, background, width);
        else memcpy(background, dest, width);
        background += width;
    }
}

static int last_row(void)
{
    const int count = (int)HostRosterCount();
    return count > Visible ? (count - Visible + Columns - 1) / Columns : 0;
}

/* Return the campaign index; the physical actor index is used by the face cache. */
static unsigned visible_index(const ScrollList *list, unsigned cell)
{
    unsigned skip = (unsigned)list->row * Columns + cell;
    for (unsigned index = 0; index < RosterTotalSlots; ++index) {
        if (!G8(HostRosterRecord(index) + Active)) continue;
        if (!skip) return index;
        --skip;
    }
    return NoSlot;
}

static unsigned aim_actor(unsigned cell)
{
    if (!aim.ready) return cell;
    const unsigned index = visible_index(&aim, cell);
    return index == NoSlot ? NoSlot : HostRosterActorSlot(index);
}

static int thumb_height(const ScrollTrack *track, int end)
{
    return (track->height - 2) * Rows / (Rows + end);
}

static int thumb_y(const ScrollTrack *track, int row, int end)
{
    const int travel = track->height - 2 - thumb_height(track, end);
    return track->y + 1 + (travel * row + end / 2) / end;
}

static void bevel(unsigned char *pixels, int x, int y, int width, int height,
                  unsigned char high, unsigned char fill, unsigned char low)
{
    memset(pixels + y * FrameWidth + x, high, width);
    for (int row = 1; row < height - 1; ++row) {
        unsigned char *line = pixels + (y + row) * FrameWidth + x;
        line[0] = high;
        memset(line + 1, fill, width - 2);
        line[width - 1] = low;
    }
    memset(pixels + (y + height - 1) * FrameWidth + x, low, width);
}

static void paint_scroll(const ScrollList *list, const ScrollTrack *track, const ScrollColors *colors)
{
    const int end = last_row();
    unsigned char *pixels = frame();
    if (!end || !pixels) return;
    bevel(pixels, track->x, track->y, track->width, track->height,
          colors->track_top, colors->track_fill, colors->track_bottom);
    bevel(pixels, track->x + 1, thumb_y(track, list->row, end),
          track->width - 2, thumb_height(track, end),
          colors->thumb_top, colors->thumb_fill, colors->thumb_bottom);
}

static int scroll_input(ScrollList *list, const ScrollTrack *track)
{
    HostListScreenSeen();
    const int end = last_row();
    const int old = list->row;
    const int x = GS32(GL(loc_229D00)), y = GS32(GL(loc_229D04));
    const int left = G8(GL(loc_229CF4)) & 1;
    const int in_y = y >= track->y && y < track->y + track->height;
    const int wheel = HostListWheelTake();
    if (in_y && x >= track->list_left && x < track->x + track->width)
        list->row -= wheel;
    if (!left || !end) list->dragging = 0;
    if (list->row < 0) list->row = 0;
    if (list->row > end) list->row = end;
    const int on_track = in_y && x >= track->x && x < track->x + track->width;
    if (left && end && (on_track || list->dragging)) {
        const int height = thumb_height(track, end);
        const int travel = track->height - 2 - height;
        const int top = thumb_y(track, list->row, end);
        if (!list->dragging) {
            list->grip = y >= top && y < top + height ? y - top : height / 2;
            list->dragging = 1;
        }
        const int shifted = y - track->y - 1 - list->grip;
        if (shifted <= 0) list->row = 0;
        else if (shifted >= travel) list->row = end;
        else list->row = (shifted * end + travel / 2) / travel;
    }
    return list->row != old;
}

static void call_preserving(const HookRegs *r, uint32_t routine)
{
    HookRegs call = *r;
    host_guest_call(&call, routine, 0, NULL);
}

void HookExpandedAimBackground(HookRegs *r)
{
    HOOK_COUNT();
    guest_expanded_aim_right_x = RightPortrait;
    if (r->esi) memset(&aim, 0, sizeof aim);
    unsigned char *pixels = guest_ptr(G32(GL(loc_93E60)));
    aim_background_ready = pixels != NULL;
    if (pixels) region(pixels, aim_background, AimX, AimY, AimW, AimH, 0);
}

void HookExpandedAimPrepare(HookRegs *r)
{
    if (!aim_background_ready) return;
    HOOK_COUNT();
    aim.ready = HostRosterHasReserves();
    if (aim.ready) HostRosterEnsureFaces(r);
    const int last = last_row();
    if (aim.row > last) aim.row = last;
    unsigned char *pixels = frame();
    if (!pixels) return;
    region(pixels, aim_background, AimX, AimY, AimW, AimH, 1);
    guest_expanded_aim_right_x = RightPortrait;
    if (last) {
        guest_expanded_aim_right_x -= PortraitShift;
        for (int y = AimY; y < AimY + AimH; ++y) {
            unsigned char *line = pixels + y * FrameWidth;
            unsigned char wood[PortraitShift];
            memcpy(wood, line + RightPortrait - 1 - PortraitShift, sizeof wood);
            memmove(line + RightPortrait - 1 - PortraitShift, line + RightPortrait - 1, 30);
            memcpy(line + RightPortrait - 1 - PortraitShift + 30, wood, sizeof wood);
        }
        paint_scroll(&aim, &aim_track, &aim_colors);
    }
}

void HookExpandedAimInput(HookRegs *r)
{
    if (aim.ready) {
        const int changed = scroll_input(&aim, &aim_track);
        const unsigned hover = G8(GL(loc_93EA8));
        if (hover && (changed || aim.dragging)) {
            HookRegs call = *r;
            call.eax = hover;
            host_guest_call(&call, GL(loc_23420), 0, NULL);
        }
        if (changed) call_preserving(r, GL(loc_21B3C));
    }
    hook_set_flag(r, HOOK_ZF, !aim.dragging);
}

void HookExpandedAimClear(HookRegs *r)
{
    (void)r;
    aim_background_ready = 0;
    memset(&aim, 0, sizeof aim);
    guest_expanded_aim_right_x = RightPortrait;
}

void HookExpandedAimHire(HookRegs *r)
{
    aim.ready = HostRosterHasReserves();
    hook_set_flag(r, HOOK_ZF, !aim.ready);
    if (!aim.ready) return;
    const unsigned actor = r->esi & 0xff;
    const int end = last_row();
    for (unsigned cell = 0; cell < Visible; ++cell) {
        if (aim_actor(cell) != actor) continue;
        call_preserving(r, GL(loc_21B3C));
        return;
    }
    aim.row = end;
    call_preserving(r, GL(loc_21B3C));
}

void HookExpandedAimPicture(HookRegs *r)
{
    const unsigned actor = aim_actor(r->ebx & 0xff);
    /* The face cache outlives the soldier in a vacated field slot. */
    const int empty = actor == NoSlot || (!aim.ready && !G8(HostRosterRecord(actor) + Active));
    hook_set_flag(r, HOOK_ZF, empty);
    if (actor != NoSlot) r->eax = actor * 4;
}

void HookExpandedAimName(HookRegs *r)
{
    if (aim.ready) r->edi = aim_actor(r->edi & 0xff);
}

void HookExpandedAimCount(HookRegs *r)
{
    if (aim.ready) r->eax = Visible;
}

void HookExpandedAimTarget(HookRegs *r)
{
    const unsigned cell = G32(HOOK_ESP(r) + 0x74);
    const unsigned index = aim.ready ? visible_index(&aim, cell) : cell;
    hook_set_flag(r, HOOK_ZF, index == NoSlot);
    if (aim.ready && index != NoSlot) r->edx = HostRosterRecord(index);
}

void HookExpandedAimDismiss(HookRegs *r)
{
    if (aim.ready) r->eax = aim_actor(r->eax & 0xff);
}

void HookExpandedAimDismissPortrait(HookRegs *r)
{
    if (aim.ready) r->edi = aim_actor(r->edi & 0xff);
}

void HookExpandedViewEnter(HookRegs *r)
{
    memset(&view, 0, sizeof view);
    view_redrawing = 0;
    if (!HostRosterHasReserves()) return;
    HOOK_COUNT();
    HostRosterEnsureFaces(r);
    unsigned char *pixels = frame();
    if (!pixels) return;
    region(pixels, view_background, ViewX, ViewY, ViewW, ViewH, 0);
    view.ready = 1;
}

void HookExpandedViewCard(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, 0);
    if (!view.ready || r->eax >= Visible) return;
    const unsigned cell = r->eax % Rows * Columns + r->eax / Rows;
    const unsigned index = visible_index(&view, cell);
    if (index == NoSlot) {
        /* Native drawing visits each column in order, even when the lower
         * left cells are empty and the upper right cells are occupied. */
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    r->esi = r->ebp = HostRosterRecord(index);
    G32(HOOK_ESP(r) + 0x10) = HostRosterActorSlot(index) * 4;
}

void HookExpandedViewInput(HookRegs *r)
{
    view_redrawing = view.ready && scroll_input(&view, &view_track);
    hook_set_flag(r, HOOK_ZF, !view_redrawing);
    if (!view_redrawing) return;
    call_preserving(r, GL(loc_67BF0));
    region(frame(), view_background, ViewX, ViewY, ViewW, ViewH, 1);
}

void HookExpandedViewFinish(HookRegs *r)
{
    if (view.ready) paint_scroll(&view, &view_track, &view_colors);
    hook_set_flag(r, HOOK_ZF, !view_redrawing);
    if (!view_redrawing) return;
    HOOK_COUNT();
    view_redrawing = 0;
    call_preserving(r, GL(loc_673AC));
}

void HookExpandedViewClick(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, !view.dragging);
}
