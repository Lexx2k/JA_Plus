/* Action bindings are resolved at each screen's keyboard dispatcher. The native
 * command still owns its eligibility, AP checks, animation and other effects. */
#define _CRT_SECURE_NO_WARNINGS
#include "host-keybindings.h"
#include "host-hook-util.h"
#include "host-platform.h"
#include "host-text.h"
#define HOST_SETTINGS_MAX_KEYS 512
#include "host-settings-json.h"
#include <ctype.h>
#include <errno.h>

typedef struct { enum KeyContext context; const char *id, *label, *defaults, *retired; enum KeyContext display_group; unsigned command_scan; } ActionDef;
static const ActionDef actions[] = {
    { KeysField, "field.selectAll", "Select all mercs", "Grave" },
    { KeysField, "field.nextMerc", "Next merc", "Space" },
    { KeysField, "field.sight", "Personal sight", "F9" },
    { KeysField, "field.enemy", "Next visible enemy", "Enter" },
    { KeysField, "field.endTurn", "End turn", "D" },
    { KeysField, "field.pause", "Pause", "P" },
    { KeysField, "field.compress", "Compress time", "C" },
    { KeysField, "field.cancel", "Cancel order", "Esc" },
    { KeysField, "field.abort", "Abort day", "A" },
    { KeysField, "field.inventory", "Inventory", "I" },
    { KeysField, "field.stats", "Squad statistics", "S" },
    { KeysField, "field.look", "Look", "L" },
    { KeysFieldInventory, "field.map", "Guard map", "M" },
    { KeysField, "field.trees", "Tree visibility", "T" },
    { KeysField, "field.traverse", "Traversal", "Shift+T" },
    { KeysField, "field.swap", "Swap mercs", "X" },
    { KeysField, "field.inspect", "Inspect ground", "Z" },
    { KeysField, "field.options", "Options", "O F10" },
    { KeysField, "field.quit", "Quit game", "Alt+X" },
    { KeysField, "field.sneak", "Sneak", "Y" },
    { KeysField, "field.scrollUp", "Scroll up", "Up" },
    { KeysField, "field.scrollDown", "Scroll down", "Down" },
    { KeysField, "field.scrollLeft", "Scroll left", "Left" },
    { KeysField, "field.scrollRight", "Scroll right", "Right" },
    { KeysField, "field.crouch", "Crouch", "PgDn", NULL, KeysField, 0xf1 },
    { KeysField, "field.stand", "Stand up", "PgUp", NULL, KeysField, 0xf2 },
    { KeysField, "field.viewNext", "Next view", "Num9", NULL, KeysField, 0x49 },
    { KeysField, "field.viewPrev", "Previous view", "Num3", NULL, KeysField, 0x51 },
    { KeysField, "field.view", "Switch view", "Tab" },
    { KeysField, "field.automap", "Automap", "Ins" },
    { KeysField, "field.zoomIn", "Zoom in", "", "= + NumPlus" },
    { KeysField, "field.zoomOut", "Zoom out", "", "- NumMinus" },
    { KeysField, "field.musicDown", "Music down", "9" },
    { KeysField, "field.musicUp", "Music up", "0" },
    { KeysField, "field.effectsDown", "Effects down", "," },
    { KeysField, "field.effectsUp", "Effects up", "." },
    { KeysField, "field.quickLoad", "Quick-load", "Alt+R Alt+L", NULL, KeysSlotLists },
    { KeysField, "field.save", "Save list", "F11", NULL, KeysSlotLists },
    { KeysField, "field.load", "Load list", "F12", NULL, KeysSlotLists },
    { KeysMercSlots, "field.slot1", "Select merc 1", "F1" },
    { KeysField, "field.group1", "Toggle merc 1 in group", "Ctrl+F1" },
    { KeysMercSlots, "field.slot2", "Select merc 2", "F2" },
    { KeysField, "field.group2", "Toggle merc 2 in group", "Ctrl+F2" },
    { KeysMercSlots, "field.slot3", "Select merc 3", "F3" },
    { KeysField, "field.group3", "Toggle merc 3 in group", "Ctrl+F3" },
    { KeysMercSlots, "field.slot4", "Select merc 4", "F4" },
    { KeysField, "field.group4", "Toggle merc 4 in group", "Ctrl+F4" },
    { KeysMercSlots, "field.slot5", "Select merc 5", "F5" },
    { KeysField, "field.group5", "Toggle merc 5 in group", "Ctrl+F5" },
    { KeysMercSlots, "field.slot6", "Select merc 6", "F6" },
    { KeysField, "field.group6", "Toggle merc 6 in group", "Ctrl+F6" },
    { KeysMercSlots, "field.slot7", "Select merc 7", "F7" },
    { KeysField, "field.group7", "Toggle merc 7 in group", "Ctrl+F7" },
    { KeysMercSlots, "field.slot8", "Select merc 8", "F8" },
    { KeysField, "field.group8", "Toggle merc 8 in group", "Ctrl+F8" },
    { KeysSectorMaps, "guard.stash", "Open sector stash", "I" },
    { KeysPrep, "prep.empty", "Empty equipment", "E" },
    { KeysPrep, "prep.offer", "Sell to Micky", "S" },
    { KeysSlotLists, "slots.delete", "Delete selection", "Del" },
    { KeysMenuFlip, "navigation.left", "Menu left", "Left" },
    { KeysMenuFlip, "navigation.right", "Menu right", "Right" },
    { KeysVersion, "general.version", "Show version", "V" },
    { KeysQuickSave, "general.quickSave", "Quick-save", "Alt+S" },
    { KeysReplay, "general.replay", "Replay last message", "Shift+L L" },
    { KeysAnswer, "general.yes", "Answer Yes", "Y Enter" },
    { KeysDecline, "general.no", "Answer No", "N" },
    { KeysActivate, "general.activate", "Activate selection", "Enter" },
    { KeysMenuRows, "navigation.up", "Previous row", "Up" },
    { KeysMenuRows, "navigation.down", "Next row", "Down" },
    { KeysMenuPages, "navigation.prevPage", "Previous page", "PgUp" },
    { KeysMenuPages, "navigation.nextPage", "Next page", "PgDn" },
    { KeysMenuRows, "navigation.first", "First row", "Home" },
    { KeysMenuRows, "navigation.last", "Last row", "End" },
    { KeysCloseMenu, "navigation.close", "Close menu", "Esc" },
    { KeysTraversal, "traversal.north", "North border", "N" },
    { KeysTraversal, "traversal.south", "South border", "S" },
    { KeysTraversal, "traversal.east", "East border", "E" },
    { KeysTraversal, "traversal.west", "West border", "W" },
    { KeysIntro, "intro.skip", "Skip intro", "Esc" },
    { KeysField, "field.recovery", "Emergency recovery", "Ctrl+F" },
    { KeysDeveloper, "developer.enemies", "Enemy display", "Alt+E" },
    { KeysDeveloper, "developer.roofs", "Roof display", "Alt+Q" },
    { KeysDeveloper, "developer.heal", "Heal merc", "Alt+L" },
    { KeysDeveloper, "developer.reload", "Refill weapons", "Ctrl+R" },
    { KeysDeveloper, "developer.relocate", "Relocate merc", "Ctrl+T" },
    { KeysDeveloper, "developer.damage", "Damage character", "K" },
    { KeysDeveloper, "developer.sight", "Sight diagnostics", "Ctrl+O" },
    { KeysDeveloper, "developer.cycle", "Cycle debug merc", "Ctrl+P" },
    { KeysDeveloper, "developer.overlay", "Overlay IDs", "E" },
    { KeysDeveloper, "developer.structure", "Structure ID", "F" },
    { KeysDeveloper, "developer.grid", "Grid number", "G" },
    { KeysDeveloper, "developer.change", "Change structure", "@" },
    { KeysGlobal, "global.screenshot", "Screenshot", "PrintScreen" },
};
enum { ActionCount = sizeof actions / sizeof actions[0], Chords = 8 * 256,
       Shift = 256, Ctrl = 512, Alt = 1024, PrintScan = 0xb7 };
