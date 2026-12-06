/* A.I.M. contact sheet. Deadly Games' loc_28DF8 uses the small roster faces,
 * a status stamp and a nickname on the focused portrait. The bottom row
 * holds the sort buttons and the page controls. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-hook.h"
#include "host-mods-fields.h"
#include "host-text.h"

GUEST_LABEL(loc_95678);
GUEST_LABEL(loc_22A044);
GUEST_LABEL(loc_229D00);
GUEST_LABEL(loc_229D04);
GUEST_LABEL(loc_229CF4);
GUEST_LABEL(loc_358D0);
GUEST_LABEL(loc_5616C);
GUEST_LABEL(loc_560F4);
GUEST_LABEL(loc_5C8A0);   /* native button down sound */
GUEST_LABEL(loc_5C900);   /* native button release sound */
GUEST_LABEL(loc_67BF0);
GUEST_LABEL(loc_673AC);
GUEST_LABEL(loc_6782C);
GUEST_LABEL(loc_6742C);
GUEST_LABEL(loc_67444);
GUEST_LABEL(loc_681D0);
GUEST_LABEL(loc_E8CC0);

extern unsigned char guest_profiles[], guest_extra_faces[];
unsigned char *HostModsInstalledPixels(const char *name, int *width, int *height, unsigned char palette[768]);
int HostDetailedPortraitsEnabled(void);
void HostDetailedPortraitGalleryReset(int active);
void HostDetailedPortraitGalleryFace(unsigned cell, unsigned portrait, int x, int y,
                                     const unsigned char *source, int stride, uint32_t shade);
void HostListScreenSeen(void);
int HostListWheelTake(void);

enum { Width = 320, Height = 200, Columns = 10, PageSize = 60,
       FaceW = 28, FaceH = 25, PitchX = 31, PitchY = 28, OriginX = 6, OriginY = 4,
       SortX = 6, SortGap = 1, NameW = 22, StatW = 20, SortY = 176, SortH = 13,
       ButtonArtW = 38, ButtonArtH = 16, Bevel = 3,
       PrevX = 241, NextX = 290, ButtonY = 174, ArrowW = 25, ArrowH = 18 };

enum Sort { SortName, SortSalary, SortHealth, SortAgility, SortDexterity, widthisdom,
            SortMedical, SortExplosives, SortMechanical, SortMarksmanship, SortExperience, SortCount };

static const struct {
    unsigned offset;
    const char *key, *caption;
} sorts[SortCount] = {
    {  0, "STR_JAP_AIM_SORT_NAME", "Name" },
    { 40, "STR_JAP_AIM_SORT_SALARY", "SAL" },
    { 42, "STR_JAP_AIM_SORT_HEALTH", "HEA" },
    { 44, "STR_JAP_AIM_SORT_AGILITY", "AGI" },
    { 66, "STR_JAP_AIM_SORT_DEXTERITY", "DEX" },
    { 46, "STR_JAP_AIM_SORT_WISDOM", "WIS" },
    { 64, "STR_JAP_AIM_SORT_MEDICAL", "MED" },
    { 67, "STR_JAP_AIM_SORT_EXPLOSIVES", "EXP" },
    { 65, "STR_JAP_AIM_SORT_MECHANICAL", "MEC" },
    { 45, "STR_JAP_AIM_SORT_MARKSMANSHIP", "MRK" },
    { 68, "STR_JAP_AIM_SORT_EXPERIENCE", "LVL" }
};
static enum Sort sort_order;
static int reverse_sort, control_down;
static unsigned char background[Width * Height], ids[DATA_MERC_SLOTS];
static unsigned char gallery_art[Width * Height];
static unsigned char button_art[2][ButtonArtW * ButtonArtH];
static unsigned char arrow_art[2][2][ArrowW * ArrowH];
static int have_gallery_art, have_buttons[2], have_arrows[2][2], loaded_art;
static unsigned char *stock_faces, stock_palette[768], stamps[61 * 24];
static int stock_w, stock_h, have_stamps, count, focus, last_x, last_y, last_buttons, opened, highlighted, return_x, return_y;
static int mouse_selection;

static unsigned call_native(uint32_t address)
{
    HookRegs call = { 0 };
    call.eflags = 0x202;
    host_guest_call(&call, address, 0, NULL);
    return call.eax;
}

