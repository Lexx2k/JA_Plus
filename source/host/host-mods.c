#include "host-text.h"
/* Host arrays behind the engine patches, and their filling before the game starts.
 *
 * The arrays start as the original game's tables. HostModsLoadData() (host-mods-data.c) then
 * applies the editable files of the data folder: mercs.json, items.json, recipes.json and
 * the PNG pictures in portraits\ and pictures\. Without a data folder everything stays original.
 *
 * Recipes: patch-recipes.ps1 points the game's code at guest_recipes below, which holds 128
 * records instead of the original 82 (4 bytes: item, item, result, kind).
 *
 * Mercs: patch-roster.ps1 moves the profile array and two per-merc tables into the larger
 * arrays below (99 mercs instead of 64; added mercs are numbers 67 to 98) and takes the small
 * faces of added mercs from guest_extra_faces: 8-bit pixels, 320 wide, 87 high, a 28x29 cell
 * per merc in rows of 11, starting with merc 67, in the colours of FACES.PCX. The data loader
 * fills it from portraits\<id>-face.png. The profiles themselves are read by the game from
 * EDT\NEWPROF.EDT, which the data loader generates in JA_ASSET_CACHE.
 *
 * Items: patch-items.ps1 points the game's code at the 256-entry arrays below.
 *   guest_items    12 bytes per item (was loc_94DFA, 136 records). Records 136..255 are zero
 *                  unless items.json fills them.
 *   guest_weapons  6 bytes per item, indexed by item number (was loc_94C31, which only has
 *                  real records for items 1..16). Items 0..135 get the bytes the original code
 *                  read at that place (for 17..135 that is whatever follows the table in
 *                  JA.EXE; kept so that original items behave exactly as before); 136..255
 *                  are zero unless items.json fills them. Byte 0 is the class: 1 pistol,
 *                  2 shotgun, 3 rifle, 4 blade, 0 not a weapon.
 *   guest_stock    one count per item (was loc_93DD4, 136 bytes). The game still reads and
 *                  writes only the first 136 bytes in save games, so the save format is
 *                  unchanged and the stock of added items is not saved.
 *   guest_like     for an added item, the original item (0..135) it behaves like wherever
 *                  the game decides by item number: the gun (1..14), weapon (up to 16) and
 *                  blade (15, 16) tests, the armour, slot and pocket ranges, and the small
 *                  tables indexed by item number (fire sound, silencer, armour values).
 *                  Identity for 0..135 and for added items without "behavesLike". After
 *                  loading it is made to agree with the weapon class of each added item:
 *                  class 1-3 needs an original gun (default: the first original gun of the
 *                  same class), class 4 needs 15 or 16 (default 15), class 0 must not name
 *                  1..16. Number 255 always stays 255 because the game uses 0xFF as "no item".
 *   guest_dg_item  for an item taken over from Deadly Games, its number there (items.json
 *                  "deadlyGames"; 0 = none). Such an item does not behave like an original
 *                  item: its "behavesLike" is ignored, and guest_like only holds the category
 *                  that the game's fixed-number tests need, worked out from the item's own data
 *                  (settle_deadly_games below). What Deadly Games ties to the item itself
 *                  (sounds, loudness, armour, threat, blade wear, launcher, mortar, cutting) is
 *                  in weapons.json (host-mods-weapons.c). Traced per item in
 *                  docs\deadly-games-item-behaviour.md.
 *
 *   guest_item_names  15 bytes per item (was loc_96AEF): the name shown on the A.I.M.
 *                  equipment screen, 14 characters padded with spaces and a NUL. For added
 *                  items, and for original items whose name was edited, it is taken from the
 *                  name in EDT\INVQUOTE.EDT (JA_ASSET_CACHE first, where the data loader
 *                  generates it, then the game folder), cut to 14 characters.
 *
 * host.c calls HostModsApply() once in main() before the guest entry; build-host.cmd compiles
 * this file. The arrays are only used by a game build that had the patches applied; the first
 * 82 recipes, the 136 items and weapons 1..16 are also copied back into the original tables
 * for code that still reads those.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-sys.h"
#include "host-mods-fields.h"

extern char stack_start;              /* last label of the game's data segment */

