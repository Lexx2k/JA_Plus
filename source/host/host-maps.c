#include "host-text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-maps.h"
#include "host-hook.h"
#include "host-sys.h"
extern const char *HostModsDataDir(void);
extern unsigned int guest_map_player_starts[60];
extern unsigned char guest_map_supply_table[];
extern unsigned char guest_items[];
extern unsigned char guest_wx[];

enum { SectorCount = 60, TerrainSize = 15681, CampaignOffset = 0x40, HeaderSize = 8,
       ItemSize = 14, CrateSize = 4, MaxItemSlots = 11, MaxCrateSlots = 10,
       ItemAsset = HostMapAssetEnemies + 1, CrateAsset = ItemAsset + SectorCount,
       DoorLockOffset = 0xb8, DoorLockSize = 48, DoorLockFlag = 1, EnemyFlag = 2, PlayerFlag = 4, DropFlag = 8, EnemyCountFlag = 16,
       CrateLockOffset = DoorLockOffset + SectorCount * DoorLockSize, CrateLockSize = 40,
       MapExtensionRoutes = 1, MapExtensionTraps = 2,
       Enemies = 16, EnemyStartBytes = 6, EnemySectorSize = 11928, EnemyRecordSize = 512, EnemyGridOffset = 0x114,
       DropActors = 8, DropSlots = 5, DropItemSize = 12, DropEntrySize = 13,
       MapItemFlag = 32, MapItemOffset = 0x2000, MapItemBytes = EnemySectorSize - MapItemOffset, SupplyBytes = 11 * 8,
       EquipmentFlag = 64, Hands = 2, ProfileFlag = 128, ProfileFields = 14,
       Launcher = 1, Mortar = 2, MortarShell = 143, FirstReserve = 0x54,
       MagnumAmmo = 57, Redhawk = 136, ModifiedRedhawk = 137, RedhawkAmmo = 142 };
static unsigned char terrain[SectorCount][TerrainSize];
static unsigned char tree_totals[SectorCount];
static unsigned char item_data[SectorCount][MaxItemSlots * ItemSize];
static unsigned char crate_data[SectorCount][MaxCrateSlots * CrateSize];
static size_t item_lengths[SectorCount], crate_lengths[SectorCount];
static unsigned char door_locks[SectorCount][DoorLockSize];
static unsigned char crate_locks[SectorCount][CrateLockSize];
static int has_crate_locks[SectorCount];
static int has_door_locks[SectorCount], has_enemies[SectorCount - 1];
static unsigned char enemy_positions[SectorCount - 1][Enemies * EnemyStartBytes];
static unsigned char drop_overrides[SectorCount][DropActors][DropSlots][DropEntrySize];
static int has_drop_overrides[SectorCount];
static unsigned char equipment[SectorCount - 1][DropActors][Hands][2];
static int has_equipment[SectorCount - 1];
static unsigned char roster_drop_ammo[SectorCount - 1][DropActors][DropSlots][DropItemSize];
static unsigned char enemy_profiles[SectorCount - 1][DropActors][ProfileFields];
static int has_profiles[SectorCount - 1];
enum { PatrolPoints = 9, PatrolRecordBytes = 1 + 2 * PatrolPoints };
enum { GuardOrder = 5, PointPatrolOrder = 6 };
static unsigned char patrol_routes[SectorCount - 1][Enemies][PatrolRecordBytes];
enum { TrapSlots = 50, TrapBytes = 6, TrapMaskBytes = (TrapSlots + 7) / 8,
       ItemTrap = 1, LinkedCharge = 2, LinkedSwitch = 3, LinkedStepTrigger = 4 };
static unsigned char map_traps[SectorCount - 1][TrapSlots][TrapBytes];
static unsigned char spent_traps[SectorCount - 1][TrapMaskBytes];
static unsigned char trap_count[SectorCount - 1];
static unsigned char map_items[SectorCount - 1][MapItemBytes];
static int has_map_items[SectorCount - 1];
static int installed[SectorCount], shown[SectorCount], any;
unsigned char host_map_enemy_counts[SectorCount];

static int ValidMapItems(const unsigned char *data, size_t bytes)
{
    if (bytes == SupplyBytes) {
        for (unsigned int at = 0; at < SupplyBytes; at += 8) {
            unsigned int grid = data[at] | ((unsigned int)data[at + 1] << 8);
            if (data[at + 3] || data[at + 5] || data[at + 4] > 127 ||
                (data[at + 2] && grid >= 3136)) return 0;
        }
    } else {
        for (unsigned int i = 0; i < 3136; ++i) {
            unsigned int slot = data[i];
            if (slot != 255 && (slot >= 50 || !data[3136 + 12 * slot])) return 0;
        }
    }
    return 1;
}

/* The file in memory, read piece by piece in its order. */
enum { MapFileLimit = 1 << 20 };   /* far above the largest valid override */
typedef struct { const unsigned char *data; size_t size, at; } MapReader;

static int Take(MapReader *file, void *out, size_t bytes)
{
    if (file->size - file->at < bytes) return 0;
    memcpy(out, file->data + file->at, bytes);
    file->at += bytes;
    return 1;
}

static uint16_t patrol_point(const unsigned char *route, unsigned int index)
{
    const unsigned char *tile = route + 1 + index * 2;
    return (uint16_t)(tile[0] | (tile[1] << 8));
}

static int read_patrol_routes(MapReader *file, unsigned int sector)
{
    unsigned char routes[Enemies][PatrolRecordBytes];
    if (!Take(file, routes, sizeof routes)) return 0;
    for (unsigned int i = 0; i < Enemies; ++i) {
        if (routes[i][0] > PatrolPoints) return 0;
        for (unsigned int point = 0; point < routes[i][0]; ++point)
            if (patrol_point(routes[i], point) >= 3136) return 0;
    }
    memcpy(patrol_routes[sector], routes, sizeof routes);
    return 1;
}

static unsigned int trap_tile(const unsigned char *row)
{
    return row[0] | ((unsigned int)row[1] << 8);
}

static int read_map_traps(MapReader *file, unsigned int sector)
{
    unsigned char rows[TrapSlots][TrapBytes];
    unsigned char seen[3136] = {0}, groups[4] = {0};
    if (!Take(file, rows, sizeof rows)) return 0;
    unsigned int count = 0;
    for (unsigned int i = 0; i < TrapSlots; ++i) {
        const unsigned char *row = rows[i];
        unsigned int tile = trap_tile(row), item = row[2], kind = row[3], level = row[4], channel = row[5];
        if (!kind) continue;
        if (tile >= 3136 || seen[tile] || !item || level > 100 || channel > 3) return 0;
        if (kind == ItemTrap) {
            if (!level || channel || item == 17 || item == 18 || item == 19 || item == 44) return 0;
        } else if (kind == LinkedCharge) {
            if (!level || !channel || item != 33) return 0;
            groups[channel] |= 1;
        } else if (kind == LinkedSwitch || kind == LinkedStepTrigger) {
            if (level || !channel || item != 64) return 0;
            groups[channel] |= 2;
        } else return 0;
        seen[tile] = 1;
        memcpy(map_traps[sector][count++], row, TrapBytes);
    }
    for (unsigned int i = 1; i < 4; ++i) if (groups[i] && groups[i] != 3) return 0;
    trap_count[sector] = (unsigned char)count;
    return 1;
}

