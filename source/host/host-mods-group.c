#include <stdio.h>
/* Host part of patch-group.ps1 (multi-selection on the tactical screen).
 *
 * Entry point: HostGroupMouse(event), called by host.c's queue_mouse for every mouse event it
 * is given (event bits as there: 1 move, 2 left down, 4 left up, 8 right down, ...). It keeps
 *   guest_group_rctrl  1 while the right Ctrl key is down at the time of the latest mouse event
 *                      (a right-Ctrl + portrait click adds or removes a merc in the game);
 *   guest_group_downs  number of left-button presses so far (the game toggles a merc only once
 *                      per press although it sees the held button on every pass).
 *
 * Test aid: JA_GROUP_TEST_RCTRL="3,5" treats the 3rd and 5th left-button press of the run (and
 * the events up to the next press) as made with right Ctrl held, for scripted runs whose posted
 * mouse messages cannot carry the key state. JA_GROUP_TEST_TURNS=1: the selection also in
 * turn-based combat (group_allowed), for runs on the combat save.
 *
 * Second entry point (patch-group3.ps1): HostGroupKey(vk, repeat), called by host.c for every
 * WM_KEYDOWN before the key is queued. For each new press of F1..F8 (not a key repeat) it sets
 *   guest_group_fkeys      number of such presses so far (the game acts once per number, so the
 *                          second key of quickSelect and key repeats change nothing);
 *   guest_group_fkey_ctrl  1 when the LEFT Ctrl key is down (Ctrl + F1..F8 adds or removes merc
 *                          1..8 in the game).
 * Test aid: JA_GROUP_TEST_FCTRL="1,3" treats the 1st and 3rd press of F1..F8 of the run as made
 * with left Ctrl held (posted key messages do not set the key state).
 */
#include <stdlib.h>
#include <string.h>
#include "host-platform.h"
#include "host-sneak.h"
#include "host-hook-flags.h"

volatile unsigned char guest_group_rctrl;
uint32_t guest_group_route_soldier;
uint16_t guest_group_route_goal;
uint32_t guest_group_route_walkers;
unsigned char guest_group_cancelled;
volatile unsigned int guest_group_downs;

static int test_read;
static unsigned int test_presses[32];
static unsigned int test_count;
static unsigned char test_held;

static void read_test_list(void)
{
    const char *list = getenv("JA_GROUP_TEST_RCTRL");
    test_read = 1;
    while (list && *list && test_count < 32) {
        char *end;
        unsigned long value = strtoul(list, &end, 10);
        if (end == list) { ++list; continue; }
        test_presses[test_count++] = (unsigned int)value;
        list = end;
    }
}

void HostGroupMouse(unsigned int event)
{
    if (!test_read) read_test_list();
    if (event & 2) {
        ++guest_group_downs;
        test_held = 0;
        for (unsigned int i = 0; i < test_count; ++i)
            if (test_presses[i] == guest_group_downs) test_held = 1;
    }
    /* The LEFT Ctrl key (the user corrected the first request, which said right). The variable keeps its old name. */
    guest_group_rctrl = (unsigned char)(HostKeyLeftCtrl() || test_held);
}

volatile unsigned char guest_group_fkey_ctrl;
volatile unsigned int guest_group_fkeys;

static unsigned int group_solo_fkey;
static int test_fkeys_read;
static unsigned int test_fkeys[32];
static unsigned int test_fkey_count;

void HostGroupKey(unsigned int vk, int repeat, int left_ctrl)
{
    if (vk < 0x70 || vk > 0x77 || repeat) return;   /* VK_F1 .. VK_F8 */
    if (!test_fkeys_read) {
        const char *list = getenv("JA_GROUP_TEST_FCTRL");
        test_fkeys_read = 1;
        while (list && *list && test_fkey_count < 32) {
            char *end;
            unsigned long value = strtoul(list, &end, 10);
            if (end == list) { ++list; continue; }
            test_fkeys[test_fkey_count++] = (unsigned int)value;
            list = end;
        }
    }
    unsigned int press = guest_group_fkeys + 1;
    unsigned char held = (unsigned char)(left_ctrl != 0);
    for (unsigned int i = 0; i < test_fkey_count; ++i)
        if (test_fkeys[i] == press) held = 1;
    guest_group_fkey_ctrl = held;
    guest_group_fkeys = press;
}

/* ---- the game's side: the hooks (patch-group.ps1) ----------------------------------------------
 *
 * Translated from the assembly of patch-group.ps1 .. patch-group4.ps1 (their description is in the
 * header of patch-group.ps1). Data: group_mask = selected slots 0-7, group_leader = loc_284F11
 * when it was made; the selection is valid only while loc_284F11 is still that merc and loc_92DCB
 * is 0. A decision goes back in ZF to the jump after the hook line. The game routines run through
 * host_guest_call with the registers the assembly gave them.
 *
 * The native path preview belongs to the leader. Each selected merc gets an
 * individual walking order when the click is committed. */

GUEST_LABEL(loc_92DCB);    /* turn-based combat */
GUEST_LABEL(loc_92DCC);    /* the tactical screen is up (the player's phase) */
GUEST_LABEL(loc_92DDF);    /* view: 0 none, 1 map with portraits at the side, ... */
GUEST_LABEL(loc_92DE0);    /* ALL-MOVE (both buttons) */
GUEST_LABEL(loc_284F11);   /* the merc who gets the orders */
GUEST_LABEL(loc_284F0E);   /* the merc with the yellow portrait frame */
GUEST_LABEL(loc_284F20);
extern unsigned int host_move_click_shift;
GUEST_LABEL(loc_100958);   /* soldier record address per slot (dword) */
GUEST_LABEL(loc_229CB8);   /* map area in the frame: left, top, right, bottom */
GUEST_LABEL(loc_229CC4);
GUEST_LABEL(loc_229CD8);
GUEST_LABEL(loc_229CDC);
GUEST_LABEL(loc_229CF8);   /* view origin x, y */
GUEST_LABEL(loc_229CFC);
GUEST_LABEL(loc_229CF4);   /* mouse buttons */
GUEST_LABEL(loc_229D00);   /* pointer x, y (frame) */
GUEST_LABEL(loc_229D04);
GUEST_LABEL(loc_229D2C);   /* the pointer's tile */
GUEST_LABEL(loc_95678);    /* the frame (320 bytes per row) */
GUEST_LABEL(loc_9A0EB);    /* "Can't move there!" */
GUEST_LABEL(loc_299B8);    /* play a merc line */
GUEST_LABEL(loc_903AC);    /* tactical dialogue file pattern */
GUEST_LABEL(loc_32EB8);    /* draw a portrait as after an order */
GUEST_LABEL(loc_3341C);    /* portrait frame in a colour */
GUEST_LABEL(loc_33204);    /* portrait to the screen */
GUEST_LABEL(loc_1148C);    /* select merc */
GUEST_LABEL(loc_30FA0);    /* can the merc leave the sector that way */
GUEST_LABEL(loc_176C8);    /* redraw */
GUEST_LABEL(loc_72578);    /* a tile the merc can stand on */
GUEST_LABEL(loc_1C608);    /* move order */
GUEST_LABEL(loc_27D24);    /* show a message */
GUEST_LABEL(loc_678E8);    /* poll mouse input and update the cursor */
/* zoom_unscale (patch-zoomfar.ps1: frame position -> map position at the zoom level), exported by
 * patch-group.ps1 as group_zoom_unscale */
extern unsigned char group_zoom_unscale[];

#define GROUP_COLOUR 0xffu
#define GROUP_SOLDIER(slot) G32(GL(loc_100958) + (uint32_t)(slot) * 4u)

static uint8_t group_mask, group_leader = 0x40, group_band, group_flag;
static int32_t group_x0, group_y0, group_x1, group_y1;   /* band: press and pointer (frame) */
static int32_t group_l, group_t, group_r, group_b;       /* band rectangle, sorted, inside the map area */
static uint32_t group_last_down = 0xffffffffu, group_last_fkey = 0xffffffffu;
static int group_formation, group_prepared;
static uint32_t group_dest[8];

static struct {
    uint32_t order;
    uint16_t destination;
    uint8_t arrival_attempted;
    uint8_t dry_crossing;
    uint8_t formation;
    uint8_t blocked_spoken;
    uint8_t follower;
} group_moves[8];
static uint32_t group_move_order;
static int group_order_spoke;
static uint32_t group_bridge_pending;
static unsigned group_bridge_remaining;
static uint8_t group_pending_dry, group_accept_dry_approach;
static unsigned group_bridge_orders;
uint32_t guest_group_bridge_walkers;
uint8_t guest_group_dry_arrival_probe;