typedef struct { unsigned short count, keys[4]; } Bindings;
static Bindings retired[ActionCount], defaults[ActionCount], active[ActionCount], draft[ActionCount];
static Bindings old_close_keys[KeysCampaigns + 1];
static int loaded, read_error;
static Entry extras[MAX_KEYS];
static int extra_count;
static const char *contexts[] = { "Tactical", "Inventory", "Preparation", "Sector stash", "Guard map", "AIM",
    "Office", "Options", "Save and load", "Confirmation", "Message", "Custom merc", "Enlistment",
    "Main menu", "Traversal", "Intro", "Save confirmation", "Amount", "Global", "Developer", "Deployment", "Campaign list", "Save and campaign lists", "Menu navigation", "Guard map and deployment", "Menu lists", "Menus and dialogs", "Tactical and inventory", "Lists and dossiers", "Tactical, AIM and office", "Tactical and office", "Message replay", "Confirmations and lists", "Confirmations", "Menu selection", "Tactical, inventory and sector stash" };
static const struct { const char *name; int scan, character; } specials[] = {
    {"Esc",1,27},{"Backspace",14,8},{"Tab",15,9},{"Enter",28,13},{"Space",57,32},
    {"Grave",41,0},{"Home",71,0},{"Up",72,0},{"PgUp",73,0},{"Left",75,0},{"Right",77,0},
    {"End",79,0},{"Down",80,0},{"PgDn",81,0},{"Ins",82,0},{"Del",83,0},{"NumPlus",78,'+'},
    {"Num9",KeyNum9,0},{"Num3",KeyNum3,0},{"NumMinus",74,'-'},{"PrintScreen",PrintScan,0}
};
extern const char *HostSettingsDir(void);
extern unsigned char guest_keys[], guest_key_read, guest_key_count;
GUEST_LABEL(loc_955E9);
extern unsigned char guest_stash_active, guest_stash_map_keyboard, guest_island_map_visible;
extern volatile unsigned char guest_group_fkey_ctrl;
extern unsigned char host_key_repeat[16], host_key_resolved[16];
int HostQuickSelect(void);
void HostGroupKey(unsigned vk,int repeat,int left_ctrl);
extern unsigned char host_key_left_ctrl[16];
int HostSlotQuestionActive(void);

int KeyChord(unsigned scan, unsigned mods)
{
    if (!scan || scan > 255 || scan == 0x1d || scan == 0x38 || scan == 0x2a || scan == 0x36) return 0;
    return (int)scan | (mods & 3 ? Shift : 0) | (mods & 4 ? Ctrl : 0) | (mods & 8 ? Alt : 0);
}

