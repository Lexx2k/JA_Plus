/* Aim cursor over enemies (patch-autoaim.ps1, docs\auto-aim-cursor.md).
 *
 * The tactical pointer has a mode, loc_284F1B: 1 = move, 2 = attack (3 = an item action, 0 = the
 * selected merc cannot act). A right click (pressed and released without anything else happening)
 * steps it 1 -> 2 -> 1 and calls loc_1C464, which picks the pointer picture for the mode: the move
 * arrow in mode 1, the picture of the weapon in hand in mode 2.
 *
 * HookAutoAim runs at the start of the "no button held" branch of the map pointer handler
 * loc_1D9B8 (loc_1E436), once per pass while the pointer is on the map during the player's turn.
 * There esi is the selected merc's record and [esp+0x18] the slot of the soldier on the pointer
 * tile (loc_23944; 0x40 and up: nobody).
 *
 *   - pointer on a living enemy (slots 40-47) that the player's side sees (record +0x9c above 0,
 *     the byte the soldier drawing routine reads), mode 1, and the merc could switch to attack
 *     himself (an item in hand, life 15 and up, and an animation state the attack click accepts):
 *     mode 2, remembered as ours (auto_on);
 *   - pointer elsewhere or the merc can no longer attack while in auto aim: back to mode 1;
 *   - the mode is no longer the 2 we set: the game changed it (after an attack the action routine
 *     loc_59C14 puts the pointer back to move, loc_5A1F7 -> loc_1C438(1); choosing another merc
 *     does too). It is no longer ours; if the pointer is still on a visible enemy and the mode is
 *     1, the next pass aims again.
 * A mode 2 the player chose stays as it is: auto_on is only set when this hook made the switch.
 * A right click over the enemy is handled by HookAutoAimToggle (below); only a right click to
 * "move" holds the auto aim off (held_off) until the pointer leaves that enemy.
 * Clicking in mode 2 is the game's own attack click (loc_1DDEF), so an auto aim attacks exactly
 * as a manual one does.
 *
 * JA_AUTOAIM_LOG=1 writes each change of the soldier under the pointer and each switch to stderr
 * (game.log in the regression runs).
 */
#include "host-hook.h"
#include "host-input-trace.h"
#include "host-sneak.h"
#include <stdio.h>
#include <stdlib.h>

GUEST_LABEL(loc_284F1B);   /* pointer mode: 0 none, 1 move, 2 attack, 3 item action (byte) */
GUEST_LABEL(loc_FA958);    /* the soldier records, slot 0, 0x200 bytes each */
GUEST_LABEL(loc_1C464);    /* pointer picture for the mode, eax = the selected merc's record */
GUEST_LABEL(loc_95E0C);    /* slot whose health text is shown at the pointer (byte; 0x40: none) */
GUEST_LABEL(loc_336E8);    /* puts the health text of soldier al into loc_22A444, sets loc_95E0C */

enum {
    RecordSize = 0x200, FirstEnemy = 40, EnemyEnd = 48, Nobody = 0x40,
    InHand = 0x000, Seen = 0x09c, InSector = 0x138, InUse = 0x182, Life = 0x183,
    ModeMove = 1, ModeAttack = 2
};

/* The DOS keyboard interrupt normally updates the held Ctrl bits independently of key presses. */
void HookHandModifier(HookRegs *r)
{
    if (!HostInputTraceReplaying()) {
        r->eax &= ~0x104u;
        r->eax |= HostKeyModifiers() & 4u;
    }
}

static int auto_on;              /* the mode 2 now set was set by this hook */
static int held_off = Nobody;    /* the enemy the player turned the auto aim off on */
static int trace = -1;           /* JA_AUTOAIM_LOG, read on first use */
static unsigned last_slot = 0xffu;

static void say(const char *what, unsigned slot, unsigned mode)
{
    if (trace < 0) {
        const char *v = getenv("JA_AUTOAIM_LOG");
        trace = v && *v && *v != '0';
    }
    if (!trace) return;
    if (trace == 1) {   /* once: where the enemies are */
        trace = 2;
        for (unsigned e = FirstEnemy; e < EnemyEnd; ++e) {
            uint32_t s = GL(loc_FA958) + e * RecordSize;
            if (G8(s + InUse) && G8(s + InSector))
                fprintf(stderr, "Auto aim: enemy slot %u at tile %u, seen %d, life %d\n", e, (unsigned)G16(s + 0x114),
                        GS8(s + Seen), GS8(s + Life));
        }
    }
    if (slot < Nobody) {
        uint32_t s = GL(loc_FA958) + slot * RecordSize;
        fprintf(stderr, "Auto aim: %s; pointer on slot %u (seen %d, life %d, tile %u), mode %u\n", what, slot,
                GS8(s + Seen), GS8(s + Life), (unsigned)G16(s + 0x114), mode);
    } else {
        fprintf(stderr, "Auto aim: %s; pointer on nobody, mode %u\n", what, mode);
    }
}