void HostGroupResetMoves(void)
{
    memset(group_moves, 0, sizeof group_moves);
    group_bridge_pending = 0;
    group_bridge_remaining = 0;
    group_bridge_orders = 0;
    guest_group_route_soldier = guest_group_route_walkers = 0;
    group_prepared = 0;
}

/* A move can outlast the selection. Protect partners in the same order while the
 * mover still has its assigned destination, including when the blocker pauses. */
int HostGroupMovePartners(unsigned mover, unsigned blocker, uint16_t goal)
{
    return mover < 8 && blocker < 8 && group_moves[mover].order &&
           group_moves[mover].order == group_moves[blocker].order &&
           group_moves[mover].destination == goal;
}

/* Loading a campaign ends the previous group's selection. */
void HostGroupReset(void)
{
    group_mask = 0;
    group_band = 0;
    HostGroupResetMoves();
}

static void group_call(HookRegs *g, uint32_t routine)
{
    host_guest_call(g, routine, 0, NULL);
}

/* the selection may act: no turn-based combat (actions are free), the tactical screen is up, one
 * of our mercs leads */
static int group_allowed(void)
{
    /* Test aid: JA_GROUP_TEST_TURNS=1 lets the selection act in turn-based combat as well, for
     * scripted runs on the combat save (there is no test save of a sector in real time). */
    static int turns_too = -1;
    if (turns_too < 0) turns_too = getenv("JA_GROUP_TEST_TURNS") && atoi(getenv("JA_GROUP_TEST_TURNS")) > 0;
    return (turns_too || !G8(GL(loc_92DCB))) && G8(GL(loc_92DCC)) && G8(GL(loc_284F11)) < 8u;
}

/* the soldier can be selected: in the sector, conscious, not away */
static int group_eligible(uint32_t s)
{
    return G8(s + 0x182) && G8(s + 0x138) && !G8(s + 0x194) && GS8(s + 0x183) > 0;
}

static unsigned group_bits(uint32_t mask)
{
    unsigned n = 0;
    for (unsigned i = 0; i < 8; ++i) n += (mask >> i) & 1u;
    return n;
}

static unsigned group_lowest(uint32_t mask)
{
    unsigned i = 0;
    while (!((mask >> i) & 1u)) ++i;
    return i;
}

/* the slot belongs to a multi-selection that is in force */
int HostGroupMember(uint32_t slot)
{
    if (!group_mask || !group_allowed()) return 0;
    if (G8(GL(loc_284F11)) != group_leader) return 0;
    if (slot >= 8u) return 0;
    return (group_mask >> slot) & 1u;
}

uint32_t HostGroupSelectedSoldier(unsigned slot)
{
    if (!HostGroupMember(slot)) return 0;
    uint32_t soldier = GROUP_SOLDIER(slot);
    return soldier && group_eligible(soldier) ? soldier : 0;
}

GUEST_LABEL(loc_197D8);

static void group_stop_others(const HookRegs *r, unsigned int except)
{
    if (!HostGroupMember(except)) return;
    for (unsigned int slot = 0; slot < 8; ++slot) {
        if (slot == except || !HostGroupMember(slot)) continue;
        uint32_t soldier = GROUP_SOLDIER(slot);
        if (!group_eligible(soldier) || (G16(soldier + 0x12a) >= 3136 && G16(soldier + 0x120) >= 3136)) continue;
        HookRegs g = *r;
        g.eax = soldier;
        g.edx = 1;
        group_call(&g, GL(loc_197D8));
    }
}

void HostGroupStopForMine(const HookRegs *r, unsigned int spotter)
{
    group_stop_others(r, spotter);
}

/* Portraits of all mercs except loc_284F0E (whose frame the game keeps) drawn again as the game
 * does after an order (loc_32EB8), then the yellow frame for the selection (loc_3341C) and the
 * portrait to the screen (loc_33204); only where the portraits are at the side of the map. */
static void group_repaint(const HookRegs *r)
{
    if (G8(GL(loc_92DDF)) > 1u) return;
    HookRegs g = *r;
    for (uint32_t slot = 0; slot < 8u; ++slot) {
        uint32_t s = GROUP_SOLDIER(slot);
        if (!G8(s + 0x182) || !G8(s + 0x138) || G8(s + 0x17f) == 1u) continue;
        if ((slot & 0xffu) == G8(GL(loc_284F0E))) continue;
        g.ecx = slot;
        g.esi = s;
        g.eax = slot;
        g.edx = 1;
        group_call(&g, GL(loc_32EB8));
        if (!HostGroupMember(slot)) continue;
        g.ecx = slot;
        g.esi = s;
        g.eax = slot;
        g.edx = GROUP_COLOUR;
        group_call(&g, GL(loc_3341C));
        g.ecx = slot;
        g.esi = s;
        g.eax = slot;
        group_call(&g, GL(loc_33204));
    }
}

/* Ends the multi-selection. */
static void group_clear(const HookRegs *r)
{
    if (!group_mask) return;
    group_mask = 0;
    group_repaint(r);
}

/* The selection ends when combat starts or another merc leads; mercs who can no longer be
 * selected leave it. */
static void group_check(const HookRegs *r)
{
    uint32_t mask = group_mask;
    if (!mask) return;
    if (group_allowed() && G8(GL(loc_284F11)) == group_leader) {
        for (uint32_t slot = 0; slot < 8u; ++slot)
            if (((mask >> slot) & 1u) && !group_eligible(GROUP_SOLDIER(slot))) mask &= ~(1u << slot);
        if (group_bits(mask) < 2) mask = 0;
    } else {
        mask = 0;
    }
    if ((uint8_t)mask == group_mask) return;
    group_mask = (uint8_t)mask;
    group_repaint(r);
}

/* Selects the merc in slot `first` through the game (loc_1148C, edx = ebx = 1); returns whether
 * he leads now. */
static int group_make_leader(const HookRegs *r, unsigned first)
{
    HookRegs g = *r;
    g.eax = first;
    g.edx = 1;
    g.ebx = 1;
    group_call(&g, GL(loc_1148C));
    return (first & 0xffu) == G8(GL(loc_284F11));
}

/* The new selection (fewer than two: none) with the merc who leads now. */
static void group_store(const HookRegs *r, uint32_t mask)
{
    if (group_bits(mask) < 2) mask = 0;
    group_mask = (uint8_t)mask;
    group_leader = G8(GL(loc_284F11));
    group_repaint(r);
}

/* Right/left Ctrl + portrait click, Ctrl + F1..F8: merc `slot` joins or leaves the selection;
 * removing the leader makes the next merc leader. */
static void group_toggle(const HookRegs *r, uint32_t slot)
{
    if (slot >= 8u) return;
    uint32_t leader = G8(GL(loc_284F11));
    uint32_t mask = group_mask;
    if (!mask) mask |= 1u << leader;
    if (slot != leader) {
        if (!group_eligible(GROUP_SOLDIER(slot))) return;
        mask ^= 1u << slot;
        group_store(r, mask);
        return;
    }
    mask &= ~(1u << leader);
    if (!mask) return;
    unsigned first = group_lowest(mask);
    group_mask = 0;
    if (!group_make_leader(r, first)) mask = 0;
    group_store(r, mask);
}

/* the answer of a hook: ZF = 0 when group_flag is set (cmp byte [group_flag], 0) */
static void group_answer(HookRegs *r)
{
    hook_flags_cmp(r, group_flag, 0, 8);
}

/* Band rectangle from the press and the pointer, inside the map area of the frame. */
static void group_band_rect(void)
{
    int32_t a = group_x0, b = group_x1, t;
    if (a > b) { t = a; a = b; b = t; }
    if (a < GS32(GL(loc_229CB8))) a = GS32(GL(loc_229CB8));
    if (b > GS32(GL(loc_229CD8))) b = GS32(GL(loc_229CD8));
    group_l = a;
    group_r = b;
    a = group_y0;
    b = group_y1;
    if (a > b) { t = a; a = b; b = t; }
    if (a < GS32(GL(loc_229CC4))) a = GS32(GL(loc_229CC4));
    if (b > GS32(GL(loc_229CDC))) b = GS32(GL(loc_229CDC));
    group_t = a;
    group_b = b;
}