static int default_chord(const char *token, unsigned *character)
{
    int modifiers = 0;
    if (!strncmp(token,"Shift+",6)) { token += 6; modifiers = Shift; }
    else if (!strncmp(token,"Ctrl+",5)) { token += 5; modifiers = Ctrl; }
    else if (!strncmp(token,"Alt+",4)) { token += 4; modifiers = Alt; }
    *character = 0;
    for (unsigned i = 0; i < sizeof specials / sizeof specials[0]; ++i) {
        if (!strcmp(token, specials[i].name)) {
            *character = specials[i].character;
            return modifiers | specials[i].scan;
        }
    }
    if (token[0] == 'F' && isdigit((unsigned char)token[1])) {
        int f = atoi(token + 1);
        return modifiers | (f <= 10 ? 58 + f : 76 + f);
    }
    unsigned c = (unsigned char)tolower((unsigned char)*token);
    *character = modifiers == Alt ? 0 : modifiers == Ctrl ? c & 31 : c;
    int chord = HostLayoutChord(c);
    return chord ? chord | modifiers : 0;
}

static int find_key(const Bindings *b, int chord)
{
    for (int i = 0; i < b->count; ++i) if (b->keys[i] == chord) return i;
    return -1;
}

static void append(Bindings *b, int chord)
{
    if (chord && b->count < sizeof b->keys / sizeof b->keys[0] && find_key(b,chord) < 0) b->keys[b->count++] = (unsigned short)chord;
}

static void erase(Bindings *b, int at)
{
    if (at < 0 || at >= b->count) return;
    --b->count;
    memmove(b->keys + at,b->keys + at + 1,(b->count - at) * sizeof b->keys[0]);
}

static int same(const Bindings *a, const Bindings *b)
{
    return a->count == b->count && !memcmp(a->keys,b->keys,a->count * sizeof a->keys[0]);
}

/* The file uses stable physical scan codes. The UI supplies layout-specific labels. */
static int read_chord(const char **at)
{
    const char *p = *at;
    if (*p++ != '"') return 0;
    int mods = 0;
    if (!strncmp(p,"Ctrl+",5)) { p += 5; mods |= Ctrl; }
    if (!strncmp(p,"Alt+",4)) { p += 4; mods |= Alt; }
    if (!strncmp(p,"Shift+",6)) { p += 6; mods |= Shift; }
    if (strncmp(p,"Scan",4)) return 0;
    p += 4;
    if (!isxdigit((unsigned char)p[0]) || !isxdigit((unsigned char)p[1]) || p[2] != '"') return 0;
    unsigned scan;
    if (sscanf(p,"%2x",&scan) != 1 || !KeyChord(scan,0)) return 0;
    *at = p + 3;
    return mods | (int)scan;
}

static int parse_list(const char *p, Bindings *b)
{
    p = skip_space(p);
    if (*p++ != '[') return 0;
    b->count = 0;
    p = skip_space(p);
    while (*p != ']') {
        int key = read_chord(&p);
        if (!key) return 0;
        if (b->count < KeyBindingSlots) append(b,key);
        p = skip_space(p);
        if (*p == ']') break;
        if (*p++ != ',') return 0;
        p = skip_space(p);
    }
    return !*skip_space(p + 1);
}

static int file_path(char *path, const char *name)
{
    const char *dir = HostSettingsDir();
    return dir && HostPathJoin(path, HOST_PATH, dir, name);
}

/* A stored shortcut can have a screen-specific default. Save lists accept
 * Space for the Enter slot. Campaigns accept only Space for that slot. */
typedef struct { int key, alternate; } PhysicalKeys;
static int replay_letter, decline_letter;

static PhysicalKeys physical_keys(enum KeyContext action, enum KeyContext screen, int chord)
{
    if (action == KeysDecline && screen == KeysMessage && chord == decline_letter) return (PhysicalKeys){chord,0x1c};
    if (action == KeysAnswer && chord == 0x1c) {
        if (screen == KeysSlotPrompt) return (PhysicalKeys){0};
        if (screen == KeysCampaigns) return (PhysicalKeys){0x39,0};
        if (screen == KeysSlots) return (PhysicalKeys){0x1c,0x39};
    }
    if (action == KeysReplay && screen == KeysField && chord == replay_letter) return (PhysicalKeys){0};
    return (PhysicalKeys){chord,0};
}

static int match_key(const Bindings *b, enum KeyContext action, enum KeyContext screen, int physical)
{
    if (!physical) return -1;
    for (int i = 0; i < b->count; ++i) {
        PhysicalKeys keys = physical_keys(action,screen,b->keys[i]);
        if (keys.key == physical || keys.alternate == physical) return i;
    }
    return -1;
}

static int overlaps(int a, int b);
static int used_in(enum KeyContext action, enum KeyContext screen);
static int conflict_index(int a,int chord,int b,const Bindings *other);

int KeyReserved(int a, int key)
{
    enum KeyContext ctx = actions[a].context;
    if ((ctx == KeysGlobal || used_in(ctx,KeysOptions)) && (key == 15 || key == (15 | Shift))) return 1;
    if ((ctx == KeysGlobal || used_in(ctx,KeysWizard)) && (key == 15 || key == (15 | Shift) || key == 14)) return 1;
    if (ctx == KeysGlobal || used_in(ctx,KeysSlots)) {
        for (int digit = '0'; digit <= '9'; ++digit)
            if (key == HostLayoutChord(digit)) return 1;
    }
    return 0;
}