#define STACK_START_ADDRESS 0x33A730u /* its address in the original image (loc_33A730) */
#define FILE_TO_ADDRESS     0x470A4u  /* JA.EXE file offset minus this = original address */
#define ITEM_TABLE          0xDBE9Eu  /* 136 records of 12 bytes */
#define ITEM_ORIGINAL       136u
#define ITEM_CAPACITY       256u
#define WEAPON_TABLE        0xDBCDBu  /* items 1 to 16, 6 bytes each */
#define RECIPE_TABLE        0xDBB4Eu  /* records of 4 bytes: item, item, result, kind */
#define RECIPE_ORIGINAL     82u
#define RECIPE_CAPACITY     128u
#define MERC_CAPACITY       DATA_MERC_SLOTS
#define MERC_ORIGINAL       64u
#define MERC_BYTES_FILE     (0x955EDu + FILE_TO_ADDRESS) /* loc_955ED: one byte per merc */
#define FACE_SHEET_BYTES    (320u * 29u * ((DATA_MERC_SLOTS - DATA_FIRST_ADDED_MERC + 10u) / 11u))

unsigned char guest_recipes[RECIPE_CAPACITY * 4u];
unsigned char guest_profiles[MERC_CAPACITY * 0x5Au];   /* was loc_EBB40 */
unsigned char guest_merc_bytes[MERC_CAPACITY];         /* was loc_955ED */
unsigned char guest_merc_flags[MERC_CAPACITY * 10u];   /* was loc_10DD10 */
unsigned char guest_extra_faces[FACE_SHEET_BYTES];
unsigned char guest_main_dir[512u * 32u];             /* was loc_10AD58: archive entry table */
unsigned char *guest_face_sheet;                       /* scratch for the small-face routine */
unsigned int guest_face_id;
unsigned char guest_items[ITEM_CAPACITY * 12u];        /* was loc_94DFA */
unsigned char guest_weapons[ITEM_CAPACITY * 6u];       /* was loc_94C31 */
unsigned char guest_stock[ITEM_CAPACITY + 8u];         /* was loc_93DD4; one loop reads [256] */
unsigned char guest_like[ITEM_CAPACITY];
unsigned char guest_dg_item[ITEM_CAPACITY];
char guest_item_names[ITEM_CAPACITY * 15u];            /* was loc_96AEF */

static unsigned char *original(unsigned long offset)
{
    return (unsigned char *)&stack_start - (STACK_START_ADDRESS - (offset - FILE_TO_ADDRESS));
}

/* One item name of INVQUOTE.EDT (270 bytes per item: 30 name + 240 description, every
 * character except the space stored +1). */
static int read_item_name(FILE *file, unsigned int id, unsigned char name[30])
{
    return file && fseek(file, (long)(id * 270u), SEEK_SET) == 0 && fread(name, 1, 30, file) == 30;
}

/* Item names for the A.I.M. equipment screen, from INVQUOTE.EDT: the one in JA_ASSET_CACHE
 * (generated from items.json) if there is one, else the installed one. Added items always get
 * their name from there. Original items keep the game's own short form (".38 REVOLVER" for
 * ".38 Cal Revolver") unless their name differs from the installed one, i.e. was edited. */
