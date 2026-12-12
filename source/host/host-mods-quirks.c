/* Merc quirks and relations taken from Deadly Games (patch-quirks.ps1, see
 * docs\deadly-games-quirks-and-relations.md): the data the patched code reads and its log.
 *
 * guest_quirk_vest_item  the item that a merc with quirk 10 ("keeps his vest", Nails) will not
 *                        take off his body-armour slot and keeps when he drops everything.
 *                        Deadly Games item 53 "Leather Vest" is item 144 in our data folder.
 *
 * guest_likes            the merc each merc likes (99 = nobody), by merc number.  Read once at
 *                        start from profile byte 79 of the merc profiles the game will load
 *                        (EDT\NEWPROF.EDT in JA_ASSET_CACHE, which host-mods-data.c writes from
 *                        mercs.json, else the installed one).  The patched code reads this table
 *                        and not the live profile, because the original profiles and old save
 *                        games hold 0 in byte 79, which would read as "likes Needle".  When every
 *                        record has 0 there, nobody likes anybody.
 *
 * Environment JA_QUIRK_LOG=1: one line on stderr for every quirk or relation decision the patch
 * makes (hiring, complaints, the quiet merc's noise roll, the vest, hit-chance modifiers).
 *
 * HostModsApply() calls HostModsLoadQuirks() after HostModsLoadData().
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-sys.h"
#include "host-expanded-roster.h"
#include "host-custom-merc.h"
#include "host-merc-packs.h"

#define QUIRK_MERCS 256
#define PROFILE_SIZE 90
#define PROFILE_LIKES 79

unsigned char guest_quirk_vest_item = 144;
unsigned char guest_likes[QUIRK_MERCS];

void HostModsLoadQuirks(void)
{
    unsigned char record[PROFILE_SIZE];
    unsigned char likes[QUIRK_MERCS];
    char path[1024];
    const char *root = getenv("JA_ASSET_CACHE");
    FILE *file = NULL;
    unsigned int count = 0, nonzero = 0;

    memset(guest_likes, 99, sizeof guest_likes);
    memset(likes, 99, sizeof likes);
    if (root && *root) {
        snprintf(path, sizeof path, "%s" HOST_SEP "EDT" HOST_SEP "NEWPROF.EDT", root);
        file = host_fopen(path, "rb");
    }
    if (!file) file = host_fopen("EDT" HOST_SEP "NEWPROF.EDT", "rb");
    if (!file) return;
    while (count < 99 && fread(record, PROFILE_SIZE, 1, file) == 1) {
        likes[count] = record[PROFILE_LIKES];
        if (likes[count]) ++nonzero;
        ++count;
    }
    fclose(file);
    if (nonzero) memcpy(guest_likes, likes, count);
    guest_likes[CustomMercId] = 99;   /* his reserved record holds 0, which would be Needle */
    if (getenv("JA_QUIRK_LOG")) fprintf(stderr, "QUIRKS likes: %u profiles read, %s\n", count, nonzero ? "using byte 79" : "byte 79 empty, nobody likes anybody");
}

static int quirk_log_state = -1;

/* Called from the guest code (cdecl, all registers saved by the caller). */
void guest_quirks_log(int kind, int a, int b, int c)
{
    if (quirk_log_state < 0) {
        const char *v = getenv("JA_QUIRK_LOG");
        quirk_log_state = v && *v && *v != '0';
    }
    if (!quirk_log_state) return;
    switch (kind) {
    case 1: fprintf(stderr, "QUIRKS hire: merc %d would refuse (reason %d) but likes merc %d on the team: joins\n", a, b, c); break;
    case 2: fprintf(stderr, "QUIRKS complaint: merc %d likes merc %d on the team: no complaint about the record\n", a, b); break;
    case 3: fprintf(stderr, "QUIRKS quiet: merc %d (slot %d) moves quietly, noise-avoid skill %d (+25)\n", a, b, c); break;
    case 4: fprintf(stderr, "QUIRKS vest: merc %d will not take item %d off slot %d\n", a, b, c); break;
    case 5: fprintf(stderr, "QUIRKS vest: merc %d drops his gear but keeps item %d\n", a, b); break;
    case 6: fprintf(stderr, "QUIRKS relation: merc %d attacking merc %d: hit value %+d (%s)\n", a, b, c, c > 0 ? "hated" : "liked"); break;
    case 7: fprintf(stderr, "QUIRKS group 100 (Gary, Larry, Sparky): %d of them on the team\n", a); break;
    default: fprintf(stderr, "QUIRKS %d: %d %d %d\n", kind, a, b, c); break;
    }
    fflush(stderr);
}