static int32_t group_abs(int32_t v)
{
    return v < 0 ? (int32_t)(0u - (uint32_t)v) : v;
}

GUEST_LABEL(loc_23B4C);    /* the sector overview's redraw (al = to the frame, dl = pointer shape) */
GUEST_LABEL(loc_284F1D);   /* the pointer shape (byte) */

/* The map redrawn with the band: the tactical redraw, or on the sector overview (view mode 0) its
 * own redraw, as loc_1CFEC does there. */
static void group_redraw(const HookRegs *r)
{
    HookRegs g = *r;
    g.eax = 1;
    if (G8(GL(loc_92DDF))) {
        group_call(&g, GL(loc_176C8));
        return;
    }
    g.edx = G8(GL(loc_284F1D));
    g.ebx = 0;
    g.ecx = 0;
    group_call(&g, GL(loc_23B4C));
}

static int group_update_band(const HookRegs *r)
{
    group_x1 = GS32(GL(loc_229D00));
    group_y1 = GS32(GL(loc_229D04));
    if (!group_band && group_abs((int32_t)((uint32_t)group_x1 - (uint32_t)group_x0)) < 4 &&
        group_abs((int32_t)((uint32_t)group_y1 - (uint32_t)group_y0)) < 4)
        return 0;
    group_band = 1;
    G32(GL(loc_229D2C)) = 0xc41;
    group_redraw(r);
    return 1;
}

/* In loc_1CFEC's loop while the button is held (loc_1D0DE: ebp = merc, si / di = press, [esp+4]
 * = ALL-MOVE, [esp+0xc] = leave-the-sector drag): ZF = 0 when the band is on (jnz loc_1D1D3: the
 * caller skips its own drag test, which patch-edge-travel.ps1 has taken out: no drag to travel). */
void HookGroupDrag(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t sp = HOOK_ESP(r);
    group_flag = 0;
    if (!group_allowed() || G8(sp + 0xc) || G8(sp + 4)) goto off;
    HookRegs g = *r;
    group_x0 = (int16_t)r->esi;
    group_y0 = (int16_t)r->edi;
    if (!G8(GL(loc_92DDF))) {
        /* the sector overview's loop keeps no press position (si / di follow the pointer): the
         * pointer at the first pass of this press */
        static uint32_t press_seen = 0xffffffffu;
        static int32_t press_x, press_y;
        if (press_seen != guest_group_downs) {
            press_seen = guest_group_downs;
            press_x = GS32(GL(loc_229D00));
            press_y = GS32(GL(loc_229D04));
        }
        group_x0 = press_x;
        group_y0 = press_y;
    }
    group_x1 = GS32(GL(loc_229D00));
    group_y1 = GS32(GL(loc_229D04));
    /* (the game's leave-the-sector drag had priority here; patch-edge-travel.ps1 replaced it with the
     * arrow at the map edge, so a drag is always the band) */
    group_flag = (uint8_t)group_update_band(r);
    group_answer(r);
    return;
off:
    group_band = 0;
    group_answer(r);
}

static void group_select_mask(const HookRegs *r, uint32_t mask)
{
    if (!mask) return;
    group_mask = 0;
    uint32_t leader = G8(GL(loc_284F11));
    if (leader >= 8u || !((mask >> leader) & 1u)) {
        if (!group_make_leader(r, group_lowest(mask))) mask = 0;
    }
    group_store(r, mask);
}

void HookGroupSelectAll(HookRegs *r)
{
    HOOK_COUNT();
    if (G8(GL(loc_92DCB)) || !G8(GL(loc_92DCC))) return;
    uint32_t mask = 0;
    for (unsigned slot = 0; slot < 8; ++slot) {
        uint32_t s = GROUP_SOLDIER(slot);
        if (s && group_eligible(s) && !G8(s + 0x17e) && GS8(s + 0x183) >= 15)
            mask |= 1u << slot;
    }
    group_select_mask(r, mask);
}

/* Selects every own merc whose figure centre lies in the band (pointer converted with
 * zoom_unscale, so at every zoom level). If the leader is not inside, the first merc inside
 * leads (loc_1148C). */
static void group_select_band(const HookRegs *r)
{
    group_band_rect();
    uint32_t mask = 0;
    if (!G8(GL(loc_92DDF))) {
        /* the sector overview (loc_23B4C): a soldier's dot at x / 4 and y * 10 / 47 map pixels from
         * the top left of the map area (48, 14); its middle about one pixel further */
        for (uint32_t slot = 0; slot < 8u; ++slot) {
            uint32_t s = GROUP_SOLDIER(slot);
            if (!group_eligible(s)) continue;
            int32_t x = 48 + GS16(s + 0x116) / 4 + 1, y = 14 + GS16(s + 0x118) * 10 / 47 + 1;
            if (x >= group_l - 1 && x <= group_r + 1 && y >= group_t - 1 && y <= group_b + 1) mask |= 1u << slot;
        }
        goto chosen;
    }
    HookRegs g = *r;
    g.eax = (uint32_t)group_l;
    g.edx = (uint32_t)group_t;
    group_call(&g, guest_addr(group_zoom_unscale));
    group_l = (int32_t)g.eax;
    group_t = (int32_t)g.edx;
    g.eax = (uint32_t)group_r;
    g.edx = (uint32_t)group_b;
    group_call(&g, guest_addr(group_zoom_unscale));
    group_r = (int32_t)g.eax;
    group_b = (int32_t)g.edx;
    for (uint32_t slot = 0; slot < 8u; ++slot) {
        uint32_t s = GROUP_SOLDIER(slot);
        if (!group_eligible(s)) continue;
        int32_t x = (int32_t)((uint32_t)(int32_t)GS16(s + 0x116) + 1u - G32(GL(loc_229CF8)) + G32(GL(loc_229CB8)));
        if (x < group_l || x > group_r) continue;
        int32_t y = (int32_t)((uint32_t)(int32_t)GS16(s + 0x118) - 2u - G32(GL(loc_229CFC)) + G32(GL(loc_229CC4)));
        if (y < group_t || y > group_b) continue;
        mask |= 1u << slot;
    }
chosen:
    group_select_mask(r, mask);
}

static int group_finish_band(const HookRegs *r)
{
    if (!group_band) return 0;
    group_band = 0;
    group_x1 = GS32(GL(loc_229D00));
    group_y1 = GS32(GL(loc_229D04));
    group_select_band(r);
    group_redraw(r);
    return 1;
}

/* In loc_1CFEC after the button was released: ZF = 0 when a band was drawn (jnz loc_1D2B3: no
 * order); selects the mercs inside it. */
void HookGroupRelease(HookRegs *r)
{
    HOOK_COUNT();

    group_flag = (uint8_t)group_finish_band(r);
    group_formation = !group_flag && host_move_click_shift;
    group_answer(r);
}

/* Follows the held left button (loc_678E8 every pass) with the band from the pointer at the
 * press; 1 when a band was drawn (its mercs are selected), 0 for a plain click. */
static int group_band_while_held(const HookRegs *r)
{
    group_x0 = GS32(GL(loc_229D00));
    group_y0 = GS32(GL(loc_229D04));
    HookRegs g = *r;
    while (G8(GL(loc_229CF4)) & 1u) {
        g.eax = 0;
        group_call(&g, GL(loc_678E8));
        group_update_band(r);
    }
    return group_finish_band(r);
}

/* The map click handler rejected this terrain before reaching the move-order loop. Poll for
 * a selection here and let the caller take the same no-order exit after the button is released. */
void HookGroupBlockedDrag(HookRegs *r)
{
    HOOK_COUNT();
    if (!G8(GL(loc_92DDF)) || !group_allowed()) return;
    group_band_while_held(r);
}

/* loc_1D9B8 for a press on a tile under the "no" pointer (0xb5: a wall, a tile nobody can
 * reach), where the game never enters loc_1CFEC: the band follows the held button here. ZF = 0
 * when a band was drawn (jnz loc_1ECFD: the game's own "no" click is left out), ZF = 1 for a
 * plain click (the game's way: pointer 0x94, loc_229D2C = the tile). eax is kept. */
void HookGroupNoPress(HookRegs *r)
{
    HOOK_COUNT();
    group_flag = 0;
    if (G8(GL(loc_92DDF)) && group_allowed() && (G8(GL(loc_229CF4)) & 1u))
        group_flag = (uint8_t)group_band_while_held(r);
    group_answer(r);
}