static void load_item_names(const char *root)
{
    char path[512];
    FILE *changed = NULL, *installed = fopen("EDT" HOST_SEP "INVQUOTE.EDT", "rb");
    if (root && host_snprintf(path, sizeof path, "%s" HOST_SEP "EDT" HOST_SEP "INVQUOTE.EDT", root) >= 0)
        changed = fopen(path, "rb");
    for (unsigned int id = 0; id < ITEM_CAPACITY; ++id) {
        unsigned char name[30], before[30];
        char *out = guest_item_names + id * 15u;
        int have = read_item_name(changed ? changed : installed, id, name);
        if (id < ITEM_ORIGINAL) {
            if (!have || !changed || !read_item_name(installed, id, before) ||
                strncmp((const char *)name, (const char *)before, sizeof name) == 0) continue;
        }
        memset(out, ' ', 14);
        out[14] = 0;
        if (!have) continue;
        for (unsigned int i = 0; i < 14 && name[i]; ++i) out[i] = (char)(name[i] == ' ' ? ' ' : name[i] - 1);
    }
    if (changed) fclose(changed);
    if (installed) fclose(installed);
}

/* Makes guest_like agree with the weapon class of every added item (see the top comment). */
static void settle_like(void)
{
    for (unsigned int id = ITEM_ORIGINAL; id < ITEM_CAPACITY; ++id) {
        unsigned int class = guest_weapons[id * 6u];
        unsigned int like = guest_like[id];
        if (class >= 1 && class <= 3) {
            if (like < 1 || like > 14) {
                like = 1;
                for (unsigned int gun = 1; gun <= 14; ++gun)
                    if (guest_weapons[gun * 6u] == class) { like = gun; break; }
            }
        } else if (class == 4) {
            if (like != 15 && like != 16) like = 15;
        } else if (class == 0 && like >= 1 && like <= 16) {
            like = id;
        }
        guest_like[id] = (unsigned char)like;
    }
    guest_like[255] = 255;
}

/* Category of each Deadly Games item for the game's fixed-number tests (patch-items.ps1: ITEMCMP,
 * ITEMLIKE, ITEMTAB). Every such test was checked against Deadly Games' own code (docs\
 * deadly-games-item-behaviour.md, "Fixed item numbers"): the tests only sort items into the
 * groups below, and within a group the first game and Deadly Games do the same, except for the
 * enemy threat rating and the halved blade wear, which are per item now (weapons.json "threat",
 * "halfBladeWear"). So the number given here is the first item of the group, not an item whose
 * behaviour is borrowed:
 *   weapon class 1, 2, 3 (pistol, shotgun, rifle)  1, 8, 9   gun tests 1..14, pistol animation <= 7
 *   weapon class 4 (blade)                         15        blade tests 15..16, weapon tests <= 16
 *   use 149, not a weapon (thrown: the mortar)     28        throw action, thrown-item tests
 *   body armour (weapons.json "armour")            45        body armour place 45..48
 *   body armour with pockets                       49        vest place 49..53, as the Ultra Shield
 *   ammunition of some gun                         54        enemy ammunition 54..62
 *   anything else                                  67        steel: in no test at all, so no rule;
 *                                                            it also lends its map icon
 * Needs the weapon and item records, the pockets and weapons.json, so it runs after
 * HostModsLoadWeapons(). */
extern unsigned char guest_wx[];             /* host-mods-weapons.c, 16 bytes per item */
extern unsigned char guest_item_pockets[];   /* host-mods-weapons.c */
#define WX_RECORD 16u
#define WX_ARMOUR_FIELD 10u
static void settle_deadly_games(void)
{
    for (unsigned int id = ITEM_ORIGINAL; id < ITEM_CAPACITY - 1u; ++id) {
        if (!guest_dg_item[id]) continue;
        unsigned int class = guest_weapons[id * 6u], group = 67;
        int ammo = 0;
        /* only real weapon records: the original guns 1..14 and added items (the bytes of 17..135
         * are whatever followed the original table) */
        for (unsigned int gun = 1; gun < ITEM_CAPACITY - 1u && !ammo; gun = gun == 14 ? ITEM_ORIGINAL : gun + 1u)
            ammo = guest_weapons[gun * 6u] >= 1 && guest_weapons[gun * 6u] <= 3 && guest_weapons[gun * 6u + 1u] == id;
        if (class == 1) group = 1;
        else if (class == 2) group = 8;
        else if (class == 3) group = 9;
        else if (class == 4) group = 15;
        else if (guest_items[id * 12u] == 149) group = 28;
        else if (guest_wx[id * WX_RECORD + WX_ARMOUR_FIELD]) group = guest_item_pockets[id] ? 49 : 45;
        else if (ammo) group = 54;
        guest_like[id] = (unsigned char)group;
        if (getenv("JA_WEAPONS_TRACE"))
            fprintf(stderr, "Deadly Games item %u (there %u): group %u\n", id, guest_dg_item[id], group);
    }
}

