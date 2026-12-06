/* The expanded personnel panels borrow their wood/blue textures and fonts from the
 * native screens. Only the roster area is redrawn; the original footers and detail
 * screens are still drawn by the game. */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "host-expanded-roster.h"
#include "host-hook.h"
#include "host-platform.h"
#include "host-text.h"

GUEST_LABEL(loc_93E60);   /* back buffer */
GUEST_LABEL(loc_95678);   /* displayed frame */
GUEST_LABEL(loc_93428);   /* small portrait caches */
GUEST_LABEL(loc_229D00);  /* pointer */
GUEST_LABEL(loc_229D04);
GUEST_LABEL(loc_229CF4);  /* pointer buttons */
GUEST_LABEL(loc_229C38);  /* selected inventory actor */
GUEST_LABEL(loc_229C20);  /* last occupied field actor */
GUEST_LABEL(loc_9662A);   /* assignment names */
GUEST_LABEL(loc_358D0);   /* native text */
GUEST_LABEL(loc_47504);   /* one native assignment-screen statistic */
unsigned char *HostModsInstalledEntry(const char *name, size_t *size);
GUEST_LABEL(loc_47144);   /* health bar */
GUEST_LABEL(loc_47700);   /* work progress */
GUEST_LABEL(loc_469F0);   /* indexed interface sprite */
GUEST_LABEL(loc_5C8A0);   /* button down sound */
GUEST_LABEL(loc_5C900);   /* button up sound */
GUEST_LABEL(loc_67BF0);   /* hide pointer before changing the frame */
GUEST_LABEL(loc_673AC);   /* restore pointer */
GUEST_LABEL(loc_6742C);   /* save the button's pointer position */
GUEST_LABEL(loc_67444);   /* restore the button's pointer position */
GUEST_LABEL(loc_6782C);   /* poll pointer while held */
GUEST_LABEL(loc_67C68);   /* wait for right-click release */
GUEST_LABEL(loc_46BF4);   /* copy the full back buffer */
GUEST_LABEL(loc_E8CC0);   /* face shade table */
void HostDetailedPortraitRemember(uint32_t soldier, const unsigned char *frame, int x, int y, uint32_t shade);
void HostListScreenSeen(void);
int HostListWheelTake(void);

enum {
    Width = 320, Upper = 146, PortraitWidth = 28, PortraitHeight = 25,
    PageSize = 8, MaxRecords = RosterTotalSlots, StatCount = 10
};
enum { GearPanel, ReportPanel, Panels };

typedef struct RosterPanel {
    int first;
    unsigned count;
    unsigned actor[MaxRecords];
    uint32_t merc[MaxRecords];
    unsigned char art[Width * Upper];
} RosterPanel;

static RosterPanel panels[Panels];

int guest_gear_strip_active;
uint32_t guest_gear_visible[PageSize];
static int report_paid;
int guest_roster_assignment_y;
static int report_stat_visible;

static void native_call(uint32_t function)
{
    HookRegs call = { 0 };
    call.eflags = 0x202;
    host_guest_call(&call, function, 0, NULL);
}

static void label(unsigned char *frame, int x, int y, const char *value,
                  unsigned color, unsigned shadow, int centered, unsigned font)
{
    HookRegs call = { 0 };
    const uint32_t args[] = { y, centered, color, shadow, font, 300 };
    call.eax = guest_addr(value);
    call.edx = guest_addr(frame);
    call.ebx = Width;
    call.ecx = x;
    call.eflags = 0x202;
    host_guest_call(&call, GL(loc_358D0), 6, args);
}

static void refresh_roster(RosterPanel *panel)
{
    panel->count = 0;
    unsigned capacity = HostRosterCapacity();
    for (unsigned index = 0; index < capacity && index < MaxRecords; ++index) {
        uint32_t merc = HostRosterRecord(index);
        if (!merc || !G8(merc + 0x182) || G8(merc + 0x19d)) continue;
        panel->actor[panel->count] = HostRosterActorSlot(index);
        panel->merc[panel->count++] = merc;
    }
}

static int member_index(const RosterPanel *panel, unsigned actor)
{
    for (unsigned i = 0; i < panel->count; ++i)
        if (panel->actor[i] == actor) return (int)i;
    return -1;
}