/* ---- the hooks of patch-quirks.ps1 ------------------------------------------------------------
 * Every site in the listing is one HOST_HOOK line (host-hook.h); the logic is here. The numbers
 * after Deadly Games (DG) are its routines, see the header of patch-quirks.ps1 for the fields.
 *
 * Soldier (0x200 bytes, loc_FA958 + slot * 0x200): +0x179 profile id, +0x17A slot, +0x182 on the
 * team, +0x183 life, +0x19C quirk, +0x3C item in slot 5 (body armour).
 * Profile (0x5A bytes, guest_profiles + id * 0x5A): +0x3C "refuses / hates now".
 *
 * patch-relvoices.ps1 used to add two things inside this code; they are part of the hooks now:
 * the hire check notes the merc that joins for his friend (guest_rel_join), and the complaint
 * check lets a pending complaint from a dismissal return 2 (turnover).
 *
 * Registers: where the former assembly changed a register or flag that the code after the site
 * could still read, the hook sets it the same way (noted at the hook). */
#include "host-hook-util.h"

GUEST_LABEL(loc_FA958);   /* the soldier records, slot 0 */
GUEST_LABEL(loc_50AC0);   /* al = merc: how many of him are on the team (al) */
GUEST_LABEL(loc_67C54);   /* waits until the mouse button is released */
GUEST_LABEL(loc_67BF0);
GUEST_LABEL(loc_673AC);
GUEST_LABEL(loc_95678);   /* pointer to the frame */
GUEST_LABEL(loc_92F8B);
GUEST_LABEL(loc_2299BC);  /* text buffer */
GUEST_LABEL(loc_24F08);   /* loads a merc's spoken line (voice and text) */
GUEST_LABEL(loc_28C84);   /* shows the line in the dialog box with his face */

extern unsigned char guest_profiles[];   /* host-mods.c */
extern unsigned char guest_rel_join;     /* host-mods-relvoices.c */
extern unsigned char guest_rel_complain[];
void guest_rel_log(int kind, int a, int b);

#define SOLDIER(slot) (GL(loc_FA958) + (uint32_t)(slot) * 0x200u)
#define SET_LOW8(reg, value) ((reg) = ((reg) & ~0xffu) | ((uint32_t)(value) & 0xffu))

/* The merc is on the team and alive (DG loc_58B2C). */
static int quirk_alive_on_team(unsigned int merc)
{
    if (merc >= 99 && !HostMercPackBound(merc)) return 0;
    unsigned capacity = HostRosterCapacity();
    for (unsigned slot = 0; slot < capacity; ++slot) {
        uint32_t man = HostRosterRecord(slot);
        if (!G8(man + 0x182)) continue;
        if ((uint8_t)merc != G8(man + 0x179)) continue;
        if (GS8(man + 0x183) <= 0) continue;
        return 1;
    }
    return 0;
}

/* Hit modifier of attacker against target, both soldier addresses (DG loc_5E880): +20 when the
 * target is the merc he refuses / hates now, else -20 when it is the merc he likes. */
static int quirk_relation(uint32_t attacker, uint32_t target)
{
    unsigned int a = G8(attacker + 0x179), t = G8(target + 0x179);
    int modifier;
    if (a >= 0x40 && (a < 0x43 || (a >= 0x63 && !HostMercPackBound(a)))) return 0;
    if (t >= 0x40 && (t < 0x43 || (t >= 0x63 && !HostMercPackBound(t)))) return 0;
    unsigned int hates = guest_profiles[a * 0x5au + 0x3c];
    if (hates == t || (hates == 0x64 && (t == 0x1 || t == 0xc || t == 0x35))) modifier = 20;
    else if (guest_likes[a] == t) modifier = -20;
    else return 0;
    guest_quirks_log(6, (int)a, (int)t, modifier);
    return modifier;
}

/* The merc says his "hands off" line (DAY line 14) in the inventory's dialog box, the way the
 * inventory says item-use lines (loc_4A5EE): loc_24F08 loads voice and text, loc_28C84 shows the
 * box with his face and lets him talk. The field speech of the tactical map (loc_299B8) is not
 * used: on the mission preparation screen it called address 0 (the map drawing finds no picture
 * routine there). Deadly Games leaves the field speech out on its preparation screen too
 * (loc_55F66: loc_31768 = our loc_24F08, then its own face routine).
 *
 * loc_28C84 leaves its box (216 x 80 at x 52, y 37) in the frame for the caller to redraw; the
 * item use redraws the inventory after it, the refused swap does not. So the frame under the box
 * (offset 0x2E74) is saved before and put back after (pointer off meanwhile), and the click that
 * refused the swap is waited out first (loc_67C54) so that it does not end the line at once.
 * Registers and flags of the hook stay as they are. */
static unsigned char quirk_under[0x50 * 0xd8];