void HostModsLoadPictures(void); /* host-mods-pictures.c */
void HostModsSettlePictures(void);
void HostModsClosePng(void);
void HostModsLoadSettings(void); /* host-mods-ai.c */
void HostModsLoadCrouch(void);   /* host-mods-crouch.c */
void HostModsLoadBlood(void);    /* host-zoom.c */
void HostModsLoadSpeech(void);   /* host-mods-speech.c */
void HostModsLoadVoices(void);   /* host-mods-voices.c */
void HostModsLoadFaces(void);    /* host-mods-faces.c */
void HostModsLoadQuirks(void);   /* host-mods-quirks.c */
void HostModsLoadOptions(void);  /* host-mods-options.c */
void HostModsLoadTreeView(void); /* host-tree-visibility.c */
void HostModsLoadRelVoices(void); /* host-mods-relvoices.c */
void HostModsLoadWeapons(void);  /* host-mods-weapons.c */
void HostModsLoadData(void);     /* host-mods-data.c */
void HostModsLoadTacticalMouth(void); /* host-tactical-mouth.c */

void HostModsApply(void)
{
    HostModsLoadPictures();
    HostModsLoadSettings();
    HostModsLoadTacticalMouth();
    HostModsLoadOptions();
    HostModsLoadTreeView();
    HostModsLoadCrouch();
    HostModsLoadBlood();
    HostModsLoadSpeech();
    memcpy(guest_recipes, original(RECIPE_TABLE), RECIPE_ORIGINAL * 4u);
    memcpy(guest_merc_bytes, original(MERC_BYTES_FILE), MERC_ORIGINAL);
    memset(guest_merc_bytes + MERC_ORIGINAL, 5, MERC_CAPACITY - MERC_ORIGINAL);
    memcpy(guest_items, original(ITEM_TABLE), ITEM_ORIGINAL * 12u);
    memcpy(guest_weapons, original(WEAPON_TABLE - 6u), ITEM_ORIGINAL * 6u);
    memcpy(guest_stock, original(0x93DD4u + FILE_TO_ADDRESS), ITEM_ORIGINAL);
    memcpy(guest_item_names, original(0x96AEFu + FILE_TO_ADDRESS), ITEM_ORIGINAL * 15u);
    for (unsigned int id = 0; id < ITEM_CAPACITY; ++id) guest_like[id] = (unsigned char)id;

    /* The data folder is the only source of changes. It also generates EDT\INVQUOTE.EDT in
     * JA_ASSET_CACHE, so the item names below must be read after it. */
    HostModsLoadData();
    HostModsLoadVoices();
    HostModsLoadFaces();
    HostModsLoadQuirks();
    HostModsLoadRelVoices();

    /* Code that was not redirected to the host arrays keeps reading the original tables, so
     * they get the same values as far as they reach. Weapon bytes of items 17..135 are not
     * copied back: in the original image that place belongs to other data. */
    memcpy(original(RECIPE_TABLE), guest_recipes, RECIPE_ORIGINAL * 4u);
    memcpy(original(ITEM_TABLE), guest_items, ITEM_ORIGINAL * 12u);
    memcpy(original(WEAPON_TABLE), guest_weapons + 6u, 16u * 6u);

    load_item_names(getenv("JA_ASSET_CACHE"));
    settle_like();
    HostModsLoadWeapons();
    settle_deadly_games();
    HostModsSettlePictures(); /* map icons follow the items and what they behave like */
    HostModsClosePng();
}