static void move_pointer(int x, int y)
{
    HookRegs call = { 0 };
    call.eax = x;
    call.edx = y;
    call.eflags = 0x202;
    host_guest_call(&call, GL(loc_681D0), 0, NULL);
    last_x = x;
    last_y = y;
}

static void point_at_focus(void)
{
    int cell = focus % PageSize;
    move_pointer(OriginX + cell % Columns * PitchX + FaceW / 2,
                 OriginY + cell / Columns * PitchY + FaceH / 2);
}

static void draw_text(unsigned char *frame, int x, int y, const char *text,
                      unsigned color, unsigned shadow, unsigned font)
{
    HookRegs call = { 0 };
    uint32_t args[] = { y, 1, color, shadow, font, 300 };
    call.eax = guest_addr(text);
    call.edx = guest_addr(frame);
    call.ebx = Width;
    call.ecx = x;
    call.eflags = 0x202;
    host_guest_call(&call, GL(loc_358D0), 6, args);
}

static void label(unsigned char *frame, int x, int y, const char *text, int color)
{
    draw_text(frame, x, y, text, color, 5, 0);
}

static void outline(unsigned char *frame, int x, int y, int w, int h, int color)
{
    memset(frame + y * Width + x, color, w);
    memset(frame + (y + h - 1) * Width + x, color, w);
    for (int row = 1; row < h - 1; ++row) {
        frame[(y + row) * Width + x] = (unsigned char)color;
        frame[(y + row) * Width + x + w - 1] = (unsigned char)color;
    }
}

static void draw_face(unsigned char *frame, int index, int cell, int x, int y, int detailed)
{
    int id = ids[index], stride = stock_w;
    const unsigned char *profile = guest_profiles + id * DATA_MERC_RECORD;
    const unsigned char *sheet = stock_faces;
    int slot = id;
    if (HostIsRosterMerc(id)) {
        sheet = guest_extra_faces;
        slot -= DATA_FIRST_ADDED_MERC;
        stride = Width;
    } else if (stock_w < (id % 11 + 1) * FaceW || stock_h < id / 11 * 29 + FaceH) {
        sheet = NULL;
    }
    const int dead = !profile[42], unavailable = profile[75] != 0;
    uint32_t shade_address = (dead || unavailable) ? G32(GL(loc_E8CC0)) : 0;
    const unsigned char *shade = shade_address ? guest_ptr(shade_address) : NULL;
    if (sheet) {
        const unsigned char *src = sheet + slot / 11 * 29 * stride + slot % 11 * FaceW;
        if (detailed) HostDetailedPortraitGalleryFace(cell, id, x, y, src, stride, shade_address);
        for (int row = 0; row < FaceH; ++row) {
            unsigned char *dst = frame + (y + row) * Width + x;
            if (shade) {
                for (int col = 0; col < FaceW; ++col) dst[col] = shade[src[col]];
            } else memcpy(dst, src, FaceW);
            src += stride;
        }
    }
    if (dead || unavailable) {
        if (have_stamps) {
            int side = dead ? 19 : 24, start = dead ? 24 : 0;
            int dx = x + (dead ? 4 : 2), dy = y + (dead ? 3 : 0);
            for (int sy = 0; sy < side; ++sy)
                for (int sx = 0; sx < side; ++sx) {
                    unsigned char ink = stamps[sy * 61 + start + sx];
                    if (ink) frame[(dy + sy) * Width + dx + sx] = ink;
                }
        } else label(frame, x + FaceW / 2, y + 9, dead ? "X" : "-", 237);
    }
    outline(frame, x - 1, y - 1, FaceW + 2, FaceH + 2, highlighted && index == focus ? 237 : 48);
}

static const unsigned char *profile_at(int id)
{
    return guest_profiles + id * DATA_MERC_RECORD;
}

static int compare_names(const unsigned char *left, const unsigned char *right)
{
    for (int i = 0; i < 10; ++i) {
        int a = tolower(left[i]), b = tolower(right[i]);
        if (a != b) return a - b;
        if (!a) break;
    }
    return 0;
}

static int attribute(const unsigned char *profile)
{
    unsigned offset = sorts[sort_order].offset;
    return sort_order == SortSalary ? profile[offset] | (profile[offset + 1] << 8) : profile[offset];
}