void HostMapsLoad(void)
{
    const char *root = HostModsDataDir();
    if (!root || !*root) return;

    for (unsigned int sector = 0; sector < SectorCount; ++sector) {
        char path[HOST_MAX_PATH];
        if (host_snprintf(path, sizeof path, "%s" HOST_SEP "maps" HOST_SEP "sector-%02u.jam", root, sector + 1) < 0) return;
        unsigned char *data = NULL;
        size_t size = 0;
        int opened = host_read_file(path, MapFileLimit, &data, &size);
        if (!opened) continue;
        MapReader file = { data, opened > 0 ? size : 0, 0 };
        unsigned char header[HeaderSize];
        int header_read = opened > 0 && Take(&file, header, HeaderSize);
        int crate_override = header_read && memcmp(header, "JAM4", 4) == 0;
        int legacy_traps = header_read && memcmp(header, "JAM3", 4) == 0;
        unsigned char extensions = 0;
        int extension_valid = !crate_override || (Take(&file, &extensions, 1) &&
            !(extensions & ~(MapExtensionRoutes | MapExtensionTraps)));
        int has_traps = legacy_traps || (extensions & MapExtensionTraps);
        int has_routes = legacy_traps || (extensions & MapExtensionRoutes) ||
            (header_read && memcmp(header, "JAM2", 4) == 0);
        int valid = header_read && extension_valid &&
            (memcmp(header, "JAM1", 4) == 0 || crate_override || has_routes) &&
            (sector < SectorCount - 1 || (!has_routes && !has_traps)) &&
            header[5] <= MaxItemSlots && header[6] <= MaxCrateSlots &&
            (sector < SectorCount - 1 || !(header[7] & (EnemyFlag | EnemyCountFlag | EquipmentFlag | ProfileFlag)));
        size_t items = valid ? header[5] * ItemSize : 0;
        size_t crates = valid ? header[6] * CrateSize : 0;
        size_t locks = valid && (header[7] & DoorLockFlag) ? DoorLockSize : 0;
        size_t positions = valid && (header[7] & EnemyFlag) ? Enemies * EnemyStartBytes : 0;
        size_t start_size = valid && (header[7] & PlayerFlag) ? 2 : 0;
        size_t drops = valid && (header[7] & DropFlag) ? sizeof drop_overrides[sector] : 0;
        size_t count_size = valid && (header[7] & EnemyCountFlag) ? 1 : 0;
        size_t item_size = valid && (header[7] & MapItemFlag) ? (sector == SectorCount - 1 ? SupplyBytes : MapItemBytes) : 0;
        size_t equipment_size = valid && (header[7] & EquipmentFlag) ? sizeof equipment[0] : 0;
        size_t profile_size = valid && (header[7] & ProfileFlag) ? sizeof enemy_profiles[0] : 0;
        unsigned short player_start = 0;
        unsigned char start_bytes[2] = { 0, 0 };   /* little-endian in the file */
        unsigned char enemy_count = 0;
        unsigned char map_item_data[MapItemBytes];
        size_t route_size = has_routes ? sizeof patrol_routes[0] : 0;
        size_t trap_size = has_traps ? sizeof map_traps[0] : 0;
        size_t crate_lock_size = crate_override ? CrateLockSize : 0;
        valid = valid && size == file.at + TerrainSize + items + crates + locks + positions + start_size + drops + count_size + item_size + equipment_size + profile_size + route_size + trap_size + crate_lock_size &&
            Take(&file, terrain[sector], TerrainSize) &&
            terrain[sector][TerrainSize - 1] <= 9 &&
            (!items || Take(&file, item_data[sector], items)) &&
            (!crates || Take(&file, crate_data[sector], crates)) &&
            (!locks || Take(&file, door_locks[sector], locks)) &&
            (!positions || Take(&file, enemy_positions[sector], positions)) &&
            (!start_size || (Take(&file, start_bytes, start_size) &&
                              (player_start = (unsigned short)(start_bytes[0] | (start_bytes[1] << 8))) < 3136)) &&
            (!drops || Take(&file, drop_overrides[sector], drops)) &&
            (!count_size || (Take(&file, &enemy_count, count_size) && enemy_count >= 1 && enemy_count <= DropActors)) &&
            (!item_size || (Take(&file, map_item_data, item_size) && ValidMapItems(map_item_data, item_size))) &&
            (!equipment_size || Take(&file, equipment[sector], equipment_size)) &&
            (!profile_size || Take(&file, enemy_profiles[sector], profile_size)) &&
            (!route_size || read_patrol_routes(&file, sector)) && (!trap_size || read_map_traps(&file, sector)) &&
            (!crate_lock_size || Take(&file, crate_locks[sector], crate_lock_size));
        free(data);
        if (!valid) {
            if (sector < SectorCount - 1) memset(patrol_routes[sector], 0, sizeof patrol_routes[sector]);
            fprintf(stderr, "Ignored invalid map override %s\n", path);
            continue;
        }
        tree_totals[sector] = header[4];
        item_lengths[sector] = items;
        crate_lengths[sector] = crates;
        has_door_locks[sector] = locks != 0;
        has_crate_locks[sector] = crate_override;
        if (positions) has_enemies[sector] = 1;
        if (start_size) guest_map_player_starts[sector] = player_start;
        has_drop_overrides[sector] = drops != 0;
        host_map_enemy_counts[sector] = enemy_count;
        if (equipment_size) has_equipment[sector] = 1;
        if (profile_size) has_profiles[sector] = 1;
        if (item_size == SupplyBytes) memcpy(guest_map_supply_table, map_item_data, SupplyBytes);
        if (item_size == MapItemBytes) {
            memcpy(map_items[sector], map_item_data, MapItemBytes);
            has_map_items[sector] = 1;
        }
        installed[sector] = any = 1;
        fprintf(stderr, "Loaded map override for sector %u, campaign tree total %u\n",
                sector + 1, (unsigned int)tree_totals[sector]);
    }
}

static unsigned int SetEnemyItem(unsigned char *record, unsigned int id)
{
    if (id && !guest_items[id * 12 + 4]) return 0;
    memset(record, 0, DropItemSize);
    record[0] = (unsigned char)id;
    return id != 0;
}

static unsigned int LaunchMode(unsigned int weapon)
{
    return guest_wx[16 * weapon + 5];
}