/* ---- hooks of patch-features.ps1 and patch-fixes.ps1 (one HOST_HOOK line each, host-hook.h) ---- */
#include "host-hook-util.h"

unsigned char guest_roster_interviews[DATA_MERC_SLOTS];

void HookRosterInterviewReset(HookRegs *r)
{
    (void)r;
    memset(guest_roster_interviews, 0, sizeof guest_roster_interviews);
}

/* loc_43F68 has just aged the sixty original A.I.M. profiles. Statuses 1..49
 * count down. Zero, job/death markers and the separately managed custom merc stay as they are. */
void HookRosterDailyAvailability(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    for (unsigned id = DATA_FIRST_ADDED_MERC; id <= DATA_MERC_LAST; ++id) {
        if (!HostIsRosterMerc(id)) continue;
        unsigned char *status = guest_profiles + id * DATA_MERC_RECORD + 0x4b;
        if (*status > 0 && *status < 50) --*status;
    }
}

GUEST_LABEL(loc_229E24);   /* the tile effects: 10 records of 11 bytes */
GUEST_LABEL(loc_90000);    /* the start of the game's data */

/* Mine spotting (patch-features.ps1 2; esi = soldier, called where the original loaded the
 * explosives and took the level): a merc about to step on a buried mine notices it when
 *     level + explosives / 20 - (100 - wisdom) / 20     (at least 1)
 * reaches the mine's difficulty (the original compared the experience level alone). Soldier bytes:
 * level +0x192, explosives +0x18F, wisdom +0x18D. The result is in ebx; the flags are those of the
 * last comparison (cmp ebx, 1) and eax and edx are not touched, as the former macro left them. */
static unsigned int mine_sense(uint32_t soldier)
{
    int score = G8(soldier + 0x192) + G8(soldier + 0x18f) / 20;
    int ignorance = 100 - G8(soldier + 0x18d);
    if (ignorance > 0) score -= ignorance / 20;
    return score < 1 ? 1u : (unsigned int)score;
}

void HookFeatureMineSense(HookRegs *r)
{
    HOOK_COUNT();
    r->ebx = mine_sense(r->esi);
    hook_flags_cmp(r, r->ebx, 1, 32);
}

GUEST_LABEL(loc_100A18);   /* map cells, eight bytes each */
GUEST_LABEL(loc_EB160);    /* ground item records */
GUEST_LABEL(loc_22A488);   /* five timed-charge records, 13 bytes each */
GUEST_LABEL(loc_3FC78);    /* place an item record on a tile */
GUEST_LABEL(loc_470B0);    /* clear an item record */

static int live_charge(unsigned char item)
{
    return item == 31 || item == 32;
}

/* loc_3CBAC: the native code has determined the blast type. Leave one armed
 * record on the tile, then let the native code set its fuse and update the UI. */
void HookFixPlantCharge(HookRegs *r)
{
    enum { ItemBytes = 12, ExtraConditions = 8, MaxStack = 5,
           TileCount = 56 * 56, GroundSlots = 200, FuseSlots = 5, FuseBytes = 13 };
    unsigned char *hand = guest_ptr(r->esi);
    r->ebp = 0;
    hook_set_flag(r, HOOK_CF, 0);
    if (!live_charge(hand[0])) {
        hand[2] = 0xff;  /* original arming for other items using this branch */
        return;
    }

    r->ebp = 1;    /* the ground record is handled here */
    unsigned int timer = 0;
    while (timer < FuseSlots && GS32(GL(loc_22A488) + timer * FuseBytes) != -1) ++timer;
    if (r->edi >= TileCount || timer == FuseSlots) {
        hook_set_flag(r, HOOK_CF, 1);
        return;
    }

    uint32_t args[7] = {0, 0, 0, 1, 1, 0, 1};
    unsigned char *planted = (unsigned char *)args;
    memcpy(planted, hand, ItemBytes);
    planted[1] = 1;
    planted[2] = 0xff;
    memset(planted + ExtraConditions, 0, ItemBytes - ExtraConditions);

    uint32_t link = GL(loc_100A18) + r->edi * 8 + 6;
    unsigned char previous = G8(link);
    HookRegs g = *r;
    g.eax = r->edi;
    g.edx = 6;
    g.ebx = 5;
    host_guest_call(&g, GL(loc_3FC78), 7, args);
    if (G8(link) == previous || G8(link) >= GroundSlots) {
        hook_set_flag(r, HOOK_CF, 1);
        return;
    }

    if (hand[1] > 1 && hand[1] <= MaxStack) {
        unsigned int remaining = --hand[1];
        hand[2] = hand[ExtraConditions];
        memmove(hand + ExtraConditions, hand + ExtraConditions + 1, remaining - 1);
        memset(hand + ExtraConditions + remaining - 1, 0, MaxStack - remaining);
    } else {
        memset(hand, 0, ItemBytes);
    }
}