/* After the tactical redraw has put the map into the frame (group_overlay, after zoom_snapshot),
 * or the sector overview its picture (after loc_2446A): the band. Every register is kept. */
void HookGroupOverlay(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (!group_band) return;
    group_band_rect();
    if (group_l > group_r || group_t > group_b) return;
    uint32_t frame = G32(GL(loc_95678));
    int32_t rows[2] = { group_t, group_b }, columns[2] = { group_l, group_r };
    for (int i = 0; i < 2; ++i) {
        uint32_t at = (uint32_t)rows[i] * 0x140u + (uint32_t)group_l + frame;
        for (uint32_t n = (uint32_t)(group_r - group_l) + 1u; n; --n) G8(at++) = GROUP_COLOUR;
    }
    for (int i = 0; i < 2; ++i) {
        uint32_t at = (uint32_t)group_t * 0x140u + (uint32_t)columns[i] + frame;
        for (uint32_t n = (uint32_t)(group_b - group_t) + 1u; n; --n, at += 0x140u) G8(at) = GROUP_COLOUR;
    }
}

/* loc_333B8 for a portrait that is not loc_284F0E (edx = soldier): ZF = 1 (jz loc_333ED, the
 * game's own way) unless the merc belongs to the selection; then his yellow frame (loc_3341C,
 * colour 0xff) and ZF = 0 (the listing pops edx and returns; no flag is read there). eax = his
 * slot either way. */
void HookGroupFrame(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t slot = G8(r->edx + 0x17a);
    r->eax = slot;
    int member = HostGroupMember(slot);
    hook_flags_test(r, (uint32_t)member, 32);
    if (!member) return;
    HookRegs g = *r;
    g.edx = GROUP_COLOUR;
    group_call(&g, GL(loc_3341C));
    *r = g;
    hook_set_flag(r, HOOK_ZF, 0);
}

/* The soldier draw's figure colour (loc_167AE), bl = slot below 8 that is not loc_284F11: ZF = 0
 * (the listing goes on to the white set) when he belongs to the selection, ZF = 1 (jz loc_167CE)
 * otherwise. */
void HookGroupWhite(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_test(r, (uint32_t)HostGroupMember(r->ebx & 0xffu), 32);
}

/* loc_11B18 in loc_11714, before a portrait click selects the merc ([esp+0x14] = slot): with the
 * Ctrl key (guest_group_rctrl, once per press: guest_group_downs) the merc joins or leaves the
 * selection and ZF = 0 (jnz loc_11B29: the caller skips its own selection); without, the
 * multi-selection ends and the click selects as before. */
void HookGroupPortrait(HookRegs *r)
{
    HOOK_COUNT();
    group_flag = 0;
    group_check(r);
    if (!group_allowed() || !guest_group_rctrl) {
        group_clear(r);
    } else {
        group_flag = 1;
        uint32_t downs = guest_group_downs;
        if (downs != group_last_down) {
            group_last_down = downs;
            group_toggle(r, G8(HOOK_ESP(r) + 0x14));
        }
    }
    group_answer(r);
}

/* Left Ctrl + F1..F8 (patch-group3.ps1), right after loc_560F4 returned the scan code al of a key
 * without character: ZF = 0 (jnz loc_1409B: the key is used up) when it was left Ctrl + F1..F8 and
 * the selection may act; merc 1..8 joins or leaves the selection, once per press
 * (guest_group_fkeys). */
void HookGroupFkey(HookRegs *r)
{
    HOOK_COUNT();
    group_flag = 0;
    uint32_t slot = (r->eax - 0x3bu) & 0xffu;
    if (slot < 8u && guest_group_fkey_ctrl) {
        group_check(r);
        if (group_allowed()) {
            group_flag = 1;
            uint32_t presses = guest_group_fkeys;
            if (presses != group_last_fkey) {
                group_last_fkey = presses;
                group_toggle(r, slot);
            }
        }
    } else if (slot < 8u && slot == group_leader) {
        uint32_t press = guest_group_fkeys;
        if (HostGroupMember(slot)) {
            group_clear(r);
            group_solo_fkey = press;
            group_flag = 1;
        } else if (press && press == group_solo_fkey) {
            group_flag = 1;    /* quick select can queue the same press twice */
        }
    }
    group_answer(r);
}

/* A portrait click without Ctrl or a click on a merc on the map ends the multi-selection.
 * Every register and the flags are kept. */
void HookGroupClear(HookRegs *r)
{
    HOOK_COUNT();
    group_clear(r);
}

/* Escape stops the rest of the group before the native handler stops its lead merc. */
void HookGroupEscape(HookRegs *r)
{
    HOOK_COUNT();
    group_stop_others(r, group_leader);
    group_clear(r);
}

/* Every pass of the tactical loop (loc_13490). */
void HookGroupCheck(HookRegs *r)
{
    HOOK_COUNT();
    HostSneakTick();
    group_check(r);
}

/* JA's loc_40810 searches eight neighbours on a 56-square map. At loc_40BC6
 * an entering cost of 25500 is impassable; loc_40B32 may first replace that
 * cost for an occupied intermediate tile outside turn-based play. All other
 * restrictions are deliberately left to JA. */
enum { FieldSide = 56, FieldCells = FieldSide * FieldSide, WallCost = 25500, PocketLimit = 256 };
GUEST_LABEL(loc_108258);
GUEST_LABEL(loc_100A18);

static int field_wall(const uint16_t *cost, const uint8_t *tiles, int turn_based, int cell)
{
    return cost[cell] == WallCost && (turn_based || (tiles[cell * 8 + 5] & 0x7f) >= 48);
}

static int isolated_destination(const uint16_t *cost, const uint8_t *tiles, int turn_based,
                                unsigned start, unsigned target)
{
    if (start >= FieldCells || target >= FieldCells || start == target) return 0;
    /* Occupancy never overrides the destination's cost. The starting tile may
     * itself be a wall: JA can walk out of it. */
    if (cost[target] == WallCost) return 1;
    int x = target % FieldSide, y = target / FieldSide;
    int sx = start % FieldSide, sy = start / FieldSide;
    while (x != sx || y != sy) {
        x += (sx > x) - (sx < x);
        y += (sy > y) - (sy < y);
        if (x == sx && y == sy) return 0;
        if (field_wall(cost, tiles, turn_based, y * FieldSide + x)) break;
    }

    /* Prove that a small destination pocket is disconnected. For larger
     * regions, or if the mover is found, run the original pathfinder. */
    uint16_t queue[PocketLimit];
    uint8_t seen[(FieldCells + 7) / 8] = {0};
    unsigned count = 1;
    queue[0] = (uint16_t)target;
    seen[target / 8] = (uint8_t)(1u << (target % 8));
    for (unsigned head = 0; head < count; ++head) {
        int cell = queue[head];
        int cx = cell % FieldSide, cy = cell / FieldSide;
        for (int ny = cy - 1; ny <= cy + 1; ++ny) {
            if ((unsigned)ny >= FieldSide) continue;
            for (int nx = cx - 1; nx <= cx + 1; ++nx) {
                if ((unsigned)nx >= FieldSide) continue;
                unsigned next = ny * FieldSide + nx;
                if (next == start) return 0;
                uint8_t mask = (uint8_t)(1u << (next % 8));
                if (seen[next / 8] & mask) continue;
                seen[next / 8] |= mask;
                if (field_wall(cost, tiles, turn_based, next)) continue;
                if (count == PocketLimit) return 0;
                queue[count++] = (uint16_t)next;
            }
        }
    }
    return 1;
}

static int merc_destination_isolated(uint32_t soldier, unsigned target)
{
    return isolated_destination((const uint16_t *)guest_ptr(GL(loc_108258)),
                                (const uint8_t *)guest_ptr(GL(loc_100A18)),
                                G8(GL(loc_92DCB)), G16(soldier + 0x114), target);
}

/* loc_1D35E, after JA resets the order/AP accumulator and before its route
 * request. The failure continuation performs the normal path-preview cleanup. */
void HookMoveIsolated(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_CF, G8(r->eax + 0x17a) < 8 &&
                  merc_destination_isolated(r->eax, r->edx));
}

GUEST_LABEL(loc_23538);   /* native destination standability */
extern unsigned char group_terrain_standable[];