static void init(void)
{
    if (loaded) return;
    loaded = 1;
    replay_letter = HostLayoutChord('l');
    decline_letter = HostLayoutChord('n');
    for (int a = 0; a < ActionCount; ++a) {
        char tokens[96];
        const char *lists[] = { actions[a].defaults, actions[a].retired };
        Bindings *targets[] = { &defaults[a], &retired[a] };
        for (int i = 0; i < 2 && lists[i]; ++i) {
            snprintf(tokens,sizeof tokens,"%s",lists[i]);
            for (char *p = strtok(tokens," "); p; p = strtok(NULL," ")) {
                unsigned ignored;
                append(targets[i],default_chord(p,&ignored));
            }
        }
    }
    /* These native shortcuts belonged to individual menus before Close Menu was shared. */
    static const struct { enum KeyContext ctx; const char *token; } old_close[] = {
        { KeysInventory,"I" }, { KeysGuard,"M" }, { KeysGuard,"Enter" },
        { KeysAim,"Up" }, { KeysAim,"Down" },
        { KeysStash,"I" }, { KeysStash,"Enter" }, { KeysOptions,"O" },
        { KeysSlotPrompt,"Enter" }, { KeysSlotPrompt,"Space" }, { KeysSlotPrompt,"O" },
        { KeysMessage,"Space" }, { KeysPrompt,"O" }, { KeysCampaigns,"Enter" }, { KeysCampaigns,"Right" },
        { KeysOptions,"Space" }, { KeysOptions,"F10" }, { KeysSlots,"Backspace" }, { KeysSlots,"Left" }
    };
    for (unsigned i = 0; i < sizeof old_close / sizeof old_close[0]; ++i) {
        unsigned ignored;
        append(&old_close_keys[old_close[i].ctx],default_chord(old_close[i].token,&ignored));
    }
    memcpy(active,defaults,sizeof active);
    char path[HOST_PATH];
    if (!file_path(path,"keybindings.json")) return;
    FILE *f = fopen(path,"rb");
    if (!f) { read_error = errno != ENOENT; return; }
    Entry entries[MAX_KEYS] = {0};
    int count = 0;
    read_error = !read_settings_object(f,entries,&count);
    fclose(f);
    static const struct { const char *old_id, *shared_id; int priority; } aliases[] = {
        { "field.version", "general.version", 2 },
        { "office.version", "general.version", 1 },
        { "aim.version", "general.version", 1 },
        { "field.quickSave", "general.quickSave", 2 },
        { "office.quickSave", "general.quickSave", 1 },
        { "field.replay", "general.replay", 2 },
        { "guard.replay", "general.replay", 1 },
        { "prep.replay", "general.replay", 1 },
        { "aim.replay", "general.replay", 1 },
        { "prompt.accept", "general.yes", 2 },
        { "slotprompt.accept", "general.yes", 1 },
        { "wizardconfirm.enlist", "general.yes", 1 },
        { "prep.done", "general.yes", 1 }, { "amount.accept", "general.yes", 1 },
        { "message.dismiss", "general.no", 1 },
        { "slots.open", "general.yes", 1 },
        { "campaigns.open", "general.yes", 1 },
        { "prompt.decline", "general.no", 2 },
        { "slotprompt.decline", "general.no", 1 },
        { "wizardconfirm.cancel", "general.no", 1 },
        { "menu.select", "general.activate", 2 },
        { "options.activate", "general.activate", 1 },
        { "wizard.next", "general.activate", 1 },
        { "prep.prev", "navigation.left", 2 }, { "stash.prev", "navigation.left", 1 },
        { "prep.next", "navigation.right", 2 }, { "stash.next", "navigation.right", 1 },
        { "inventory.slot1", "field.slot1", 1 },
        { "inventory.slot2", "field.slot2", 1 },
        { "inventory.slot3", "field.slot3", 1 },
        { "inventory.slot4", "field.slot4", 1 },
        { "inventory.slot5", "field.slot5", 1 },
        { "inventory.slot6", "field.slot6", 1 },
        { "inventory.slot7", "field.slot7", 1 },
        { "inventory.slot8", "field.slot8", 1 },
        { "inventory.prev", "navigation.left", 2 }, { "inventory.next", "navigation.right", 2 },
        { "options.decrease", "navigation.left", 1 }, { "options.increase", "navigation.right", 1 },
        { "aim.prev", "navigation.left", 1 }, { "aim.next", "navigation.right", 1 },
        { "deployment.stash", "guard.stash", 1 }, { "campaigns.close", "navigation.close", 1 },
        { "inventory.close", "navigation.close", 2 },
        { "guard.close", "navigation.close", 1 },
        { "stash.close", "navigation.close", 1 },
        { "aim.close", "navigation.close", 1 },
        { "options.close", "navigation.close", 2 },
        { "slots.close", "navigation.close", 1 },
        { "wizard.cancel", "navigation.close", 1 },
        { "traversal.cancel", "navigation.close", 1 },
        { "amount.cancel", "navigation.close", 1 },
        { "slots.prevPage", "navigation.prevPage", 1 },
        { "options.prevPage", "navigation.prevPage", 2 },
        { "slots.nextPage", "navigation.nextPage", 1 },
        { "options.nextPage", "navigation.nextPage", 2 },
        { "slots.first", "navigation.first", 1 },
        { "options.first", "navigation.first", 2 },
        { "slots.last", "navigation.last", 1 },
        { "options.last", "navigation.last", 2 },
        { "options.up", "navigation.up", 2 },
        { "slots.up", "navigation.up", 1 },
        { "menu.up", "navigation.up", 1 },
        { "options.down", "navigation.down", 2 },
        { "slots.down", "navigation.down", 1 },
        { "menu.down", "navigation.down", 1 }
    };
    int priority[ActionCount] = {0};
    for (int i = 0; i < count; ++i) {
        const char *id = entries[i].key;
        if (!strcmp(id,"wizard.field") || !strcmp(id,"wizard.erase") || !strcmp(id,"options.nextTab") ||
            !strcmp(id,"options.prevTab") || !strncmp(id,"slots.slot",10)) continue;
        if (!strcmp(id,"aim.subtitles") || !strcmp(id,"guard.subtitles") ||
            !strcmp(id,"inventory.subtitles") || !strcmp(id,"prep.subtitles")) continue;
        int rank = 3;
        for (unsigned j = 0; j < sizeof aliases / sizeof aliases[0]; ++j) {
            if (strcmp(aliases[j].old_id,id)) continue;
            id = aliases[j].shared_id;
            rank = aliases[j].priority;
            break;
        }
        int a = 0;
        while (a < ActionCount && strcmp(actions[a].id,id)) ++a;
        if (a == ActionCount) {
            extras[extra_count++] = entries[i];
            entries[i] = (Entry){0};
        } else if (rank >= priority[a]) {
            priority[a] = rank;
            if (!parse_list(entries[i].value,&active[a])) read_error = 1;
            /* Space on a legacy open-list row belongs to the list-specific default. */
            if ((!strcmp(entries[i].key,"slots.open") || !strcmp(entries[i].key,"campaigns.open")) &&
                find_key(&active[a],0x39) >= 0) {
                int at = find_key(&active[a],0x39);
                if (find_key(&active[a],0x1c) >= 0) erase(&active[a],at);
                else active[a].keys[at] = 0x1c;
            }
            if (rank < 3 && actions[a].context == KeysMenuFlip) {
                const char *legacy = entries[i].key;
                int secondary = !strcmp(legacy,"aim.prev") ? 0x49 : !strcmp(legacy,"aim.next") ? 0x51 :
                                !strcmp(legacy,"options.increase") ? 0x1c : 0;
                if (secondary) erase(&active[a],find_key(&active[a],secondary));
            }
            if (rank < 3 && actions[a].context == KeysCloseMenu) {
                const char *legacy = entries[i].key;
                const char *toggle = !strcmp(legacy,"options.close") ? "O" :
                    !strcmp(legacy,"guard.close") ? "M" :
                    (!strcmp(legacy,"stash.close") || !strcmp(legacy,"inventory.close")) ? "I" : NULL;
                if (toggle) {
                    unsigned ignored;
                    int slot = find_key(&active[a],default_chord(toggle,&ignored));
                    if (slot >= 0) {
                        if (find_key(&active[a],1) >= 0) erase(&active[a],slot);
                        else active[a].keys[slot] = 1; /* Esc replaces the old screen toggle. */
                    }
                }
            }
        }
    }
    /* Merging screens can introduce an overlap in an older profile. Prefer an
     * explicit screen-specific override, otherwise the shared assignment. */
    for (int a = 0; a < ActionCount; ++a) {
        enum KeyContext ctx = actions[a].context;
        if (!actions[a].command_scan && ctx != KeysMenuFlip && ctx != KeysFieldInventory && ctx != KeysMenuPages && ctx != KeysSectorMaps && ctx != KeysMenuRows && ctx != KeysCloseMenu && ctx < KeysVersion) continue;
        for (int b = 0; b < ActionCount; ++b) {
            if (a == b || !overlaps(a,b)) continue;
            for (int k = active[a].count - 1; k >= 0; --k) {
                int at = conflict_index(a,active[a].keys[k],b,&active[b]);
                if (at < 0) continue;
                if (priority[b]) erase(&active[a],k);
                else erase(&active[b],at);
            }
        }
    }
    for (int a = 0; a < ActionCount; ++a)
        for (int k = active[a].count - 1; k >= 0; --k)
            if (KeyReserved(a,active[a].keys[k])) erase(&active[a],k);
    clear_settings(entries,&count);
    if (read_error) memcpy(active,defaults,sizeof active);
}