static void quirk_inventory_speech(const HookRegs *r, uint32_t soldier)
{
    HookRegs g = *r;
    g.esi = soldier;
    host_guest_call(&g, GL(loc_67C54), 0, NULL);
    host_guest_call(&g, GL(loc_67BF0), 0, NULL);
    uint32_t frame = G32(GL(loc_95678)) + 0x2e74;
    for (unsigned int row = 0; row < 0x50; ++row) memcpy(quirk_under + row * 0xd8, guest_ptr(frame + row * 0x140), 0xd8);
    g.ecx = 0;
    g.edx = 0;
    g.edi = guest_addr(quirk_under) + 0x50 * 0xd8;
    host_guest_call(&g, GL(loc_673AC), 0, NULL);
    G8(GL(loc_92F8B)) = 1;
    uint32_t merc = G8(soldier + 0x179);
    uint32_t line_args[4] = { GL(loc_2299BC), 1, merc, 1 };
    g.eax = merc;
    g.edx = merc * 33;
    g.ebx = 0xe;
    g.ecx = 0xc8;
    host_guest_call(&g, GL(loc_24F08), 4, line_args);
    uint32_t show_args[1] = { 0 };
    g.eax = GL(loc_2299BC);
    g.ebx = soldier + 0x16e;
    g.edx = merc;
    g.ecx = 0;
    host_guest_call(&g, GL(loc_28C84), 1, show_args);
    host_guest_call(&g, GL(loc_67BF0), 0, NULL);
    frame = G32(GL(loc_95678)) + 0x2e74;
    for (unsigned int row = 0; row < 0x50; ++row) memcpy(guest_ptr(frame + row * 0x140), quirk_under + row * 0xd8, 0xd8);
    g.ecx = 0;
    g.edx = 0;
    g.edi = frame + 0x50 * 0x140;
    host_guest_call(&g, GL(loc_673AC), 0, NULL);
}

/* Q9, loc_19A6C movement noise (ebp = soldier, ebx = 5 x level + dexterity / 2): the noise-avoid
 * value gets +25 for quirk 9 before the wound and breath reductions (DG loc_205CC, "add cl, 0x19"). */
void HookQuirkQuiet(HookRegs *r)
{
    HOOK_COUNT();
    if (G8(r->ebp + 0x19c) != 0x9) return;
    SET_LOW8(r->ebx, r->ebx + 0x19);   /* add bl, 0x19 */
    guest_quirks_log(3, G8(r->ebp + 0x179), G8(r->ebp + 0x17a), (int)r->ebx);
}

/* Q10a, loc_52150 drop all gear (dismissed, dead; esi = soldier, ebx = slot being emptied, from
 * slot 11 down): slot 5 is kept for quirk 10 (DG loc_59B9C). ZF = 1: leave this slot (jz loc_52193).
 * eax is the address of the slot, as the former "lea eax, [esi+0x3c]" left it. */
void HookQuirkKeepVest(HookRegs *r)
{
    HOOK_COUNT();
    int keep = 0;
    if (G8(r->esi + 0x19c) == 0xa) {
        r->eax = r->esi + 0x3c;
        keep = r->ebx == r->eax;
        if (keep) guest_quirks_log(5, G8(r->esi + 0x179), G8(r->esi + 0x3c), 0);
    }
    hook_set_flag(r, HOOK_ZF, keep);
}

/* Q10b, loc_497AB (first inventory screen, ebp = soldier, [esp+0x84] = slot, edi = 0 when the swap
 * goes ahead): with quirk 10 and the vest in slot 5, putting something there or taking it off is
 * refused and the merc says his "hands off" line (DG says its line 38; DG loc_55F66 in loc_54764,
 * loc_5BFAE in loc_5B6B4). edi = 1: refused. al is the item in slot 5, as the former
 * "mov al, [ebp+0x3c]" left it. */
void HookQuirkVest1(HookRegs *r)
{
    HOOK_COUNT();
    if (r->edi) return;
    if (G32(HOOK_ESP(r) + 0x84) != 0x5) return;
    if (G8(r->ebp + 0x19c) != 0xa) return;
    unsigned int item = G8(r->ebp + 0x3c);
    SET_LOW8(r->eax, item);
    if (!item || item != guest_quirk_vest_item) return;
    guest_quirks_log(4, G8(r->ebp + 0x179), (int)item, 5);
    quirk_inventory_speech(r, r->ebp);
    r->edi = 1;
}

/* Q10b, loc_54317 (second inventory screen, esi = soldier, [esp+4] = slot, [esp+0x14] = 0 when the
 * swap goes ahead); [esp+0x14] = 1: refused. */
void HookQuirkVest2(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t esp = HOOK_ESP(r);
    if (G32(esp + 0x14)) return;
    if (G32(esp + 0x4) != 0x5) return;
    if (G8(r->esi + 0x19c) != 0xa) return;
    unsigned int item = G8(r->esi + 0x3c);
    SET_LOW8(r->eax, item);
    if (!item || item != guest_quirk_vest_item) return;
    guest_quirks_log(4, G8(r->esi + 0x179), (int)item, 5);
    quirk_inventory_speech(r, r->esi);
    G32(esp + 0x14) = 1;
}

