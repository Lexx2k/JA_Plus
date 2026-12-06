#include "host-expanded-roster.h"
#include "host-hook-util.h"

GUEST_LABEL(loc_22A15A); /* Native progress, nine words per tactical slot */
GUEST_LABEL(loc_22A4E8); /* On Duty entry of the assignment menu */
GUEST_LABEL(loc_229FAC); /* Number on duty */

enum {
    NominalPay = 0x110, ActualPay = 0x112, SoldierSlot = 0x17a,
    Duty = 0x17e, Active = 0x182, Rest = 1, Patient = 4
};

uint8_t guest_roster_skill[RosterReserveSlots][RosterSkillBytes];

static unsigned logical_slot(unsigned actor)
{
    return actor >= RosterFirstReserve && actor < RosterFirstReserve + RosterReserveSlots ?
        RosterFieldSlots + actor - RosterFirstReserve : actor;
}

static uint32_t skill_progress(unsigned actor)
{
    if (actor >= RosterFirstReserve && actor < RosterFirstReserve + RosterReserveSlots)
        return guest_addr(guest_roster_skill[actor - RosterFirstReserve]);
    return GL(loc_22A15A) + actor * RosterSkillBytes;
}

int HostRosterCanJoinDuty(uint32_t merc)
{
    unsigned capacity = HostRosterCapacity();
    if (capacity <= RosterFieldSlots || G8(merc + Duty) == 0) return 1;

    unsigned on_duty = 0;
    for (unsigned index = 0; index < capacity; ++index) {
        uint32_t teammate = HostRosterRecord(index);
        if (G8(teammate + Active) && G8(teammate + Duty) == 0) ++on_duty;
    }
    return on_duty < RosterFieldSlots;
}

void HookRosterDutyMenu(HookRegs *r)
{
    HOOK_COUNT();
    G8(GL(loc_22A4E8)) = (uint8_t)HostRosterCanJoinDuty(r->eax);
}

void HookRosterDutySelected(HookRegs *r)
{
    HOOK_COUNT();
    if (!(r->eax & 0xffu) && !HostRosterCanJoinDuty(r->ebp))
        r->eax |= G8(r->ebp + Duty);
}

void HookRosterFallbackEbp(HookRegs *r)
{
    HOOK_COUNT();
    G8(r->ebp + Duty) = HostRosterCanJoinDuty(r->ebp) ? 0 : Rest;
}

void HookRosterFallbackEsi(HookRegs *r)
{
    HOOK_COUNT();
    G8(r->esi + Duty) = HostRosterCanJoinDuty(r->esi) ? 0 : Rest;
}

void HookRosterPayroll(HookRegs *r)
{
    HOOK_COUNT();
    unsigned capacity = HostRosterCapacity();
    if (capacity <= RosterFieldSlots) return;

    unsigned headcount = 0, on_duty = 0, minimum = 0, maximum = 0, actual = 0;
    for (unsigned index = 0; index < capacity; ++index) {
        uint32_t merc = HostRosterRecord(index);
        if (!G8(merc + Active)) continue;
        unsigned full = G16(merc + NominalPay);
        unsigned half = (full + 1) / 2;
        unsigned duty = G8(merc + Duty);
        unsigned paid = duty == Rest || duty == Patient ? half : full;
        G16(merc + ActualPay) = (uint16_t)paid;
        ++headcount;
        if (!duty) ++on_duty;
        minimum += half;
        maximum += full;
        actual += paid;
    }
    r->ebp = headcount;
    r->ecx = actual;
    HOOK_STACK(r, 1) = minimum;
    HOOK_STACK(r, 2) = maximum;
    G32(GL(loc_229FAC)) = on_duty;
}

static uint32_t next_record(HookRegs *r, unsigned index, uint32_t current)
{
    unsigned capacity = HostRosterCapacity();
    hook_flags_cmp(r, index, capacity, 32);
    return index < capacity ? HostRosterRecord(index) : current + RosterRecordBytes;
}

void HookRosterPassiveNext(HookRegs *r)
{
    HOOK_COUNT();
    r->ebx = next_record(r, ++r->esi, r->ebx);
}

void HookRosterOvernightNext(HookRegs *r)
{
    HOOK_COUNT();
    r->esi = next_record(r, ++r->edi, r->esi);
}

void HookRosterDoctorCountNext(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t base = HostRosterRecord(0);
    r->edx = next_record(r, ++r->eax, base + r->edx) - base;
}