static int CompatibleAmmo(unsigned int mode, unsigned int item)
{
    if (mode == Mortar) return item == MortarShell;
    return mode == Launcher && (item == 22 || item == 24 || item == 26 || item == 28);
}

static int EnemyCanUseAmmo(unsigned int sector, unsigned int slot, const unsigned char *soldier, unsigned int item)
{
    for (unsigned int hand = 0; hand < Hands; ++hand) {
        if (CompatibleAmmo(LaunchMode(soldier[hand * DropItemSize]), item)) return 1;
        if (sector < SectorCount - 1 && has_equipment[sector] && equipment[sector][slot][hand][0] == 1 &&
            CompatibleAmmo(LaunchMode(equipment[sector][slot][hand][1]), item)) return 1;
    }
    return 0;
}

/* Units 99 ("one item", written while the item was not stackable, e.g. mortar shells of older maps)
 * count as one piece of a stackable item. */
static unsigned int StackUnits(const unsigned char *item)
{
    return item[1] > 5 && guest_items[item[0] * DropItemSize + 4] > 1 ? 1 : item[1];
}

static int ValidDropItem(const unsigned char *item)
{
    if (!item[0]) return 1;
    unsigned int capacity = guest_items[item[0] * DropItemSize + 4], units = StackUnits(item);
    return capacity && item[1] <= 127 && (capacity == 1 || (units && units <= HOST_MIN(capacity, 5)));
}

/* A reserve record just copied from the map data: a stack of at most min(stack size, 5) pieces; a
 * former single item becomes one piece. The further pieces get the condition of the first (all of
 * them, or with only_missing those that have none). */
static void SettleReserve(unsigned char *reserve, int only_missing)
{
    unsigned int capacity = guest_items[reserve[0] * DropItemSize + 4];
    if (capacity <= 1) return;
    if (reserve[1] > 5) memset(reserve + 8, 0, 4);
    reserve[1] = (unsigned char)HOST_MIN(StackUnits(reserve), HOST_MIN(capacity, 5));
    for (unsigned int round = 2; round <= reserve[1]; ++round)
        if (!only_missing || !reserve[6 + round]) reserve[6 + round] = reserve[2];
}

static int CarriesRedhawk(const unsigned char *soldier)
{
    const unsigned int main = soldier[0], secondary = soldier[DropItemSize];
    return main == Redhawk || main == ModifiedRedhawk || secondary == Redhawk || secondary == ModifiedRedhawk;
}

static void MatchRedhawkDropAmmo(unsigned char *soldier, unsigned int quest_item)
{
    if (!CarriesRedhawk(soldier) || !guest_items[RedhawkAmmo * DropItemSize + 4]) return;
    for (unsigned int slot = 0; slot < DropSlots; ++slot) {
        unsigned char *item = soldier + FirstReserve + slot * DropItemSize;
        if (item[0] == MagnumAmmo && !(slot == 2 && quest_item == MagnumAmmo)) item[0] = RedhawkAmmo;
    }
}

void HostMapCaptureRosterAmmoImpl(unsigned int sector, unsigned int slot, const unsigned char *soldier)
{
    if (sector >= SectorCount - 1 || slot >= DropActors || !has_equipment[sector]) return;
    for (unsigned int i = 0; i < DropSlots; ++i) {
        unsigned char *saved = roster_drop_ammo[sector][slot][i];
        const unsigned char *item = soldier + FirstReserve + i * DropItemSize;
        if (item[0] == MagnumAmmo && item[1] && ValidDropItem(item)) memcpy(saved, item, DropItemSize);
        else saved[0] = 0;
    }
}

unsigned int HostMapEnemyEquipmentImpl(unsigned int sector, unsigned int slot, unsigned char *soldier)
{
    if (sector >= SectorCount - 1 || slot >= DropActors) return 0;
    unsigned int changed = 0;
    if (has_equipment[sector]) {
        for (unsigned int hand = 0; hand < Hands; ++hand) {
            const unsigned char *edit = equipment[sector][slot][hand];
            if (edit[0] == 1) changed |= SetEnemyItem(soldier + hand * DropItemSize, edit[1]) << hand;
        }
    }
    if (CarriesRedhawk(soldier) && guest_items[RedhawkAmmo * DropItemSize + 4]) {
        for (unsigned int i = 0; i < DropSlots; ++i) {
            const unsigned char *saved = roster_drop_ammo[sector][slot][i];
            if (saved[0] && (!has_drop_overrides[sector] || drop_overrides[sector][slot][i][0] != 1)) {
                memcpy(soldier + FirstReserve + i * DropItemSize, saved, DropItemSize);
            }
            roster_drop_ammo[sector][slot][i][0] = 0;
        }
    }
    if (has_profiles[sector]) {
        const unsigned char *p = enemy_profiles[sector][slot];
        static const unsigned short offsets[] = {0x1a1, 0x1d4, 0x1d3, 0x183, 0x184, 0x191, 0x18b, 0x18c, 0x18d, 0x18f, 0x192};
        static const unsigned char minimum[] = {1, 0, 0, 1, 1, 0, 1, 1, 0, 0, 1};
        static const unsigned char maximum[] = {8, 4, 5, 100, 100, 100, 100, 100, 100, 100, 9};
        for (unsigned int i = 0; i < (sizeof offsets / sizeof offsets[0]); ++i) {
            if (p[i] >= minimum[i] && p[i] <= maximum[i]) soldier[offsets[i]] = p[i];
        }
        if (p[1] == GuardOrder) soldier[0x1d4] = 0; /* stationary outside the guard's patrol search */
        if (p[1] == PointPatrolOrder) soldier[0x1d4] = 2; /* far patrol when the route is unavailable */
        if (p[0] >= 1 && p[0] <= 8) soldier[0x1a2] = soldier[0x1a1];
        if (p[3] <= 100 || p[4] <= 100) {
            if (p[4] == 255 && soldier[0x183] > soldier[0x184]) soldier[0x184] = soldier[0x183];
            if (soldier[0x183] > soldier[0x184]) soldier[0x183] = soldier[0x184];
            changed |= 32;
        }
        static const unsigned char armour_offsets[] = {0x18, 0x3c, 0x48};
        for (unsigned int i = 0; i < (sizeof armour_offsets / sizeof armour_offsets[0]); ++i) {
            if (p[11 + i] != 255) changed |= SetEnemyItem(soldier + armour_offsets[i], p[11 + i]) << (2 + i);
        }
    }
    if (has_drop_overrides[sector]) {
        for (unsigned int i = 0; i < DropSlots; ++i) {
            const unsigned char *edit = drop_overrides[sector][slot][i];
            if (edit[0] != 1 || !ValidDropItem(edit + 1)) continue;
            unsigned char *reserve = soldier + FirstReserve + i * DropItemSize;
            if (EnemyCanUseAmmo(sector, slot, soldier, edit[1])) {
                memcpy(reserve, edit + 1, DropItemSize);
                SettleReserve(reserve, 0);
            } else if (EnemyCanUseAmmo(sector, slot, soldier, reserve[0])) {
                memset(reserve, 0, DropItemSize);
            }
        }
    }
    MatchRedhawkDropAmmo(soldier, 0);
    return changed;
}