static int visible_enemy(unsigned slot)
{
    if (slot < FirstEnemy || slot >= EnemyEnd) return 0;
    uint32_t s = GL(loc_FA958) + slot * RecordSize;
    return G8(s + InUse) && G8(s + InSector) && GS8(s + Life) > 0 && GS8(s + Seen) > 0;
}

static unsigned merc_state(uint32_t merc)
{
    return G16(merc + 0x1e8 + 2 * G8(merc + 0x1f3));
}

/* Match the native attack click's animation check, which excludes swimming. */
static int can_auto_aim(uint32_t merc)
{
    unsigned state = merc_state(merc);
    return G8(merc + InUse) && G8(merc + InHand) && GS8(merc + Life) >= 15 && state >= 4 && state < 50;
}

static void set_mode(HookRegs *r, unsigned mode)
{
    HookRegs g = *r;
    G8(GL(loc_284F1B)) = (uint8_t)mode;
    g.eax = r->esi;
    host_guest_call(&g, GL(loc_1C464), 0, 0);   /* keeps ebx, ecx, edx; the listing reloads eax */
}

/* The health text under a soldier ("Healthy", "Wounded", ...). The hover code (loc_1E6F2 ..
 * loc_1E70A) calls loc_336E8 for a seen soldier of slot 8 and up only in move mode; in attack
 * mode the text stays only if it was set before the mode changed. Here it is set in attack mode
 * too, as move mode does: for an auto aim, and for a right-click aim that reaches the soldier
 * later. The drawing (loc_168E2, loc_1727C) does not look at the mode. */
static void show_health(HookRegs *r, unsigned slot)
{
    if (G8(GL(loc_284F1B)) != ModeAttack || slot < 8 || slot >= Nobody) return;
    if (GS8(GL(loc_FA958) + slot * RecordSize + Seen) <= 0 || G8(GL(loc_95E0C)) == slot) return;
    HookRegs g = *r;
    g.eax = slot;
    host_guest_call(&g, GL(loc_336E8), 0, 0);   /* keeps edx, esi, edi; the listing reloads eax */
}

void HookAutoAim(HookRegs *r)
{
    HOOK_COUNT();
    unsigned mode = G8(GL(loc_284F1B));
    unsigned slot = G8(HOOK_ESP(r) + 0x18);
    int can_aim = visible_enemy(slot) && can_auto_aim(r->esi);
    if (slot != last_slot) {
        last_slot = slot;
        say("pointer moved", slot, mode);
    }

    if (auto_on && mode != ModeAttack) {   /* changed by the game, e.g. back to move after a shot */
        auto_on = 0;
        say("mode changed by the game", slot, mode);
    }
    if (held_off != Nobody && (int)slot != held_off) held_off = Nobody;

    if (auto_on) {
        if (!can_aim) {
            auto_on = 0;
            set_mode(r, ModeMove);
            say("back to move", slot, ModeMove);
        }
    } else if (can_aim && mode == ModeMove && held_off == Nobody) {
        auto_on = 1;
        set_mode(r, ModeAttack);
        say("aim", slot, ModeAttack);
    }
    show_health(r, slot);
}

/* The right click's mode step in loc_1D9B8 (cl = the mode, stepped by "inc" right after; 3 wraps to
 * 1). Over an enemy the old habit is "right click, then left click to shoot": a right click while
 * the aim is ours makes it the player's attack mode (cl = 1, stepped to 2), which then stays after
 * the pointer leaves. A right click that steps attack to move while the pointer is on a visible
 * enemy holds the auto aim off until the pointer leaves him. */
void HookAutoAimToggle(HookRegs *r)
{
    HOOK_COUNT();
    unsigned slot = G8(HOOK_ESP(r) + 0x18);
    if (auto_on) {
        auto_on = 0;
        held_off = Nobody;
        r->ecx = (r->ecx & ~0xffu) | ModeMove;
        say("right click: the aim is the player's now", slot, ModeAttack);
    } else if ((r->ecx & 0xffu) >= ModeAttack) {
        held_off = visible_enemy(slot) ? (int)slot : Nobody;
        say("right click to move", slot, ModeMove);
    }
}