void HookRosterDoctorAllocateNext(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = next_record(r, ++r->edx, r->eax);
}

void HookRosterDoctorRemainderNext(HookRegs *r)
{
    HOOK_COUNT();
    r->edx = next_record(r, ++r->ebx, r->edx);
}

void HookRosterDoctorSelfEdx(HookRegs *r)
{
    HOOK_COUNT();
    r->edx = logical_slot(r->edx & 0xffu);
}

void HookRosterDoctorSelfEax(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = logical_slot(r->eax & 0xffu);
}

void HookRosterRefundRecord(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = HostRosterRecord(r->ebx / 4);
}

void HookRosterRefundLimit(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, r->ebx, 4 * HostRosterCapacity(), 32);
}

void HookRosterReportRecord(HookRegs *r)
{
    HOOK_COUNT();
    unsigned index = r->eax;
    unsigned capacity = HostRosterCapacity();
    hook_flags_cmp(r, index, capacity, 32);
    if (index >= capacity) return;
    r->edi = HostRosterRecord(index);
    if (capacity == RosterFieldSlots && !G8(r->edi + Active))
        hook_flags_cmp(r, capacity, capacity, 32);
}

void HookRosterAllocateReportSkill(HookRegs *r)
{
    HOOK_COUNT();
    unsigned actor = (unsigned)G8(r->edi + SoldierSlot);
    if (actor >= RosterFirstReserve && actor < RosterFirstReserve + RosterReserveSlots) {
        uint32_t legacy = GL(loc_22A15A) + RosterSkillBytes * logical_slot(actor);
        if (r->esi >= legacy && r->esi < legacy + RosterSkillBytes)
            r->esi = skill_progress(actor) + r->esi - legacy;
    }
}

void HookRosterInitializeSkillLevel(HookRegs *r)
{
    HOOK_COUNT();
    G16(skill_progress(G8(r->edi + SoldierSlot)) + 16) = (uint16_t)r->eax;
}

void HookRosterAddInitialSkillLevel(HookRegs *r)
{
    HOOK_COUNT();
    G16(skill_progress(G8(r->edi + SoldierSlot)) + 16) += (uint16_t)r->eax;
}

void HookRosterInitializeSkill(HookRegs *r)
{
    HOOK_COUNT();
    r->edx = skill_progress(G8(r->edi + SoldierSlot));
}

void HookRosterSkillAllowed(HookRegs *r)
{
    HOOK_COUNT();
    unsigned actor = r->eax;
    if (actor < RosterFirstReserve || actor >= RosterFirstReserve + RosterReserveSlots)
        hook_flags_cmp(r, actor, RosterFieldSlots - 1, 32);
    else
        hook_flags_cmp(r, logical_slot(actor), HostRosterCapacity() - 1, 32);
}

void HookRosterSkillPointer(HookRegs *r)
{
    HOOK_COUNT();
    r->edx = skill_progress(G8(r->edi + SoldierSlot));
}

/* Native end-of-day warnings and terminations use these positions to animate
 * the merc's face. On an expanded roster, reveal and address its report card. */
int HostRosterReportHit(void);
int HostRosterReportShowActor(unsigned actor, int *x, int *y);
int HostRosterReportScroll(void);

GUEST_LABEL(loc_229CF4); /* Current mouse click bits. */

void HookRosterUnpaidCount(HookRegs *r)
{
    HOOK_COUNT();
    if (HostRosterHasReserves()) r->eax = HostRosterCount();
}

void HookRosterUnpaidMode(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_CF, HostRosterHasReserves());
}

void HookRosterUnpaidPick(HookRegs *r)
{
    HOOK_COUNT();
    int expanded = HostRosterHasReserves();
    hook_set_flag(r, HOOK_CF, expanded);
    if (!expanded) return;

    hook_set_flag(r, HOOK_ZF, 1);
    if (HostRosterReportScroll() || !(G8(GL(loc_229CF4)) & 1u)) return;
    int actor = HostRosterReportHit();
    if (actor < 0) return;
    unsigned index = logical_slot((unsigned)actor);
    uint32_t record = HostRosterRecord(index);

    r->esi = record;
    HOOK_STACK(r, 0) = index;
    HOOK_STACK(r, 2) = record;
    hook_set_flag(r, HOOK_ZF, 0);
}