/* Live charges were already removed by the placement hook. Mines and all
 * other items still clear the hand through the original routine. */
void HookFixClearPlantedItem(HookRegs *r)
{
    unsigned char item = G8(r->esi);
    if (item && !live_charge(item)) host_guest_call(r, GL(loc_470B0), 0, NULL);
}
GUEST_LABEL(loc_197D8);    /* stop walking */
GUEST_LABEL(loc_278A0);    /* native Yes/No dialog */
GUEST_LABEL(loc_908E4);    /* tactical confirmation panel */
GUEST_LABEL(loc_2BE54);    /* refresh tile movement cost after placing a flag */

enum { MineMapWidth = 56, MineMapCells = 56 * 56, MineMercs = 8, MineScanCells = 9,
       MineGroundSlots = 200, BuriedMine = 17, AuthoredMine = 19, BlueFlag = 134 };
static unsigned int mine_pending;
static uint16_t mine_spotted[MineMercs][MineScanCells];

void HostGroupStopForMine(const HookRegs *r, unsigned int slot);

void HostMineReset(void)
{
    mine_pending = 0;
    memset(mine_spotted, 0, sizeof mine_spotted);
}

static uint32_t mine_cell(unsigned int tile)
{
    return GL(loc_100A18) + tile * 8;
}

GUEST_LABEL(loc_22A035);
GUEST_LABEL(loc_95681);
GUEST_LABEL(loc_9568B);

/* The native interaction dispatcher uses these tileset tables for crate art.
 * A hidden mine in a container is loot; opening it runs the native trap check. */
static int mine_in_container(unsigned int tile)
{
    if (tile >= MineMapCells) return 0;
    unsigned int structure = G8(mine_cell(tile) + 1);
    if (structure == 142 || structure == 143) return 1;
    if (structure < 154 || structure > 171) return 0;
    unsigned int tileset = G8(GL(loc_22A035) + 3);
    return tileset < 10 && G8((structure < 166 ? GL(loc_95681) : GL(loc_9568B)) + tileset);
}

/* The native movement code can place a flag independently of the JAPlus prompt. */
void HookFeatureMineFlag(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, mine_in_container(r->edx));
}

void HookFeatureContainerStep(HookRegs *r)
{
    hook_set_flag(r, HOOK_CF, mine_in_container(G16(r->esi + 0x114)));
}

/* A Flagged Mine marker inside a crate is a booby trap. The native opening
 * check uses its difficulty and handles detection, disarming and detonation. */
void HookFeatureCrateTrap(HookRegs *r)
{
    if ((r->ecx & 255) != 1 || !mine_in_container(r->edi)) return;
    unsigned int index = G8(HOOK_ESP(r) + 8);
    if (index < MineGroundSlots && G8(GL(loc_EB160) + index * 12) == AuthoredMine)
        r->eax = (r->eax & ~255u) | 1;
}