static void draw_portrait(unsigned char *frame, uint32_t merc, unsigned actor, int x, int y, int gear)
{
    uint32_t portrait = G32(GL(loc_93428) + 4 * actor);
    unsigned assignment = G8(merc + 0x17e);
    uint32_t shade = gear && assignment ? G32(GL(loc_E8CC0)) : 0;
    if (portrait) {
        const unsigned char *face = guest_ptr(portrait + 0x42);
        for (int row = 0; row < PortraitHeight; ++row)
            memcpy(frame + (y + row) * Width + x + 2, face + row * 32, PortraitWidth);
        HostDetailedPortraitRemember(merc, frame, x + 2, y, shade);
    }
    if (shade) {
        const unsigned char *table = guest_ptr(shade);
        for (int row = 0; row < PortraitHeight; ++row)
            for (int col = 0; col < PortraitWidth; ++col) {
                unsigned char *dest = frame + (y + row) * Width + x + 2 + col;
                *dest = table[*dest];
            }
    }
    HookRegs bar = { 0 };
    const uint32_t bar_args[] = { 0 };
    bar.eax = merc;
    bar.ebx = y;
    bar.ecx = 1;
    bar.edx = x + 33;
    bar.eflags = 0x202;
    host_guest_call(&bar, GL(loc_47144), 1, bar_args);
    if (gear && assignment >= 2 && assignment <= 5) {
        HookRegs work = { 0 };
        work.eax = merc;
        work.edx = x;
        work.ebx = (uint32_t)(y + 18);
        work.eflags = 0x202;
        host_guest_call(&work, GL(loc_47700), 0, NULL);
    }
    unsigned profile = G8(merc + 0x179);
    if (!gear && report_paid && (profile < 60 || (profile >= 67 && profile < 99))) {
        HookRegs stamp = { 0 };
        const uint32_t stamp_args[] = { (uint32_t)y };
        stamp.eax = 0x67;
        stamp.ebx = Width;
        stamp.ecx = x + 2;
        stamp.edx = guest_addr(frame);
        stamp.eflags = 0x202;
        host_guest_call(&stamp, GL(loc_469F0), 1, stamp_args);
    }
}

static void show_panel(void)
{
    native_call(GL(loc_67BF0));
    memcpy(guest_ptr(G32(GL(loc_95678))), guest_ptr(G32(GL(loc_93E60))), Width * Upper);
    native_call(GL(loc_673AC));
}

void HookExpandedGearReset(HookRegs *r)
{
    (void)r;
    guest_gear_strip_active = HostRosterHasReserves();
    panels[GearPanel].first = 0;
}

void HookExpandedPanelsFaces(HookRegs *r)
{
    if (HostRosterHasReserves()) HostRosterEnsureFaces(r);
}

void HookExpandedReportReset(HookRegs *r)
{
    (void)r;
    panels[ReportPanel].first = 0;
    report_paid = 0;
}

enum { GearPitch = 37, ArrowWidth = 11, ArrowHeight = 29, ArrowY = 17 };
static const int arrow_x[] = { 1, 307 };

static unsigned char strip_art[2][Width * Upper], strip_down[2][2][ArrowWidth * ArrowHeight];

static int load_strip_art(int report)
{
    static int loaded[2];
    if (loaded[report]) return loaded[report] > 0;
    unsigned char palette[768];
    /* The PNG uses the panel's source colors. JA applies the active display
     * palette to those indices when it presents the frame. */
    size_t size = 0;
    unsigned char *original = HostModsInstalledEntry(report ? "BASSMAP.PCC" : "ASSMAP.PCC", &size);
    if (!original || size < 769 || original[size - 769] != 12) {
        free(original);
        return 0;
    }
    memcpy(palette, original + size - sizeof palette, sizeof palette);
    free(original);
    loaded[report] = HostLoadMenuTexture(report ? "assign2_blue.png" : "assign2.png", strip_art[report], Width, Upper, 0, palette) &&
             HostLoadMenuTexture(report ? "assign2_b1_blue.png" : "assign2_b1.png", strip_down[report][0], ArrowWidth, ArrowHeight, 0, palette) &&
             HostLoadMenuTexture(report ? "assign2_b2_blue.png" : "assign2_b2.png", strip_down[report][1], ArrowWidth, ArrowHeight, 0, palette) ? 1 : -1;
    return loaded[report] > 0;
}
static int gear_limit(const RosterPanel *panel)
{
    return panel->count > PageSize ? (int)panel->count - PageSize : 0;
}