/* L1, loc_219CC hire check (ebx = profile, cl = merc, [esp] = refusal code so far): a refusal for
 * his record (codes 1-5: success, deaths, turnover, non-payment, bad days) becomes a yes when the
 * merc he likes is alive on the team; the refuse (8) and grudge (6) checks after it still apply.
 * The merc is noted for his A.I.M. line "joins for his friend" (guest_rel_join, patch-relvoices).
 * (DG loc_2D674 code 15) eax and edx end as the former assembly left them. */
void HookQuirkHire(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t esp = HOOK_ESP(r);
    unsigned int code = G8(esp);
    guest_rel_join = 0xff;
    SET_LOW8(r->eax, code - 1u);
    if ((uint8_t)(code - 1u) > 4) return;
    unsigned int merc = r->ecx & 0xffu;
    unsigned int likes = guest_likes[merc];
    r->edx = likes;
    r->eax = (uint32_t)quirk_alive_on_team(likes);
    if (!r->eax) return;
    r->eax = code;
    guest_quirks_log(1, (int)merc, (int)code, (int)likes);
    guest_rel_join = (unsigned char)merc;
    G8(esp) = 0;
}

/* R1, the four "is he on the team" tests on the refuse / comes-to-hate bytes (al = merc): loc_50AC0
 * (how many of him are on the team, in al), with 100 = Gary, Larry or Sparky (Leon Roachburn; DG
 * loc_58BBC / loc_58C00). */
void HookQuirkTeamGroup(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    if ((r->eax & 0xffu) != 0x64) {
        host_guest_call(&g, GL(loc_50AC0), 0, NULL);
        hook_take_regs(r, &g);
        return;
    }
    SET_LOW8(g.eax, 0x1);
    host_guest_call(&g, GL(loc_50AC0), 0, NULL);
    SET_LOW8(g.ecx, g.eax);                    /* mov cl, al */
    SET_LOW8(g.eax, 0xc);
    host_guest_call(&g, GL(loc_50AC0), 0, NULL);
    SET_LOW8(g.ecx, g.ecx + g.eax);            /* add cl, al */
    SET_LOW8(g.eax, 0x35);
    host_guest_call(&g, GL(loc_50AC0), 0, NULL);
    unsigned int sum = (g.eax + g.ecx) & 0xffu;   /* add al, cl; pop ecx gives the caller's ecx back */
    guest_quirks_log(7, (int)sum, 0, 0);
    r->eax = sum;
    r->ebx = g.ebx; r->edx = g.edx; r->esi = g.esi; r->edi = g.edi; r->ebp = g.ebp;
}

/* L2 and R3, loc_44634 end-of-day complaint (ecx = soldier, ebp = profile): the record complaints
 * (1-4) are skipped while the merc he likes is alive on the team (DG loc_8864C); the pacifist (3)
 * and grudge (5) complaints stay. A complaint pending from a dismissal that offended someone
 * (patch-relvoices R2) returns 2 (turnover).
 * ZF = 1: no record complaint (jz loc_446CC); CF = 1: complain with 2 (return al = 2). */
void HookQuirkComplaint(HookRegs *r)
{
    HOOK_COUNT();
    unsigned int merc = G8(r->ecx + 0x179);
    unsigned int likes = guest_likes[merc];
    hook_set_flag(r, HOOK_ZF, 0);
    hook_set_flag(r, HOOK_CF, 0);
    r->edx = likes;
    if (quirk_alive_on_team(likes)) {
        r->eax = 1;
        guest_quirks_log(2, (int)merc, (int)likes, 0);
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    r->eax = merc;
    if (guest_rel_complain[merc]) {
        guest_rel_complain[merc] = 0;
        guest_rel_log(2, (int)merc, 0);
        hook_set_flag(r, HOOK_CF, 1);
    }
}

/* L3, loc_56630 gun hit chance (edi = shooter, ebx = target, esi = chance so far): merc against
 * merc, +20 when the target is the merc he refuses / hates now, else -20 when it is the merc he
 * likes (DG loc_5E880). */
void HookQuirkGun(HookRegs *r)
{
    HOOK_COUNT();
    r->esi += (uint32_t)quirk_relation(r->edi, r->ebx);
}

/* L3, loc_56A78 knife fight (ecx = attacker, esi = target, bx = attacker's value): the same, the
 * value at least 1. */
void HookQuirkKnife(HookRegs *r)
{
    HOOK_COUNT();
    int32_t value = (int16_t)r->ebx + quirk_relation(r->ecx, r->esi);
    if (value < 1) value = 1;
    r->ebx = (uint32_t)value;
}