int KeyActionCount(void) { init(); return ActionCount; }
/* A title starts a visible section. Following contexts share that heading but keep
 * their own input dispatch and conflict rules. */
static const struct { enum KeyContext context; const char *title; } overview[] = {
    { KeysField, "Tactical" },
    { KeysGuard, "Sector operations" },
    { KeysStash, NULL },
    { KeysSectorMaps, NULL },
    { KeysTraversal, NULL },
    { KeysPrep, "Preparation" },
    { KeysAmount, NULL },
    { KeysOffice, "Office and recruitment" },
    { KeysAim, NULL },
    { KeysWizard, NULL },
    { KeysWizardConfirm, NULL },
    { KeysMenuRows, "Menus and general" },
    { KeysVersion, NULL },
    { KeysReplay, NULL },
    { KeysActivate, NULL },
    { KeysMenuFlip, NULL },
    { KeysMenuPages, NULL },
    { KeysCloseMenu, NULL },
    { KeysMenu, NULL },
    { KeysIntro, NULL },
    { KeysGlobal, NULL },
    { KeysAnswer, NULL },
    { KeysDecline, NULL },
    { KeysQuickSave, "Saves and campaigns" },
    { KeysSlotLists, NULL },
    { KeysSlots, NULL },
    { KeysCampaigns, NULL },
    { KeysSlotPrompt, NULL },
    { KeysMessage, NULL },
    { KeysDeveloper, "Developer" },
};