void HookRosterReportPortrait(HookRegs *r)
{
    HOOK_COUNT();
    if (!HostRosterHasReserves()) return;

    int x, y;
    if (HostRosterReportShowActor(G8(r->eax + SoldierSlot), &x, &y)) {
        r->edx = (uint32_t)x;
        r->ecx = (uint32_t)y;
    } else if (r->edx >= 320) {
        r->edx = 11;
        r->ecx = 5;
    }
}

static uint32_t report_next(HookRegs *r, unsigned index, int living)
{
    unsigned capacity = HostRosterCapacity();
    uint32_t record = index < capacity ? HostRosterRecord(index) : 0;
    int skip = record && (!G8(record + Active) || (living && !G8(record + 0x183)));
    hook_set_flag(r, HOOK_CF, !record || (skip && capacity == RosterFieldSlots));
    hook_set_flag(r, HOOK_ZF, skip);
    return record;
}

void HookRosterRiskNext(HookRegs *r)
{
    HOOK_COUNT();
    r->esi = report_next(r, r->edi, 0);
}

void HookRosterComplaintNext(HookRegs *r)
{
    HOOK_COUNT();
    r->ebp = report_next(r, r->ebx, 0);
}

void HookRosterGrudgeNext(HookRegs *r)
{
    HOOK_COUNT();
    r->esi = report_next(r, r->ebp, 0);
}

void HookRosterPeerNext(HookRegs *r)
{
    HOOK_COUNT();
    r->edi = report_next(r, r->ebx, 1);
}

void HookRosterNightResetNext(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = next_record(r, r->edx, r->eax - RosterRecordBytes);
}

void HookRosterPeerRandomCount(HookRegs *r)
{
    HOOK_COUNT();
    r->edx = HostRosterHasReserves() ? HostRosterCapacity() : RosterFieldSlots;
}

void HookRosterPeerRecord(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = HostRosterRecord(r->eax);
}

/* Native end-of-day assignment cleanup also returns idle doctors and the
 * special escort to On Duty. Apply the same rules without overfilling the
 * deployment squad or dropping a recovered reserve from base duty. */
GUEST_LABEL(loc_92DDA); /* Native escort actor, 64 when there is none. */

static void finish_assignment(uint32_t record, int patient)
{
    if (!HostRosterCanJoinDuty(record)) {
        G8(record + Duty) = Rest;
        return;
    }
    G8(record + Duty) = 0;
    if (patient) G16(record + ActualPay) = G16(record + NominalPay);
    ++G32(GL(loc_229FAC));
}

void HookRosterCloseAssignments(HookRegs *r)
{
    HOOK_COUNT();
    unsigned capacity = HostRosterCapacity();
    hook_set_flag(r, HOOK_CF, capacity > RosterFieldSlots);
    if (capacity <= RosterFieldSlots) return;

    enum { Doctor = 3, Escort = 7, Health = 0x183, FullHealth = 0x184, PendingHealing = 0x19a };
    unsigned escort = G8(GL(loc_92DDA));
    if (escort < RosterFieldSlots || (escort >= RosterFirstReserve && escort < RosterFirstReserve + RosterReserveSlots)) {
        uint32_t record = HostRosterRecord(logical_slot(escort));
        if (G8(record + Active) && G8(record + Duty) == Escort) {
            finish_assignment(record, 0);
            G8(GL(loc_92DDA)) = 64;
        }
    }

    unsigned patients = 0;
    for (unsigned index = 0; index < capacity; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (!G8(record + Active) || G8(record + Duty) != Patient) continue;
        if (GS8(record + FullHealth) == GS8(record + Health) + GS8(record + PendingHealing))
            finish_assignment(record, 1);
        else
            ++patients;
    }
    if (patients) return;

    for (unsigned index = 0; index < capacity; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (G8(record + Active) && G8(record + Duty) == Doctor &&
            GS8(record + FullHealth) == GS8(record + Health) + GS8(record + PendingHealing))
            finish_assignment(record, 0);
    }
}

void HookRosterMorningCount(HookRegs *r)
{
    HOOK_COUNT();
    r->esi = HostRosterHasReserves() ? HostRosterCapacity() : RosterFieldSlots;
    r->ebx = (r->ebx & ~0xffu) | r->esi;
}

void HookRosterMorningRecordEcx(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = HostRosterRecord(r->ecx);
}

void HookRosterMorningLookupLimit(HookRegs *r)
{
    HOOK_COUNT();
    hook_flags_cmp(r, r->ebx, 4 * r->esi, 32);
}