static uint32_t mine_record(unsigned int tile)
{
    unsigned int item = G8(mine_cell(tile) + 6);
    if (item >= MineGroundSlots) return 0;
    uint32_t record = GL(loc_EB160) + item * 12;
    if (G8(record) == AuthoredMine) return record;
    /* The original pressure-plate routine treats hidden item 17 with positive condition as armed. */
    if (G8(record) == BuriedMine && GS8(record + 6) == -1 && GS8(record + 2) > 0) return record;
    return 0;
}

static unsigned int mine_difficulty(uint32_t record)
{
    int condition = GS8(record + 2);
    /* Only the authored marker has an explicit detection score. Map a regular mine's condition
     * to the same scale without using raw condition (up to 100) as a skill-check target. */
    return G8(record) == AuthoredMine ? (unsigned int)abs(condition) : (unsigned int)(condition + 19) / 20;
}

/* Next step first, then adjacent cells, without wrapping across the map edge.
 * CF returns a refused step. ZF bypasses the legacy single-tile mine check. */
void HookFeatureMineSweep(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_CF, 0);
    hook_set_flag(r, HOOK_ZF, 0);
    unsigned int slot = G8(r->esi + 0x17a);
    unsigned int step = r->edi;
    /* Other native movement paths reach this hook with the step flag clear. */
    int container_step = mine_in_container(step);
    if (container_step) hook_set_flag(r, HOOK_ZF, 1);
    if (slot >= MineMercs || step >= MineMapCells || !G8(HOOK_ESP(r) + 0xc)) return;

    int x = (int)(step % MineMapWidth), y = (int)(step / MineMapWidth);
    uint16_t *spotted = mine_spotted[slot];
    for (unsigned int i = 0; i < MineScanCells; ++i) {
        if (!spotted[i]) continue;
        int previous = spotted[i] - 1;
        if (abs(previous % MineMapWidth - x) > 1 || abs(previous / MineMapWidth - y) > 1) spotted[i] = 0;
    }
    unsigned int score = mine_sense(r->esi);
    static const signed char around[MineScanCells][2] = {{0,0}, {0,-1}, {1,-1}, {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1}};
    for (unsigned int i = 0; i < MineScanCells; ++i) {
        int tx = x + around[i][0], ty = y + around[i][1];
        if (tx < 0 || tx >= MineMapWidth || ty < 0 || ty >= MineMapWidth) continue;
        unsigned int tile = (unsigned int)(ty * MineMapWidth + tx);
        uint32_t record = mine_record(tile);
        if (!record || mine_in_container(tile) || G8(mine_cell(tile) + 1) == BlueFlag) continue;
        if (mine_difficulty(record) > score) continue;
        int vacant = -1;
        for (unsigned int j = 0; j < MineScanCells; ++j) {
            if (spotted[j] == tile + 1) { vacant = -1; break; }
            if (!spotted[j]) vacant = (int)j;
        }
        if (vacant < 0) continue;

        G8(HOOK_ESP(r) + 0xc) = 0;
        HookRegs g = *r;
        g.eax = r->esi;
        g.edx = 1;
        host_guest_call(&g, GL(loc_197D8), 0, NULL);
        HostGroupStopForMine(r, slot);
        if (!mine_pending) {
            mine_pending = tile + 1;
            spotted[vacant] = (uint16_t)mine_pending;
        }
        hook_set_flag(r, HOOK_CF, 1);
        return;
    }
    if (mine_record(step)) hook_set_flag(r, HOOK_ZF, 1);
}

int HostMinePrompt(const HookRegs *r)
{
    if (!mine_pending) return 0;
    unsigned int tile = mine_pending - 1;
    mine_pending = 0;
    if (!mine_record(tile) || mine_in_container(tile) || G8(mine_cell(tile) + 1) == BlueFlag) return 0;
    HookRegs g = *r;
    const uint32_t args[8] = {0, 0, 0, 0, 0, 1, 1, 0};
    g.eax = guest_addr(HostText("STR_JAP_TACTICAL_MINE_PROMPT", "Mine spotted. Place a blue flag here?"));
    g.edx = GL(loc_908E4);
    g.ebx = g.ecx = 0;
    host_guest_checkpoint(&g);
    host_guest_call(&g, GL(loc_278A0), 8, args);
    if (g.eax == 1 && mine_record(tile) && !mine_in_container(tile)) {
        G8(mine_cell(tile) + 1) = BlueFlag;
        g.eax = tile;
        g.ebx = 1;
        host_guest_call(&g, GL(loc_2BE54), 0, NULL);
    }
    return 1;
}

