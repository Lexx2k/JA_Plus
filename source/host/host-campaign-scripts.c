#define _CRT_SECURE_NO_WARNINGS
#include "host-campaign-scripts.h"
#include "host-campaign-save.h"
#include "host-platform.h"
#include "host-sys.h"
#include "../third_party/lua/lua.h"
#include "../third_party/lua/lauxlib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char *HostModsDataDir(void);
GUEST_LABEL(loc_95CC0);
GUEST_LABEL(loc_95BD4);
GUEST_LABEL(loc_95C34);
GUEST_LABEL(loc_95C7C);
GUEST_LABEL(loc_95C82);
GUEST_LABEL(loc_95C88);
GUEST_LABEL(loc_95C90);
GUEST_LABEL(loc_95C96);
GUEST_LABEL(loc_95C9C);
GUEST_LABEL(loc_95CA2);
GUEST_LABEL(loc_95CA8);
GUEST_LABEL(loc_95CAE);
GUEST_LABEL(loc_22A039);
GUEST_LABEL(loc_229FBC);
GUEST_LABEL(loc_229FB8);
GUEST_LABEL(loc_229FC4);
GUEST_LABEL(loc_22A062);
GUEST_LABEL(loc_22A014);
GUEST_LABEL(loc_22979C);
GUEST_LABEL(loc_229FA4);
GUEST_LABEL(loc_100A19);
GUEST_LABEL(loc_100A1E);
GUEST_LABEL(loc_2BE54);
GUEST_LABEL(loc_3FC78);
GUEST_LABEL(loc_5F5AC);
GUEST_LABEL(loc_5F76C);

enum { StockShipments = 4, QuestRows = 25, QuestRowSize = 10, QuestBytes = 750,
       CrateSlots = 10, CrateSize = 4, ItemSize = 14, MapTiles = 3136,
       MaxEvents = 128, MaxActions = 16, MaxFiles = 256, IdSize = 64, FiredSlots = 256,
       QuestAsset = 1, CrateAsset = 2, ItemAsset = CrateAsset + StockShipments };
enum Phase { Morning, Debrief, SectorEntry };
enum ActionType { SayQuest, SayDebrief, SayBrenda, PlaceItem, PlaceCrate, FinishCampaign };
enum Rule { HomeGrace, PurifierBonus, LabBonus, SecondPoisonChance, PoisonPenalty,
            PriceDays, BurialWorkerLoss, HeadstoneWorkerLoss, BrendaDeadline, VirusTreeDays, RuleCount };
enum { JackQuest = 6, JackDebrief = 3 };
enum Speaker { QuestVoice, DebriefVoice, BrendaVoice, CinemaVoice, WallVoice, SpeakerCount };
enum NativeScene {
    ScenePublisher,
    SceneTitleOne,
    SceneTitleTwo,
    ScenePrologue,
    SceneVictoryScene,
    SceneDismissalScene,
    SceneDefeatScene,
    SceneSantinoSpeech,
    SceneGuideOffer,
    SceneLabNegotiations,
    ScenePlantWarning,
    SceneCount
};
enum SceneRule {
    RuleNegotiationHarvest,
    RuleNegotiationControlled,
    RuleExclusiveHarvest,
    RuleExclusiveControlled,
    RuleExclusiveDelay,
    RuleAttackGarrison,
    RuleGuideTeamLimit,
    RuleDismissal,
    RuleBankruptcy,
    RuleShipmentClueDays,
    RuleResearchWithoutJournal,
    RuleResearchWithJournal,
    RulePurifierReward,
    RuleLabReward,
    RuleRescueReward,
    RuleSantinoWait,
    SceneRuleCount
};

typedef struct {
    unsigned char sector, day, records, late;
    unsigned char crates[CrateSlots * CrateSize], items[CrateSlots * ItemSize];
    int replaces_contents;
} Shipment;
typedef struct { unsigned type, cue, grid, item, units, condition, crate; } Action;
typedef struct {
    char id[IdSize], after[IdSize];
    unsigned phase, sector, owner_sector, owner, day, min_day, min_sectors, once, actions;
    Action action[MaxActions];
} Event;
typedef struct {
    Shipment shipments[StockShipments];
    unsigned char quest[QuestBytes], quest_present[QuestBytes / QuestRowSize];
    unsigned char cue[SpeakerCount][201], cue_present[SpeakerCount][201];
    unsigned char scene_disabled[SceneCount], purifier_sectors[3];
    unsigned scene_values[SceneRuleCount];
    uint16_t rules[RuleCount][3];
    unsigned char rule_present[RuleCount];
    unsigned char earliest[5], min_sectors[5], gate_present[5];
    unsigned char water[5], water_present;
    unsigned virus_sectors, heat_chance;
    Event events[MaxEvents];
    unsigned count;
} ScriptConfig;
static ScriptConfig config, pending;
static char fired[FiredSlots][IdSize];
static unsigned fired_count;
static int loading_shipment;