const int *KeyOverviewRows(int *count)
{
    static int rows[ActionCount + 2 * (sizeof overview / sizeof overview[0]) + 1], used;
    if (!used) {
        int pending_heading = -1;
        for (unsigned i = 0; i < sizeof overview / sizeof overview[0]; ++i) {
            if (overview[i].title) pending_heading = (int)i;
            for (int a = 0; a < ActionCount; ++a) {
                enum KeyContext group = actions[a].context;
                if (group == KeysFieldInventory || group == KeysMercSlots) group = KeysField;
                if (actions[a].display_group) group = actions[a].display_group;
                if (group != overview[i].context) continue;
                if (pending_heading >= 0) {
                    rows[used++] = KeyOverviewSpacer;
                    rows[used++] = ~pending_heading;
                    pending_heading = -1;
                }
                rows[used++] = a;
            }
        }
        rows[used++] = ActionCount;
    }
    *count = used;
    return rows;
}

static const char *binding_text(const char *id,const char *fallback)
{
    char key[96];
    snprintf(key,sizeof key,"STR_JAP_BIND_%s",id);
    for (char *p = key; *p; ++p) *p = isalnum((unsigned char)*p) ? (char)toupper((unsigned char)*p) : '_';
    return HostText(key,fallback);
}
const char *KeyOverviewTitle(int heading)
{
    const char *title = overview[~heading].title;
    return binding_text(title,title);
}
const char *KeyActionLabel(int a) { return binding_text(actions[a].id,actions[a].label); }
const char *KeyActionHelp(int a)
{
    if (!strcmp(actions[a].id,"field.recovery"))
        return HostText("STR_JAP_BIND_FIELD_RECOVERY_HELP","Use when an AI turn stalls to advance the turn and re-enable Done.");
    return NULL;
}
const char *KeyActionContext(int a) { return binding_text(contexts[actions[a].context],contexts[actions[a].context]); }
int KeyCount(int a) { init(); return active[a].count; }
int KeyAt(int a, int i) { return i >= 0 && i < KeyCount(a) ? active[a].keys[i] : 0; }

void KeyLabel(int key, char *out, size_t size)
{
    char name[48] = "";
    unsigned scan = key & 255;
    HostLayoutKeyName(scan,name,sizeof name);
    /* The original small font leaves both accent glyphs blank. */
    if (!strcmp(name,"^")) snprintf(name,sizeof name,"%s",HostText("STR_JAP_BIND_CARET","Caret"));
    if (!strcmp(name,"`")) snprintf(name,sizeof name,"%s",HostText("STR_JAP_BIND_GRAVE","Grave"));
    for (unsigned i = 0; i < sizeof specials / sizeof specials[0]; ++i)
        if (specials[i].scan == (int)scan && (scan != 41 || !name[0]))
            snprintf(name,sizeof name,"%s",specials[i].name);
    if (!name[0]) snprintf(name,sizeof name,"Key %02X",scan);
    snprintf(out,size,"%s%s%s%s",key & Ctrl ? "Ctrl+" : "",key & Alt ? "Alt+" : "",
             key & Shift ? "Shift+" : "",name);
}

void KeyBindingLabel(int a,int index,char *out,size_t size)
{
    int key = KeyAt(a,index);
    if (actions[a].context == KeysAnswer && key == 0x1c)
        snprintf(out,size,"%s",binding_text("Enter or list Space","Enter / Space"));
    else KeyLabel(key,out,size);
}

int KeyOpensSaveSlot(unsigned scan,unsigned mods)
{
    init();
    for (int a = 0; a < ActionCount; ++a)
        if (actions[a].context == KeysAnswer) return match_key(&active[a],KeysAnswer,KeysSlots,KeyChord(scan,mods)) >= 0;
    return 0;
}

int KeyScreenshot(unsigned scan, unsigned mods)
{
    init();
    return find_key(&active[ActionCount-1],KeyChord(scan,mods)) >= 0;
}

int KeyUsesSystemChord(unsigned scan, unsigned mods)
{
    if (HostControlsCapturing()) return KeyChord(scan,mods) != 0;
    init();
    int key = KeyChord(scan,mods);
    for (int a = 0; a < ActionCount; ++a) if (find_key(&active[a],key) >= 0) return 1;
    return 0;
}

static int used_in(enum KeyContext action, enum KeyContext screen)
{
    switch (action) {
    case KeysVersion: return screen == KeysField || screen == KeysAim || screen == KeysOffice;
    case KeysQuickSave: return screen == KeysField || screen == KeysOffice;
    case KeysReplay: return screen == KeysField || screen == KeysGuard || screen == KeysPrep || screen == KeysAim;
    case KeysAnswer: return screen == KeysPrep || screen == KeysAmount || screen == KeysPrompt || screen == KeysSlotPrompt || screen == KeysWizardConfirm || screen == KeysSlots || screen == KeysCampaigns;
    case KeysDecline: return screen == KeysMessage || screen == KeysPrompt || screen == KeysSlotPrompt || screen == KeysWizardConfirm;
    case KeysActivate: return screen == KeysMenu || screen == KeysOptions || screen == KeysWizard;
    default: break;
    }
    if (action == KeysFieldInventory) return screen == KeysField || screen == KeysInventory;
    if (action == KeysMercSlots) return screen == KeysField || screen == KeysInventory || screen == KeysStash;
    if (action == KeysMenuPages && screen == KeysAim) return 1;
    if (action == KeysMenuRows || action == KeysMenuPages) return screen == KeysMenu || screen == KeysOptions || screen == KeysSlots || screen == KeysCampaigns;
    if (action == KeysCloseMenu) {
        switch (screen) {
        case KeysInventory: case KeysGuard: case KeysStash: case KeysAim: case KeysOptions:
        case KeysSlots: case KeysCampaigns: case KeysWizard: case KeysWizardConfirm: case KeysMenu:
        case KeysPrompt: case KeysSlotPrompt: case KeysMessage: case KeysAmount: case KeysTraversal: return 1;
        default: return 0;
        }
    }
    return action == screen ||
           (action == KeysSlotLists && (screen == KeysSlots || screen == KeysCampaigns)) ||
           (action == KeysMenuFlip && (screen == KeysInventory || screen == KeysPrep || screen == KeysStash || screen == KeysAim || screen == KeysOptions)) ||
           (action == KeysSectorMaps && (screen == KeysDeployment || screen == KeysGuard || screen == KeysStash));
}

