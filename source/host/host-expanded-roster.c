#include "host-expanded-roster.h"
#include "host-campaign-save.h"
#include <string.h>

GUEST_LABEL(loc_FA958);  /* Native soldier records, followed by reserve records in the listing. */
GUEST_LABEL(loc_100958); /* Actor slot to soldier pointer. */
GUEST_LABEL(loc_93428);  /* Actor slot to small portrait. */
GUEST_LABEL(loc_22A03D); /* Confirmed hires. */
GUEST_LABEL(loc_22A15A); /* Native skill progress, 18 bytes per field slot. */
GUEST_LABEL(loc_5097C);  /* Cancel/fire a hire. */
GUEST_LABEL(loc_21B3C);  /* Refresh the A.I.M. shopping list. */
GUEST_LABEL(loc_286C4);  /* Load a small portrait and the soldier's face metadata. */
GUEST_LABEL(loc_93E60);  /* Shared scratch picture buffer. */
GUEST_LABEL(loc_9344B);  /* The scratch buffer currently contains FACES.PCX. */
GUEST_LABEL(loc_229D18); /* Size of the last loaded resource. */

const char *HostSettingText(const char *key);
extern unsigned char guest_profiles[];

enum { Active = 0x182, Profile = 0x179, Slot = 0x17a, Assignment = 0x17e,
       Health = 0x183, Pending = 0x19d, Animation = 0x90, Rest = 1,
       ProfileSize = 90, Availability = 75, Confirmed = 100,
       ReserveEntryBytes = 1 + RosterRecordBytes + RosterSkillBytes,
       ReservePayloadBytes = RosterReserveSlots * ReserveEntryBytes };
static unsigned char reserve_faces[RosterReserveSlots][32 * 32];
static unsigned char reserve_face_sheet[320 * 200];
static int restore_faces;
const unsigned char RosterReserveSaveMark[8] = {'J','A','R','E','S','E','R',1};

unsigned HostRosterActorSlot(unsigned index)
{
    return index < RosterFieldSlots ? index : RosterFirstReserve + index - RosterFieldSlots;
}

uint32_t HostRosterRecord(unsigned index)
{
    return GL(loc_FA958) + HostRosterActorSlot(index) * RosterRecordBytes;
}

int HostRosterHasReserves(void)
{
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index)
        if (G8(HostRosterRecord(index) + Active)) return 1;
    return 0;
}

static int expansion_enabled(void)
{
    const char *value = HostSettingText("maxHiredMercs");
    return value && !strcmp(value, "16");
}

int HostRosterExpanded(void)
{
    /* A campaign with reserve records must remain manageable if the setting was edited externally. */
    return expansion_enabled() || HostRosterHasReserves();
}

unsigned HostRosterCapacity(void)
{
    return HostRosterExpanded() ? RosterTotalSlots : RosterFieldSlots;
}

unsigned HostRosterCount(void)
{
    unsigned count = 0;
    for (unsigned index = 0; index < RosterTotalSlots; ++index)
        count += G8(HostRosterRecord(index) + Active) != 0;
    return count;
}

/* loc_37862 initialized the table for the 48 original actors. */
void HookRosterInitReserve(HookRegs *r)
{
    (void)r;
    for (unsigned index = 0; index < RosterReserveSlots; ++index) {
        unsigned slot = RosterFirstReserve + index;
        G32(GL(loc_100958) + slot * 4) = HostRosterRecord(RosterFieldSlots + index);
        G32(GL(loc_93428) + slot * 4) = guest_addr(reserve_faces[index]);
    }
}

void HostRosterReserveReset(void)
{
    memset(guest_ptr(HostRosterRecord(RosterFieldSlots)), 0, RosterReserveSlots * RosterRecordBytes);
    memset(guest_roster_skill, 0, RosterReserveSlots * RosterSkillBytes);
    memset(reserve_faces, 0, sizeof reserve_faces);
    restore_faces = 0;
}

void HookRosterNewCampaign(HookRegs *r)
{
    (void)r;
    HostRosterReserveReset();
    HostRelVoicesReset();
}

