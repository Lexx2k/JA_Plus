/* Extensions following the final native campaign block in office and tactical saves.
 * Preserve the historical order and omissions: old builds must be able to read new saves. */
#include "host-campaign-save.h"
#include "host-campaign-scripts.h"
#include "host-expanded-roster.h"
#include "host-maps.h"
#include "host-mods-fields.h"
#include "host-merc-packs.h"
#include "host-zoom.h"
#include "host-sneak.h"
#include <stdio.h>
#include <string.h>

GUEST_LABEL(loc_92F54);
GUEST_LABEL(loc_758AD);
GUEST_LABEL(loc_75FE3);
GUEST_LABEL(loc_FA958);
extern unsigned char guest_profiles[];
void HostGroupReset(void);

static const unsigned char mark[8] = { 'M', 'I', 'C', 'K', 'Y', 1, 0, 0 };
enum { HeaderBytes = 12, StockOffset = CampaignHistoryBytes + 2,
       MaxPayload = StockOffset + CampaignMaxStockNodes * 3 + CampaignSellingBytes +
                    HostPatrolSaveBytes + HostTrapSaveBytes + HostBloodSaveBytes + SneakSaveBytes };

static int transfer(HookRegs *r, unsigned char *bytes, unsigned length, uint32_t routine)
{
    HookRegs args = *r;
    args.eax = guest_addr(bytes);
    args.edx = length;
    args.ebx = 1;
    args.ecx = G32(GL(loc_92F54));
    host_guest_call(&args, routine, 0, NULL);
    return args.eax == 1;
}

int HostCampaignRead(HookRegs *r, unsigned char *bytes, unsigned size)
{
    return transfer(r, bytes, size, GL(loc_758AD));
}

int HostCampaignWrite(HookRegs *r, unsigned char *bytes, unsigned size)
{
    return transfer(r, bytes, size, GL(loc_75FE3));
}

enum { RosterCount = DATA_CUSTOM_MERC_ID - DATA_FIRST_ADDED_MERC,
       RosterEntryBytes = 1 + DATA_MERC_RECORD, RosterPayloadBytes = RosterCount * RosterEntryBytes };
static const unsigned char roster_mark[8] = { 'J','A','R','O','S','T','R',1 };
static unsigned char roster_defaults[RosterCount][DATA_MERC_RECORD];
static unsigned char *const added_profiles = guest_profiles + DATA_FIRST_ADDED_MERC * DATA_MERC_RECORD;

/* loc_379B4 has just loaded NEWPROF.EDT, before any campaign or save is applied. */
void HookRosterDefaults(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    memcpy(roster_defaults, added_profiles, sizeof roster_defaults);
    HostMercPacksReset(0);
    HostWpnVegReset();
    HostLockDamageReset();
}

static void save_roster(HookRegs *r)
{
    static unsigned char block[HeaderBytes + RosterPayloadBytes];
    uint32_t length = 0;
    for (unsigned index = 0; index < RosterCount; ++index) {
        if (HostMercPackBound(DATA_FIRST_ADDED_MERC + index)) continue;
        const unsigned char *profile = added_profiles + index * DATA_MERC_RECORD;
        if (!memcmp(profile, roster_defaults[index], DATA_MERC_RECORD)) continue;
        unsigned char *entry = block + HeaderBytes + length;
        entry[0] = (unsigned char)(DATA_FIRST_ADDED_MERC + index);
        memcpy(entry + 1, profile, DATA_MERC_RECORD);
        length += RosterEntryBytes;
    }
    if (!length) return;
    memcpy(block, roster_mark, sizeof roster_mark);
    memcpy(block + sizeof roster_mark, &length, sizeof length);
    HostCampaignWrite(r, block, HeaderBytes + length);
}

/* Old saves have the team but no added profiles. Native shopping-list and
 * checkout code (loc_220D9 / loc_21024) records pending/confirmed in +0x19D.
 * A dead teammate still occupies their slot until native corpse cleanup. */
static void restore_legacy_hires(void)
{
    for (unsigned slot = 0; slot < HostRosterCapacity(); ++slot) {
        uint32_t merc = HostRosterRecord(slot);
        unsigned id = G8(merc + 0x179);
        if (id < DATA_FIRST_ADDED_MERC || id >= DATA_CUSTOM_MERC_ID || !G8(merc + 0x182)) continue;
        guest_profiles[id * DATA_MERC_RECORD + 75] = G8(merc + 0x19d) == 1 ? 50 : 100;
    }
}

int HostMercPackTeamMember(unsigned id)
{
    uint32_t team = GL(loc_FA958);
    if (!team) return 0;
    for (unsigned slot = 0; slot < HostRosterCapacity(); ++slot) {
        uint32_t merc = HostRosterRecord(slot);
        if (G8(merc + 0x182) && G8(merc + 0x179) == id) return 1;
    }
    return 0;
}