static int overlaps(int a, int b)
{
    enum KeyContext x = actions[a].context, y = actions[b].context;
    if (x == KeysGlobal || y == KeysGlobal || (x == KeysDeveloper && used_in(y,KeysField)) ||
        (y == KeysDeveloper && used_in(x,KeysField))) return 1;
    for (int ctx = KeysField; ctx <= KeysCampaigns; ++ctx)
        if (used_in(x,ctx) && used_in(y,ctx)) return 1;
    return 0;
}

static int conflict_index(int a, int chord, int b, const Bindings *other)
{
    enum KeyContext x = actions[a].context, y = actions[b].context;
    if (!overlaps(a,b)) return -1;
    for (int ctx = KeysField; ctx <= KeysCampaigns; ++ctx) {
        int debug_field = ctx == KeysField && (x == KeysDeveloper || y == KeysDeveloper);
        if (!used_in(x,ctx) && x != KeysGlobal && !(debug_field && x == KeysDeveloper)) continue;
        if (!used_in(y,ctx) && y != KeysGlobal && !(debug_field && y == KeysDeveloper)) continue;
        PhysicalKeys keys = physical_keys(x,ctx,chord);
        int at = match_key(other,y,ctx,keys.key);
        if (at >= 0) return at;
        at = match_key(other,y,ctx,keys.alternate);
        if (at >= 0) return at;
    }
    return -1;
}

int KeyConflict(int a, int key)
{
    init();
    for (int i = 0; i < ActionCount; ++i)
        if (i != a && conflict_index(a,key,i,&active[i]) >= 0) return i;
    return -1;
}

int KeyConflictCount(int a,int key)
{
    int n = 0;
    for (int i = 0; i < ActionCount; ++i)
        if (i != a && conflict_index(a,key,i,&active[i]) >= 0) ++n;
    return n;
}

static int save(void)
{
    char path[HOST_PATH], temp[HOST_PATH];
    char temp_name[64];
    snprintf(temp_name,sizeof temp_name,"keybindings.json.%lu.tmp",HostOsProcessId());
    if (read_error || !file_path(path,"keybindings.json") || !file_path(temp,temp_name)) return 0;
    FILE *f = fopen(temp,"wb");
    if (!f) return 0;
    fputs("{",f);
    int count = 0;
    for (int a = 0; a < ActionCount; ++a) {
        if (same(&defaults[a],&draft[a])) continue;
        fprintf(f,"%s\n  \"%s\": [",count++ ? "," : "",actions[a].id);
        for (int i = 0; i < draft[a].count; ++i) {
            int k = draft[a].keys[i];
            fprintf(f,"%s\"%s%s%sScan%02X\"",i ? ", " : "",k & Ctrl ? "Ctrl+" : "",
                    k & Alt ? "Alt+" : "",k & Shift ? "Shift+" : "",k & 255);
        }
        fputc(']',f);
    }
    for (int i = 0; i < extra_count; ++i)
        fprintf(f,"%s\n  \"%s\": %s",count++ ? "," : "",extras[i].key,extras[i].value);
    fputs("\n}\n",f);
    int ok = !ferror(f);
    if (fclose(f) || !ok || !HostPathRename(temp,path,1)) { HostPathDelete(temp); return 0; }
    memcpy(active,draft,sizeof active);
    return 1;
}

int KeyChange(int a, int index, int chord)
{
    init();
    if (a < 0 || a >= ActionCount || index < 0 || index >= KeyBindingSlots || index > active[a].count || chord < 0 || chord >= Chords || (chord && KeyReserved(a,chord))) return 0;
    memcpy(draft,active,sizeof draft);
    for (int i = 0; chord && i < ActionCount; ++i)
        if (i != a) {
            int at;
            while ((at = conflict_index(a,chord,i,&draft[i])) >= 0) erase(&draft[i],at);
        }
    Bindings *b = &draft[a];
    if (!chord) erase(b,index);
    else if (index == b->count) append(b,chord);
    else {
        b->keys[index] = (unsigned short)chord;
        for (int i = b->count - 1; i >= 0; --i) if (i != index && b->keys[i] == chord) erase(b,i);
    }
    return save();
}

int KeyRestoreAction(int a)
{
    init();
    memcpy(draft,active,sizeof draft);
    for (int i = 0; i < ActionCount; ++i) {
        if (i == a || !overlaps(a,i)) continue;
        for (int k = 0; k < defaults[a].count; ++k) {
            int key = defaults[a].keys[k];
            /* Some legacy chords intentionally have a different developer meaning. */
            if (conflict_index(a,key,i,&defaults[i]) < 0) {
                int at;
                while ((at = conflict_index(a,key,i,&draft[i])) >= 0) erase(&draft[i],at);
            }
        }
    }
    draft[a] = defaults[a];
    return save();
}

int KeyResetAll(void)
{
    init();
    memcpy(draft,defaults,sizeof draft);
    return save();
}