/* Tactical Look is local to the selected merc. The native pointer mode stays in move
 * until a completed ready action deliberately hands control to the attack cursor. */
GUEST_LABEL(loc_284F11);
GUEST_LABEL(loc_284F1D);
GUEST_LABEL(loc_229CF4);
GUEST_LABEL(loc_92DCC);
GUEST_LABEL(loc_92DCB);
GUEST_LABEL(loc_92DDF);
GUEST_LABEL(loc_52560);  /* direction between two map points */
GUEST_LABEL(loc_15960);  /* can spend edx AP */
GUEST_LABEL(loc_1AA18);  /* turn to edx, debit and animate */
GUEST_LABEL(loc_5AA08);  /* face a tile and ready the main-hand weapon */
GUEST_LABEL(loc_67C54);  /* wait for left release */
GUEST_LABEL(loc_67C68);  /* wait for right release */
extern unsigned char guest_items[], guest_weapons[];
int HostWpnHasProjectileAction(unsigned item);

extern unsigned int host_move_click_shift;
void HostSettleStoppedMercMovement(const HookRegs *r, uint32_t man, int recover_only);
GUEST_LABEL(loc_229DDC); /* countdown before hovering reveals a ground item */
static uint32_t shift_pointer_merc;

/* A queued press retains its modifier even if Shift is released before dispatch. */
void HookShiftMove(HookRegs *r)
{
    /* Also recover positions saved before the real-time combat handoff was fixed. */
    if (G8(GL(loc_92DCB))) HostSettleStoppedMercMovement(r, r->esi, 1);
    unsigned buttons = G8(GL(loc_229CF4));
    unsigned mode = G8(GL(loc_284F1B));
    int shift = buttons & 1 ? host_move_click_shift :
        (!HostInputTraceReplaying() && (HostKeyModifiers() & 3));
    int force = shift && !(buttons & 2) && mode && GS8(r->esi + Life) >= 15;
    hook_set_flag(r, HOOK_CF, force);
    if (force) {
        if (shift_pointer_merc != r->esi || G8(GL(loc_284F1D)) != 0xb5)
            G8(GL(loc_284F1D)) = 0x8e; /* walk */
        shift_pointer_merc = r->esi;
    } else if (shift_pointer_merc) {
        shift_pointer_merc = 0;
        set_mode(r,mode);
        G32(GL(loc_229DDC)) = 10; /* immediately reconsider the item on this tile */
    }
}

static uint32_t look_merc;
static unsigned look_direction, look_target;
static int ready_requested;
static unsigned group_look_direction, group_look_pending;
static int group_look_dx, group_look_dy, group_look_readied, group_look_leader_readied;
static uint32_t group_look_aim_merc;
static unsigned char return_to_crouch[8]; /* destination facing of each pending Look turn */
int HostCrouchedPose(uint32_t soldier, unsigned state);
GUEST_LABEL(loc_23A34); /* stance changes are unavailable in water */

static uint32_t look_call(HookRegs *r, uint32_t proc, uint32_t a, uint32_t d, uint32_t b, uint32_t c)
{
    HookRegs g = *r;
    g.eax = a; g.edx = d; g.ebx = b; g.ecx = c;
    host_guest_call(&g, proc, 0, NULL);
    return g.eax;
}

GUEST_LABEL(loc_17F90); /* native stance animation request */
GUEST_LABEL(loc_92DCE);

static void request_stance(HookRegs *r, uint32_t merc, int crouch)
{
    if (!G8(merc + InUse) || !G8(merc + InSector) || GS8(merc + Life) < 15) return;
    unsigned state = merc_state(merc);
    /* Let ongoing actions finish. Idle and weapon-ready poses accept a stance order. */
    if (state != 4 && state != 5 && state != 27 && state != 31) return;
    if (crouch == HostCrouchedPose(merc,state) ||
        (look_call(r, GL(loc_23A34), merc, 0, 0, 0) & 255)) return;
    if (crouch && !look_call(r, GL(loc_15960), merc, 2, 0, 0)) return;
    look_call(r, GL(loc_17F90), merc, crouch ? 6 : 7, 1, 0);
}

void HookStanceKey(HookRegs *r)
{
    unsigned leader = G8(GL(loc_284F11));
    if (leader >= 8 || !G8(GL(loc_92DCC)) || !G8(GL(loc_92DDF)) ||
        (G8(GL(loc_92DCB)) && G8(GL(loc_92DCE)))) return;
    int crouch = (r->eax & 255) == 0xf1;
    request_stance(r, r->esi, crouch);
    for (unsigned slot = 0; slot < 8; ++slot) {
        if (slot == leader) continue;
        uint32_t merc = HostGroupSelectedSoldier(slot);
        if (merc) request_stance(r, merc, crouch);
    }
}