static const char *const shipment_ids[] = {
    "sector_36_resupply", "sector_18_resupply", "sector_43_resupply", "sector_4_resupply"
};
static const unsigned stock_sectors[] = { 35, 17, 42, 3 };
static const char *const rule_names[] = {
    "home_attack_grace", "purifier_bonus_deadline", "lab_bonus_deadline", "second_poison_chance",
    "poison_penalty", "price_streak_days", "burial_worker_loss", "headstone_worker_loss",
    "brenda_search_deadline", "virus_tree_days"
};
static const char *const gate_names[] = { "purifier", "water_illness", "second_poisoning", "burial_ground", "lab" };
static const char *const speaker_names[] = { "jack_quest", "jack_debrief", "brenda", "cinematic", "wall" };
static const unsigned cue_counts[] = { 101, 201, 31, 80, 122 };
static const char *const scene_names[] = {
    "publisher",
    "title_one",
    "title_two",
    "metavira_prologue",
    "victory",
    "dismissal",
    "defeat",
    "santino_speech",
    "native_guide_offer",
    "dynamic_labs",
    "plant_counterattack_warning"
};
static const struct { const char *name; unsigned stock, min, max; } scene_rules[] = {
    { "dynamic_negotiation_harvest", 17, 1, 2000 },
    { "dynamic_negotiation_controlled", 33, 1, 2000 },
    { "dynamic_exclusive_harvest", 21, 1, 2000 },
    { "dynamic_exclusive_controlled", 41, 1, 2000 },
    { "dynamic_exclusive_delay_max", 3, 1, 30 },
    { "plant_warning_garrison", 7, 1, 255 },
    { "guide_team_limit", 8, 2, 8 },
    { "dismissal_bad_days", 5, 2, 127 },
    { "bankruptcy_below_cash", 0, 0, 1000000 },
    { "shipment_clue_days", 5, 0, 255 },
    { "research_days_without_journal", 3, 1, 127 },
    { "research_days_with_journal", 1, 1, 127 },
    { "purifier_reward", 1000, 0, 30000 },
    { "lab_reward", 5000, 0, 30000 },
    { "brenda_rescue_reward", 15000, 0, 30000 },
    { "santino_interrupt_wait", 20, 0, 32767 }
};

static unsigned choice(lua_State *lua, const char *key, const char *const *names, unsigned count)
{
    lua_getfield(lua, -1, key);
    const char *name = lua_type(lua, -1) == LUA_TSTRING ? lua_tostring(lua, -1) : NULL;
    for (unsigned i = 0; i < count; ++i) {
        if (name && !strcmp(name, names[i])) {
            lua_pop(lua, 1);
            return i;
        }
    }
    return (unsigned)luaL_error(lua, "unknown or missing '%s'", key);
}

static unsigned integer(lua_State *lua, const char *key, unsigned min, unsigned max, unsigned fallback)
{
    lua_getfield(lua, -1, key);
    if (lua_isnil(lua, -1) && fallback <= max) {
        lua_pop(lua, 1);
        return fallback;
    }
    lua_Integer value = lua_isinteger(lua, -1) ? lua_tointeger(lua, -1) : -1;
    if (value < (lua_Integer)min || value > (lua_Integer)max)
        return (unsigned)luaL_error(lua, "'%s' must be an integer from %d through %d", key, (int)min, (int)max);
    lua_pop(lua, 1);
    return (unsigned)value;
}

static int boolean(lua_State *lua, const char *key, int fallback)
{
    lua_getfield(lua, -1, key);
    if (!lua_isnil(lua, -1) && !lua_isboolean(lua, -1)) return luaL_error(lua, "'%s' must be true or false", key);
    int value = lua_isnil(lua, -1) ? fallback : lua_toboolean(lua, -1);
    lua_pop(lua, 1);
    return value;
}