static unsigned char *FindLauncherReserve(unsigned char *soldier, unsigned int mode)
{
    for (unsigned int slot = 0; slot < DropSlots; ++slot) {
        unsigned char *reserve = soldier + FirstReserve + slot * DropItemSize;
        const unsigned int id = reserve[0], count = StackUnits(reserve);
        if (CompatibleAmmo(mode, id) && count && count <= 5) return reserve;
    }
    return NULL;
}

/* The condition of the round taken from a reserve record: the last piece of a stack (the stack of
 * shells works as the grenade stack does). A non-stackable round is the whole record. */
static unsigned int RoundCondition(const unsigned char *reserve)
{
    const unsigned int count = StackUnits(reserve);
    return count <= 1 || guest_items[reserve[0] * DropItemSize + 4] <= 1 ? reserve[2] : reserve[6 + count];
}

/* 0 is a normal item, 1 can fire and 2 is an unloaded launcher without compatible ammunition. */
unsigned int HostEnemyLauncherAmmo(unsigned char *soldier, unsigned char *weapon, unsigned int load)
{
    const unsigned int mode = LaunchMode(weapon[0]);
    if (mode != Launcher && mode != Mortar) return 0;
    if (weapon[3]) return 1;
    if (soldier[0x17a] < 40 || soldier[0x17a] >= 48) return 2;
    unsigned char *reserve = FindLauncherReserve(soldier, mode);
    if (!reserve) return 2;
    if (load) {
        /* exactly one round goes into the weapon; the rest of a stack stays in the reserve */
        const unsigned int count = StackUnits(reserve);
        weapon[3] = reserve[0];
        weapon[4] = 1;
        weapon[5] = (unsigned char)RoundCondition(reserve);
        if (count <= 1 || guest_items[reserve[0] * DropItemSize + 4] <= 1) memset(reserve, 0, DropItemSize);
        else {
            reserve[6 + count] = 0;
            reserve[1] = (unsigned char)(count - 1);
        }
    }
    return 1;
}

unsigned int HostEnemyLauncherPayload(unsigned char *soldier)
{
    const unsigned int mode = LaunchMode(soldier[0]);
    if (mode != Launcher && mode != Mortar) return 0;
    if (soldier[3]) return soldier[3] | ((unsigned int)soldier[5] << 8);
    if (soldier[0x17a] < 40 || soldier[0x17a] >= 48) return 0;
    const unsigned char *reserve = FindLauncherReserve(soldier, mode);
    return reserve ? reserve[0] | (RoundCondition(reserve) << 8) : 0;
}

HostMapAsset HostMapsIdentify(const char *path)
{
    if (!any || !path || !*path) return HostMapAssetNone;
    if (path[1] == ':') {
        int drive = path[0] | 0x20;
        if (drive != 'c' && drive != 'd') return HostMapAssetNone;
        path += 2;
    }
    if (path[0] == '.' && (path[1] == '\\' || path[1] == '/')) path += 2;
    while (*path == '\\' || *path == '/') ++path;
    if (!host_strnicmp(path, "dat", 3) && (path[3] == '\\' || path[3] == '/')) {
        path += 4;
        if (!host_stricmp(path, "terrain.dat")) return HostMapAssetTerrain;
        if (!host_stricmp(path, "jagged.dat")) return HostMapAssetCampaign;
        if (!host_stricmp(path, "xra.dat")) return HostMapAssetEnemies;
    }
    if (host_strnicmp(path, "misc", 4) || (path[4] != '\\' && path[4] != '/')) return HostMapAssetNone;
    path += 5;
    unsigned int base, digits;
    if (!host_strnicmp(path, "item", 4)) {
        base = ItemAsset;
        digits = 4;
    } else if (!host_strnicmp(path, "crate", 5)) {
        base = CrateAsset;
        digits = 5;
    } else return HostMapAssetNone;

    if (path[digits] < '0' || path[digits] > '5' || path[digits + 1] < '0' ||
        path[digits + 1] > '9' || host_stricmp(path + digits + 2, ".bin")) return HostMapAssetNone;
    unsigned int i = (path[digits] - '0') * 10 + path[digits + 1] - '0';
    return (base == ItemAsset ? item_lengths[i] : crate_lengths[i]) ? base + i : HostMapAssetNone;
}

void HostMapsApplyRead(HostMapAsset asset, unsigned long offset, unsigned char *buffer, size_t length)
{
    if (!length) return;
    if (asset == HostMapAssetTerrain && offset < SectorCount * TerrainSize) {
        size_t end = HOST_MIN(offset + length, SectorCount * TerrainSize);
        for (size_t i = offset / TerrainSize; i <= (end - 1) / TerrainSize; ++i) {
            if (!installed[i]) continue;
            size_t record = i * TerrainSize;
            size_t from = HOST_MAX(offset, record), to = HOST_MIN(end, record + TerrainSize);
            memcpy(buffer + from - offset, terrain[i] + from - record, to - from);
            if (!shown[i]) {
                shown[i] = 1;
                fprintf(stderr, "Applied tactical map override for sector %u\n", (unsigned int)(i + 1));
            }
        }
    } else if (asset == HostMapAssetCampaign && offset < CrateLockOffset + CrateLockSize * SectorCount) {
        size_t end = offset + length;
        if (offset < CrateLockOffset) {
            for (size_t i = 0; i < SectorCount; ++i) {
                unsigned long at = CampaignOffset + 2 * (unsigned long)i;
                if (installed[i] && at >= offset && at - offset < length) buffer[at - offset] = tree_totals[i];
                if (!has_door_locks[i]) continue;
                size_t record = DoorLockOffset + DoorLockSize * i;
                size_t from = HOST_MAX(offset, record), to = HOST_MIN(end, record + DoorLockSize);
                if (from < to) memcpy(buffer + from - offset, door_locks[i] + from - record, to - from);
            }
        }
        size_t first_crate = HOST_MAX(offset, CrateLockOffset) - CrateLockOffset;
        size_t crate_end = HOST_MIN(end, CrateLockOffset + CrateLockSize * SectorCount);
        if (crate_end > CrateLockOffset) {
            for (size_t i = first_crate / CrateLockSize; i <= (crate_end - CrateLockOffset - 1) / CrateLockSize; ++i) {
                if (!has_crate_locks[i]) continue;
                size_t record = CrateLockOffset + CrateLockSize * i;
                size_t from = HOST_MAX(offset, record), to = HOST_MIN(crate_end, record + CrateLockSize);
                memcpy(buffer + from - offset, crate_locks[i] + from - record, to - from);
            }
        }
    } else if (asset == HostMapAssetEnemies && offset < (SectorCount - 1) * EnemySectorSize) {
        size_t end = HOST_MIN(offset + length, (SectorCount - 1) * EnemySectorSize);
        for (size_t sector = offset / EnemySectorSize; sector <= (end - 1) / EnemySectorSize; ++sector) {
            size_t base = sector * EnemySectorSize;
            if (has_enemies[sector]) {
                size_t first = base + EnemyGridOffset;
                for (size_t slot = 0; slot < Enemies; ++slot) {
                    size_t at = first + EnemyRecordSize * slot;
                    size_t from = HOST_MAX(offset, at), to = HOST_MIN(end, at + EnemyStartBytes);
                    if (from < to) memcpy(buffer + from - offset, enemy_positions[sector] + slot * EnemyStartBytes + from - at, to - from);
                }
            }
            if (has_map_items[sector]) {
                size_t at = base + MapItemOffset;
                size_t from = HOST_MAX(offset, at), to = HOST_MIN(end, at + MapItemBytes);
                if (from < to) memcpy(buffer + from - offset, map_items[sector] + from - at, to - from);
            }
        }
    } else if (asset >= ItemAsset && asset < CrateAsset + SectorCount) {
        unsigned int i = asset >= CrateAsset ? asset - CrateAsset : asset - ItemAsset;
        size_t bytes = asset >= CrateAsset ? crate_lengths[i] : item_lengths[i];
        if (offset < bytes) {
            const unsigned char *source = asset >= CrateAsset ? crate_data[i] : item_data[i];
            memcpy(buffer, source + offset, HOST_MIN(length, bytes - offset));
        }
    }
}