static void draw_strip(RosterPanel *panel)
{
    unsigned char *frame = guest_ptr(G32(GL(loc_93E60)));
    memcpy(frame, panel->art, sizeof panel->art);
    int gear = panel == &panels[GearPanel];
    if (gear) memset(guest_gear_visible, 0, sizeof guest_gear_visible);
    for (unsigned col = 0; col < PageSize && panel->first + col < panel->count; ++col) {
        unsigned index = panel->first + col;
        uint32_t merc = panel->merc[index];
        unsigned assignment = G8(merc + 0x17e);
        if (gear) guest_gear_visible[col] = merc;
        int x = col * GearPitch;
        draw_portrait(frame, merc, panel->actor[index], x + 11, 20, gear);
        label(frame, x + 29, 9, guest_ptr(GL(loc_9662A) + 8 * (assignment <= 7 ? assignment : 0)), 181, 8, 1, 0);
        label(frame, x + 28, 48, guest_ptr(merc + 0x16e), 14, 5, 1, 0);
        /* JA positions its stat digits by actor slot. Give the renderer the
         * visible column without changing the campaign's soldier record. */
        static unsigned char display_record[0x200];
        memcpy(display_record, guest_ptr(merc), sizeof display_record);
        display_record[0x17a] = (unsigned char)col;
        for (unsigned stat = 0; stat < StatCount; ++stat) {
            HookRegs call = { 0 };
            call.eax = stat;
            call.edx = guest_addr(display_record);
            call.eflags = 0x202;
            host_guest_call(&call, GL(loc_47504), 0, NULL);
        }
    }
}
void HookExpandedGearPaint(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, !HostRosterHasReserves());
    if (!HostRosterHasReserves()) return;
    RosterPanel *panel = &panels[GearPanel];
    refresh_roster(panel);
    if (panels[GearPanel].first > gear_limit(panel)) panels[GearPanel].first = gear_limit(panel);
    unsigned char *frame = guest_ptr(G32(GL(loc_93E60)));
    memcpy(panel->art, panel->count > PageSize && load_strip_art(0) ? strip_art[0] : frame, sizeof panel->art);
    /* The native localized panel supplies the printed stat abbreviations. */
    memcpy(panel->art + 57 * Width, frame + 57 * Width, 80 * Width);
    draw_strip(panel);
    G32(GL(loc_229C38)) = 99;
    unsigned last_field = 0;
    for (unsigned index = 0; index < panel->count && panel->actor[index] < RosterFieldSlots; ++index)
        last_field = panel->actor[index];
    G32(GL(loc_229C20)) = last_field;
}

void HookExpandedReportPaint(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, !HostRosterHasReserves());
    if (!HostRosterHasReserves()) return;
    RosterPanel *panel = &panels[ReportPanel];
    refresh_roster(panel);
    if (panel->first > gear_limit(panel)) panel->first = gear_limit(panel);
    unsigned char *frame = guest_ptr(G32(GL(loc_93E60)));
    memcpy(panel->art, panel->count > PageSize && load_strip_art(1) ? strip_art[1] : frame, sizeof panel->art);
    draw_strip(panel);
}

void HookExpandedReportPaid(HookRegs *r)
{
    (void)r;
    if (!HostRosterHasReserves()) return;
    report_paid = 1;
    draw_strip(&panels[ReportPanel]);
    native_call(GL(loc_67BF0));
    native_call(GL(loc_46BF4));
    native_call(GL(loc_673AC));
}

/* Native day-end dialogue restores a fixed rectangle saved before its speaker
 * was revealed. Repaint the upper panel once the complete sequence has ended. */
void HookExpandedReportSettled(HookRegs *r)
{
    (void)r;
    if (!HostRosterHasReserves()) return;
    RosterPanel *panel = &panels[ReportPanel];
    refresh_roster(panel);
    draw_strip(panel);
    show_panel();
}

int HostRosterReportHit(void)
{
    RosterPanel *panel = &panels[ReportPanel];
    int x = GS32(GL(loc_229D00)) - 13, y = GS32(GL(loc_229D04));
    if (x < 0 || y < 20 || y >= 20 + PortraitHeight || x % GearPitch >= PortraitWidth) return -1;
    int col = x / GearPitch, member = panel->first + col;
    return col < PageSize && member < (int)panel->count ? (int)panel->actor[member] : -1;
}