static void identifier(lua_State *lua, const char *key, char id[IdSize], int optional)
{
    lua_getfield(lua, -1, key);
    if (optional && lua_isnil(lua, -1)) { lua_pop(lua, 1); return; }
    const char *value = lua_type(lua, -1) == LUA_TSTRING ? lua_tostring(lua, -1) : "";
    size_t length = strspn(value, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.");
    if (!length || length >= IdSize || length != lua_rawlen(lua, -1))
        luaL_error(lua, "'%s' needs 1 through 63 letters, digits, dots, underscores or hyphens", key);
    memcpy(id, value, length + 1);
    lua_pop(lua, 1);
}

static void put16(unsigned char *out, unsigned value)
{
    out[0] = (unsigned char)value;
    out[1] = (unsigned char)(value >> 8);
}

static int add_shipment(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    unsigned slot = choice(lua, "id", shipment_ids, StockShipments);
    Shipment *ship = &pending.shipments[slot];
    ship->day = (unsigned char)integer(lua, "day", 1, 127, ship->day);
    ship->sector = (unsigned char)(integer(lua, "sector", 1, 59, ship->sector + 1) - 1);
    lua_getfield(lua, 1, "crates");
    if (lua_isnil(lua, -1)) return 0;
    luaL_checktype(lua, -1, LUA_TTABLE);
    lua_Unsigned count = lua_rawlen(lua, -1);
    if (count > CrateSlots) return luaL_error(lua, "shipment supports up to ten crate records");
    ship->records = (unsigned char)count;
    ship->replaces_contents = 1;
    for (unsigned i = 0; i < count; ++i) {
        lua_rawgeti(lua, -1, i + 1);
        luaL_checktype(lua, -1, LUA_TTABLE);
        unsigned grid = integer(lua, "grid", 0, MapTiles - 1, MapTiles);
        unsigned item = integer(lua, "item", 1, 143, 144);
        unsigned char *crate = ship->crates + i * CrateSize, *data = ship->items + i * ItemSize;
        put16(crate, grid);
        put16(crate + 2, integer(lua, "crate", 158, 170, 158));
        memset(data, 0, ItemSize);
        put16(data, grid);
        data[2] = (unsigned char)item;
        data[3] = (unsigned char)integer(lua, "units", 1, 99, 1);
        data[4] = (unsigned char)integer(lua, "condition", 0, 255, 100);
        data[8] = 255;
        lua_pop(lua, 1);
    }
    return 0;
}

static int add_placement(lua_State *lua)
{
    static const char *const names[] = { "virus", "kidnapping", "headstone" };
    luaL_checktype(lua, 1, LUA_TTABLE);
    unsigned block = choice(lua, "quest", names, 3);
    unsigned max_row = block == 2 ? 4 : QuestRows;
    unsigned row = block * QuestRows + integer(lua, "row", 1, max_row, max_row + 1) - 1;
    unsigned sector = integer(lua, "sector", 1, 59, 60) - 1;
    unsigned destination = block == 2 ? sector : integer(lua, "destination", 1, 59, 60) - 1;
    unsigned grid = integer(lua, "grid", 0, block == 1 ? MapTiles - 2 : MapTiles - 1, block == 0 ? 1000 : MapTiles);
    unsigned clue = block == 1 ? integer(lua, "clue_grid", 0, MapTiles - 1, MapTiles) : grid;
    unsigned dest_grid = block == 2 ? grid : integer(lua, "destination_grid", 0, MapTiles - 1, block == 0 ? 1000 : MapTiles);
    unsigned char *bytes = pending.quest + row * QuestRowSize;
    put16(bytes, sector);
    put16(bytes + 2, grid);
    put16(bytes + 4, clue);
    put16(bytes + 6, destination);
    put16(bytes + 8, dest_grid);
    pending.quest_present[row] = 1;
    return 0;
}

static int add_rule(lua_State *lua)
{
    static const unsigned max[] = { 127, 127, 127, 100, 100, 127, 100, 100, 127, 127 };
    luaL_checktype(lua, 1, LUA_TTABLE);
    unsigned rule = choice(lua, "id", rule_names, RuleCount);
    const unsigned min = rule == PriceDays || rule == BrendaDeadline || rule == VirusTreeDays;
    pending.rules[rule][0] = (uint16_t)integer(lua, "easy", min, max[rule], max[rule] + 1);
    pending.rules[rule][1] = (uint16_t)integer(lua, "normal", min, max[rule], max[rule] + 1);
    pending.rules[rule][2] = (uint16_t)integer(lua, "hard", min, max[rule], max[rule] + 1);
    pending.rule_present[rule] = 1;
    return 0;
}

static int add_gate(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    unsigned gate = choice(lua, "id", gate_names, 5);
    pending.earliest[gate] = (unsigned char)integer(lua, "earliest_day", 1, 127, 128);
    pending.min_sectors[gate] = (unsigned char)integer(lua, "min_sectors", 1, 60, 61);
    pending.gate_present[gate] = 1;
    return 0;
}

static int add_water(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    if (lua_rawlen(lua, 1) != 5) return luaL_error(lua, "water_sectors needs five sector numbers");
    for (unsigned i = 0; i < 5; ++i) {
        lua_rawgeti(lua, 1, i + 1);
        lua_Integer sector = lua_isinteger(lua, -1) ? lua_tointeger(lua, -1) : 0;
        if (sector < 1 || sector > 60) return luaL_error(lua, "water sector must be from 1 through 60");
        for (unsigned j = 0; j < i; ++j)
            if (pending.water[j] == sector - 1) return luaL_error(lua, "duplicate water sector");
        pending.water[i] = (unsigned char)(sector - 1);
        lua_pop(lua, 1);
    }
    pending.water_present = 1;
    return 0;
}

static int add_thresholds(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    pending.virus_sectors = integer(lua, "virus_sectors", 1, 60, pending.virus_sectors);
    pending.heat_chance = integer(lua, "extreme_heat_chance", 0, 100, pending.heat_chance);
    return 0;
}

static int add_scene(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    unsigned scene = choice(lua, "id", scene_names, SceneCount);
    pending.scene_disabled[scene] = !boolean(lua, "enabled", 1);
    return 0;
}

static int add_scene_rule(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    lua_getfield(lua, 1, "id");
    const char *name = lua_type(lua, -1) == LUA_TSTRING ? lua_tostring(lua, -1) : NULL;
    for (unsigned i = 0; name && i < SceneRuleCount; ++i)
        if (!strcmp(name, scene_rules[i].name)) {
            lua_pop(lua, 1);
            pending.scene_values[i] = integer(lua, "value", scene_rules[i].min, scene_rules[i].max, scene_rules[i].max + 1);
            return 0;
        }
    return luaL_error(lua, "unknown or missing scene rule id");
}

static int add_purifier_sectors(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    if (lua_rawlen(lua, 1) != 3) return luaL_error(lua, "purifier_sectors needs exactly three sectors");
    for (unsigned i = 0; i < 3; ++i) {
        lua_rawgeti(lua, 1, i + 1);
        lua_Integer sector = lua_isinteger(lua, -1) ? lua_tointeger(lua, -1) : 0;
        lua_pop(lua, 1);
        if (sector < 1 || sector > 59) return luaL_error(lua, "purifier sectors must be 1 through 59");
        for (unsigned j = 0; j < i; ++j)
            if (pending.purifier_sectors[j] == sector)
                return luaL_error(lua, "purifier sectors must be distinct");
        pending.purifier_sectors[i] = (unsigned char)sector;
    }
    return 0;
}

static int add_cue(lua_State *lua)
{
    luaL_checktype(lua, 1, LUA_TTABLE);
    unsigned speaker = choice(lua, "speaker", speaker_names, SpeakerCount);
    unsigned count = cue_counts[speaker];
    unsigned first = speaker == WallVoice ? 110 : 0;
    unsigned from = integer(lua, "from", first, count - 1, count);
    pending.cue[speaker][from] = (unsigned char)integer(lua, "to", first, count - 1, count);
    pending.cue_present[speaker][from] = 1;
    return 0;
}

static int add_event(lua_State *lua)
{
    static const char *const phases[] = { "morning", "debrief", "sector_entry" };
    static const char *const owners[] = { "any", "player", "santino" };
    static const char *const actions[] = { "jack_quest", "jack_debrief", "brenda", "spawn_item", "spawn_crate", "finish_campaign" };
    static const char *const endings[] = { "victory", "dismissed", "defeat", "home_lost" };
    luaL_checktype(lua, 1, LUA_TTABLE);
    Event event = {0};
    identifier(lua, "id", event.id, 0);
    identifier(lua, "after", event.after, 1);
    if (!strcmp(event.after, event.id)) return luaL_error(lua, "event cannot wait for itself");
    event.phase = choice(lua, "on", phases, 3);
    event.sector = integer(lua, "sector", 1, 60, 0);
    event.owner_sector = integer(lua, "owner_sector", 1, 60, event.sector);
    lua_getfield(lua, 1, "owner");
    int has_owner = !lua_isnil(lua, -1);
    lua_pop(lua, 1);
    if (has_owner) event.owner = choice(lua, "owner", owners, 3);
    if (event.owner && !event.owner_sector) return luaL_error(lua, "'owner' needs a sector");
    if (event.sector && event.phase != SectorEntry) return luaL_error(lua, "'sector' is only valid on sector_entry; use owner_sector");
    event.day = integer(lua, "day", 1, 65535, 0);
    event.min_day = integer(lua, "min_day", 1, 65535, 0);
    event.min_sectors = integer(lua, "min_sectors", 1, 60, 0);
    event.once = (unsigned)boolean(lua, "once", 1);
    lua_getfield(lua, 1, "actions");
    luaL_checktype(lua, -1, LUA_TTABLE);
    lua_Unsigned count = lua_rawlen(lua, -1);
    if (!count || count > MaxActions) return luaL_error(lua, "event needs 1 through 16 actions");
    event.actions = (unsigned)count;
    for (unsigned i = 0; i < count; ++i) {
        lua_rawgeti(lua, -1, i + 1);
        luaL_checktype(lua, -1, LUA_TTABLE);
        Action *action = &event.action[i];
        action->type = choice(lua, "type", actions, 6);
        if (action->type == FinishCampaign) {
            if (event.phase != Debrief || i + 1 != count)
                return luaL_error(lua, "finish_campaign must be the last debrief action");
            action->cue = 1 + choice(lua, "ending", endings, 4);
        } else if (action->type >= PlaceItem) {
            if (event.phase != SectorEntry) return luaL_error(lua, "spawn actions require sector_entry");
            action->grid = integer(lua, "grid", 0, MapTiles - 1, MapTiles);
            action->item = integer(lua, "item", 1, 143, 144);
            action->units = integer(lua, "units", 1, 99, 1);
            action->condition = integer(lua, "condition", 1, 100, 100);
            action->crate = integer(lua, "crate", 158, 170, 158);
        } else {
            if (event.phase == SectorEntry) return luaL_error(lua, "office dialogue requires morning or debrief");
            unsigned limit = cue_counts[action->type];
            action->cue = integer(lua, "cue", 0, limit - 1, limit);
        }
        lua_pop(lua, 1);
    }
    for (unsigned i = 0; i < pending.count; ++i)
        if (!strcmp(pending.events[i].id, event.id)) {
            pending.events[i] = event;
            return 0;
        }
    if (pending.count == MaxEvents) return luaL_error(lua, "campaign supports up to 128 events");
    pending.events[pending.count++] = event;
    return 0;
}

typedef struct { unsigned count; char names[MaxFiles][HOST_PATH]; } ScriptFiles;
static int collect_script(const char *name, int is_dir, void *context)
{
    ScriptFiles *files = context;
    const char *extension = strrchr(name, '.');
    if (is_dir || !extension || host_stricmp(extension, ".lua") || strlen(name) >= HOST_PATH) return 1;
    if (files->count == MaxFiles) return 0;
    strcpy(files->names[files->count++], name);
    return 1;
}

static int compare_names(const void *left, const void *right)
{
    int order = host_stricmp(left, right);
    return order ? order : strcmp(left, right);
}

static void instruction_limit(lua_State *lua, lua_Debug *debug)
{
    (void)debug;
    luaL_error(lua, "script exceeded its instruction limit");
}

static void *script_memory(void *context, void *pointer, size_t old_size, size_t new_size)
{
    size_t *used = context;
    if (!pointer) old_size = 0;
    if (!new_size) {
        free(pointer);
        *used -= old_size;
        return NULL;
    }
    if (new_size > old_size && new_size - old_size > (4u << 20) - *used) return NULL;
    void *result = realloc(pointer, new_size);
    if (result) *used = *used - old_size + new_size;
    return result;
}

static int unique_sectors(void)
{
    for (unsigned i = 0; i < StockShipments; ++i)
        for (unsigned j = 0; j < i; ++j)
            if (pending.shipments[i].sector == pending.shipments[j].sector) return 0;
    return 1;
}

static void load_script(const char *path)
{
    unsigned char *source = NULL;
    size_t size;
    if (host_read_file(path, 256u << 10, &source, &size) != 1) {
        fprintf(stderr, "Campaign script could not be read: %s\n", path);
        free(source);
        return;
    }
    size_t memory = 0;
    lua_State *lua = lua_newstate(script_memory, &memory);
    if (!lua) { free(source); return; }
    pending = config;
    lua_register(lua, "shipment", add_shipment);
    lua_register(lua, "quest_placement", add_placement);
    lua_register(lua, "campaign_rule", add_rule);
    lua_register(lua, "campaign_thresholds", add_thresholds);
    lua_register(lua, "water_sectors", add_water);
    lua_register(lua, "quest_timing", add_gate);
    lua_register(lua, "replace_cue", add_cue);
    lua_register(lua, "scene", add_scene);
    lua_register(lua, "scene_rule", add_scene_rule);
    lua_register(lua, "purifier_sectors", add_purifier_sectors);
    lua_register(lua, "event", add_event);
    lua_sethook(lua, instruction_limit, LUA_MASKCOUNT, 1000000);
    size_t bom = size >= 3 && !memcmp(source, "\xef\xbb\xbf", 3) ? 3 : 0;
    int status = luaL_loadbufferx(lua, (const char *)source + bom, size - bom, path, "t");
    if (status == LUA_OK) status = lua_pcall(lua, 0, 0, 0);
    if (status != LUA_OK)
        fprintf(stderr, "Ignored campaign script %s: %s\n", path, lua_tostring(lua, -1));
    else if (!unique_sectors())
        fprintf(stderr, "Ignored campaign script %s: two stock shipments use the same sector\n", path);
    else {
        config = pending;
        fprintf(stderr, "Loaded campaign script %s\n", path);
    }
    lua_close(lua);
    free(source);
}

void HostCampaignScriptsLoad(void)
{
    config.virus_sectors = 30;
    config.heat_chance = 10;
    for (unsigned i = 0; i < SceneRuleCount; ++i) config.scene_values[i] = scene_rules[i].stock;
    unsigned char *schedule = guest_ptr(GL(loc_95CC0));
    for (unsigned i = 0; i < StockShipments; ++i) {
        config.shipments[i].sector = schedule[4 * i];
        config.shipments[i].day = schedule[4 * i + 1];
        config.shipments[i].records = schedule[4 * i + 2];
        config.shipments[i].late = schedule[4 * i + 3];
    }
    char folder[HOST_PATH], path[HOST_PATH];
    const char *root = HostModsDataDir();
    if (!root || !*root || !HostPathJoin(folder, sizeof folder, root, "scripts")) return;
    static ScriptFiles files;
    files.count = 0;
    HostPathList(folder, "*.lua", collect_script, &files);
    qsort(files.names, files.count, sizeof files.names[0], compare_names);
    for (unsigned i = 0; i < files.count; ++i)
        if (HostPathJoin(path, sizeof path, folder, files.names[i])) load_script(path);
    for (unsigned i = 0; i < StockShipments; ++i) {
        const Shipment *ship = &config.shipments[i];
        if (schedule[4 * i] != ship->sector || schedule[4 * i + 1] != ship->day || ship->replaces_contents)
            fprintf(stderr, "Campaign shipment %s: sector %u, day %u, %u crate records\n",
                    shipment_ids[i], ship->sector + 1u, (unsigned)ship->day, (unsigned)ship->records);
        schedule[4 * i] = ship->sector;
        schedule[4 * i + 1] = ship->day;
        schedule[4 * i + 2] = ship->records;
    }
    const uint32_t rule_destinations[] = {
        GL(loc_95C34) + 2, GL(loc_95C7C) + 2, GL(loc_95C82) + 2, GL(loc_95C88) + 2, GL(loc_95C90),
        GL(loc_95C96), GL(loc_95C9C), GL(loc_95CA2), GL(loc_95CA8), GL(loc_95CAE)
    };
    for (unsigned i = 0; i < RuleCount; ++i)
        if (config.rule_present[i])
            for (unsigned level = 0; level < 3; ++level)
                G16(rule_destinations[i] + level * 2) = config.rules[i][level];
    for (unsigned gate = 0; gate < 5; ++gate)
        if (config.gate_present[gate]) {
            G8(GL(loc_95BD4) + gate * 16) = config.earliest[gate];
            G8(GL(loc_95BD4) + gate * 16 + 11) = config.min_sectors[gate];
        }
    if (config.water_present)
        for (unsigned gate = 1; gate <= 2; ++gate)
            memcpy(guest_ptr(GL(loc_95BD4) + gate * 16 + 4), config.water, sizeof config.water);
}

/* Native asset names use zero-based sectors. Remap a relocated shipment to its original files.
 * The file still supplies any bytes that a Lua override does not replace. */
unsigned HostCampaignScriptAsset(const char *path, char *source, size_t source_size)
{
    if (!path || !*path) return 0;
    if (path[1] == ':') path += 2;
    if (path[0] == '.' && (path[1] == '/' || path[1] == '\\')) path += 2;
    while (*path == '/' || *path == '\\') ++path;
    if (!host_stricmp(path, "dat\\quests.dat") || !host_stricmp(path, "dat/quests.dat")) return QuestAsset;
    if (!loading_shipment) return 0;
    if (host_strnicmp(path, "misc", 4) || (path[4] != '/' && path[4] != '\\')) return 0;
    const char *name = path + 5;
    unsigned asset, prefix;
    if (!host_strnicmp(name, "crate", 5)) { asset = CrateAsset; prefix = 5; }
    else if (!host_strnicmp(name, "item", 4)) { asset = ItemAsset; prefix = 4; }
    else return 0;
    if (strlen(name) != prefix + 6 || host_stricmp(name + prefix + 2, ".bin") ||
        name[prefix] < '0' || name[prefix] > '5' || name[prefix + 1] < '0' || name[prefix + 1] > '9') return 0;
    unsigned sector = (unsigned)(name[prefix] - '0') * 10 + (unsigned)(name[prefix + 1] - '0');
    for (unsigned i = 0; i < StockShipments; ++i) {
        const Shipment *ship = &config.shipments[i];
        if (ship->sector != sector || (!ship->replaces_contents && sector == stock_sectors[i])) continue;
        if (sector != stock_sectors[i])
            snprintf(source, source_size, "D:\\MISC\\%s%02u.BIN", asset == CrateAsset ? "CRATE" : "ITEM", stock_sectors[i]);
        return asset + i;
    }
    return 0;
}

void HostCampaignScriptRead(unsigned asset, unsigned long offset, unsigned char *data, size_t size)
{
    if (asset == QuestAsset) {
        for (size_t i = 0; i < size && offset + i < QuestBytes; ++i)
            if (config.quest_present[(offset + i) / QuestRowSize]) data[i] = config.quest[offset + i];
    } else if (asset >= CrateAsset && asset < ItemAsset + StockShipments) {
        int crate = asset < ItemAsset;
        const Shipment *ship = &config.shipments[asset - (crate ? CrateAsset : ItemAsset)];
        size_t length = ship->records * (crate ? CrateSize : ItemSize);
        const unsigned char *bytes = crate ? ship->crates : ship->items;
        if (ship->replaces_contents && offset < length) {
            size_t available = length - offset;
            memcpy(data, bytes + offset, size < available ? size : available);
        }
    }
}

static int already_fired(const char *id)
{
    for (unsigned i = 0; i < fired_count; ++i)
        if (!strcmp(id, fired[i])) return 1;
    return 0;
}

static void run_action(HookRegs *registers, const Action *action)
{
    if (action->type == FinishCampaign) {
        registers->eax = action->cue;
        return;
    }
    HookRegs args = *registers;
    if (action->type < PlaceItem) {
        args.eax = action->cue;
        args.edx = action->type == SayQuest ? JackQuest : JackDebrief;
        host_guest_call(&args, action->type == SayBrenda ? GL(loc_5F76C) : GL(loc_5F5AC), 0, NULL);
        return;
    }
    unsigned grid = action->grid;
    if (G8(GL(loc_100A1E) + grid * 8) != 255) {
        fprintf(stderr, "Campaign script placement skipped, grid %u already has an item\n", grid);
        return;
    }
    if (action->type == PlaceCrate) {
        if (G8(GL(loc_100A19) + grid * 8)) {
            fprintf(stderr, "Campaign script crate skipped, grid %u already has a structure\n", grid);
            return;
        }
        G8(GL(loc_100A19) + grid * 8) = (uint8_t)action->crate;
        args.eax = grid;
        args.edx = 0;
        host_guest_call(&args, GL(loc_2BE54), 0, NULL);
    }
    uint32_t item[] = {action->item | action->units << 8 | action->condition << 16, 0, 0, 0, 1, 1, 0};
    args.eax = grid;
    host_guest_call(&args, GL(loc_3FC78), 7, item);
    if (G8(GL(loc_100A1E) + grid * 8) == 255) {
        fprintf(stderr, "Campaign script could not place item %u on grid %u\n", action->item, grid);
        if (action->type == PlaceCrate) {
            G8(GL(loc_100A19) + grid * 8) = 0;
            args.eax = grid;
            args.edx = 0;
            host_guest_call(&args, GL(loc_2BE54), 0, NULL);
        }
    } else {
        fprintf(stderr, "Campaign script placed item %u on grid %u\n", action->item, grid);
    }
}

static void run_events(HookRegs *registers, unsigned phase)
{
    if (!config.count) return;
    unsigned day = G32(GL(loc_229FA4));
    unsigned sector = G8(GL(loc_22A039)) + 1u;
    unsigned controlled = G32(GL(loc_22A014));
    if (!day || (phase == SectorEntry && sector > 60)) return;
    for (unsigned i = 0; i < config.count; ++i) {
        const Event *event = &config.events[i];
        if (event->phase != phase || (event->sector && event->sector != sector) ||
            (event->day && event->day != day) || day < event->min_day || controlled < event->min_sectors ||
            (event->after[0] && !already_fired(event->after)) ||
            (event->once && (fired_count == FiredSlots || already_fired(event->id)))) continue;
        if (event->owner) {
            unsigned ours = G8(GL(loc_22979C) + (event->owner_sector - 1) * 9) & 1;
            if (event->owner != (ours ? 1u : 2u)) continue;
        }
        if (event->once) memcpy(fired[fired_count++], event->id, IdSize);
        fprintf(stderr, "Campaign event %s fired on day %u\n", event->id, day);
        for (unsigned j = 0; j < event->actions; ++j) run_action(registers, &event->action[j]);
        if (phase == Debrief && registers->eax) return;
    }
}

void HookScriptMorning(HookRegs *r) { run_events(r, Morning); }
void HookScriptDebrief(HookRegs *r) { if (!r->eax) run_events(r, Debrief); }
void HookScriptSectorEntry(HookRegs *r) { run_events(r, SectorEntry); }
void HookScriptShipmentBegin(HookRegs *r) { (void)r; loading_shipment = 1; }
void HookScriptShipmentEnd(HookRegs *r) { (void)r; loading_shipment = 0; }
void HookScriptVirusThreshold(HookRegs *r)
{
    hook_set_flag(r, HOOK_OF, 0);
    hook_set_flag(r, HOOK_SF, G32(GL(loc_22A014)) < config.virus_sectors);
}
void HookScriptHeatChance(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, r->eax < config.heat_chance);
}