/* Keep the original eight-slot full result when the setting is off. */
void HookRosterRecruitCheck(HookRegs *r)
{
    if (!HostRosterExpanded()) return;
    unsigned limit = expansion_enabled() ? RosterTotalSlots : RosterFieldSlots;
    r->eax = HostRosterCount() < limit ? 0 : RosterFieldSlots;
}

void HookRosterRecruitSlot(HookRegs *r)
{
    if (!HostRosterExpanded() || (r->eax & 0xff) < RosterFieldSlots) return;
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (G8(record + Active)) continue;
        memset(guest_ptr(record), 0, RosterRecordBytes);
        memset(guest_roster_skill[index - RosterFieldSlots], 0, RosterSkillBytes);
        r->eax = HostRosterActorSlot(index);
        HOOK_COUNT();
        return;
    }
}

/* loc_21B74 initializes hires on duty. Use the original Rest assignment for overflow. */
void HookRosterRecruitAssignment(HookRegs *r)
{
    if (!HostRosterExpanded()) return;
    unsigned on_duty = 0;
    for (unsigned index = 0; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (record != r->ebp && G8(record + Active) && !G8(record + Assignment)) ++on_duty;
    }
    if (r->esi >= RosterFirstReserve || on_duty >= RosterFieldSlots) G8(r->ebp + Assignment) = Rest;
}

void HookRosterCountPending(HookRegs *r)
{
    unsigned count = 0;
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (G8(record + Active) && G8(record + Pending) == 1) ++count;
    }
    G32(HOOK_ESP(r) + 0x74) += count;
}

void HookRosterConfirmPending(HookRegs *r)
{
    (void)r;
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (!G8(record + Active) || G8(record + Pending) != 1) continue;
        G8(record + Pending) = 0;
        guest_profiles[G8(record + Profile) * ProfileSize + Availability] = Confirmed;
        ++G8(GL(loc_22A03D));
        HOOK_COUNT();
    }
}

void HookRosterCancelPending(HookRegs *r)
{
    int redraw = 0;
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (!G8(record + Active) || G8(record + Pending) != 1) continue;
        HookRegs args = *r;
        args.eax = HostRosterActorSlot(index);
        args.ebx = args.edx = 0;
        host_guest_call(&args, GL(loc_5097C), 0, NULL);
        redraw = 1;
    }
    if (redraw) {
        HookRegs args = *r;
        host_guest_call(&args, GL(loc_21B3C), 0, NULL);
    }
}

static unsigned reserve_matches(unsigned profile, int pending_only)
{
    unsigned count = 0;
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (G8(record + Active) && G8(record + Profile) == profile &&
            (!pending_only || G8(record + Pending))) ++count;
    }
    return count;
}

void HookRosterProfileOnTeam(HookRegs *r)
{
    unsigned count = (r->eax & 0xff) + reserve_matches(r->ebx & 0xff, 0);
    r->eax = (r->eax & 0xffff0000) | count * 0x101;
}

void HookRosterProfilePending(HookRegs *r)
{
    r->eax += reserve_matches(r->ebx & 0xff, 1);
}

static void exchange(void *first, void *second, unsigned size)
{
    unsigned char temp[sizeof reserve_faces[0]];
    memcpy(temp, first, size);
    memcpy(first, second, size);
    memcpy(second, temp, size);
}