void HookLookCancel(HookRegs *r)
{
    if (!look_merc) return;
    if (G8(GL(loc_284F1D)) == 0x0e)
        look_call(r, GL(loc_1C464), look_merc, 0, 0, 0);
    look_merc = 0;
    look_direction = 0;
    ready_requested = 0;
    group_look_direction = group_look_pending = 0;
}

void HookLookKey(HookRegs *r)
{
    HOOK_COUNT();
    if (G8(GL(loc_284F11)) >= 8 || !G8(GL(loc_92DCC)) || !G8(GL(loc_92DDF)) ||
        !G8(r->esi + InSector) || GS8(r->esi + Life) < 15) return;
    look_merc = r->esi;
    look_direction = 0;
    ready_requested = auto_on = 0;
    group_look_direction = group_look_pending = 0;
    held_off = Nobody;
    set_mode(r, ModeMove);
    G8(GL(loc_284F1D)) = 0x0e;
}

void HookLookReset(HookRegs *r)
{
    shift_pointer_merc = 0;
    for (unsigned i = 0; i < 8; ++i) return_to_crouch[i] = 0;
    HookLookCancel(r);
}

/* Once the turn animation requests standing idle, substitute the normal crouch
 * transition. A different action supersedes the pending stance change. */
void HookLookTurnEnd(HookRegs *r)
{
    unsigned slot = G8(r->esi + 0x17a);
    if (slot >= 8) return;
    if (r->edi == 8) {
        if (return_to_crouch[slot] || HostCrouchedPose(r->esi, merc_state(r->esi)))
            return_to_crouch[slot] = G8(r->esi + 0x1a2);
        return;
    }
    if (!return_to_crouch[slot]) return;
    unsigned dir = return_to_crouch[slot];
    return_to_crouch[slot] = 0;
    if (r->edi == 4 && merc_state(r->esi) == 8 && G8(r->esi + 0x1a1) == dir &&
        GS8(r->esi + Life) >= 15 && !G8(r->esi + 0x195) &&
        !(look_call(r, GL(loc_23A34), r->esi, 0, 0, 0) & 0xff) &&
        look_call(r, GL(loc_15960), r->esi, 2, 99, 0))
        r->edi = 6;
}

static int look_ready(HookRegs *r, uint32_t merc, unsigned tile)
{
    unsigned item = G8(merc), state = merc_state(merc);
    if (guest_items[item * 12] != 0x92 || !G8(merc + 1) || HostWpnHasProjectileAction(item))
        return 0;
    if (state == 27 || state == 31) return 1;
    if (state != 4 && state != 5) return 0;
    if (!look_call(r, GL(loc_15960), merc, guest_weapons[item * 6 + 2], 0, 0)) return 0;
    look_call(r, GL(loc_5AA08), merc, tile, 0, 0);
    state = merc_state(merc);
    return state == 26 || state == 27 || state == 30 || state == 31;
}

/* The native raise animation computes an aim angle from two points.
 * Give each group member the same relative aim point the leader clicked. */
void HookLookReadyPoint(HookRegs *r)
{
    if (!group_look_aim_merc || r->esi != group_look_aim_merc) return;
    r->ebx = r->eax + group_look_dx;
    r->ecx = r->edx + group_look_dy;
}

static unsigned look_heading(HookRegs *r, unsigned origin, unsigned tile)
{
    /* Same tile centres as loc_15E50 / loc_15E6C in the original two-button turn. */
    return look_call(r, GL(loc_52560), (origin % 56) * 16 + 5, (origin / 56) * 14 + 5,
                     (tile % 56) * 16 + 5, (tile / 56) * 14 + 5);
}

static int look_turn(HookRegs *r, uint32_t merc, unsigned direction)
{
    if (!look_call(r, GL(loc_15960), merc, 1, 0, 0) ||
        !look_call(r, GL(loc_1AA18), merc, direction, 30, 0)) return 0;
    G8(merc + 0x1d6) = G8(merc + 0x1d1) = 1;
    return 1;
}

static uint32_t group_look_member(unsigned slot)
{
    if (!HostGroupMember(slot)) return 0;
    uint32_t merc = GL(loc_FA958) + slot * RecordSize;
    if (!G8(merc + InUse) || !G8(merc + InSector) || G8(merc + 0x194) ||
        GS8(merc + Life) < 15) return 0;
    return merc;
}