static unsigned remap_cue(unsigned speaker, unsigned cue)
{
    if (cue < cue_counts[speaker] && config.cue_present[speaker][cue])
        return config.cue[speaker][cue];
    return cue;
}

void HookScriptJackCue(HookRegs *r)
{
    if (r->edx == JackQuest) r->eax = remap_cue(QuestVoice, r->eax);
    else if (r->edx == JackDebrief) r->eax = remap_cue(DebriefVoice, r->eax);
}

void HookScriptBrendaCue(HookRegs *r) { r->eax = remap_cue(BrendaVoice, r->eax); }
void HookScriptCinemaCue(HookRegs *r)
{
    r->eax = (r->eax & 0xffff0000u) | remap_cue(CinemaVoice, r->eax & 0xffffu);
}
void HookScriptWallCue(HookRegs *r) { r->esi = remap_cue(WallVoice, r->esi); }

static void gate_scene(HookRegs *r, unsigned scene)
{
    hook_set_flag(r, HOOK_ZF, config.scene_disabled[scene]);
    if (config.scene_disabled[scene])
        fprintf(stderr, "Campaign scene %s disabled by Lua\n", scene_names[scene]);
}

void HookScriptPublisher(HookRegs *r) { gate_scene(r, ScenePublisher); }
void HookScriptTitleOne(HookRegs *r) { gate_scene(r, SceneTitleOne); }
void HookScriptTitleTwo(HookRegs *r) { gate_scene(r, SceneTitleTwo); }
void HookScriptPrologue(HookRegs *r) { gate_scene(r, ScenePrologue); }
void HookScriptVictoryScene(HookRegs *r) { gate_scene(r, SceneVictoryScene); }
void HookScriptDismissalScene(HookRegs *r) { gate_scene(r, SceneDismissalScene); }
void HookScriptDefeatScene(HookRegs *r) { gate_scene(r, SceneDefeatScene); }
void HookScriptSantinoSpeech(HookRegs *r) { gate_scene(r, SceneSantinoSpeech); }
void HookScriptGuideOffer(HookRegs *r) { gate_scene(r, SceneGuideOffer); }
void HookScriptLabNegotiations(HookRegs *r) { gate_scene(r, SceneLabNegotiations); }
void HookScriptPlantWarning(HookRegs *r) { gate_scene(r, ScenePlantWarning); }