static int compare_profiles(const void *a, const void *b)
{
    int left_id = *(const unsigned char *)a;
    int right_id = *(const unsigned char *)b;
    const unsigned char *left = profile_at(left_id);
    const unsigned char *right = profile_at(right_id);
    int order = sort_order == SortName ? compare_names(left, right) : attribute(right) - attribute(left);
    if (order) return reverse_sort ? -order : order;
    order = compare_names(left, right);
    return order ? order : left_id - right_id;
}

static void collect_profiles(int preferred)
{
    focus = count = 0;
    for (int id = 0; id <= DATA_MERC_LAST; ++id) {
        if (id >= 60 && !HostIsRosterMerc(id)) continue;
        if (!profile_at(id)[46]) continue;
        ids[count++] = (unsigned char)id;
    }
    qsort(ids, count, sizeof ids[0], compare_profiles);
    for (int index = 0; index < count; ++index)
        if (ids[index] == preferred) {
            focus = index;
            break;
        }
}

static void load_art(void)
{
    if (loaded_art) return;
    loaded_art = 1;
    if (stock_faces)
        have_gallery_art = HostLoadMenuTexture("merc.png", gallery_art, Width, Height, 0, stock_palette);
    have_buttons[0] = HostLoadMenuTexture("aim-button.png", button_art[0], ButtonArtW, ButtonArtH, 1, stock_palette);
    have_buttons[1] = HostLoadMenuTexture("aim-button-pressed.png", button_art[1], ButtonArtW, ButtonArtH, 1, stock_palette);
    have_arrows[0][0] = HostLoadMenuTexture("aim-left.png", arrow_art[0][0], ArrowW, ArrowH, 1, stock_palette);
    have_arrows[0][1] = HostLoadMenuTexture("aim-left-pressed.png", arrow_art[0][1], ArrowW, ArrowH, 1, stock_palette);
    have_arrows[1][0] = HostLoadMenuTexture("aim-right.png", arrow_art[1][0], ArrowW, ArrowH, 1, stock_palette);
    have_arrows[1][1] = HostLoadMenuTexture("aim-right-pressed.png", arrow_art[1][1], ArrowW, ArrowH, 1, stock_palette);
}

static int sort_width(enum Sort order)
{
    return order == SortName ? NameW : StatW;
}

static int sort_x(enum Sort order)
{
    return order == SortName ? SortX : SortX + NameW + SortGap + (order - 1) * (StatW + SortGap);
}

static int sort_button_at(int x, int y)
{
    if (y < SortY || y >= SortY + SortH) return -1;
    for (int i = 0; i < SortCount; ++i) {
        enum Sort order = (enum Sort)i;
        int left = sort_x(order);
        if (x >= left && x < left + sort_width(order)) return i;
    }
    return -1;
}

/* Scale the middle of the existing button and keep its beveled edges. */
static int button_art_coordinate(int position, int size, int art_size)
{
    if (position < Bevel) return position;
    if (position >= size - Bevel) return art_size - size + position;
    return Bevel + (position - Bevel) * (art_size - 2 * Bevel) / (size - 2 * Bevel);
}

static void draw_sort_button(unsigned char *frame, enum Sort order)
{
    int x = sort_x(order);
    int width = sort_width(order);
    int active = sort_order == order;
    if (have_buttons[active]) {
        for (int row = 0; row < SortH; ++row) {
            int src_row = button_art_coordinate(row, SortH, ButtonArtH);
            for (int col = 0; col < width; ++col) {
                int src_col = button_art_coordinate(col, width, ButtonArtW);
                frame[(SortY + row) * Width + x + col] = button_art[active][src_row * ButtonArtW + src_col];
            }
        }
    } else outline(frame, x, SortY, width, SortH, active ? 237 : 48);
    /* Native A.I.M. button lettering uses the engraved face and shadow. */
    unsigned ink = active ? 43 : 42;
    const char *caption = HostText(sorts[order].key, sorts[order].caption);
    draw_text(frame, x + width / 2 - (active ? 2 : 0), SortY + 4,
              caption, ink, active ? 2 : 3, 0);
    if (active) {
        int upward = (order == SortName) != reverse_sort;
        for (int row = 0; row < 2; ++row)
            for (int col = -row; col <= row; ++col)
                frame[(SortY + 5 + (upward ? row : 1 - row)) * Width + x + width - 4 + col] = (unsigned char)ink;
    }
}