static int group_mover(unsigned slot)
{
    uint32_t soldier = GROUP_SOLDIER(slot);
    return (group_mask & (1u << slot)) && soldier && group_eligible(soldier) && G16(soldier + 0x114) < FieldCells &&
           GS8(soldier + 0x183) >= 15 && !G8(soldier + 0x17e);
}

static int formation_tile(const HookRegs *r, uint32_t soldier, int x, int y, unsigned departures)
{
    if ((unsigned)x >= FieldSide || (unsigned)y >= FieldSide) return -1;
    int tile = y * FieldSide + x;
    if (G16(soldier + 0x114) == tile) return tile;
    if (G16(GL(loc_108258) + 2u * tile) == WallCost) return -1;
    HookRegs g = *r;
    g.eax = tile;
    unsigned occupant = G8(GL(loc_100A18) + tile * 8 + 5) & 0x7f;
    group_call(&g, occupant < 8 && (departures & (1u << occupant))
                  ? guest_addr(group_terrain_standable) : GL(loc_23538));
    return (int32_t)g.eax > 0 ? tile : -1;
}

uint8_t guest_group_reserved[FieldCells];

GUEST_LABEL(loc_40810);

static int group_bridge_tile(unsigned tile);
static int group_swim_tile(unsigned tile);
static int formation_x[8], formation_y[8];
static unsigned formation_retried, formation_click;

typedef struct {
    int tile;
    int score;
} FormationCandidate;

static int formation_compare(const void *a, const void *b)
{
    const FormationCandidate *left = a, *right = b;
    if (left->score != right->score) return left->score - right->score;
    return left->tile - right->tile;
}

/* Rank free tiles near the intended offset, using travel distance to break ties. */
static int formation_alternative(const HookRegs *r, uint32_t soldier, unsigned slot)
{
    enum { Radius = 8, MaxProbes = 12 };
    FormationCandidate candidates[(2 * Radius + 1) * (2 * Radius + 1)];
    unsigned count = 0;
    int own = G16(soldier + 0x114);
    int sx = own % FieldSide, sy = own / FieldSide;
    int gx = formation_x[slot], gy = formation_y[slot];
    int dry = !group_swim_tile(formation_click);
    for (int y = gy - Radius; y <= gy + Radius; ++y) {
        if ((unsigned)y >= FieldSide) continue;
        for (int x = gx - Radius; x <= gx + Radius; ++x) {
            if ((unsigned)x >= FieldSide) continue;
            unsigned tile = y * FieldSide + x;
            int dx = x - gx, dy = y - gy;
            int offset = dx * dx + dy * dy;
            if (offset > Radius * Radius || guest_group_reserved[tile] ||
                G16(GL(loc_108258) + 2u * tile) == WallCost ||
                (G8(GL(loc_100A18) + tile * 8 + 5) & 0x7f) < 48 ||
                (dry && (group_swim_tile(tile) || group_bridge_tile(tile)))) continue;
            int tx = x - sx, ty = y - sy;
            candidates[count++] = (FormationCandidate){ (int)tile, offset * (2 * FieldCells) + tx * tx + ty * ty };
        }
    }
    qsort(candidates, count, sizeof candidates[0], formation_compare);
    uint32_t previous_soldier = guest_group_route_soldier;
    uint16_t previous_goal = guest_group_route_goal;
    int alternative = -1;
    unsigned probes = 0;
    guest_group_route_soldier = soldier;
    for (unsigned i = 0; i < count && probes < MaxProbes; ++i) {
        int tile = candidates[i].tile;
        if (formation_tile(r, soldier, tile % FieldSide, tile / FieldSide, 0) < 0 ||
            merc_destination_isolated(soldier, tile)) continue;
        HookRegs probe = { .eax = soldier, .edx = (uint32_t)tile };
        guest_group_route_goal = (uint16_t)tile;
        ++probes;
        group_call(&probe, GL(loc_40810));
        if (probe.eax) {
            alternative = tile;
            break;
        }
    }
    guest_group_route_soldier = previous_soldier;
    guest_group_route_goal = previous_goal;
    return alternative;
}

/* Reserve exact offsets before finding alternatives for the blocked slots. */
static void group_assign(const HookRegs *r, unsigned target, int formation)
{
    int min_x = FieldSide, min_y = FieldSide, max_x = 0, max_y = 0;
    unsigned movers = 0;
    for (unsigned slot = 0; slot < 8; ++slot) {
        group_dest[slot] = 0xffffffffu;
        if (!group_mover(slot)) continue;
        movers |= 1u << slot;
        if (!formation) { group_dest[slot] = target; continue; }
        unsigned tile = G16(GROUP_SOLDIER(slot) + 0x114);
        int x = tile % FieldSide, y = tile / FieldSide;
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
    }
    memset(guest_group_reserved, 0, sizeof(guest_group_reserved));
    if (!formation) return;

    formation_click = target;
    formation_retried = 0;
    int dx = (int)(target % FieldSide) - (min_x + max_x) / 2;
    int dy = (int)(target / FieldSide) - (min_y + max_y) / 2;
    unsigned departures = (dx || dy) ? movers : 0;
    guest_group_route_walkers = departures;
    for (unsigned slot = 0; slot < 8; ++slot) {
        if (!(movers & (1u << slot))) continue;
        uint32_t soldier = GROUP_SOLDIER(slot);
        int tile = G16(soldier + 0x114);
        int x = tile % FieldSide + dx, y = tile / FieldSide + dy;
        formation_x[slot] = x < 0 ? 0 : x >= FieldSide ? FieldSide - 1 : x;
        formation_y[slot] = y < 0 ? 0 : y >= FieldSide ? FieldSide - 1 : y;
        int goal = formation_tile(r, soldier, x, y, departures);
        if (goal < 0) continue;
        group_dest[slot] = (unsigned)goal;
        guest_group_reserved[goal] = 1;
    }
    for (unsigned slot = 0; slot < 8; ++slot) {
        if (!(movers & (1u << slot)) || group_dest[slot] < FieldCells) continue;
        uint32_t soldier = GROUP_SOLDIER(slot);
        int goal = formation_alternative(r, soldier, slot);
        group_dest[slot] = goal >= 0 ? (unsigned)goal : G16(soldier + 0x114);
        guest_group_reserved[group_dest[slot]] = 1;
    }
}

/* A standable square can still be cut off by a wall. Retry its initial
 * route once if we can find a reachable alternative. */
void HookGroupFormationRetry(HookRegs *r)
{
    uint32_t soldier = r->eax;
    hook_set_flag(r, HOOK_CF, 0);
    if (!group_formation || !guest_group_route_soldier || soldier != guest_group_route_soldier ||
        r->edx != guest_group_route_goal) return;
    unsigned slot = G8(soldier + 0x17a);
    if (slot >= 8 || (formation_retried & (1u << slot)) || group_dest[slot] != r->edx ||
        G16(soldier + 0x114) == r->edx) return;
    formation_retried |= 1u << slot;
    int alternative = formation_alternative(r, soldier, slot);
    if (alternative < 0) return;
    guest_group_reserved[r->edx] = 0;
    guest_group_reserved[alternative] = 1;
    group_dest[slot] = (unsigned)alternative;
    guest_group_route_goal = (uint16_t)alternative;
    r->edx = (uint32_t)alternative;
    hook_set_flag(r, HOOK_CF, 1);
}
GUEST_LABEL(loc_109BD8);
GUEST_LABEL(loc_92FB6);
GUEST_LABEL(loc_284F50);

enum { GroupRouteSteps = 80, GroupBridgeMode = 0x6164 };

static int group_bridge_tile(unsigned tile)
{
    uint32_t cell = GL(loc_100A18) + tile * 8u;
    return G8(cell) >= 108 && (G8(cell + 1) == 28 || G8(cell + 1) == 31);
}

static int group_swim_tile(unsigned tile)
{
    return G8(GL(loc_100A18) + tile * 8u) >= 108 && !group_bridge_tile(tile);
}

static int group_route_step(int tile, unsigned direction)
{
    return direction < 8 ? tile + GS16(GL(loc_92FB6) + 2u * (direction + 2u)) : -1;
}

GUEST_LABEL(loc_1163BF);   /* Show Paths */

static int group_walking_hover(uint32_t soldier)
{
    unsigned slot = G8(GL(loc_284F11));
    return slot < 8 && soldier && soldier == GROUP_SOLDIER(slot) &&
           G8(GL(loc_1163BF)) && G8(GL(loc_92DCC)) && group_eligible(soldier) &&
           !G8(soldier + 0x1b8) && !G8(soldier + 0x1be) && !G8(soldier + 0x1bf);
}