int KeyTranslate(enum KeyContext ctx, unsigned *scan, unsigned *ch, unsigned *mods)
{
    init();
    int key = KeyChord(*scan,*mods), removed = 0;
    for (int a = 0; key && a < ActionCount; ++a) {
        if (!used_in(actions[a].context,ctx)) continue;
        enum KeyContext scope = actions[a].context;
        if (match_key(&active[a],scope,ctx,key) >= 0) {
            if (actions[a].command_scan) {
                *scan = actions[a].command_scan;
                *ch = 0;
                *mods &= ~15u;
                return 1;
            }
            if (scope != KeysDecline && scope != KeysAnswer && scope != KeysReplay && find_key(&defaults[a],key) >= 0) return 1;
            char token[32];
            sscanf(*actions[a].defaults ? actions[a].defaults : actions[a].retired,"%31s",token);
            if (scope == KeysDecline) strcpy(token,ctx == KeysMessage ? "Enter" : "N");
            if (scope == KeysAnswer) {
                if (ctx == KeysPrep || ctx == KeysAmount) strcpy(token,"Enter");
                else strcpy(token,(ctx == KeysSlots || ctx == KeysCampaigns) ? "Space" : "Y");
            }
            if (scope == KeysReplay) strcpy(token,ctx == KeysField ? "Shift+L" : "L");
            int k = default_chord(token,ch);
            *mods = (*mods & ~15u) | (k & Shift ? 2 : 0) | (k & Ctrl ? 4 : 0) | (k & Alt ? 8 : 0);
            *scan = k & 255;
            /* Alt commands in the DOS jump table use the original US letter scan. */
            if (!strncmp(token,"Alt+",4)) {
                switch (token[4]) {
                case 'E': *scan = 0x12; break;
                case 'Q': *scan = 0x10; break;
                case 'L': *scan = 0x26; break;
                case 'X': *scan = 0x2d; break;
                case 'S': *scan = 0x1f; break;
                case 'R': *scan = 0x13; break;
                }
            }
            return 1;
        }
        if (match_key(&defaults[a],scope,ctx,key) >= 0 || find_key(&retired[a],key) >= 0) removed = 1;
    }
    /* Outside combat the unlocked keypad can still page through native menus.
     * Resolve that fallback through the menu bindings so rebinding still works. */
    if (!removed && ctx != KeysField && !*ch && (*scan == KeyNum9 || *scan == KeyNum3)) {
        *scan = *scan == KeyNum9 ? 0x49 : 0x51;
        return KeyTranslate(ctx,scan,ch,mods);
    }
    /* The DOS dispatcher interprets the Page scans as view cycling. Only a
     * resolved layout binding should reach those commands in the field. */
    if (ctx == KeysField && (*scan == 0x49 || *scan == 0x51)) return 0;
    /* Only the configured merc-slot chords should reach the stash as F1–F8. */
    if (ctx == KeysStash && *scan >= 0x3b && *scan <= 0x42) return 0;
    return !removed && (ctx > KeysCampaigns || find_key(&old_close_keys[ctx],key) < 0);
}

void KeyTranslateGuest(enum KeyContext ctx)
{
    if (!guest_key_count) return;
    unsigned index = guest_key_read & 15;
    if (host_key_resolved[index]) return;
    unsigned char *e = guest_keys + index * 5;
    unsigned m = e[0], c = e[2], s = e[3], original = s;
    if (ctx == KeysField && G8(GL(loc_955E9) + 3) == 4) {
        int chord = KeyChord(s,m);
        for (int a = 0; a < ActionCount; ++a) {
            if (actions[a].context == KeysDeveloper &&
                (find_key(&active[a],chord) >= 0 || find_key(&defaults[a],chord) >= 0)) {
                ctx = KeysDeveloper;
                break;
            }
        }
    }
    if (!KeyTranslate(ctx,&s,&c,&m)) { s = 0xfe; c = 0xff; }
    int slot_key = (ctx == KeysField || ctx == KeysInventory) && s >= 0x3b && s <= 0x42;
    if (slot_key && ctx == KeysField) {
        HostGroupKey(0x70 + s - 0x3b,host_key_repeat[index],host_key_left_ctrl[index]);
        if (s != original || m != e[0]) guest_group_fkey_ctrl = !!(m & 4);
    }
    if (ctx == KeysSlotPrompt && (c == 13 || c == ' ')) c = 27;
    e[0] = (unsigned char)m;
    e[2] = (unsigned char)c;
    e[3] = e[4] = (unsigned char)s;
    if (slot_key && !host_key_repeat[index] && HostQuickSelect() && guest_key_count < 16) {
        unsigned head = (index + 15) & 15;
        memcpy(guest_keys + head * 5,e,5);
        host_key_resolved[index] = host_key_resolved[head] = 1;
        guest_key_read = (unsigned char)head;
        ++guest_key_count;
    }
}
#define KEY_HOOK(name,ctx) void HookKeys##name(HookRegs *r) { (void)r; KeyTranslateGuest(ctx); }
KEY_HOOK(Field,KeysField)
KEY_HOOK(Inventory,KeysInventory)
KEY_HOOK(Prep,guest_stash_active ? KeysStash : KeysPrep)
KEY_HOOK(Guard,guest_island_map_visible && !guest_stash_map_keyboard ? KeysDeployment : KeysGuard)
KEY_HOOK(Aim,KeysAim)
KEY_HOOK(Office,KeysOffice)
KEY_HOOK(Prompt,HostSlotQuestionActive() ? KeysSlotPrompt : KeysPrompt)
KEY_HOOK(Message,KeysMessage)
KEY_HOOK(Menu,KeysMenu)
KEY_HOOK(Traversal,KeysTraversal)
KEY_HOOK(Intro,KeysIntro)