static void SpillChamberedRounds(unsigned char *soldier)
{
    for (unsigned int hand = 0; hand < Hands; ++hand) {
        unsigned char *weapon = soldier + hand * DropItemSize;
        const unsigned int mode = LaunchMode(weapon[0]), projectile = weapon[3];
        if (!CompatibleAmmo(mode, projectile)) continue;
        unsigned char *vacant = NULL;
        for (unsigned int slot = 0; slot < DropSlots; ++slot) {
            unsigned char *item = soldier + FirstReserve + slot * DropItemSize;
            if (item[0] == projectile && item[1] > 0 &&
                item[1] < HOST_MIN(guest_items[projectile * DropItemSize + 4], 5)) {
                ++item[1];
                item[6 + item[1]] = weapon[5];
                memset(weapon + 3, 0, 3);
                vacant = NULL;
                break;
            }
            if (!vacant && !item[0]) vacant = item;
        }
        if (vacant) {
            memset(vacant, 0, DropItemSize);
            vacant[0] = (unsigned char)projectile;
            vacant[1] = 1;
            vacant[2] = weapon[5];
            memset(weapon + 3, 0, 3);
        }
    }
}

void HostMapEnemyDropsImpl(unsigned int sector, unsigned char *soldier, unsigned int quest_item)
{
    if (sector >= SectorCount) return;
    unsigned int actor = soldier[0x17a];
    if (actor < 40 || actor >= 40 + DropActors) return;
    for (unsigned int i = 0; has_drop_overrides[sector] && i < DropSlots; ++i) {
        unsigned char *item = soldier + FirstReserve + i * DropItemSize;
        const unsigned char *override = drop_overrides[sector][actor - 40][i];
        if (override[0] != 1) continue;
        if (i == 2 && quest_item && item[0] == quest_item) continue;
        if (!ValidDropItem(override + 1) || EnemyCanUseAmmo(sector, actor - 40, soldier, override[1])) continue;
        memcpy(item, override + 1, DropItemSize);
        SettleReserve(item, 1);
    }
    MatchRedhawkDropAmmo(soldier, quest_item);
    SpillChamberedRounds(soldier);
}

GUEST_LABEL(loc_22A039);   /* the sector the squad is in (byte) */
GUEST_LABEL(loc_222C12);   /* the sector's quest item: byte at loc_222C12 + sector * 0xb1 */

/* patch-map-drops.ps1, at loc_3ABAC (a dead enemy spills his reserve items; esi = the soldier). */
void HookMapEnemyDrops(HookRegs *r)
{
    HOOK_COUNT();
    unsigned int sector = G8(GL(loc_22A039));
    HostMapEnemyDropsImpl(sector, guest_ptr(r->esi), G8(GL(loc_222C12) + sector * 0xb1));
}

/* ---- hooks of the enemy equipment, roster ammunition, launcher and mortar patches ----------------
 * patch-map-enemy-equipment.ps1, patch-map-redhawk-roster-ammo.ps1, patch-enemy-launcher-ammo.ps1,
 * patch-enemy-payload.ps1 and patch-mortar-spotters.ps1: one HOST_HOOK line each in the listing,
 * the logic is here. Registers and flags are the game's at the site unless a hook says otherwise. */
#include "host-hook-util.h"

GUEST_LABEL(loc_53708);    /* eax = item record, edx = 2, ebx = 2: an enemy's item is set up */
GUEST_LABEL(loc_15BB8);    /* eax = soldier: refresh the body-armour and health derived values */
GUEST_LABEL(loc_222C0A);   /* roster flag per sector and actor (sector * 0xb1 + actor) */
GUEST_LABEL(loc_10D860);   /* the reports of the team's sightings, one byte per man (1 = current) */
GUEST_LABEL(loc_55B0C);
GUEST_LABEL(loc_584A0);
GUEST_LABEL(loc_717F8);
GUEST_LABEL(loc_72578);    /* validate an AI movement destination and its path */
GUEST_LABEL(loc_100A18);   /* tactical tiles */
GUEST_LABEL(loc_EB160);    /* tactical item pool */
GUEST_LABEL(loc_278A0);    /* native confirmation dialog */
GUEST_LABEL(loc_908E4);    /* native confirmation art */
GUEST_LABEL(loc_53538);    /* random number below eax */
GUEST_LABEL(loc_3C05C);    /* remove an item from the ground */
GUEST_LABEL(loc_3B79C);    /* native explosion at a tile */

static const unsigned char traps_mark[4] = { 'T', 'R', 'P', 1 };

size_t HostMapSaveTraps(unsigned char data[HostTrapSaveBytes])
{
    for (unsigned int sector = 0; sector < SectorCount - 1; ++sector) {
        for (unsigned int byte = 0; byte < TrapMaskBytes; ++byte) {
            if (!spent_traps[sector][byte]) continue;
            memcpy(data, traps_mark, sizeof traps_mark);
            memcpy(data + sizeof traps_mark, spent_traps, sizeof spent_traps);
            return HostTrapSaveBytes;
        }
    }
    return 0;
}