void HookGroupWalkingHover(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, group_walking_hover(r->esi));
}

/* The native preview draws from the pathfinder's per-merc route buffer.
 * Preserve the live route across the synchronous hover calculation. */
static struct {
    uint32_t soldier, route;
    uint16_t remaining;
    uint8_t step, path_flags;
    uint8_t directions[GroupRouteSteps];
} hover_route;

void HookGroupHoverRouteBegin(HookRegs *r)
{
    uint32_t soldier = r->eax;
    if (!group_walking_hover(soldier)) return;

    hover_route.soldier = soldier;
    hover_route.route = GL(loc_109BD8) + G8(soldier + 0x17a) * GroupRouteSteps;
    hover_route.remaining = G16(soldier + 0xd4);
    hover_route.step = G8(soldier + 0x1af);
    hover_route.path_flags = G8(soldier + 0x1fd);
    memcpy(hover_route.directions, &G8(hover_route.route), sizeof hover_route.directions);
}

void HookGroupHoverRouteEnd(HookRegs *r)
{
    (void)r;
    uint32_t soldier = hover_route.soldier;
    if (!soldier) return;

    memcpy(&G8(hover_route.route), hover_route.directions, sizeof hover_route.directions);
    G16(soldier + 0xd4) = hover_route.remaining;
    G8(soldier + 0x1af) = hover_route.step;
    G8(soldier + 0x1fd) = hover_route.path_flags;
    hover_route.soldier = 0;
}

/* Inspect the complete candidate before JA commits its first 80 steps. */
void HookGroupBridgeResult(HookRegs *r)
{
    HOOK_COUNT();
    unsigned link = (uint16_t)r->ecx;
    uint32_t soldier = G32(HOOK_ESP(r) + 0x28);
    int tile = G16(soldier + 0x114);
    int crossed = (unsigned)tile < 3136 && group_bridge_tile(tile);
    for (unsigned n = 0; !crossed && link && link < 4096 && n < 3136; ++n) {
        uint32_t node = GL(loc_284F50) + link * 4u;
        tile = group_route_step(tile, G8(node + 2));
        if ((unsigned)tile >= 3136) break;
        crossed = group_bridge_tile(tile);
        link = G16(node);
    }
    hook_set_flag(r, HOOK_CF, crossed || group_accept_dry_approach);
}

/* JA has already committed its ordinary route. If this leg would swim, try a
 * dry route over a bridge. A failed alternative leaves the original intact. */
void HookGroupBridgeRoute(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t soldier = HOOK_STACK(r, 0);
    unsigned goal = (uint16_t)HOOK_STACK(r, 1), slot = G8(soldier + 0x17a);
    if (slot >= 8 || goal >= 3136 || G8(GL(loc_92DCB))) return;
    if (soldier != group_bridge_pending &&
        (!(group_bridge_orders & (1u << slot)) || !HOOK_STACK(r, 3) ||
         group_moves[slot].destination != goal || G16(soldier + 0x120) != goal)) return;
    int tile = G16(soldier + 0x114);
    if ((unsigned)tile >= 3136 || group_swim_tile(tile) || group_swim_tile(goal)) return;
    unsigned count = G16(soldier + 0xd4);
    if (count > GroupRouteSteps) return;
    uint32_t route = GL(loc_109BD8) + slot * GroupRouteSteps;
    uint8_t *dry = soldier == group_bridge_pending ? &group_pending_dry : &group_moves[slot].dry_crossing;
    int deck = group_bridge_tile(tile);
    for (unsigned step = 0; step < count; ++step) {
        tile = group_route_step(tile, G8(route + step));
        if ((unsigned)tile >= 3136) return;
        deck |= group_bridge_tile(tile);
        if (!group_swim_tile(tile)) continue;
        unsigned walkers = soldier == group_bridge_pending ? group_bridge_remaining : 0;
        uint32_t order = soldier == group_bridge_pending ? group_move_order : group_moves[slot].order;
        int issuing_leader = soldier == group_bridge_pending && slot == group_leader;
        for (unsigned i = 0; !issuing_leader && i < 8; ++i) {
            uint32_t ally = GROUP_SOLDIER(i);
            if (group_moves[i].order == order && group_eligible(ally) &&
                G16(ally + 0x120) == group_moves[i].destination &&
                G16(ally + 0x114) != group_moves[i].destination)
                walkers |= 1u << i;
        }
        uint32_t previous = guest_group_bridge_walkers;
        guest_group_bridge_walkers = walkers;
        HookRegs probe = { .eax = soldier, .edx = goal, .ebx = GroupBridgeMode };
        group_accept_dry_approach = *dry;
        group_call(&probe, GL(loc_40810));
        group_accept_dry_approach = 0;
        guest_group_bridge_walkers = previous;
        if (probe.eax) *dry = 1;
        else if (*dry) {
            /* No dry route past the obstruction. The caller must receive a
             * failed route, including when its ordinary search found water. */
            G16(soldier + 0xd4) = 0;
            G8(soldier + 0x1af) = 0;
            HookRegs stop = *r;
            stop.eax = soldier;
            stop.edx = 1;
            group_call(&stop, GL(loc_197D8));
            r->eax = 0;
        }
        return;
    }
    if (deck) *dry = 1;
}

/* A movement animation can still touch an adjacent water square during
 * interpolation. On an order committed to a dry bridge, stop on dry land. */
void HookGroupDryStep(HookRegs *r)
{
    uint32_t soldier = r->esi;
    unsigned slot = G8(soldier + 0x17a);
    hook_set_flag(r, HOOK_CF, slot < 8 && group_moves[slot].dry_crossing &&
                  group_moves[slot].order && group_moves[slot].destination == G16(soldier + 0x120) &&
                  !group_swim_tile(G16(soldier + 0x114)));
}

/* During one dispatch a selected ally can already occupy the bridge, even
 * though JA has not reached that ally's turn to receive the new order yet. */
void HookGroupBeginMove(HookRegs *r)
{
    HOOK_COUNT();
    group_bridge_pending = 0;
    group_bridge_remaining = 0;
    group_prepared = 0;
    group_pending_dry = 0;
    guest_group_cancelled = 0;
    /* JA has pushed four loc_1C608 arguments above the click's tile and ALL-MOVE flag. */
    if (!group_mask || !group_allowed() ||
        HOOK_STACK(r, 5) || G8(r->eax + 0x17a) != group_leader ||
        r->edx >= FieldCells) return;
    group_assign(r, r->edx, group_formation);
    if (group_dest[group_leader] >= FieldCells) return;
    group_prepared = 1;
    if (++group_move_order == 0) ++group_move_order;
    group_order_spoke = 0;
    r->edx = group_dest[group_leader];
    guest_group_route_soldier = r->eax;
    guest_group_route_goal = (uint16_t)r->edx;
    guest_group_route_walkers = 0;
    for (unsigned slot = 0; slot < 8; ++slot)
        if (group_dest[slot] < FieldCells && group_dest[slot] != G16(GROUP_SOLDIER(slot) + 0x114))
            guest_group_route_walkers |= 1u << slot;
    if (G8(GL(loc_92DCB)) || group_swim_tile(HOOK_STACK(r, 4))) return;
    for (unsigned tile = 0; tile < 3136; ++tile) {
        if (!group_bridge_tile(tile)) continue;
        group_bridge_pending = r->eax;
        for (unsigned i = 0; i < 8; ++i) {
            uint32_t ally = GROUP_SOLDIER(i);
            if ((group_mask & (1u << i)) && group_eligible(ally) &&
                GS8(ally + 0x183) >= 15 && !G8(ally + 0x17e))
                group_bridge_remaining |= 1u << i;
        }
        break;
    }
}

static int walking_to_group_goal(unsigned slot)
{
    uint32_t soldier = GROUP_SOLDIER(slot);
    unsigned goal = group_moves[slot].destination;
    return goal < FieldCells && G16(soldier + 0x120) == goal &&
           G16(soldier + 0x114) != goal && group_eligible(soldier) &&
           GS8(soldier + 0x183) >= 15 && !G8(soldier + 0x17e);
}

GUEST_LABEL(loc_93165);   /* nonzero for animations that do not interpolate movement */
GUEST_LABEL(loc_1163C1);  /* Fast Animations */
void HookOptAnimTime(HookRegs *r);