static void draw_page_arrow(unsigned char *frame, int next, int enabled, int down)
{
    int x = next ? NextX : PrevX;
    if (down) {
        for (int row = 0; row < ArrowH; ++row) {
            unsigned at = (ButtonY + row) * Width + x;
            if (have_gallery_art) memcpy(frame + at, gallery_art + at, ArrowW);
            else memset(frame + at, 0, ArrowW);
        }
    }
    if (have_arrows[next][down]) {
        const unsigned char *shade = enabled ? NULL : guest_ptr(G32(GL(loc_E8CC0)));
        for (int row = 0; row < ArrowH; ++row)
            for (int col = 0; col < ArrowW; ++col) {
                unsigned char ink = arrow_art[next][down][row * ArrowW + col];
                if (ink) frame[(ButtonY + row) * Width + x + col] = shade ? shade[ink] : ink;
            }
    } else {
        outline(frame, x, ButtonY, ArrowW, ArrowH, enabled && !down ? 255 : 48);
        label(frame, x + ArrowW / 2, ButtonY + 5, next ? ">" : "<", 255);
    }
}

static void redraw(void)
{
    static unsigned char page[Width * Height];
    unsigned char *frame = page;
    int start = focus / PageSize * PageSize;
    if (have_gallery_art) memcpy(frame, gallery_art, sizeof gallery_art);
    else memset(frame, 0, Width * Height);
    int detailed = HostDetailedPortraitsEnabled();

    for (int i = 0; i < PageSize && i + start < count; ++i)
        draw_face(frame, i + start, i, OriginX + i % Columns * PitchX, OriginY + i / Columns * PitchY, detailed);
    if (count && highlighted) {
        char name[11] = { 0 };
        memcpy(name, guest_profiles + ids[focus] * DATA_MERC_RECORD, 10);
        int cell = focus - start;
        label(frame, OriginX + cell % Columns * PitchX + FaceW / 2,
              OriginY + cell / Columns * PitchY + 10, name, 255);
    }
    for (int order = 0; order < SortCount; ++order)
        draw_sort_button(frame, (enum Sort)order);
    if (count > PageSize) {
        char number[24];
        int pages = (count + PageSize - 1) / PageSize;
        snprintf(number, sizeof number, "%d / %d", start / PageSize + 1, pages);
        label(frame, (PrevX + ArrowW + NextX) / 2, ButtonY + 5, number, 255);
        draw_page_arrow(frame, 0, start > 0, 0);
        draw_page_arrow(frame, 1, start + PageSize < count, 0);
    }
    memcpy(guest_ptr(G32(GL(loc_95678))), page, sizeof page);
    HostDetailedPortraitGalleryReset(detailed);
}

static int hovered(int x, int y)
{
    x -= OriginX - 1;
    y -= OriginY - 1;
    if (x < 0 || y < 0 || x >= Columns * PitchX || y >= PageSize / Columns * PitchY ||
        x % PitchX >= FaceW + 2 || y % PitchY >= FaceH + 2) return -1;
    int index = focus / PageSize * PageSize + y / PitchY * Columns + x / PitchX;
    return index < count ? index : -1;
}

static int page_move(int direction)
{
    int page = focus / PageSize + direction;
    if (page < 0 || page * PageSize >= count) return focus;
    int target = page * PageSize + focus % PageSize;
    return target < count ? target : count - 1;
}

void HookAimGridOpen(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (!stock_faces) stock_faces = HostModsInstalledPixels("FACES.PCX", &stock_w, &stock_h, stock_palette);
    if (!have_stamps) have_stamps = HostLoadMenuTexture("aim-grid-stamps.png", stamps, 61, 24, 1, stock_palette);
    load_art();
    control_down = 0;
    collect_profiles(G8(GL(loc_22A044)));
    return_x = GS32(GL(loc_229D00));
    return_y = GS32(GL(loc_229D04));
    last_x = return_x;
    last_y = return_y;
    mouse_selection = 0;
    highlighted = 1;
    last_buttons = G8(GL(loc_229CF4));
    HostListScreenSeen();
    (void)HostListWheelTake();
    call_native(GL(loc_67BF0));
    memcpy(background, guest_ptr(G32(GL(loc_95678))), sizeof background);
    redraw();
    opened = 1;
    call_native(GL(loc_673AC));
}