size_t HostMapLoadTraps(const unsigned char *data, size_t size)
{
    memset(spent_traps, 0, sizeof spent_traps);
    if (size < HostTrapSaveBytes || memcmp(data, traps_mark, sizeof traps_mark)) return 0;
    memcpy(spent_traps, data + sizeof traps_mark, sizeof spent_traps);
    return HostTrapSaveBytes;
}

void HookMapTrapReset(HookRegs *r)
{
    (void)r;
    HostMapLoadTraps(NULL, 0);
}

static int trap_spent(unsigned int sector, unsigned int slot)
{
    return spent_traps[sector][slot / 8] & (1u << (slot % 8));
}

static void spend_trap(unsigned int sector, unsigned int slot)
{
    spent_traps[sector][slot / 8] |= (unsigned char)(1u << (slot % 8));
}

static int trap_at(unsigned int sector, unsigned int tile, unsigned int item)
{
    if (sector >= SectorCount - 1 || !item || tile >= 3136) return -1;
    for (unsigned int i = 0; i < trap_count[sector]; ++i) {
        const unsigned char *row = map_traps[sector][i];
        if (row[2] == item && trap_tile(row) == tile && !trap_spent(sector, i)) return (int)i;
    }
    return -1;
}

int HostMapTrapActive(unsigned int tile, unsigned int item)
{
    return trap_at(G8(GL(loc_22A039)), tile, item) >= 0;
}

static int trap_confirm(const HookRegs *r, const char *message)
{
    HookRegs g = *r;
    const uint32_t args[8] = {0, 0, 0, 0, 0, 1, 1, 0};
    g.eax = guest_addr(message);
    g.edx = GL(loc_908E4);
    g.ebx = g.ecx = 0;
    host_guest_call(&g, GL(loc_278A0), 8, args);
    return g.eax == 1;
}

static void trap_explode(const HookRegs *r, uint32_t soldier, unsigned int tile, unsigned int charge)
{
    HookRegs g = *r;
    g.eax = tile;
    g.edx = 0;
    host_guest_call(&g, GL(loc_3C05C), 0, NULL);
    g.eax = G8(soldier + 0x17a);
    g.edx = tile;
    g.ebx = charge ? 3 : 2;  /* stock plastic explosive or fragmentation damage */
    g.ecx = UINT32_MAX;
    host_guest_call(&g, GL(loc_3B79C), 0, NULL);
}

static void fire_trap_link(const HookRegs *r, uint32_t soldier, unsigned int sector, unsigned int slot)
{
    unsigned int channel = map_traps[sector][slot][5];
    spend_trap(sector, slot);
    for (unsigned int i = 0; i < trap_count[sector]; ++i) {
        const unsigned char *charge = map_traps[sector][i];
        if (charge[3] != LinkedCharge || charge[5] != channel || trap_spent(sector, i)) continue;
        unsigned int target = trap_tile(charge);
        unsigned int index = G8(GL(loc_100A18) + target * 8 + 6);
        if (index >= 200 || G8(GL(loc_EB160) + index * 12) != charge[2]) continue;
        spend_trap(sector, i);
        trap_explode(r, soldier, target, 1);
    }
}

/* loc_1BBE0 runs at the end of a movement step, when the soldier enters an item tile. */
void HookMapTrapStep(HookRegs *r)
{
    uint32_t soldier = r->esi;
    unsigned int sector = G8(GL(loc_22A039)), tile = G16(soldier + 0x114);
    unsigned int item = r->ebx & 255;
    if (item >= 200 || G8(soldier + 0x17a) >= 8) return;
    int slot = trap_at(sector, tile, G8(GL(loc_EB160) + item * 12));
    if (slot < 0 || map_traps[sector][slot][3] != LinkedStepTrigger) return;
    HOOK_COUNT();
    fire_trap_link(r, soldier, sector, (unsigned int)slot);
}

/* The native ground-object check returns 1 for normal pickup, 0 for refusal, or -1
 * after detonation. CF indicates that the new handler has supplied that result. */
void HookMapTrapInteraction(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, 0);
    uint32_t soldier = r->eax;
    unsigned int sector = G8(GL(loc_22A039)), tile = r->edx;
    unsigned int item = r->ebx & 255;
    if (item >= 200 || G8(soldier + 0x17a) >= 8) return;
    int slot = trap_at(sector, tile, G8(GL(loc_EB160) + item * 12));
    if (slot < 0) return;
    HOOK_COUNT();
    const unsigned char *row = map_traps[sector][slot];
    unsigned int result = 0;
    if (row[3] == LinkedSwitch) {
        if (trap_confirm(r, HostText("STR_JAP_TACTICAL_SWITCH_PROMPT", "There is a switch here. Activate it?")))
            fire_trap_link(r, soldier, sector, (unsigned int)slot);
    } else if (row[3] != LinkedStepTrigger) {
        unsigned int skill = G8(soldier + 0x18f);
        unsigned int score = skill ? (3 * skill + G8(soldier + 0x18c)) / 4 : 0;
        if (score < row[4] || trap_confirm(r, HostText("STR_JAP_TACTICAL_TRAP_PROMPT", "Item trap detected. Attempt to disarm it?"))) {
            spend_trap(sector, (unsigned int)slot);
            HookRegs g = *r;
            g.eax = 100;
            host_guest_call(&g, GL(loc_53538), 0, NULL);
            if (score >= row[4] && g.eax < score) result = 1;
            else {
                trap_explode(r, soldier, tile, row[3] == LinkedCharge);
                result = UINT32_MAX;
            }
        }
    }
    if (!result) {
        G16(soldier + 0x134) = 0xc41;
        G8(soldier + 0x1a6) = G8(soldier + 0x1a7) = 0;
    }
    r->eax = result;
    hook_set_flag(r, HOOK_CF, 1);
}

static unsigned char patrol_cursor[DropActors];
static unsigned int patrol_sector = SectorCount;
static const unsigned char patrol_mark[] = { 'P', 'A', 'T', 1 };

void HostMapResetPatrols(void)
{
    patrol_sector = SectorCount;
}

static int map_guard_order(uint32_t soldier)
{
    unsigned int sector = G8(GL(loc_22A039));
    unsigned int slot = G8(soldier + 0x17a) - 40u;
    return sector < SectorCount - 1 && slot < DropActors && has_profiles[sector] &&
        enemy_profiles[sector][slot][1] == GuardOrder;
}

void HookMapGuardRadius(HookRegs *r)
{
    /* Deadly Games On Guard patrols within two cells of its home position. */
    if (map_guard_order(r->esi)) r->eax = (r->eax & ~255u) | 2u;
}