static int formation_walker(unsigned slot)
{
    if (!walking_to_group_goal(slot)) return 0;
    uint32_t soldier = GROUP_SOLDIER(slot);
    unsigned animation = G16(soldier + 0x1e8 + 2u * G8(soldier + 0x1f3));
    return !G8(soldier + 0x1b8) && !G8(GL(loc_93165) + animation * 8u);
}

/* Use the longest animation interval among mercs still walking this Shift order.
 * Keep the native interval on each soldier so the limit ends when the order does. */
void HookGroupPace(HookRegs *r)
{
    unsigned slot = G8(r->esi + 0x17a);
    if (slot >= 8 || G8(GL(loc_92DCB)) || !group_moves[slot].order ||
        !group_moves[slot].formation || !formation_walker(slot)) return;

    uint32_t slow = r->esi;
    int delay = GS16(slow + 0xd2);
    for (unsigned i = 0; i < 8; ++i) {
        if (i == slot || group_moves[i].order != group_moves[slot].order ||
            !formation_walker(i)) continue;
        uint32_t ally = GROUP_SOLDIER(i);
        int interval = GS16(ally + 0xd2);
        if (interval > delay) {
            delay = interval;
            slow = ally;
        }
    }
    if (slow == r->esi) return;
    if (G8(GL(loc_1163C1))) {
        HookRegs g = *r;
        g.esi = slow;
        HookOptAnimTime(&g);
        r->eax = g.eax;
    } else {
        r->eax = (uint32_t)delay;
    }
}

static int group_reserved_arrival(unsigned slot, unsigned tile)
{
    for (unsigned i = 0; i < 8; ++i) {
        if (i != slot && group_moves[i].order == group_moves[slot].order &&
            group_moves[i].destination == tile && walking_to_group_goal(i)) return 1;
    }
    return 0;
}

/* Once somebody actually occupies the endpoint, choose a reachable free
 * resting square near it. Prefer the closest ring and avoid crossing an ally
 * for an equally near square. JA2 looks within six tiles and then sixteen. */
static int group_arrival_tile(const HookRegs *r, uint32_t soldier, unsigned goal)
{
    enum { MaxArrivalProbes = 8 };
    unsigned slot = G8(soldier + 0x17a), own = G16(soldier + 0x114);
    unsigned probes = 0;
    int sx = own % FieldSide, sy = own / FieldSide;
    int gx = goal % FieldSide, gy = goal / FieldSide;
    for (int ring = 1; ring <= 16; ++ring) {
        struct { unsigned tile; int distance; } candidates[8 * 16];
        unsigned count = 0;
        for (int y = gy - ring; y <= gy + ring; ++y) {
            for (int x = gx - ring; x <= gx + ring; ++x) {
                if (group_abs(y-gy) != ring && group_abs(x-gx) != ring) continue;
                if ((unsigned)x >= FieldSide || (unsigned)y >= FieldSide) continue;
                unsigned tile = (unsigned)y * FieldSide + (unsigned)x;
                if (group_reserved_arrival(slot, tile)) continue;
                if (!group_swim_tile(goal) && (group_swim_tile(tile) || group_bridge_tile(tile))) continue;
                if (tile == own) return (int)own;
                if (formation_tile(r, soldier, x, y, 0) < 0 ||
                    (G8(GL(loc_100A18) + tile * 8 + 5) & 0x7f) < 48) continue;
                candidates[count].tile = tile;
                candidates[count++].distance = (x-sx)*(x-sx) + (y-sy)*(y-sy);
            }
        }
        while (count) {
            unsigned nearest = 0;
            for (unsigned i = 1; i < count; ++i)
                if (candidates[i].distance < candidates[nearest].distance) nearest = i;
            unsigned tile = candidates[nearest].tile;
            candidates[nearest] = candidates[--count];
            if (merc_destination_isolated(soldier, tile)) continue;
            if (probes++ == MaxArrivalProbes) return -1;
            HookRegs probe = *r;
            probe.eax = soldier;
            probe.edx = tile;
            guest_group_dry_arrival_probe = group_moves[slot].dry_crossing;
            group_call(&probe, GL(loc_72578));
            guest_group_dry_arrival_probe = 0;
            if (probe.eax & 0xff) return (int)tile;
        }
    }
    return -1;
}

static int bridge_ahead(uint32_t soldier, unsigned slot);

static int group_retarget_arrival(const HookRegs *r, uint32_t soldier, unsigned goal)
{
    unsigned slot = G8(soldier + 0x17a);
    if (slot >= 8 || goal >= FieldCells || !group_moves[slot].order || group_moves[slot].arrival_attempted ||
        group_moves[slot].destination != goal || G16(soldier + 0x120) != goal) return 0;
    unsigned position = G16(soldier + 0x114);
    if (abs((int)(position % FieldSide) - (int)(goal % FieldSide)) > 2 ||
        abs((int)(position / FieldSide) - (int)(goal / FieldSide)) > 2 || bridge_ahead(soldier, slot)) return 0;
    unsigned occupant = G8(GL(loc_100A18) + goal * 8 + 5) & 0x7f;
    if (occupant >= 48 || occupant == slot) return 0;
    if (HostGroupMovePartners(slot, occupant, goal) && walking_to_group_goal(occupant)) return 0;
    group_moves[slot].arrival_attempted = 1;
    int alternative = group_arrival_tile(r, soldier, goal);
    HookRegs g = *r;
    if (alternative < 0 || alternative == G16(soldier + 0x114)) {
        if (!group_moves[slot].dry_crossing) return 0;
        /* The bank is occupied and this is the closest reachable dry square.
         * Finish the move now instead of waiting for JA's collision timeout. */
        g.eax = soldier;
        g.edx = 1;
        group_call(&g, GL(loc_197D8));
        return 1;
    }
    uint32_t args[4] = {G8(soldier + 0x177), G8(soldier + 0x196), 0, 0};
    g.eax = soldier;
    g.edx = alternative;
    g.ebx = 0;
    g.ecx = G8(soldier + 0x1a8);
    group_pending_dry = group_moves[slot].dry_crossing;
    group_bridge_pending = (group_bridge_orders & (1u << slot)) ? soldier : 0;
    host_guest_call(&g, GL(loc_1C608), 4, args);
    group_bridge_pending = 0;
    if (g.eax != 1) return 0;
    group_moves[slot].destination = (uint16_t)alternative;
    group_moves[slot].arrival_attempted = 0;
    return 1;
}

static int passing_groupmate(unsigned slot, unsigned occupant, unsigned goal)
{
    return HostGroupMovePartners(slot, occupant, goal) && walking_to_group_goal(occupant);
}