/* These branches read ZF, SF and OF after comparing nonnegative counts or signed cash. */
static void compare_scene_value(HookRegs *r, int32_t value, unsigned rule, unsigned adjustment)
{
    const int32_t threshold = (int32_t)config.scene_values[rule] - (int32_t)adjustment;
    const uint32_t difference = (uint32_t)value - (uint32_t)threshold;
    hook_set_flag(r, HOOK_OF, ((value ^ threshold) & ((uint32_t)value ^ difference)) >> 31);
    hook_set_flag(r, HOOK_SF, difference >> 31);
    hook_set_flag(r, HOOK_ZF, difference == 0);
}

void HookScriptNegotiationHarvest(HookRegs *r) { compare_scene_value(r, GS32(GL(loc_229FBC)), RuleNegotiationHarvest, 1); }
void HookScriptNegotiationControlled(HookRegs *r) { compare_scene_value(r, GS32(GL(loc_229FB8)), RuleNegotiationControlled, 1); }
void HookScriptExclusiveHarvest(HookRegs *r) { compare_scene_value(r, GS32(GL(loc_229FBC)), RuleExclusiveHarvest, 1); }
void HookScriptExclusiveControlled(HookRegs *r) { compare_scene_value(r, GS32(GL(loc_229FB8)), RuleExclusiveControlled, 1); }
void HookScriptExclusiveDelay(HookRegs *r) { r->eax = config.scene_values[RuleExclusiveDelay]; }
void HookScriptAttackGarrison(HookRegs *r) { compare_scene_value(r, r->eax, RuleAttackGarrison, 1); }
void HookScriptGuideTeamLimit(HookRegs *r) { compare_scene_value(r, r->eax, RuleGuideTeamLimit, 0); }
void HookScriptDismissal(HookRegs *r) { compare_scene_value(r, r->eax, RuleDismissal, 1); }
void HookScriptBankruptcy(HookRegs *r) { compare_scene_value(r, GS32(GL(loc_229FC4)), RuleBankruptcy, 0); }
void HookScriptShipmentClueDays(HookRegs *r) { r->edx -= config.scene_values[RuleShipmentClueDays]; }
void HookScriptResearchWithoutJournal(HookRegs *r) { G8(GL(loc_22A062)) = (uint8_t)config.scene_values[RuleResearchWithoutJournal]; }
void HookScriptResearchWithJournal(HookRegs *r) { G8(GL(loc_22A062)) = (uint8_t)config.scene_values[RuleResearchWithJournal]; }
void HookScriptPurifierReward(HookRegs *r) { r->eax += config.scene_values[RulePurifierReward]; }
void HookScriptLabReward(HookRegs *r) { r->edx += config.scene_values[RuleLabReward]; }
void HookScriptRescueReward(HookRegs *r) { r->ecx += config.scene_values[RuleRescueReward]; }
void HookScriptSantinoWait(HookRegs *r) { compare_scene_value(r, r->eax, RuleSantinoWait, 0); }