/* Called before field actor setup, while only the office roster owns these records. */
void HookRosterPackDeployment(HookRegs *r)
{
    if (!HostRosterHasReserves()) return;
    HostRosterEnsureFaces(r);
    unsigned field = 0;
    for (unsigned reserve = RosterFieldSlots; reserve < RosterTotalSlots; ++reserve) {
        uint32_t away = HostRosterRecord(reserve);
        if (!G8(away + Active) || !G8(away + Health) || G8(away + Pending) ||
            G8(away + Assignment) != 0) continue;
        while (field < RosterFieldSlots) {
            uint32_t home = HostRosterRecord(field);
            if (!G8(home + Active) || !G8(home + Health) || G8(home + Assignment) != 0) break;
            ++field;
        }
        if (field == RosterFieldSlots) break;
        uint32_t home = HostRosterRecord(field);
        exchange(guest_ptr(home), guest_ptr(away), RosterRecordBytes);
        G8(home + Slot) = (unsigned char)field;
        G8(away + Slot) = (unsigned char)HostRosterActorSlot(reserve);
        exchange(guest_ptr(GL(loc_22A15A) + field * RosterSkillBytes),
                 guest_roster_skill[reserve - RosterFieldSlots], RosterSkillBytes);
        exchange(guest_ptr(G32(GL(loc_93428) + field * 4)),
                 reserve_faces[reserve - RosterFieldSlots], sizeof reserve_faces[0]);
        HostDetailedPortraitSwapCaches(field, reserve);
        HOOK_COUNT();
        ++field;
    }
}

void HostRosterEnsureFaces(HookRegs *r)
{
    if (!restore_faces) return;
    restore_faces = 0;
    uint32_t previous_sheet = G32(GL(loc_93E60));
    uint32_t previous_size = G32(GL(loc_229D18));
    uint8_t previous_loaded = G8(GL(loc_9344B));
    G32(GL(loc_93E60)) = guest_addr(reserve_face_sheet);
    G8(GL(loc_9344B)) = 0;
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (!G8(record + Active)) continue;
        HookRegs args = *r;
        args.eax = HostRosterActorSlot(index);
        args.edx = G8(record + Profile);
        host_guest_call(&args, GL(loc_286C4), 0, NULL);
    }
    G32(GL(loc_93E60)) = previous_sheet;
    G32(GL(loc_229D18)) = previous_size;
    G8(GL(loc_9344B)) = previous_loaded;
}

void HostRosterReserveSave(HookRegs *r)
{
    static unsigned char block[12 + ReservePayloadBytes];
    uint32_t length = 0;
    for (unsigned index = RosterFieldSlots; index < RosterTotalSlots; ++index) {
        uint32_t record = HostRosterRecord(index);
        if (!G8(record + Active)) continue;
        unsigned char *entry = block + 12 + length;
        entry[0] = (unsigned char)(index - RosterFieldSlots);
        memcpy(entry + 1, guest_ptr(record), RosterRecordBytes);
        /* Reserve records never resume an in-field animation. */
        memset(entry + 1 + Animation, 0, 4);
        memcpy(entry + 1 + RosterRecordBytes, guest_roster_skill[entry[0]], RosterSkillBytes);
        length += ReserveEntryBytes;
    }
    if (!length) return;
    memcpy(block, RosterReserveSaveMark, 8);
    memcpy(block + 8, &length, sizeof length);
    HostCampaignWrite(r, block, 12 + length);
}

int HostRosterReserveLoad(HookRegs *r, uint32_t length)
{
    static unsigned char payload[ReservePayloadBytes];
    if (!length || length > sizeof payload || length % ReserveEntryBytes ||
        !HostCampaignRead(r, payload, length)) return 0;
    unsigned char seen[RosterReserveSlots] = {0};
    for (unsigned pos = 0; pos < length; pos += ReserveEntryBytes) {
        const unsigned char *entry = payload + pos;
        if (entry[0] >= RosterReserveSlots || seen[entry[0]] || !entry[1 + Active] ||
            entry[1 + Profile] >= 99) return 0;
        seen[entry[0]] = 1;
    }
    for (unsigned pos = 0; pos < length; pos += ReserveEntryBytes) {
        const unsigned char *entry = payload + pos;
        unsigned index = RosterFieldSlots + entry[0];
        uint32_t record = HostRosterRecord(index);
        memcpy(guest_ptr(record), entry + 1, RosterRecordBytes);
        G8(record + Slot) = (unsigned char)HostRosterActorSlot(index);
        G32(record + Animation) = 0;
        memcpy(guest_roster_skill[entry[0]], entry + 1 + RosterRecordBytes, RosterSkillBytes);
    }
    restore_faces = 1;
    return 1;
}