static int load_roster(HookRegs *r, uint32_t length)
{
    static unsigned char payload[RosterPayloadBytes];
    if (!length || length > sizeof payload || length % RosterEntryBytes ||
        !HostCampaignRead(r, payload, length)) return 0;
    unsigned char seen[RosterCount] = {0};
    for (unsigned pos = 0; pos < length; pos += RosterEntryBytes) {
        unsigned id = payload[pos];
        if (id < DATA_FIRST_ADDED_MERC || id >= DATA_CUSTOM_MERC_ID ||
            seen[id - DATA_FIRST_ADDED_MERC]) return 0;
        seen[id - DATA_FIRST_ADDED_MERC] = 1;
    }
    for (unsigned pos = 0; pos < length; pos += RosterEntryBytes)
        memcpy(guest_profiles + payload[pos] * DATA_MERC_RECORD, payload + pos + 1, DATA_MERC_RECORD);
    return 1;
}

void HookCampaignSave(HookRegs *r)
{
    HOOK_COUNT();
    static unsigned char block[HeaderBytes + MaxPayload];
    unsigned char *payload = block + HeaderBytes;
    memset(block, 0, sizeof block);
    memcpy(block, mark, sizeof mark);
    unsigned count = HostMickyEncode(payload);
    unsigned char *p = payload + StockOffset + count * 3 + CampaignSellingBytes;
    p += HostMapSavePatrols(p);
    p += HostMapSaveTraps(p);
    p += HostBloodSave(p);
    p += HostSneakSave(p);
    uint32_t size = (uint32_t)(p - payload);
    memcpy(block + 8, &size, sizeof size);
    if (HostCampaignWrite(r, block, HeaderBytes + size) && HostCustomMercSave(r)) {
        save_roster(r);
        HostWpnVegSave(r);
        HostRosterReserveSave(r);
        HostMercPacksSave(r);
        HostLockDamageSave(r);
        HostCampaignScriptsSave(r);
        HostRelVoicesSave(r);
    }
}

static void load_legacy_block(HookRegs *r)
{
    unsigned char header[HeaderBytes];
    static unsigned char payload[MaxPayload];
    if (!HostCampaignRead(r, header, sizeof header) || memcmp(header, mark, sizeof mark)) {
        HostMickyDecode(r, NULL, 0, NULL);
        return;
    }
    uint32_t size;
    memcpy(&size, header + 8, sizeof size);
    if (size < StockOffset || size > MaxPayload || !HostCampaignRead(r, payload, size)) {
        fprintf(stderr, "Micky: the Micky block of this save is damaged, ignored\n");
        return;
    }
    unsigned count = payload[CampaignHistoryBytes] | (unsigned)payload[CampaignHistoryBytes + 1] << 8;
    if (count > (size - StockOffset) / 3) count = (size - StockOffset) / 3;
    const unsigned char *p = payload + StockOffset + count * 3;
    size_t left = (size_t)(payload + size - p);
    const unsigned char *selling = NULL;
    if (left >= CampaignSellingBytes && !memcmp(p, "SEL", 3)) {
        selling = p;
        p += CampaignSellingBytes;
        left -= CampaignSellingBytes;
        size_t used = HostMapLoadPatrols(p, left);
        p += used;
        left -= used;
        used = HostMapLoadTraps(p, left);
        p += used;
        left -= used;
        if (left == SneakSaveBytes || left == HostBloodSaveBytes + SneakSaveBytes)
            HostSneakLoad(p + left - SneakSaveBytes, SneakSaveBytes);
        HostBloodLoad(p, left);
    }
    HostMickyDecode(r, payload, count, selling);
}

void HookCampaignLoad(HookRegs *r)
{
    HOOK_COUNT();
    HostMapResetPatrols();
    HostCampaignScriptsReset();
    HostMapLoadTraps(NULL, 0);
    HostBloodLoad(NULL, 0);
    HostSneakLoad(NULL, 0);
    HostMickyResetSave();
    load_legacy_block(r);
    HostRelVoicesReset();
    HostGroupReset();
    HostRosterReserveReset();
    HostMercPacksClear();
    memcpy(added_profiles, roster_defaults, sizeof roster_defaults);
    HostWpnVegReset();
    HostLockDamageReset();
    int have_roster = 0, have_packs = 0;
    unsigned char header[HeaderBytes];
    if (HostCustomMercLoad(r)) for (int i = 0; i < 7 && HostCampaignRead(r, header, sizeof header); ++i) {
        uint32_t length;
        memcpy(&length, header + 8, sizeof length);
        if (!memcmp(header, roster_mark, sizeof roster_mark)) {
            have_roster = load_roster(r, length);
            if (!have_roster) break;
        } else if (!memcmp(header, CampaignVegMark, 8)) {
            HostWpnVegLoad(r, length);
        } else if (!memcmp(header, RosterReserveSaveMark, 8)) {
            if (!HostRosterReserveLoad(r, length)) break;
        } else if (!memcmp(header, MercPackSaveMark, 8)) {
            int loaded = HostMercPacksLoad(r, length);
            have_packs = 1;
            if (!loaded) break;
        } else if (!memcmp(header, CampaignLockMark, 8)) {
            if (!HostLockDamageLoad(r, length)) break;
        } else if (!memcmp(header, CampaignScriptSaveMark, 8)) {
            if (!HostCampaignScriptsRestore(r, length)) break;
        } else if (!memcmp(header, CampaignRelMark, 8)) {
            if (!HostRelVoicesLoad(r, length)) break;
        } else break;
    }
    if (!have_roster) restore_legacy_hires();
    if (!have_packs) HostMercPacksReset(1);
}