void HookGroupOccupiedDestination(HookRegs *r)
{
    uint32_t soldier = r->esi;
    unsigned slot = G8(soldier + 0x17a), goal = G16(soldier + 0x12a);
    unsigned occupant = goal < FieldCells ? G8(GL(loc_100A18) + goal * 8 + 5) & 0x7f : 64;
    /* loc_195A0 activates short orders before loc_1C608 returns and before
     * group_moves can record acceptance. Use the dispatch's departing mask. */
    if (soldier == guest_group_route_soldier && goal == guest_group_route_goal &&
        occupant < 8 && (guest_group_route_walkers & (1u << occupant))) {
        hook_set_flag(r, HOOK_CF, 0);
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    hook_set_flag(r, HOOK_CF, group_retarget_arrival(r, soldier, goal));
    hook_set_flag(r, HOOK_ZF, passing_groupmate(slot, occupant, goal));
}

static int bridge_ahead(uint32_t soldier, unsigned slot)
{
    if (!(group_bridge_orders & (1u << slot))) return 0;
    int tile = G16(soldier + 0x114);
    if ((unsigned)tile >= FieldCells) return 0;
    if (group_bridge_tile(tile)) return 1;
    unsigned first = G8(soldier + 0x1af), count = G16(soldier + 0xd4);
    if (first >= GroupRouteSteps || count > GroupRouteSteps - first) return 0;
    uint32_t route = GL(loc_109BD8) + slot * GroupRouteSteps + first;
    for (unsigned i = 0; i < count; ++i) {
        tile = group_route_step(tile, G8(route + i));
        if ((unsigned)tile >= FieldCells) break;
        if (group_bridge_tile(tile)) return 1;
    }
    return 0;
}
/* A planned route may run through a teammate who has not cleared the next
 * tile yet. Wait briefly, then try a route around actual occupants. The two
 * private search modes store normal route steps; the dry variant preserves
 * the bridge preference while resolving congestion. */
void HookGroupWaitForGoal(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t soldier = r->ecx;
    unsigned slot = G8(soldier + 0x17a), goal = G16(soldier + 0x124);
    unsigned blocker = r->ebx & 0xff;
    hook_set_flag(r, HOOK_CF, 0);
    hook_set_flag(r, HOOK_ZF, 0);
    if (slot >= 8 || goal >= FieldCells || G16(soldier + 0x120) != goal ||
        !HostGroupMovePartners(slot, blocker, goal)) return;
    if (group_retarget_arrival(r, soldier, goal)) {
        hook_set_flag(r, HOOK_CF, 1);
        return;
    }
    unsigned occupant = G8(GL(loc_100A18) + goal * 8 + 5) & 0x7f;
    unsigned wait = G8(soldier + 0x1ae);
    if (wait >= 50) return;
    if (bridge_ahead(soldier, slot)) {
        /* A teammate still on the approach will vacate the next tile, even
         * after another member has reached the far-bank destination. */
        if (passing_groupmate(slot, blocker, goal)) {
            ++G8(soldier + 0x1ae);
            hook_set_flag(r, HOOK_CF, 1);
        }
        return;
    }
    ++G8(soldier + 0x1ae);
    hook_set_flag(r, HOOK_CF, 1);
    if (wait != 3 && wait != 12 && wait != 30) return;
    if (occupant < 48 && r->esi == goal) return;
    int dry = (group_bridge_orders & (1u << slot)) && !group_swim_tile(goal) &&
              !group_swim_tile(G16(soldier + 0x114));
    HookRegs g = *r;
    g.eax = soldier;
    g.edx = goal;
    g.ebx = dry ? 0x6166 : 0x6165;
    group_call(&g, GL(loc_40810));
    if (!g.eax) return;
    /* JA's walking animation still targets the blocked tile in pixel space.
     * Retarget its interpolation along the first step of the stored route. */
    unsigned first = G8(GL(loc_109BD8) + slot * GroupRouteSteps);
    int next = group_route_step(G16(soldier + 0x114), first);
    if ((unsigned)next >= FieldCells) return;
    G16(soldier + 0x126) = (uint16_t)((next % FieldSide) * 16 + 5);
    G16(soldier + 0x128) = (uint16_t)((next / FieldSide) * 14 + 5);
    G16(soldier + 0x12a) = (uint16_t)goal;
    G8(soldier + 0x1fa) = 1;
    hook_set_flag(r, HOOK_ZF, 1);   /* JA's 0x19A60 restarts the pending step. */
}
/* The native retry speaks when each merc runs out of route. Keep its first
 * report per group order, even when the remaining mercs reach it later. */
static int group_blocked_voice_spoken(uint32_t soldier, unsigned goal)
{
    unsigned slot = G8(soldier + 0x17a);
    if (slot >= 8) return 0;
    uint32_t order = 0;
    if (soldier == guest_group_route_soldier && goal == guest_group_route_goal)
        order = group_move_order;
    else if (goal == group_moves[slot].destination)
        order = group_moves[slot].order;
    if (!order) return 0;

    int spoken = order == group_move_order && group_order_spoke;
    for (unsigned i = 0; i < 8; ++i) {
        if (group_moves[i].order != order) continue;
        spoken |= group_moves[i].blocked_spoken;
        group_moves[i].blocked_spoken = 1;
    }
    if (order == group_move_order) group_order_spoke = 1;
    return spoken;
}

void HookGroupBlockedVoice(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, group_blocked_voice_spoken(r->esi, G16(r->esi + 0x124)));
}

int HostGroupSneakFollower(unsigned slot, uint16_t destination)
{
    return slot < 8 && group_moves[slot].order && group_moves[slot].follower &&
           group_moves[slot].destination == destination;
}

/* loc_1C608 has attempted to commit a path. Its return from loc_1D32C is
 * an AP cost, so inspect the actual route length before starting to walk. */
void HookMoveRejectNoRoute(HookRegs *r)
{
    uint32_t soldier = r->ebp;
    unsigned goal = HOOK_STACK(r, 2);
    int reject = G8(soldier + 0x17a) < 8 && goal < FieldCells &&
                 G16(soldier + 0x114) != goal && !G16(soldier + 0xd4);
    hook_set_flag(r, HOOK_CF, reject);
    if (!reject || (soldier == guest_group_route_soldier && group_blocked_voice_spoken(soldier, goal))) return;
    HookRegs g = *r;
    g.eax = soldier;
    g.edx = 13;
    g.ebx = 0x40;
    g.ecx = GL(loc_903AC);
    const uint32_t args[] = {1};
    host_guest_call(&g, GL(loc_299B8), 1, args);
}

/* After JA processes its leader's order, issue each eligible follower's order.
 * The leader staying put does not prevent other mercs from reaching the click. */
void HookGroupMove(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t sp = HOOK_ESP(r);
    int has_bridge = group_bridge_pending != 0;
    guest_group_route_soldier = 0;
    group_bridge_pending = 0;
    group_bridge_remaining = 0;
    group_check(r);
    unsigned leader = G8(r->ebp + 0x17a);
    if (leader >= 8) return;
    if (r->eax == 1u) {
        group_moves[leader].order = 0;
        group_bridge_orders &= ~(1u << leader);
    }
    if (!group_prepared || guest_group_cancelled || !group_mask || G8(sp + 4) ||
        !group_allowed() || leader != group_leader) return;
    group_prepared = 0;
    if (G32(sp) >= FieldCells) return;
    if (r->eax == 1u || G16(r->ebp + 0x114) == group_dest[leader]) {
        group_moves[leader].order = group_move_order;
        group_moves[leader].destination = (uint16_t)group_dest[leader];
        group_moves[leader].arrival_attempted = 0;
        group_moves[leader].dry_crossing = group_pending_dry;
        group_moves[leader].formation = (uint8_t)group_formation;
        group_moves[leader].follower = 0;
        group_moves[leader].blocked_spoken = (uint8_t)group_order_spoke;
    }
    if (r->eax != 1u) guest_group_route_walkers &= ~(1u << leader);
    if (has_bridge) {
        group_bridge_orders |= 1u << leader;
        for (unsigned i = 0; i < 8; ++i)
            if (group_dest[i] < 3136 && group_dest[i] != G16(GROUP_SOLDIER(i) + 0x114))
                group_bridge_remaining |= 1u << i;
    }
    int failed = 0;
    HookRegs g = *r;
    for (uint32_t slot = 0; slot < 8u; ++slot) {
        if (!((group_mask >> slot) & 1u) || (slot & 0xffu) == group_leader) continue;
        uint32_t s = GROUP_SOLDIER(slot);
        if (!G8(s + 0x182) || GS8(s + 0x183) < 0xf || G8(s + 0x17e)) continue;
        if (group_dest[slot] == 0xffffffffu) {
            failed = 1;
            continue;
        }
        uint32_t args[4] = { 0, (uint32_t)(int32_t)GS8(GL(loc_284F20)), 0, 0 };
        g.esi = s;
        g.eax = s;
        g.edx = group_dest[slot];
        g.ebx = 0;
        g.ecx = 0;
        group_pending_dry = 0;
        group_bridge_pending = has_bridge ? s : 0;
        guest_group_route_soldier = s;
        guest_group_route_goal = (uint16_t)group_dest[slot];
        host_guest_call(&g, GL(loc_1C608), 4, args);
        guest_group_route_soldier = 0;
        group_bridge_pending = 0;
        group_bridge_remaining &= ~(1u << slot);
        if (g.eax == 1u) {
            group_bridge_orders &= ~(1u << slot);
            if (has_bridge) group_bridge_orders |= 1u << slot;
            group_moves[slot].order = group_move_order;
            group_moves[slot].destination = G16(s + 0x120);
            group_moves[slot].arrival_attempted = 0;
            group_moves[slot].dry_crossing = group_pending_dry;
            group_moves[slot].formation = (uint8_t)group_formation;
            group_moves[slot].follower = 1;
            group_moves[slot].blocked_spoken = (uint8_t)group_order_spoke;
        } else guest_group_route_walkers &= ~(1u << slot);
    }
    if (failed) {
        g.eax = GL(loc_9A0EB);
        group_call(&g, GL(loc_27D24));
    }
}