/* Tile effects in save games (patch-fixes.ps1 2): the record's pointer at +7 (an address in the
 * game's data) is stored relative to loc_90000 with the top bit set before a save is written. */
void HookFixPackEffects(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    for (unsigned int i = 0; i < 10; ++i) {
        uint32_t record = GL(loc_229E24) + i * 11u;
        if (GS8(record) <= 0) continue;
        uint32_t pointer = G32(record + 0x7);
        if (pointer < GL(loc_90000)) continue;
        G32(record + 0x7) = (pointer - GL(loc_90000)) | 0x80000000u;
    }
}

/* ... and turned back after writing and after reading. A record that still holds a plain address
 * comes from a save made before this fix; its effect is switched off, because the address cannot
 * be trusted. */
void HookFixUnpackEffects(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    for (unsigned int i = 0; i < 10; ++i) {
        uint32_t record = GL(loc_229E24) + i * 11u;
        if (GS8(record) <= 0) continue;
        uint32_t pointer = G32(record + 0x7);
        if (!(pointer & 0x80000000u)) {
            G8(record) = 0;
            continue;
        }
        G32(record + 0x7) = (pointer & 0x7fffffffu) + GL(loc_90000);
    }
}

/* ---- inventory keys (patch-inventory-keys.ps1) ------------------------------------------------
 * The tactical inventory (loc_53A9C) reads its keys itself: Escape closes it (or puts back the item
 * on the pointer), extended keys were thrown away. */

/* After the key is upper-cased (eax): I works as Escape, so the key that opened the inventory
 * closes it again. */
void HookInvKey(HookRegs *r)
{
    HOOK_COUNT();
    if (r->eax == 'I') r->eax = 0x1b;
}

GUEST_LABEL(loc_100958); /* soldier record addresses by tactical slot */

/* An extended key (scan code in al): F1..F8 (0x3B..0x42) pick merc slot 0..7 the way a click on
 * his portrait does. ZF = 1: [esp+0x8] (the portrait loop's slot) is set and the listing goes on
 * where a portrait hit goes on, so the game's own checks (merc present and alive, action points in
 * turn-based mode, an item on the pointer) apply. ZF = 0: the key is ignored as before; so is the
 * key of the merc already shown (esi), because a click on his own portrait closes the inventory and
 * quick select (settings.json) hands every F key to the game twice. */
void HookInvFkey(HookRegs *r)
{
    HOOK_COUNT();
    unsigned scan = r->eax & 255u;
    unsigned current = G8(r->esi + 0x17a);
    unsigned slot = scan - 0x3bu;
    if ((scan == 0x4bu || scan == 0x4du) && current < 8u) {
        unsigned direction = scan == 0x4bu ? 7u : 1u;
        slot = 8;
        for (unsigned step = 1; step < 8; ++step) {
            unsigned candidate = (current + step * direction) % 8;
            uint32_t merc = G32(GL(loc_100958) + candidate * 4);
            if (!merc || !G8(merc + 0x182) || G8(merc + 0x17e) || G8(merc + 0x1bb) ||
                GS8(merc + 0x183) <= 0 || (GS8(merc + 0x183) < 15 && GS8(r->esi + 0x183) < 15)) continue;
            slot = candidate;
            break;
        }
    }
    int take = slot < 8u && slot != current;
    if (take) G32(HOOK_ESP(r) + 8) = slot;
    hook_set_flag(r, HOOK_ZF, take);
}