int HostRosterReportShowActor(unsigned actor, int *x, int *y)
{
    RosterPanel *panel = &panels[ReportPanel];
    refresh_roster(panel);
    int member = member_index(panel, actor);
    if (member < 0) return 0;
    int old = panel->first;
    if (member < old) panel->first = member;
    else if (member >= old + PageSize) panel->first = member - PageSize + 1;
    if (old != panel->first) {
        draw_strip(panel);
        show_panel();
    }
    if (x) *x = 13 + (member - panel->first) * GearPitch;
    if (y) *y = 20;
    return 1;
}
/* The native assignment and equipment paths consume the selected actor's original locals. */
static void set_gear_click_target(HookRegs *r, const RosterPanel *panel, unsigned member, int x)
{
    G32(HOOK_ESP(r) + 0x88) = panel->actor[member];
    G32(HOOK_ESP(r) + 0x90) = panel->merc[member];
    G32(HOOK_ESP(r) + 0x98) = (uint32_t)x;
    r->esi = (uint32_t)x;
}

static int press_strip_arrow(RosterPanel *panel, int x, int y)
{
    for (int side = 0; side < 2; ++side) {
        int left = arrow_x[side];
        if (x < left || x >= left + ArrowWidth || y < ArrowY || y >= ArrowY + ArrowHeight) continue;
        int next = panel->first + (side ? 1 : -1);
        if (next < 0 || next > gear_limit(panel)) return 1;
        native_call(GL(loc_5C8A0));
        native_call(GL(loc_67BF0));
        unsigned char *front = guest_ptr(G32(GL(loc_95678)));
        for (int row = 0; row < ArrowHeight; ++row)
            memcpy(front + (ArrowY + row) * Width + left, strip_down[panel == &panels[ReportPanel]][side] + row * ArrowWidth, ArrowWidth);
        native_call(GL(loc_673AC));
        native_call(GL(loc_6742C));
        do native_call(GL(loc_6782C)); while (G8(GL(loc_229CF4)) & 1);
        native_call(GL(loc_67444));
        native_call(GL(loc_5C900));
        panel->first = next;
        draw_strip(panel);
        show_panel();
        return 1;
    }
    return 0;
}

void HookExpandedGearClick(HookRegs *r)
{
    guest_roster_assignment_y = 0;
    r->eax = 0;
    if (!HostRosterHasReserves()) return;
    r->eax = 1;
    RosterPanel *panel = &panels[GearPanel];
    int x = GS32(GL(loc_229D00)), y = GS32(GL(loc_229D04));
    if (press_strip_arrow(panel, x, y)) return;
    if (x < 11) return;
    unsigned col = (unsigned)(x - 11) / GearPitch, index = panels[GearPanel].first + col;
    if (col >= PageSize || index >= panel->count) return;
    int left = 11 + GearPitch * col;
    int assignment = y >= 7 && y <= 15 && x <= left + 36;
    if (!assignment && !(y >= 20 && y <= 46 && x <= left + 30)) return;
    set_gear_click_target(r, panel, index, left);
    r->eax = assignment ? 2 : 3;
}

void HookExpandedGearRightClick(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, 1);
    if (G32(GL(loc_229C38)) != 99 || !HostRosterHasReserves()) return;
    int x = GS32(GL(loc_229D00)), y = GS32(GL(loc_229D04));
    if (x < 13 || y < 20 || y >= 45) return;
    unsigned col = (unsigned)(x - 13) / GearPitch, index = panels[GearPanel].first + col;
    RosterPanel *panel = &panels[GearPanel];
    if (col >= PageSize || index >= panel->count || (x - 13) % GearPitch >= PortraitWidth) return;
    native_call(GL(loc_67C68));
    set_gear_click_target(r, panel, index, 11 + GearPitch * col);
    r->eax = 1;
    hook_set_flag(r, HOOK_ZF, 0);
}

static void scroll_strip(RosterPanel *panel, int step)
{
    int next = panel->first + step;
    if (next < 0) next = 0;
    if (next > gear_limit(panel)) next = gear_limit(panel);
    if (next != panel->first) {
        panel->first = next;
        draw_strip(panel);
        show_panel();
    }
}