size_t HostMapSavePatrols(unsigned char data[HostPatrolSaveBytes])
{
    if (patrol_sector >= SectorCount - 1 || patrol_sector != G8(GL(loc_22A039))) return 0;
    memcpy(data, patrol_mark, sizeof patrol_mark);
    data[sizeof patrol_mark] = (unsigned char)patrol_sector;
    memcpy(data + sizeof patrol_mark + 1, patrol_cursor, sizeof patrol_cursor);
    return HostPatrolSaveBytes;
}

size_t HostMapLoadPatrols(const unsigned char *data, size_t size)
{
    HostMapResetPatrols();
    if (size < HostPatrolSaveBytes || memcmp(data, patrol_mark, sizeof patrol_mark)) return 0;
    unsigned int sector = data[sizeof patrol_mark];
    if (sector >= SectorCount - 1) return HostPatrolSaveBytes;
    const unsigned char *cursors = data + sizeof patrol_mark + 1;
    for (unsigned int slot = 0; slot < DropActors; ++slot)
        if (cursors[slot] >= PatrolPoints) return HostPatrolSaveBytes;
    memcpy(patrol_cursor, cursors, sizeof patrol_cursor);
    patrol_sector = sector;
    return HostPatrolSaveBytes;
}

/* Green AI after the native hazard escape. CF selects our action, including waiting. */
void HookMapPatrol(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_CF, 0);
    const uint32_t soldier = r->ebx;
    const unsigned int slot = G8(soldier + 0x17a) - 40u;
    const unsigned int sector = G8(GL(loc_22A039));
    if (sector >= SectorCount - 1 || slot >= DropActors || (r->ecx & 0xff) || (r->edx & 0xff) ||
        G8(soldier + 0xbb) >= 2 || G8(soldier + 0x1d7) || map_guard_order(soldier)) return;
    const unsigned int roster = G8(GL(loc_222C0A) + sector * 0xb1u + slot);
    if (roster != 1 && roster != 2) return;
    /* XRA loads the first roster for flag 2 and the second for flag 1. */
    const unsigned char *route = patrol_routes[sector][slot + (2 - roster) * DropActors];
    const unsigned int count = route[0];
    if (!count) return;

    if (patrol_sector != sector) {
        memset(patrol_cursor, 0, sizeof patrol_cursor);
        patrol_sector = sector;
    }
    hook_set_flag(r, HOOK_CF, 1);
    r->eax = 0;
    if (G8(soldier + 0x18a) < 50) return;

    unsigned int point = patrol_cursor[slot] % count;
    const uint16_t here = G16(soldier + 0x114);
    for (unsigned int i = 0; i < count && patrol_point(route, point) == here; ++i)
        point = (point + 1) % count;
    patrol_cursor[slot] = (unsigned char)point;
    const uint16_t target = patrol_point(route, point);
    if (target == here) return;

    HookRegs g = *r;
    g.eax = soldier;
    g.edx = target;
    /* A previous failed walk caches its destination. Recheck it in case an obstacle moved. */
    if (G16(soldier + 0x10e) == target) G16(soldier + 0x10e) = 0xc41;
    host_guest_call(&g, GL(loc_72578), 0, NULL);
    if (!(g.eax & 0xff)) return;
    G16(soldier + 0x132) = target;
    G8(soldier + 0x1a8) = 0;
    r->eax = 2; /* Native walk action. */
}

extern unsigned char guest_ai_enhanced;   /* host-mods-ai.c */


/* Hand items, reserve slots and the roster ammunition of one enemy of the sector are set from the
 * map override after the encounter's equipment call (loc_2F00D: soldier in ebx, the encounter
 * loop's zero-based slot at [esp+0x54]). HostMapEnemyEquipmentImpl returns bits for what changed:
 * 1 right hand, 2 left hand, 4 helmet, 8 body armour, 16 vest (each set up again with loc_53708),
 * 32 health (loc_15BB8). */
void HookMapEnemyEquipment(HookRegs *r)
{
    HOOK_COUNT();
    static const struct { unsigned int bit, offset; } parts[] = {
        { 1, 0 }, { 2, 0xc }, { 4, 0x18 }, { 8, 0x3c }, { 16, 0x48 }
    };
    unsigned int changed = HostMapEnemyEquipmentImpl(G8(GL(loc_22A039)), G32(HOOK_ESP(r) + 0x54), guest_ptr(r->ebx));
    HookRegs g = *r;
    for (unsigned int i = 0; i < sizeof parts / sizeof parts[0]; ++i) {
        if (!(changed & parts[i].bit)) continue;
        g.eax = r->ebx + parts[i].offset;
        g.edx = 2;
        g.ebx = 2;
        host_guest_call(&g, GL(loc_53708), 0, NULL);
        g.ebx = r->ebx;
    }
    if (changed & 32) {
        g.eax = r->ebx;
        host_guest_call(&g, GL(loc_15BB8), 0, NULL);
    }
}

/* The roster loads of a sector's enemies (after loc_758AD at loc_2EC89 and loc_2ED23; esi = the
 * soldier, [esp+0x54] = the guest's actor index, 40 and up): the Redhawk's roster ammunition is
 * noted when the roster flag byte is the one of this load (2 at loc_2EC89, 1 at loc_2ED23). */
static void map_capture_roster_ammo(HookRegs *r, unsigned int flag)
{
    uint32_t slot = G32(HOOK_ESP(r) + 0x54) - 40u;
    uint32_t sector = G8(GL(loc_22A039));
    if (G8(GL(loc_222C0A) + sector * 0xb1u + slot) != flag) return;
    HostMapCaptureRosterAmmoImpl(sector, slot, guest_ptr(r->esi));
}

void HookMapRosterAmmo2(HookRegs *r)
{
    HOOK_COUNT();
    map_capture_roster_ammo(r, 2);
}

void HookMapRosterAmmo1(HookRegs *r)
{
    HOOK_COUNT();
    map_capture_roster_ammo(r, 1);
}

/* HostEnemyLauncherAmmo(soldier, weapon, load) == expected, as the flags of "cmp eax, expected"
 * (the jump after the hook line is jne / je). eax and the other registers stay what they were. */
static void launcher_test(HookRegs *r, uint32_t soldier, uint32_t weapon, unsigned int load, unsigned int expected)
{
    unsigned int result = HostEnemyLauncherAmmo(guest_ptr(soldier), guest_ptr(weapon), load);
    hook_flags_cmp(r, result, expected, 32);
}

/* loc_58544 (WPNCANATTACK, ebx = the man): an unloaded launcher without compatible ammunition
 * returns -6, "cannot attack". ZF = 1: it is one. */
void HookLauncherCanAttack(HookRegs *r)
{
    HOOK_COUNT();
    launcher_test(r, r->ebx, r->ebx, 0, 2);
}