static int look_facing_or_turning(uint32_t merc, unsigned direction)
{
    return G8(merc + (merc_state(merc) == 8 ? 0x1a2 : 0x1a1)) == direction;
}

static void group_look_click(HookRegs *r, unsigned tile, unsigned origin, unsigned direction)
{
    unsigned facing = 0, turning = 0;
    for (unsigned slot = 0; slot < 8; ++slot) {
        uint32_t merc = group_look_member(slot);
        if (!merc) continue;
        if (look_facing_or_turning(merc, direction)) facing |= 1u << slot;
        else turning |= 1u << slot;
    }
    group_look_pending = 0;
    if (!turning || group_look_direction == direction) {
        /* A repeat click can happen while some turn animations are still running. */
        group_look_pending = facing;
        group_look_readied = group_look_leader_readied = 0;
        group_look_dx = ((int)(tile % 56) - (int)(origin % 56)) * 16;
        group_look_dy = ((int)(tile / 56) - (int)(origin / 56)) * 14;
        look_target = tile;
    } else {
        for (unsigned slot = 0; slot < 8; ++slot)
            if (turning & (1u << slot)) look_turn(r, group_look_member(slot), direction);
    }
    group_look_direction = direction;
}

static void group_look_ready(HookRegs *r)
{
    if (!group_look_pending) return;
    for (unsigned slot = 0; slot < 8; ++slot) {
        unsigned bit = 1u << slot;
        if (!(group_look_pending & bit)) continue;
        uint32_t merc = group_look_member(slot);
        if (merc && look_facing_or_turning(merc, group_look_direction) &&
            (merc_state(merc) == 8 || merc_state(merc) == 6)) continue;
        group_look_pending &= ~bit;
        if (!merc || G8(merc + 0x1a1) != group_look_direction) continue;
        group_look_aim_merc = merc;
        int readied = look_ready(r, merc, look_target);
        group_look_aim_merc = 0;
        if (readied) {
            group_look_readied = 1;
            if (merc == look_merc) group_look_leader_readied = 1;
        }
    }
    if (!group_look_pending && group_look_readied) {
        HookLookCancel(r);
        if (group_look_leader_readied) set_mode(r, ModeAttack);
    }
}

void HookLookMap(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, 0);
    if (!look_merc) return;
    if (r->esi != look_merc || GS8(look_merc + Life) < 15 || G8(GL(loc_284F1B)) != ModeMove) {
        HookLookCancel(r);
        return;
    }
    hook_set_flag(r, HOOK_CF, 1);
    unsigned buttons = G8(GL(loc_229CF4));
    if (buttons & 2) {
        look_call(r, GL(loc_67C68), 0, 0, 0, 0);
        HookLookCancel(r);
        return;
    }
    G8(GL(loc_284F1D)) = 0x0e;
    int group = HostGroupMember(G8(look_merc + 0x17a));
    if (buttons & 1) {
        unsigned tile = r->edi, origin = G16(look_merc + 0x114);
        look_call(r, GL(loc_67C54), 0, 0, 0, 0);
        if (tile >= 56 * 56 || origin >= 56 * 56 || tile == origin) return;
        unsigned dir = look_heading(r, origin, tile);
        if (group) {
            group_look_click(r, tile, origin, dir);
            group_look_ready(r);
            return;
        }
        look_target = tile;
        ready_requested = dir == G8(look_merc + 0x1a1) ||
            (dir == look_direction && merc_state(look_merc) == 8);
        if (!ready_requested && !look_turn(r, look_merc, dir)) return;
        look_direction = dir;
        if (trace > 0) fprintf(stderr, "Look click: tile %u direction %u facing %u state %u AP %d ammo %u ready %d\n",
            tile, dir, G8(look_merc + 0x1a1), merc_state(look_merc), GS8(look_merc + 0x1a5),
            G8(look_merc + 1), ready_requested);
    }
    if (group) {
        group_look_ready(r);
        return;
    }
    if (ready_requested && G8(look_merc + 0x1a1) == look_direction &&
        merc_state(look_merc) != 8 && merc_state(look_merc) != 6) {
        /* A quick second click can arrive during the turn. Keep its target if the mouse moves. */
        ready_requested = 0;
        if (look_ready(r, look_merc, look_target)) {
            if (trace > 0) fprintf(stderr, "Look ready: state %u AP %d ammo %u\n",
                merc_state(look_merc), GS8(look_merc + 0x1a5), G8(look_merc + 1));
            HookLookCancel(r);
            set_mode(r, ModeAttack);
        }
    }
}