int HostRosterGearWheel(void)
{
    if (G32(GL(loc_229C38)) != 99 || !HostRosterHasReserves()) return 0;
    HostListScreenSeen();
    scroll_strip(&panels[GearPanel], -HostListWheelTake());
    return 1;
}
/* Extended keys enter the same previous/next paths as the gear arrows. */
void HookPrepArrow(HookRegs *r)
{
    unsigned scan = r->eax & 255u;
    int open = G32(GL(loc_229C38)) != 0x63;
    int previous = scan == 0x4bu, next = scan == 0x4du;
    if (!open && (previous || next) && HostRosterHasReserves())
        scroll_strip(&panels[GearPanel], next ? 1 : -1);
    if (open && (previous || next)) {
        G32(HOOK_ESP(r) + 0x88) = 0xe; /* exit the button loop after refreshing the new merc */
        r->ecx = 0;
    }
    hook_set_flag(r, HOOK_ZF, open && previous);
    hook_set_flag(r, HOOK_CF, open && next);
}

static void gear_cycle(HookRegs *r, int next)
{
    hook_set_flag(r, HOOK_ZF, 0);
    RosterPanel *panel = &panels[GearPanel];
    refresh_roster(panel);
    r->ebx = GL(loc_229C38);
    if (!panel->count) return;
    int index = member_index(panel, G32(GL(loc_229C38)));
    int direction = next ? 1 : (int)panel->count - 1;
    int candidate = index < 0 ? (next ? (int)panel->count - 1 : 0) : index;
    for (unsigned step = 0; step < panel->count; ++step) {
        candidate = (candidate + direction) % (int)panel->count;
        if (GS8(panel->merc[candidate] + 0x183) <= 0) continue;
        G32(GL(loc_229C38)) = panel->actor[candidate];

        if (candidate < panels[GearPanel].first) panels[GearPanel].first = candidate;
        else if (candidate >= panels[GearPanel].first + PageSize) panels[GearPanel].first = candidate - PageSize + 1;
        return;
    }
}

void HookExpandedGearCyclePrev(HookRegs *r) { gear_cycle(r, 0); }
void HookExpandedGearCycleNext(HookRegs *r) { gear_cycle(r, 1); }

int HostRosterReportScroll(void)
{
    RosterPanel *panel = &panels[ReportPanel];
    HostListScreenSeen();
    scroll_strip(panel, -HostListWheelTake());
    return (G8(GL(loc_229CF4)) & 1) &&
           press_strip_arrow(panel, GS32(GL(loc_229D00)), GS32(GL(loc_229D04)));
}

void HookReportStripArrow(HookRegs *r)
{
    if (!HostRosterHasReserves() || G8(HOOK_ESP(r) + 0x8c) != 1) return;
    unsigned scan = r->eax & 255;
    if (scan == 0x4b || scan == 0x4d)
        scroll_strip(&panels[ReportPanel], scan == 0x4d ? 1 : -1);
}

/* Both portrait buttons reach the report's native dismissal confirmation. */
void HookExpandedReportClick(HookRegs *r)
{
    r->eax = 0;
    if (!HostRosterHasReserves()) return;
    r->eax = 1;
    if (HostRosterReportScroll() || !(G8(GL(loc_229CF4)) & 3)) return;
    int actor = HostRosterReportHit();
    if (actor < 0) return;
    RosterPanel *panel = &panels[ReportPanel];
    int member = member_index(panel, actor);
    r->esi = panel->merc[member];
    G32(HOOK_ESP(r) + 0x84) = 11 + (member - panel->first) * GearPitch;
    r->edi = 0x133 - 0x25; /* finish the native loop after this selected card */
    r->eax = 2;
}

void HookExpandedReportCheckMerc(HookRegs *r)
{
    if (HostRosterHasReserves()) HostRosterReportShowActor(G8(r->edi + 0x17a), NULL, NULL);
}

/* The native animation reads the real actor's stats and writes them at
 * x = 27 + 37 * column. Only its drawing coordinate needs translating. */
void HookReportStatColumn(HookRegs *r)
{
    if (!HostRosterHasReserves()) return;
    int x;
    report_stat_visible = HostRosterReportShowActor(r->edx, &x, NULL);
    r->edx = report_stat_visible ? (unsigned)(x - 13) / GearPitch : 0;
}

void HookExpandedReportAnimationFrame(HookRegs *r)
{
    hook_set_flag(r, HOOK_ZF, !HostRosterHasReserves() || report_stat_visible);
}

void HookExpandedReportHealth(HookRegs *r)
{
    int draw = 1;
    if (HostRosterHasReserves()) {
        int x;
        draw = HostRosterReportShowActor(G8(r->eax + 0x17a), &x, NULL);
        if (draw) r->edx = x + 31;
    }
    hook_set_flag(r, HOOK_ZF, draw);
}