void HookAimGridPoll(HookRegs *r)
{
    r->eax = 0;
    if (!opened) { r->eax = 1; return; }
    int x = GS32(GL(loc_229D00)), y = GS32(GL(loc_229D04));
    int buttons = G8(GL(loc_229CF4));
    int pressed = buttons & ~last_buttons & 3;
    if (control_down && !(buttons & 1)) {
        control_down = 0;
        call_native(GL(loc_5C900));
    }
    int hit = hovered(x, y), target = focus;
    int mark = highlighted, warp = 0;
    if (x != last_x || y != last_y) {
        mark = hit >= 0;
        if (mark) target = hit;
    }
    last_x = x;
    last_y = y;
    last_buttons = buttons;
    HostListScreenSeen();
    int wheel = HostListWheelTake();
    if (wheel) {
        target = page_move(wheel > 0 ? -1 : 1);
        if (target != focus && hit >= 0) warp = mark = 1;
    }
    if ((pressed & 1) && y >= ButtonY && y < ButtonY + ArrowH) {
        int button = sort_button_at(x, y);
        if (button >= 0) {
            control_down = 1;
            call_native(GL(loc_5C8A0));
            enum Sort next = (enum Sort)button;
            reverse_sort = next == sort_order ? !reverse_sort : 0;
            sort_order = next;
            collect_profiles(-1);
            highlighted = 0;
            call_native(GL(loc_67BF0));
            redraw();
            call_native(GL(loc_673AC));
            return;
        }
        if (x >= PrevX && x < PrevX + ArrowW) target = page_move(-1);
        else if (x >= NextX && x < NextX + ArrowW) target = page_move(1);
        else return;
        if (target != focus) {
            int next = target > focus;
            call_native(GL(loc_5C8A0));
            call_native(GL(loc_67BF0));
            draw_page_arrow(guest_ptr(G32(GL(loc_95678))), next, 1, 1);
            call_native(GL(loc_673AC));
            call_native(GL(loc_6742C));
            do call_native(GL(loc_6782C)); while (G8(GL(loc_229CF4)) & 1);
            call_native(GL(loc_67444));
            call_native(GL(loc_5C900));
            last_buttons = G8(GL(loc_229CF4));
        }
    } else if (pressed && hit >= 0) {
        mouse_selection = 1;
        r->eax = 2u + ids[hit];
        return;
    }
    if (call_native(GL(loc_5616C)) & 0xffffu) {
        unsigned key = call_native(GL(loc_560F4)) & 255u;
        if (!key) {
            int old_target = target;
            switch (call_native(GL(loc_560F4)) & 255u) {
            case 75: if (mark && target > 0) --target; break;
            case 77: if (mark && target + 1 < count) ++target; break;
            case 72: if (mark && target >= Columns) target -= Columns; break;
            case 80: if (mark && target + Columns < count) target += Columns; break;
            case 73: target = page_move(-1); break;
            case 81: target = page_move(1); break;
            }
            if (old_target != target) warp = mark = 1;
        } else if (key == 27) { r->eax = 1; return; }
        else if (count && (key == 13 || key == ' ')) { r->eax = mark ? 2u + ids[target] : 1; return; }
    }
    if (!count) return;
    if (target < 0) target = 0;
    if (target >= count) target = count - 1;
    if (target != focus || mark != highlighted) {
        focus = target;
        highlighted = mark;
        call_native(GL(loc_67BF0));
        if (warp) point_at_focus();
        redraw();
        call_native(GL(loc_673AC));
    }
}

void HookAimGridClose(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (!opened) return;
    HostDetailedPortraitGalleryReset(0);
    if (control_down) {
        control_down = 0;
        call_native(GL(loc_5C900));
    }
    call_native(GL(loc_67BF0));
    memcpy(guest_ptr(G32(GL(loc_95678))), background, sizeof background);
    opened = 0;
    if (!mouse_selection) move_pointer(return_x, return_y);
    call_native(GL(loc_673AC));
}