static void launcher_candidate(HookRegs *r, uint32_t weapon)
{
    unsigned slot = G8(r->ebp + 0x17a);
    if (slot >= 40 && slot < 48 && LaunchMode(G8(weapon)) == Launcher &&
        (int8_t)G8(weapon + 2) < 10) hook_set_flag(r, HOOK_ZF, 0);
    else launcher_test(r, r->ebp, weapon, 0, 1);
}

/* The thrown-weapon test of the main hand (ebp = the man, eax = item): a launcher that can fire
 * counts as a throwing item. ZF = 1: it does. */
void HookLauncherMainThrow(HookRegs *r)
{
    HOOK_COUNT();
    launcher_candidate(r, r->ebp);
}

/* The same for the second hand (weapon record at +0xc). ZF = 1: it does. */
void HookLauncherSecondThrow(HookRegs *r)
{
    HOOK_COUNT();
    launcher_candidate(r, r->ebp + DropItemSize);
}

/* loc_717F8 (evaluates a throw; eax = the man, edx = result block): an unloaded launcher has no
 * throw to evaluate. ZF = 1: it is one (the listing sets the result byte to 0 and returns). */
void HookLauncherEvaluate(HookRegs *r)
{
    HOOK_COUNT();
    launcher_test(r, r->eax, r->eax, 0, 2);
}

/* loc_6D9C3 (the AI's dispatch for the man in ecx): an unloaded launcher without ammunition
 * loads it (load = 1); ZF = 1: it is unloaded without ammunition (action 0, "do nothing"). */
void HookLauncherDispatch(HookRegs *r)
{
    HOOK_COUNT();
    launcher_test(r, r->ecx, r->ecx, 1, 2);
}

/* loc_72250 (damage estimate of an explosive; esi = the item, edx kept in ecx): the payload of a
 * launcher (item in al, condition in ah) comes back in eax; al = 0 means a normal item. */
void HookEnemyPayload(HookRegs *r)
{
    HOOK_COUNT();
    r->ecx = r->edx;
    r->eax = HostEnemyLauncherPayload(guest_ptr(r->esi));
}

/* ---- mortar spotters: a crew without personal sight acts on a current team report ------------- */
static uint32_t mortar_block[4];   /* the result block loc_717F8 fills in: byte 0 flag, word at 8 target */

/* eax = the hostile soldier. Returns action 12 with a target and the weapon ready, or zero.
 * g carries the registers as the former assembly did; esi = the soldier, edi = 0 first hand,
 * 1 second hand. */
static unsigned int reported_explosive_attack(HookRegs *g, uint32_t soldier)
{
    unsigned int hand = Hands;
    unsigned int mode = 0;
    for (unsigned int i = 0; i < Hands; ++i) {
        unsigned char *weapon = guest_ptr(soldier + i * DropItemSize);
        unsigned int candidate = LaunchMode(weapon[0]);
        if (candidate == Mortar ||
            (hand == Hands && candidate == Launcher && (int8_t)weapon[2] >= 10 &&
             HostEnemyLauncherAmmo(guest_ptr(soldier), weapon, 0) == 1)) {
            hand = i;
            mode = candidate;
        }
        if (candidate == Mortar) break;
    }
    if (hand == Hands ||
        HostEnemyLauncherAmmo(guest_ptr(soldier), guest_ptr(soldier + hand * DropItemSize), 0) != 1)
        return 0;
    /* A healthy crew needs at least two targets, as in the indirect-fire planner. */
    unsigned int counted = 0;
    int ready = 0;
    uint32_t ecx;
    for (ecx = 0; ecx < 0x28; ++ecx) {
        if (G8(GL(loc_10D860) + ecx) != 1) continue;
        if (++counted == 2) { ready = 1; break; }
    }
    if (!ready) {
        if (!counted) return 0;
        if (G8(soldier + 0x183) * 2u > G8(soldier + 0x184)) return 0;
    }
    g->ecx = ecx;
    g->ebx = counted;
    g->esi = soldier;
    g->edi = hand;
    if (hand) {
        g->eax = soldier; g->ebx = 6; g->edx = 0;
        host_guest_call(g, GL(loc_55B0C), 0, NULL);
    }
    g->eax = soldier;
    g->edx = 0xc41;
    host_guest_call(g, GL(loc_584A0), 0, NULL);
    if ((g->eax & 0xffu) == 1) {
        mortar_block[0] = 0;
        g->eax = soldier;
        g->edx = guest_addr(mortar_block);
        host_guest_call(g, GL(loc_717F8), 0, NULL);
        if ((uint8_t)mortar_block[0]) {
            G16(soldier + 0x132) = (uint16_t)mortar_block[2];
            if (mode == Launcher) {
                G8(soldier + 0x1fd) = (uint8_t)(mortar_block[0] >> 16);
                G8(soldier + 0x1d8) = (uint8_t)(mortar_block[0] >> 8);
            }
            return 12;
        }
    }
    if (hand) {
        g->eax = soldier; g->ebx = 6; g->edx = 0;
        host_guest_call(g, GL(loc_55B0C), 0, NULL);
    }
    return 0;
}

/* loc_6D7E0 (the AI's state test; eax = the man): a spotter of the crew (slot 40 and up, enhanced
 * AI) who sees nobody himself (seen count +0x1D5 not above 0) checks the team's reports before the
 * movement is chosen. ZF = 1: he attacks, eax = 12 (jz loc_6D816); ZF = 0: the state test goes on
 * (eax is the man again). */
void HookMortarSpotter(HookRegs *r)
{
    HOOK_COUNT();
    uint32_t soldier = r->eax;
    hook_set_flag(r, HOOK_ZF, 0);
    if (!guest_ai_enhanced) return;
    if (G8(soldier + 0x17a) < 40 || G8(soldier + 0x17a) >= 48) return;
    if (GS8(soldier + 0x1d5) > 0) return;
    HookRegs g = *r;
    unsigned int action = reported_explosive_attack(&g, soldier);
    r->ebp = g.ebp;
    if (!action) return;
    r->eax = action;
    hook_set_flag(r, HOOK_ZF, 1);
}

/* The indirect-fire planner's test of a target (loc_7197B is "no target"; eax = the pointer to the
 * target's sighting byte, esi = the man, edi = the target's index): personal sight, or a current
 * team report when evaluating a launcher or an enhanced-AI mortar. ZF = 1: the target counts. */
void HookMortarTargetSeen(HookRegs *r)
{
    HOOK_COUNT();
    int seen = G8(r->eax) == 1;
    if (!seen && G8(r->esi + 0x17a) >= 40 && G8(r->esi + 0x17a) < 48) {
        unsigned mode = LaunchMode(G8(r->esi));
        seen = (mode == Launcher || (mode == Mortar && guest_ai_enhanced)) &&
               G8(GL(loc_10D860) + r->edi) == 1;
    }
    hook_set_flag(r, HOOK_ZF, seen);
}