void HookScriptPurifierSectors(HookRegs *r)
{
    if (config.purifier_sectors[0])
        for (unsigned i = 0; i < 3; ++i)
            HOOK_STACK(r, i) = config.purifier_sectors[i] - 1u;
}

const unsigned char CampaignScriptSaveMark[8] = {'J','A','S','C','R','I','P',1};

void HostCampaignScriptsReset(void) { fired_count = 0; }
void HookScriptNewCampaign(HookRegs *r) { (void)r; HostCampaignScriptsReset(); }

void HostCampaignScriptsSave(HookRegs *r)
{
    if (!fired_count) return;
    static unsigned char block[12 + sizeof fired];
    uint32_t size = fired_count * IdSize;
    memcpy(block, CampaignScriptSaveMark, 8);
    memcpy(block + 8, &size, 4);
    memcpy(block + 12, fired, size);
    HostCampaignWrite(r, block, 12 + size);
}

int HostCampaignScriptsRestore(HookRegs *r, unsigned size)
{
    if (!size || size > sizeof fired || size % IdSize ||
        !HostCampaignRead(r, (unsigned char *)fired, size)) return 0;
    unsigned count = size / IdSize;
    for (unsigned i = 0; i < count; ++i)
        if (!fired[i][0] || !memchr(fired[i], 0, IdSize)) return 0;
    fired_count = count;
    return 1;
}
