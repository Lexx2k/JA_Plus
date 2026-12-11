/* Campaign save groups. Each has three rotating quicksave slots; manual slots are allocated as needed.
 * Native office and tactical payloads are staged and replaced as complete directories. */
#define _CRT_SECURE_NO_WARNINGS
#include "host-hook.h"
#include "host-sys.h"
#include "host-options-screen.h"
#include "host-text.h"
#include <limits.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { QuickSlot = 1, QuickSlot2 = INT_MAX - 1, QuickSlot3 = INT_MAX,
       QuickSlotCount = 3, LoadMode = 0, SaveMode = 1 };
static const unsigned quick_slots[QuickSlotCount] = { QuickSlot, QuickSlot2, QuickSlot3 };

static unsigned quick_number(unsigned slot)
{
    for (unsigned i = 0; i < QuickSlotCount; ++i)
        if (slot == quick_slots[i]) return i + 1;
    return 0;
}
#define UnassignedCampaign UINT_MAX
enum { KindTactical = 'T', KindOffice = 'O' };

static const char *const set_files[] = { "quick.sav", "DAY.SAV", "OFFICE.SAV", "replay.rec" };
static const char sector_files[] = "sec??.tmp";
static const char office_file[] = "office.sav";    /* an office save in a slot folder */
static char office_temp[] = "slot.sav";            /* the game writes and reads office saves here (write folder) */
static const char office_return[] = "OFFICE.SAV";   /* what the game reads when a day is aborted */

struct Slot {
    unsigned id;
    int filled, kind;
    unsigned int seq, day, sector, year, month, date, hour, minute;
    char name[HostSaveNameCapacity];
};
static unsigned active_campaign = UnassignedCampaign, picked_campaign = UnassignedCampaign;
static unsigned new_slot_offered;
static int create_only;
static char manual_name[HostSaveNameCapacity];
static HostTime campaign_started;

static const char *root(void)
{
    const char *path = getenv("JA_WRITE_ROOT");
    return path && *path ? path : NULL;
}

static int join(char out[HOST_MAX_PATH], const char *folder, const char *name)
{
    return host_snprintf(out, HOST_MAX_PATH, "%s" HOST_SEP "%s", folder, name) >= 0;
}

static int saves_folder(char out[HOST_MAX_PATH])
{
    const char *library = getenv("JA_SAVE_LIBRARY");
    if (library && *library) return host_strcpy(out, HOST_MAX_PATH, library);
    return root() && join(out, root(), "saves");
}

static int group_folder(char out[HOST_MAX_PATH], unsigned campaign)
{
    char saves[HOST_MAX_PATH], name[32];
    if (!saves_folder(saves) || campaign == UnassignedCampaign) return 0;
    if (campaign == 0) return join(out, saves, "legacy");
    return host_snprintf(name, sizeof name, "game%u", campaign) >= 0 && join(out, saves, name);
}

/* Keep slot1 for existing quicksaves. The other two directories cannot
 * collide with a campaign's numbered manual saves. */
static int slot_name(char out[48], unsigned slot, const char *suffix)
{
    unsigned quick = quick_number(slot);
    return quick > 1 ? host_snprintf(out, 48, "quick%u%s", quick, suffix) >= 0
                     : host_snprintf(out, 48, "slot%u%s", slot, suffix) >= 0;
}

static int slot_path(char out[HOST_MAX_PATH], unsigned campaign, unsigned slot, const char *suffix)
{
    char folder[HOST_MAX_PATH], name[48];
    return group_folder(folder, campaign) && slot_name(name, slot, suffix) &&
           join(out, folder, name);
}

/* An interrupted replacement leaves the previous complete slot under .old. */
static int slot_folder(char out[HOST_MAX_PATH], unsigned campaign, unsigned slot)
{
    char old[HOST_MAX_PATH];
    if (!slot_path(out, campaign, slot, "")) return 0;
    if (!host_dir_exists(out) && slot_path(old, campaign, slot, ".old") && host_dir_exists(old))
        return host_strcpy(out, HOST_MAX_PATH, old);
    return 1;
}

static int in_root(char out[HOST_MAX_PATH], const char *name)
{
    return root() && join(out, root(), name);
}

static int exists(const char *path)
{
    return host_file_exists(path);
}

/* The day number at the start of a save file (quick.sav and the office saves both begin with it). */
static unsigned int file_day(const char *path)
{
    unsigned char word[2] = { 0, 0 };
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    size_t got = fread(word, 1, 2, file);
    fclose(file);
    return got == 2 ? (unsigned int)(word[0] | (word[1] << 8)) : 0;
}

static int read_metadata(const char *folder, struct Slot *s)
{
    char path[HOST_MAX_PATH], line[160];
    memset(s, 0, sizeof *s);
    if (!join(path, folder, "slot.txt")) return 0;
    FILE *file = fopen(path, "r");
    if (!file) return errno == ENOENT;
    int ok = 0;
    if (fgets(line, sizeof line, file)) {
        char kind = 0;
        if (sscanf(line, "JA_SLOT_2 %c %u %u %u %u %u %u %u %u", &kind, &s->seq, &s->day, &s->sector, &s->year,
                   &s->month, &s->date, &s->hour, &s->minute) == 9 &&
            (kind == KindTactical || kind == KindOffice)) {
            s->kind = kind;
            ok = 1;
        } else if (sscanf(line, "JA_SLOT_1 %u %u %u %u %u %u %u", &s->day, &s->sector, &s->year, &s->month, &s->date,
                          &s->hour, &s->minute) == 7) {
            s->kind = KindTactical;
            s->seq = 0;
            ok = 1;
        }
    }
    /* Older slot readers use only the header. Optional display text never becomes a path. */
    if (ok && fgets(line, sizeof line, file) && !strncmp(line, "NAME ", 5)) {
        char *name = line + 5;
        size_t length = strcspn(name, "\r\n");
        size_t i = 0;
        while (i < length && (unsigned char)name[i] >= 32 && (unsigned char)name[i] <= 126) ++i;
        if (i == length && length < sizeof s->name) memcpy(s->name, name, length);
    }
    int readable = !ferror(file);
    fclose(file);
    if (ok) {
        if (!join(path, folder, s->kind == KindOffice ? office_file : "quick.sav")) return 0;
        s->filled = exists(path);
        if (!s->filled) {
            FILE *payload = fopen(path, "rb");
            if (!payload) return readable && errno == ENOENT;
            fclose(payload);
            s->filled = 1;
        }
    }
    return readable;
}

static struct Slot read_slot(unsigned campaign, unsigned slot)
{
    char folder[HOST_MAX_PATH];
    struct Slot result = {0};
    if (slot_folder(folder, campaign, slot)) read_metadata(folder, &result);
    result.id = slot;
    return result;
}

/* Removes from `folder` the sector files that `keep` does not hold (all when keep is NULL). */
struct Drop {
    const char *folder, *keep;
    int complete;
};

static int drop_one(const char *name, int is_dir, void *context)
{
    struct Drop *drop = context;
    char path[HOST_MAX_PATH];
    if (is_dir || !host_wildcard_match(sector_files, name)) return 0;
    if (drop->keep && join(path, drop->keep, name) && exists(path)) return 0;
    if (!join(path, drop->folder, name) || !host_delete_file(path)) drop->complete = 0;
    return 0;
}

static int drop_sector_files(const char *folder, const char *keep)
{
    struct Drop drop = {folder, keep, 1};
    return host_list_dir(folder, "*", drop_one, &drop) >= 0 && drop.complete;
}

/* Makes the tactical set in `to` equal to the one in `from`. 0 when a file could not be copied. */
struct Copy {
    const char *from, *to;
    int complete;
};

static int copy_one(const char *name, int is_dir, void *context)
{
    struct Copy *copy = context;
    char source[HOST_MAX_PATH], target[HOST_MAX_PATH];
    if (!host_wildcard_match(sector_files, name)) return 0;
    if (is_dir || !join(source, copy->from, name) || !join(target, copy->to, name) || !host_copy_file(source, target))
        copy->complete = 0;
    return 0;
}

static int copy_set(const char *from, const char *to)
{
    char source[HOST_MAX_PATH], target[HOST_MAX_PATH];
    struct Copy copy = {from, to, 1};
    if (!drop_sector_files(to, from)) return 0;
    for (unsigned int i = 0; i < HOST_COUNT(set_files); ++i) {
        if (!join(source, from, set_files[i]) || !join(target, to, set_files[i])) return 0;
        if (!exists(source)) {
            if (exists(target) && !host_delete_file(target)) copy.complete = 0;
        } else if (!host_copy_file(source, target))
            copy.complete = 0;
    }
    return host_list_dir(from, "*", copy_one, &copy) >= 0 && copy.complete;
}

static int write_slot_txt(const char *folder, int kind, unsigned int seq, unsigned int day, unsigned int sector,
                          const HostTime *when, const char *name)
{
    char path[HOST_MAX_PATH], temp[HOST_MAX_PATH];
    if (!join(path, folder, "slot.txt") || !join(temp, folder, "slot.txt.new")) return 0;
    FILE *file = fopen(temp, "w");
    if (!file) return 0;
    int ok = fprintf(file, "JA_SLOT_2 %c %u %u %u %u %u %u %u %u\n", kind, seq, day, sector & 0xff,
                     when->year, when->month, when->day, when->hour, when->minute) >= 0;
    if (ok && name && *name) ok = fprintf(file, "NAME %s\n", name) >= 0;
    if (fclose(file) != 0) ok = 0;
    if (ok && host_replace_file(temp, path)) return 1;
    host_delete_file(temp);
    return 0;
}

/* Remove only game-owned files. Carry editor backups and other additions into the published
 * slot without replacing anything. A failed cleanup leaves its remaining files for the retry. */
struct Retire { const char *folder, *live; };
static int retire_one(const char *name, int is_dir, void *context)
{
    const struct Retire *r = context;
    char path[HOST_MAX_PATH], dest[HOST_MAX_PATH];
    if (!strcmp(name, ".") || !strcmp(name, "..") || !join(path, r->folder, name)) return 0;
    int owned = !strcmp(name, "slot.txt") || !strcmp(name, "slot.txt.new") ||
                !strcmp(name, office_file) || host_wildcard_match(sector_files, name);
    for (unsigned int i = 0; i < HOST_COUNT(set_files); ++i)
        if (!host_stricmp(name, set_files[i])) owned = 1;
    if (owned && !is_dir) host_delete_file(path);
    else if (r->live && join(dest, r->live, name) && !host_path_exists(dest)) rename(path, dest);
    return 0;
}

static int retire_folder(const char *folder, const char *live)
{
    if (!host_path_exists(folder)) return 1;
    struct Retire retire = { folder, live };
    host_list_dir(folder, "*", retire_one, &retire);
    return host_rmdir(folder);
}

static int store_slot(unsigned campaign, unsigned slot, int kind, const char *source, unsigned int sector,
                      const HostTime *when, unsigned int seq, int only_empty, const char *name)
{
    char live[HOST_MAX_PATH], stage[HOST_MAX_PATH], old[HOST_MAX_PATH], lock_path[HOST_MAX_PATH];
    char saves[HOST_MAX_PATH], payload[HOST_MAX_PATH];
    if (!group_folder(saves, campaign) || !host_mkdirs(saves) || !slot_path(live, campaign, slot, "") ||
        !slot_path(stage, campaign, slot, ".new") || !slot_path(old, campaign, slot, ".old") ||
        !slot_path(lock_path, campaign, slot, ".lock") ||
        !join(payload, stage, kind == KindOffice ? office_file : "quick.sav")) return 0;

    FILE *lock = host_try_file_lock(lock_path);
    if (!lock) return 0;
    int ok = 0;
    /* Recover an interrupted publication before reusing either working directory. */
    if (!host_dir_exists(live) && host_dir_exists(old) && rename(old, live) != 0) goto done;
    if (only_empty && host_dir_exists(live)) { ok = -1; goto done; }
    if (!retire_folder(old, live) || !retire_folder(stage, NULL) || !host_mkdir(stage)) goto done;
    if (kind == KindOffice ? !host_copy_file(source, payload) : !copy_set(source, stage)) goto done;
    HostFileInfo info;
    if (!host_file_info(payload, &info) || info.is_dir || info.size < 2) goto done;
    unsigned int day = file_day(payload);
    if (!write_slot_txt(stage, kind, seq, day, sector, when, quick_number(slot) ? NULL : name)) goto done;

    int previous = host_dir_exists(live);
    if (previous && rename(live, old) != 0) goto done;
    if (rename(stage, live) != 0) {
        if (previous && rename(old, live) != 0)
            fprintf(stderr, "Save slot %d remains available in %s\n", slot, old);
        goto done;
    }
    ok = 1;
    if (previous) retire_folder(old, live);
done:
    if (!ok) retire_folder(stage, NULL);
    fclose(lock);
    return ok;
}

typedef struct {
    struct Slot *items;
    unsigned count, capacity, campaign;
    int failed;
} SlotList;

static int numeric_name(const char *name, const char *prefix, const char *suffix, unsigned *out)
{
    size_t n = strlen(prefix);
    if (strncmp(name, prefix, n) || name[n] < '1' || name[n] > '9') return 0;
    unsigned id = 0;
    const char *p = name + n;
    while (*p >= '0' && *p <= '9') {
        unsigned digit = (unsigned)(*p++ - '0');
        if (id > (INT_MAX - digit) / 10u) return 0;
        id = id * 10u + digit;
    }
    if (strcmp(p, suffix)) return 0;
    *out = id;
    return 1;
}

static int read_slot_name(const char *name, const char *suffix, unsigned *slot)
{
    unsigned quick;
    if (numeric_name(name, "quick", suffix, &quick) && quick >= 2 && quick <= QuickSlotCount) {
        *slot = quick_slots[quick - 1];
        return 1;
    }
    return numeric_name(name, "slot", suffix, slot) && quick_number(*slot) <= 1;
}

static int append_slot(const char *name, int is_dir, void *context)
{
    SlotList *list = context;
    unsigned id;
    if (!is_dir) return 0;
    if (!read_slot_name(name, "", &id)) {
        char live[HOST_MAX_PATH];
        if (!read_slot_name(name, ".old", &id) || !slot_path(live, list->campaign, id, "") ||
            host_dir_exists(live))
            return 0;
    }
    struct Slot s = read_slot(list->campaign, id);
    if (!s.filled) return 0;
    if (list->count == list->capacity) {
        unsigned capacity = list->capacity ? list->capacity * 2u : 16u;
        if (capacity < list->capacity || capacity > INT_MAX / sizeof s) {
            list->failed = 1;
            return 1;
        }
        void *items = realloc(list->items, capacity * sizeof s);
        if (!items) {
            list->failed = 1;
            return 1;
        }
        list->items = items;
        list->capacity = capacity;
    }
    list->items[list->count++] = s;
    return 0;
}

static int scan_slots(unsigned campaign, SlotList *list)
{
    char folder[HOST_MAX_PATH];
    memset(list, 0, sizeof *list);
    list->campaign = campaign;
    if (!group_folder(folder, campaign)) return 0;
    if (!host_dir_exists(folder)) return 1;
    return host_list_dir(folder, "*", append_slot, list) >= 0 && !list->failed;
}

static int newer_first(const void *pa, const void *pb)
{
    const struct Slot *a = pa, *b = pb;
    if (a->seq != b->seq) return a->seq > b->seq ? -1 : 1;
    return a->id > b->id ? -1 : a->id < b->id;
}

static unsigned next_manual(const SlotList *list)
{
    unsigned largest = QuickSlot;
    for (unsigned i = 0; i < list->count; ++i)
        if (!quick_number(list->items[i].id) && list->items[i].id > largest) largest = list->items[i].id;
    return largest < QuickSlot2 - 1 ? largest + 1 : 0;
}

/* Publish small advisory files with an atomic rename; callers serialize writers. */
static int write_text(const char *folder, const char *name, const char *text)
{
    char path[HOST_MAX_PATH], temp[HOST_MAX_PATH];
    if (!join(path, folder, name) || host_snprintf(temp, sizeof temp, "%s.new", path) < 0) return 0;
    FILE *f = fopen(temp, "w");
    if (!f) return 0;
    int ok = fputs(text, f) >= 0;
    if (fclose(f) != 0) ok = 0;
    if (ok && host_replace_file(temp, path)) return 1;
    host_delete_file(temp);
    return 0;
}

static void remember_current(unsigned campaign, unsigned slot)
{
    char folder[HOST_MAX_PATH], lock_path[HOST_MAX_PATH], text[64];
    if (!saves_folder(folder) || !join(lock_path, folder, "current.lock")) return;
    FILE *lock = host_try_file_lock(lock_path);
    if (!lock) return;
    if (read_slot(campaign, slot).filled) {
        host_snprintf(text, sizeof text, "%u %u\n", campaign, slot);
        write_text(folder, "current.txt", text);
    }
    fclose(lock);
}

static int import_legacy(void);

static int save_campaign_date(const char *folder, const HostSlotGroup *g)
{
    char text[96];
    host_snprintf(text, sizeof text, "JA_CAMPAIGN_1 %04u %02u %02u %02u %02u\n", g->year, g->month, g->date, g->hour,
                  g->minute);
    return write_text(folder, "campaign.txt", text);
}

static int valid_group_date(unsigned year, unsigned month, unsigned date, unsigned hour, unsigned minute)
{
    static const unsigned days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 1 || year > 9999 || month < 1 || month > 12 || hour > 23 || minute > 59) return 0;
    unsigned leap = month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return date >= 1 && date <= days[month - 1] + leap;
}

static int read_campaign_date(const char *folder, HostSlotGroup *group)
{
    char path[HOST_MAX_PATH];
    if (!join(path, folder, "campaign.txt")) return 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    unsigned y, m, d, h, n;
    int ok = fscanf(f, "JA_CAMPAIGN_1 %u %u %u %u %u", &y, &m, &d, &h, &n) == 5 && valid_group_date(y, m, d, h, n);
    fclose(f);
    if (ok) {
        group->year = y;
        group->month = m;
        group->date = d;
        group->hour = h;
        group->minute = n;
    }
    return ok;
}

static void infer_campaign_date(const SlotList *list, HostSlotGroup *g)
{
    uint64_t earliest = UINT64_MAX;
    for (unsigned i = 0; i < list->count; ++i) {
        const struct Slot *s = &list->items[i];
        if (!valid_group_date(s->year, s->month, s->date, s->hour, s->minute)) continue;
        uint64_t stamp = ((((uint64_t)s->year * 13 + s->month) * 32 + s->date) * 24 + s->hour) * 60 + s->minute;
        if (stamp >= earliest) continue;
        earliest = stamp;
        g->year = s->year;
        g->month = s->month;
        g->date = s->date;
        g->hour = s->hour;
        g->minute = s->minute;
    }
}

int HostSaveGroupInfo(unsigned campaign, HostSlotGroup *out)
{
    *out = (HostSlotGroup){.campaign = campaign};
    char folder[HOST_MAX_PATH];
    if (!group_folder(folder, campaign) || !host_dir_exists(folder)) return 0;
    if (!campaign || read_campaign_date(folder, out)) return 1;
    SlotList list;
    int ok = scan_slots(campaign, &list);
    if (ok) infer_campaign_date(&list, out);
    free(list.items);
    return ok;
}

static int preserve_campaign_date(unsigned campaign)
{
    if (!campaign) return 1;
    char folder[HOST_MAX_PATH];
    HostSlotGroup group = {0};
    if (!group_folder(folder, campaign)) return 0;
    if (read_campaign_date(folder, &group)) return 1;
    if (!HostSaveGroupInfo(campaign, &group)) return 0;
    return !group.year || save_campaign_date(folder, &group);
}

static unsigned retired_campaign_id(const char *folder)
{
    char path[HOST_MAX_PATH];
    if (!join(path, folder, "campaign-id.txt")) return UINT_MAX;
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT ? 0 : UINT_MAX;
    unsigned last;
    if (fscanf(f, "%u", &last) != 1 || last > INT_MAX) last = UINT_MAX;
    fclose(f);
    return last;
}

static int ensure_campaign(void)
{
    if (!import_legacy()) return 0;
    char folder[HOST_MAX_PATH];
    if (active_campaign != UnassignedCampaign && group_folder(folder, active_campaign) && host_dir_exists(folder))
        return 1;
    active_campaign = UnassignedCampaign;
    if (!saves_folder(folder)) return 0;
    unsigned retired = retired_campaign_id(folder);
    if (retired >= INT_MAX) return 0;
    /* mkdir claims the identity atomically, even for simultaneous new games. */
    for (unsigned id = retired + 1; id <= INT_MAX; ++id) {
        if (!group_folder(folder, id)) return 0;
        if (host_mkdir(folder)) {
            if (!campaign_started.year) host_local_time(&campaign_started);
            HostSlotGroup g = {.year = campaign_started.year,
                               .month = campaign_started.month,
                               .date = campaign_started.day,
                               .hour = campaign_started.hour,
                               .minute = campaign_started.minute};
            if (!save_campaign_date(folder, &g)) {
                host_rmdir(folder);
                return 0;
            }
            active_campaign = id;
            return 1;
        }
        if (!host_dir_exists(folder)) return 0;
    }
    return 0;
}

typedef struct {
    HostSlotGroup group;
    unsigned seq, slot;
} GroupEntry;
typedef struct {
    GroupEntry *entries;
    unsigned count, capacity;
    int failed;
} GroupList;

static int append_group(const char *name, int is_dir, void *context)
{
    GroupList *groups = context;
    unsigned campaign = 0;
    if (!is_dir || (strcmp(name, "legacy") && !numeric_name(name, "game", "", &campaign))) return 0;
    SlotList list;
    int ok = scan_slots(campaign, &list);
    if (!ok) {
        free(list.items);
        groups->failed = 1;
        return 1;
    }
    if (!list.count) {
        free(list.items);
        return 0;
    }
    struct Slot newest = list.items[0];
    for (unsigned i = 1; i < list.count; ++i)
        if (newer_first(&list.items[i], &newest) < 0) newest = list.items[i];
    HostSlotGroup info = {.campaign = campaign, .latest = newest.day, .count = list.count, .revision = newest.seq};
    char folder[HOST_MAX_PATH];
    if (campaign && group_folder(folder, campaign) && !read_campaign_date(folder, &info))
        infer_campaign_date(&list, &info);
    free(list.items);
    if (groups->count == groups->capacity) {
        unsigned capacity = groups->capacity ? groups->capacity * 2u : 8u;
        if (capacity < groups->capacity || capacity > INT_MAX / sizeof(GroupEntry)) {
            groups->failed = 1;
            return 1;
        }
        void *p = realloc(groups->entries, capacity * sizeof(GroupEntry));
        if (!p) {
            groups->failed = 1;
            return 1;
        }
        groups->entries = p;
        groups->capacity = capacity;
    }
    GroupEntry *entry = &groups->entries[groups->count++];
    entry->group = info;
    entry->seq = newest.seq;
    entry->slot = newest.id;
    return 0;
}

static int group_newer_first(const void *pa, const void *pb)
{
    const GroupEntry *a = pa, *b = pb;
    if (a->seq != b->seq) return a->seq > b->seq ? -1 : 1;
    return a->group.campaign > b->group.campaign ? -1 : a->group.campaign < b->group.campaign;
}

static int scan_groups(GroupList *groups)
{
    char folder[HOST_MAX_PATH];
    memset(groups, 0, sizeof *groups);
    if (!saves_folder(folder) || host_list_dir(folder, "*", append_group, groups) < 0 || groups->failed) return 0;
    if (groups->count > 1) qsort(groups->entries, groups->count, sizeof *groups->entries, group_newer_first);
    return 1;
}

int HostSaveGroups(HostSlotGroup **out)
{
    GroupList list;
    *out = NULL;
    if (!import_legacy()) return -1;
    int ok = scan_groups(&list);
    if (ok && list.count) {
        *out = malloc(list.count * sizeof **out);
        if (!*out)
            ok = 0;
        else
            for (unsigned i = 0; i < list.count; ++i)
                (*out)[i] = list.entries[i].group;
    }
    free(list.entries);
    return ok ? (int)list.count : -1;
}

int HostSaveRows(unsigned campaign, int save, HostSlotRow **out)
{
    *out = NULL;
    if (!import_legacy() || (save && campaign != active_campaign)) return -1;
    SlotList list;
    if (!scan_slots(campaign, &list)) {
        free(list.items);
        return -1;
    }
    if (list.count > 1) qsort(list.items, list.count, sizeof *list.items, newer_first);
    HostSlotRow *rows = calloc(list.count + 2u, sizeof *rows);
    if (!rows) {
        free(list.items);
        return -1;
    }
    unsigned n = 0;
    if (save && (new_slot_offered = next_manual(&list)) != 0)
        rows[n++] = (HostSlotRow){.slot = new_slot_offered, .usable = 1};
    int quick_found = 0;
    for (unsigned i = 0; i < list.count; ++i) {
        const struct Slot *s = &list.items[i];
        unsigned quick = quick_number(s->id);
        if (quick) quick_found = 1;
        rows[n++] = (HostSlotRow){.slot = s->id,
                                  .quicksave = quick,
                                  .usable = !save || !quick,
                                  .filled = 1,
                                  .office = s->kind == KindOffice,
                                  .day = s->day,
                                  .sector = s->sector,
                                  .has_time = s->year != 0,
                                  .date = s->date,
                                  .month = s->month,
                                  .hour = s->hour,
                                  .minute = s->minute,
                                  .revision = s->seq};
        if (!quick) memcpy(rows[n - 1].name, s->name, sizeof s->name);
    }
    if (save && !quick_found) rows[n++] = (HostSlotRow){.slot = QuickSlot, .quicksave = 1};
    free(list.items);
    *out = rows;
    return (int)n;
}

/* Reserve a publication sequence for the entire write root. A failed write can leave a gap. */
static unsigned next_seq(void)
{
    char folder[HOST_MAX_PATH], path[HOST_MAX_PATH], text[48];
    if (!saves_folder(folder) || !join(path, folder, "sequence.txt")) return 0;
    unsigned last = 0;
    FILE *f = fopen(path, "r");
    int known = f && fscanf(f, "%u", &last) == 1;
    if (f) fclose(f);
    if (!known) {
        GroupList groups;
        int ok = scan_groups(&groups);
        if (ok && groups.count) last = groups.entries[0].seq;
        free(groups.entries);
        if (!ok) return 0;
    }
    unsigned next = last + 1;
    host_snprintf(text, sizeof text, "%u\n", next);
    if (!next || !write_text(folder, "sequence.txt", text)) next = 0;
    return next;
}

static unsigned quick_load_slot(unsigned campaign)
{
    struct Slot newest = {0};
    for (unsigned i = 0; i < QuickSlotCount; ++i) {
        struct Slot slot = read_slot(campaign, quick_slots[i]);
        if (slot.filled && (!newest.filled || slot.seq > newest.seq)) newest = slot;
    }
    return newest.id;
}

/* Fill a free slot first, then replace the oldest quicksave. Derive the
 * rotation from successful publications, including after a restart. */
static unsigned quick_write_slot(unsigned campaign)
{
    struct Slot oldest = {0};
    for (unsigned i = 0; i < QuickSlotCount; ++i) {
        struct Slot slot = read_slot(campaign, quick_slots[i]);
        if (!slot.filled) return quick_slots[i];
        if (!oldest.filled || slot.seq < oldest.seq) oldest = slot;
    }
    return oldest.id;
}

static int store_current(unsigned slot, int kind, const char *from, unsigned sector)
{
    HostTime now;
    if (!ensure_campaign()) return 0;
    char folder[HOST_MAX_PATH], lock_path[HOST_MAX_PATH];
    if (!saves_folder(folder) || !join(lock_path, folder, "sequence.lock")) return 0;
    FILE *lock = host_try_file_lock(lock_path);
    if (!lock) return 0;
    host_local_time(&now);
    if (!ensure_campaign() || !preserve_campaign_date(active_campaign)) {
        fclose(lock);
        return 0;
    }
    unsigned seq = next_seq();
    if (!seq) {
        fclose(lock);
        return 0;
    }
    if (slot == QuickSlot) slot = quick_write_slot(active_campaign);
    int fresh = create_only && !quick_number(slot);
    int ok;
    while ((ok = store_slot(active_campaign, slot, kind, from, sector, &now, seq, fresh, manual_name)) < 0) {
        SlotList list;
        int scanned = scan_slots(active_campaign, &list);
        unsigned next = scanned ? next_manual(&list) : 0;
        free(list.items);
        if (next <= slot) {
            fclose(lock);
            return 0;
        }
        slot = next;
    }
    if (ok) {
        char latest[64];
        host_snprintf(latest, sizeof latest, "%u %u %u\n", seq, active_campaign, slot);
        write_text(folder, "latest.txt", latest);
        remember_current(active_campaign, slot);
        fprintf(stderr, "%s save copied into save slot %u (game %u)\n", kind == KindOffice ? "Office" : "Tactical",
                slot, active_campaign);
    } else
        fprintf(stderr, "Save could not be copied into slot %u (game %u)\n", slot, active_campaign);
    fclose(lock);
    return ok;
}

static int same_file(const char *a, const char *b)
{
    unsigned char *da = NULL, *db = NULL;
    size_t sa = 0, sb = 0;
    int same = host_read_file(a, 16u << 20, &da, &sa) == 1 && host_read_file(b, 16u << 20, &db, &sb) == 1 && sa == sb &&
               memcmp(da, db, sa) == 0;
    free(da);
    free(db);
    return same;
}

/* Legacy numbered directories keep their slot numbers. Loose gameN offices have
 * stable manual destinations 11..20; the loose quicksave uses 1 (or 21 if 1
 * already holds a different save). Deterministic targets make retries harmless. */
typedef struct {
    char source[HOST_MAX_PATH];
    struct Slot meta;
    unsigned target;
    int64_t modified;
} ImportSlot;

static int import_order(const void *pa, const void *pb)
{
    const ImportSlot *a = pa, *b = pb;
    if (a->modified != b->modified) return a->modified < b->modified ? -1 : 1;
    if (a->meta.seq != b->meta.seq) return a->meta.seq < b->meta.seq ? -1 : 1;
    if ((a->target == QuickSlot) != (b->target == QuickSlot)) return a->target == QuickSlot ? 1 : -1;
    return a->target < b->target ? -1 : a->target > b->target;
}

static int numbered_order(const void *pa, const void *pb)
{
    const ImportSlot *a = pa, *b = pb;
    if (a->meta.seq != b->meta.seq) return a->meta.seq < b->meta.seq ? -1 : 1;
    return import_order(pa, pb);
}

static int time_order(const void *pa, const void *pb)
{
    int64_t a = *(const int64_t *)pa, b = *(const int64_t *)pb;
    return a < b ? -1 : a > b;
}

static int file_equal_optional(const char *a, const char *b, const char *name)
{
    char x[HOST_MAX_PATH], y[HOST_MAX_PATH];
    if (!join(x, a, name) || !join(y, b, name)) return 0;
    return exists(x) ? exists(y) && same_file(x, y) : !exists(y);
}

static int same_tactical_set(const char *a, const char *b)
{
    for (unsigned i = 0; i < HOST_COUNT(set_files); ++i)
        if (!file_equal_optional(a, b, set_files[i])) return 0;
    char name[16];
    for (unsigned i = 0; i < 60; ++i) {
        host_snprintf(name, sizeof name, "sec%02u.tmp", i);
        if (!file_equal_optional(a, b, name)) return 0;
    }
    return 1;
}

/* Install one file without exposing a partial copy after a failed transfer.
 * The outer migration lock covers the destination check and publication. */
static int copy_missing_file(const char *source, const char *target)
{
    if (exists(target)) return 1;
    char temporary[HOST_MAX_PATH];
    if (host_snprintf(temporary, sizeof temporary, "%s.layout-new", target) < 0) return 0;
    if (host_copy_file(source, temporary) && host_replace_file(temporary, target)) return 1;
    host_delete_file(temporary);
    return 0;
}

static int copy_slot_extra(const char *name, int is_dir, void *context)
{
    struct Copy *copy = context;
    char source[HOST_MAX_PATH], destination[HOST_MAX_PATH];
    if (is_dir) return 0;
    if (!join(source, copy->from, name) || !join(destination, copy->to, name) ||
        !copy_missing_file(source, destination)) {
        copy->complete = 0;
        return 1;
    }
    return 0;
}

static int copy_slot_extras(const char *source, const char *destination)
{
    struct Copy copy = {source, destination, 1};
    return host_list_dir(source, "*", copy_slot_extra, &copy) >= 0 && copy.complete;
}

static int numbered_folder(char folder[HOST_MAX_PATH], const char *primary, const char *alternate, unsigned slot)
{
    const char *locations[2] = {primary, alternate};
    for (unsigned i = 0; i < 2 && locations[i]; ++i) {
        char name[32];
        host_snprintf(name, sizeof name, "slot%u", slot);
        if (!join(folder, locations[i], name)) return 0;
        if (host_dir_exists(folder)) return 1;
        host_snprintf(name, sizeof name, "slot%u.old", slot);
        if (!join(folder, locations[i], name)) return 0;
        if (host_dir_exists(folder)) return 1;
    }
    return 1; /* A missing slot is handled by read_metadata. */
}

static int migrate_files(const char *saves, const char *alternate, const char *loose)
{
    ImportSlot candidates[21] = {0};
    unsigned count = 0;
    char name[32], folder[HOST_MAX_PATH], path[HOST_MAX_PATH];
    HostFileInfo info;
    for (unsigned slot = 1; slot <= 10; ++slot) {
        if (!numbered_folder(folder, saves, alternate, slot)) return 0;
        struct Slot meta;
        if (!read_metadata(folder, &meta)) return 0;
        if (!meta.filled) continue;
        if (!join(path, folder, meta.kind == KindOffice ? office_file : "quick.sav") || !host_file_info(path, &info))
            return 0;
        ImportSlot *item = &candidates[count++];
        item->meta = meta;
        item->modified = info.modified;
        item->target = slot;
        if (!host_strcpy(item->source, sizeof item->source, meta.kind == KindOffice ? path : folder)) return 0;
    }
    unsigned numbered = count;
    /* A numbered save may have inherited the payload's old modification time.
     * Keep its published slot order while interleaving loose saves by filesystem time. */
    int64_t times[10];
    for (unsigned i = 0; i < numbered; ++i)
        times[i] = candidates[i].modified;
    qsort(times, numbered, sizeof *times, time_order);
    qsort(candidates, numbered, sizeof *candidates, numbered_order);
    for (unsigned i = 0; i < numbered; ++i)
        candidates[i].modified = times[i];
    int matched[10] = {0};
    for (unsigned game = 0; game < 10; ++game) {
        host_snprintf(name, sizeof name, "game%u.sav", game);
        if (!join(path, loose, name)) return 0;
        if (!host_file_info(path, &info) || info.is_dir || info.size < 2) continue;
        unsigned i = 0;
        for (; i < numbered; ++i)
            if (!matched[i] && candidates[i].meta.kind == KindOffice && same_file(path, candidates[i].source)) break;
        if (i < numbered) {
            matched[i] = 1;
            continue;
        }
        ImportSlot *item = &candidates[count++];
        item->meta.kind = KindOffice;
        item->target = 11 + game;
        item->modified = info.modified;
        if (!host_strcpy(item->source, sizeof item->source, path)) return 0;
    }
    if (!join(path, loose, "quick.sav")) return 0;
    if (host_file_info(path, &info) && !info.is_dir && info.size >= 2) {
        int held = 0, quick_occupied = 0;
        for (unsigned i = 0; i < numbered; ++i) {
            if (candidates[i].target == QuickSlot) quick_occupied = 1;
            if (candidates[i].meta.kind == KindTactical && same_tactical_set(loose, candidates[i].source)) held = 1;
        }
        if (!held) {
            ImportSlot *item = &candidates[count++];
            item->target = quick_occupied ? 21 : QuickSlot;
            item->meta.kind = KindTactical;
            item->modified = info.modified;
            if (!host_strcpy(item->source, sizeof item->source, loose)) return 0;
            FILE *f = fopen(path, "rb");
            if (!f) return 0;
            if (fseek(f, 0xA0B2 + 0x99, SEEK_SET) == 0) {
                int sector = fgetc(f);
                if (sector >= 0) item->meta.sector = (unsigned)sector;
            }
            fclose(f);
        }
    }
    qsort(candidates, count, sizeof *candidates, import_order);
    for (unsigned i = 0; i < count; ++i) {
        ImportSlot *item = &candidates[i];
        struct Slot *s = &item->meta;
        struct Slot existing = read_slot(0, item->target);
        HostTime date = {.year = s->year, .month = s->month, .day = s->date, .hour = s->hour, .minute = s->minute};
        if (!existing.filled && store_slot(0, item->target, s->kind, item->source, s->sector, &date, i + 1, 1, s->name) != 1)
            return 0;
        if (item->target <= 10 && numbered_folder(folder, saves, alternate, item->target) && host_dir_exists(folder)) {
            if (!slot_folder(path, 0, item->target) || !copy_slot_extras(folder, path)) return 0;
        }
    }
    return 1;
}

/* A native tactical load consumes several loose files. Stage the complete set
 * and retain the prior working set until all replacements have succeeded. */
static int restore_tactical_files(const char *source)
{
    char folder[HOST_MAX_PATH], stage[HOST_MAX_PATH], backup[HOST_MAX_PATH], marker[HOST_MAX_PATH],
        lock_path[HOST_MAX_PATH];
    if (!saves_folder(folder) || !join(stage, folder, "restore.new") || !join(backup, folder, "restore.old") ||
        !join(marker, folder, "restore.pending") || !join(lock_path, folder, "restore.lock"))
        return 0;
    if (!source && !exists(marker)) return 1;
    FILE *lock = host_try_file_lock(lock_path);
    if (!lock) return 0;
    int ok = 0;
    if (exists(marker)) {
        if (!host_dir_exists(backup) || !copy_set(backup, root()) || !host_delete_file(marker)) goto done;
    }
    if (!source) {
        ok = 1;
        goto done;
    }
    if (!retire_folder(stage, NULL) || !retire_folder(backup, NULL) || !host_mkdir(stage) || !host_mkdir(backup))
        goto done;
    if (!copy_set(source, stage) || !copy_set(root(), backup)) goto done;
    char quick[HOST_MAX_PATH];
    HostFileInfo info;
    if (!join(quick, stage, "quick.sav") || !host_file_info(quick, &info) || info.size < 2) goto done;
    if (!write_text(folder, "restore.pending", "JA_RESTORE_1\n")) goto done;
    if (copy_set(stage, root()) && host_delete_file(marker)) {
        ok = 1;
    } else if (copy_set(backup, root())) {
        host_delete_file(marker);
    }
done:
    if (!exists(marker)) {
        retire_folder(stage, NULL);
        retire_folder(backup, NULL);
    }
    fclose(lock);
    return ok;
}

struct GroupImport {
    const char *from;
    unsigned campaign;
    int complete;
};

static int import_group_slot(const char *name, int is_dir, void *context)
{
    struct GroupImport *copy = context;
    unsigned slot;
    char source[HOST_MAX_PATH], destination[HOST_MAX_PATH], stage[HOST_MAX_PATH], live[HOST_MAX_PATH];
    if (!is_dir) return 0;
    if (!read_slot_name(name, "", &slot)) {
        char child[48];
        if (!read_slot_name(name, ".old", &slot)) return 0;
        if (!slot_name(child, slot, "") || !join(live, copy->from, child)) goto failed;
        if (host_dir_exists(live)) return 0;
    }
    if (!join(source, copy->from, name)) goto failed;
    struct Slot meta;
    if (!read_metadata(source, &meta)) goto failed;
    if (!meta.filled) return 0;
    if (!slot_path(destination, copy->campaign, slot, "") || !slot_path(stage, copy->campaign, slot, ".layout-new"))
        goto failed;
    if (host_dir_exists(destination)) {
        if (!copy_slot_extras(source, destination)) goto failed;
    } else {
        if (!host_mkdirs(stage) || !copy_slot_extras(source, stage) || rename(stage, destination) != 0) goto failed;
    }
    return 0;
failed:
    copy->complete = 0;
    return 1;
}

static int import_group(const char *name, int is_dir, void *context)
{
    struct Copy *copy = context;
    unsigned campaign = 0;
    if (!is_dir || (strcmp(name, "legacy") && !numeric_name(name, "game", "", &campaign))) return 0;
    char source[HOST_MAX_PATH], destination[HOST_MAX_PATH];
    if (join(source, copy->from, name) && group_folder(destination, campaign) && host_mkdirs(destination)) {
        char old_date[HOST_MAX_PATH], new_date[HOST_MAX_PATH];
        if (!join(old_date, source, "campaign.txt") || !join(new_date, destination, "campaign.txt") ||
            (exists(old_date) && !copy_missing_file(old_date, new_date))) {
            copy->complete = 0;
            return 1;
        }
        struct GroupImport group = {source, campaign, 1};
        if (host_list_dir(source, "*", import_group_slot, &group) >= 0 && group.complete) return 0;
    }
    copy->complete = 0;
    return 1;
}

static int is_installed_layout(const char *saves)
{
    char expected[HOST_MAX_PATH], actual[HOST_MAX_PATH];
    if (!getenv("JA_SAVE_LIBRARY") || !join(expected, saves, "working") || !host_strcpy(actual, sizeof actual, root()))
        return 0;
#if defined(HOST_SYS_WIN32)
    for (char *p = expected; *p; ++p) if (*p == '/') *p = '\\';
    for (char *p = actual; *p; ++p) if (*p == '/') *p = '\\';
    return !host_stricmp(actual, expected);
#else
    return !strcmp(actual, expected);
#endif
}

static int import_current_pointer(const char *former, const char *saves)
{
    char from[HOST_MAX_PATH], to[HOST_MAX_PATH], text[48];
    if (!join(from, former, "current.txt") || !join(to, saves, "current.txt")) return 0;
    if (!exists(from) || exists(to)) return 1;
    FILE *f = fopen(from, "r");
    if (!f) return 0;
    unsigned a, b;
    int fields = fscanf(f, "%u %u", &a, &b);
    int readable = !ferror(f);
    fclose(f);
    if (!readable) return 0;
    if (fields == 2) return copy_missing_file(from, to);
    if (fields != 1 || !read_slot(0, a).filled) return 1;
    host_snprintf(text, sizeof text, "0 %u\n", a);
    return write_text(saves, "current.txt", text);
}

static int prepare_library(const char *saves, const char *marker)
{
    const char *complete = "JA_CAMPAIGNS_1\n";
    if (!is_installed_layout(saves))
        return migrate_files(saves, NULL, root()) && write_text(saves, "campaigns-merged.txt", complete);

    char former[HOST_MAX_PATH], from[HOST_MAX_PATH], to[HOST_MAX_PATH];
    if (!join(former, saves, "saves")) return 0;
    if (!host_dir_exists(former))
        return migrate_files(saves, NULL, saves) && write_text(saves, "campaigns-merged.txt", complete);

    /* A previous build kept its library one level below the loose native files.
     * A completed old migration already accounted for those files. */
    struct Copy groups = {former, saves, 1};
    if (host_list_dir(former, "*", import_group, &groups) < 0 || !groups.complete) return 0;
    if (!join(from, former, "campaigns-merged.txt")) return 0;
    int was_grouped = exists(from);
    if (!was_grouped && !migrate_files(former, saves, saves)) return 0;
    static const char *const catalog[] = {"sequence.txt", "latest.txt", "campaign-id.txt", "slots-merged.txt"};
    for (unsigned i = 0; i < HOST_COUNT(catalog); ++i) {
        if (!join(from, former, catalog[i]) || !join(to, saves, catalog[i])) return 0;
        if (exists(from) && !copy_missing_file(from, to)) return 0;
    }
    if (!import_current_pointer(former, saves)) return 0;
    if (was_grouped)
        return join(from, former, "campaigns-merged.txt") && copy_missing_file(from, marker);
    return write_text(saves, "campaigns-merged.txt", complete);
}

static int repair_delete_pointers(const char *saves, unsigned campaign, unsigned slot, unsigned generation);

/* Each removal directory belongs to a single confirmed operation. A crash
 * after unpublishing a slot only leaves files to reclaim, never a loadable slot. */
static int reclaim_removed(const char *name, int is_dir, void *context)
{
    unsigned id, campaign, slot;
    char folder[HOST_MAX_PATH], mark[HOST_MAX_PATH], dirname[40], tag[64];
    if (is_dir || !numeric_name(name, "removed-", ".pending", &id) || !join(mark, context, name)) return 0;
    FILE *f = fopen(mark, "r");
    if (!f) return 0;
    int owned = fgets(tag, sizeof tag, f) != NULL && sscanf(tag, "JA_REMOVE_1 %u %u", &campaign, &slot) == 2 &&
                campaign <= INT_MAX && slot <= INT_MAX;
    fclose(f);
    if (!owned) return 0;
    char primary[HOST_MAX_PATH];
    if (!(slot ? slot_folder(primary, campaign, slot) : group_folder(primary, campaign))) return 0;
    if (!host_dir_exists(primary) && !repair_delete_pointers(context, campaign, slot, id)) return 0;
    host_snprintf(dirname, sizeof dirname, "removed-%u", id);
    if (join(folder, context, dirname) && host_remove_private_tree(folder)) host_delete_file(mark);
    return 0;
}

static int import_legacy(void)
{
    static char completed_library[HOST_MAX_PATH];
    char saves[HOST_MAX_PATH], marker[HOST_MAX_PATH], lock_path[HOST_MAX_PATH];
    if (!root()) return 0;
    if (!saves_folder(saves) || !host_mkdirs(saves) || !join(marker, saves, "campaigns-merged.txt") ||
        !join(lock_path, saves, "campaigns-merge.lock"))
        return 0;
    if (!restore_tactical_files(NULL)) return 0;
    if (!strcmp(completed_library, saves)) return 1;
    if (!exists(marker)) {
        FILE *lock = host_try_file_lock(lock_path);
        if (!lock) return 0;
        int ok = exists(marker) || prepare_library(saves, marker);
        fclose(lock);
        if (!ok) return 0;
    }
    if (join(lock_path, saves, "sequence.lock")) {
        FILE *lock = host_try_file_lock(lock_path);
        if (lock) {
            if (join(lock_path, saves, "current.lock")) {
                FILE *current = host_try_file_lock(lock_path);
                if (current) {
                    host_list_dir(saves, "removed-*.pending", reclaim_removed, saves);
                    fclose(current);
                }
            }
            fclose(lock);
        }
    }
    host_strcpy(completed_library, sizeof completed_library, saves);
    return 1;
}

int HostSavesPrepare(void) { return import_legacy(); }

static int matches_delete_confirmation(unsigned campaign, unsigned slot, unsigned revision, unsigned count)
{
    if (slot) {
        char path[HOST_MAX_PATH];
        if (!slot_folder(path, campaign, slot) || !host_plain_directory(path)) return 0;
        struct Slot saved = read_slot(campaign, slot);
        return saved.filled && saved.seq == revision;
    }
    SlotList list;
    int ok = scan_slots(campaign, &list) && list.count == count && count != 0;
    unsigned newest = 0;
    for (unsigned i = 0; i < list.count; ++i)
        if (list.items[i].seq > newest) newest = list.items[i].seq;
    free(list.items);
    return ok && newest == revision;
}

static int move_slot_part(unsigned campaign, unsigned slot, const char *suffix, const char *trash, const char *name,
                          int required)
{
    char target[HOST_MAX_PATH], folder[HOST_MAX_PATH], child[48];
    if (!group_folder(folder, campaign) || !slot_name(child, slot, suffix) ||
        !join(target, trash, name))
        return 0;
    int moved = host_rename_child(folder, child, target);
    return moved == 1 || (moved == -1 && !required);
}

static int unpublish_slot(unsigned campaign, unsigned slot, const char *trash)
{
    char path[HOST_MAX_PATH];
    if (!slot_path(path, campaign, slot, "")) return 0;
    int live = host_dir_exists(path);
    /* Keep a complete primary visible until the final rename. Otherwise .old is
     * itself the primary after an interrupted save and must be moved last. */
    if (!move_slot_part(campaign, slot, ".new", trash, "stage", 0) ||
        !move_slot_part(campaign, slot, ".layout-new", trash, "layout", 0))
        return 0;
    if (live && !move_slot_part(campaign, slot, ".old", trash, "old", 0)) return 0;
    return move_slot_part(campaign, slot, live ? "" : ".old", trash, "slot", 1);
}

static int repair_delete_pointers(const char *saves, unsigned campaign, unsigned slot, unsigned generation)
{
    char path[HOST_MAX_PATH], text[96];
    if (join(path, saves, "current.txt")) {
        FILE *f = fopen(path, "r");
        unsigned game, id;
        if (f) {
            int matches = fscanf(f, "%u %u", &game, &id) == 2 && game == campaign && (!slot || id == slot);
            fclose(f);
            if (matches && !host_delete_file(path)) return 0;
        } else if (errno != ENOENT)
            return 0;
    }
    GroupList groups;
    int ok = scan_groups(&groups);
    if (ok && groups.count) {
        const GroupEntry *g = &groups.entries[0];
        if (join(path, saves, "sequence.txt")) {
            FILE *f = fopen(path, "r");
            unsigned latest;
            if (f) {
                if (fscanf(f, "%u", &latest) == 1) generation = latest;
                fclose(f);
            }
        }
        host_snprintf(text, sizeof text, "%u %u %u %u\n", generation, g->group.campaign, g->slot, g->seq);
        ok = write_text(saves, "latest.txt", text);
    } else if (ok && join(path, saves, "latest.txt") && exists(path))
        ok = host_delete_file(path);
    free(groups.entries);
    return ok;
}

int HostSaveDelete(unsigned campaign, unsigned slot, unsigned revision, unsigned count)
{
    char saves[HOST_MAX_PATH], group[HOST_MAX_PATH], lock_path[HOST_MAX_PATH];
    if (campaign > INT_MAX || slot > INT_MAX || !saves_folder(saves) || !host_plain_directory(saves) ||
        !group_folder(group, campaign) || !host_plain_directory(group) || !import_legacy() ||
        !join(lock_path, saves, "sequence.lock"))
        return 0;
    FILE *sequence_lock = host_try_file_lock(lock_path);
    if (!sequence_lock) return 0;
    FILE *restore_lock = NULL, *current_lock = NULL;
    char trash[HOST_MAX_PATH], name[40], mark[48], target[HOST_MAX_PATH];
    int ok = 0, prepared = 0;
    if (!join(lock_path, saves, "restore.lock") || !(restore_lock = host_try_file_lock(lock_path)) ||
        !join(lock_path, saves, "current.lock") || !(current_lock = host_try_file_lock(lock_path)) ||
        !host_plain_directory(group) || !matches_delete_confirmation(campaign, slot, revision, count))
        goto done;
    if (slot && !preserve_campaign_date(campaign)) goto done;
    if (!slot && campaign) {
        unsigned old = retired_campaign_id(saves);
        if (old == UINT_MAX) goto done;
        if (old < campaign) {
            char text[48];
            host_snprintf(text, sizeof text, "%u\n", campaign);
            if (!write_text(saves, "campaign-id.txt", text)) goto done;
        }
    }
    unsigned generation = next_seq();
    if (!generation) goto done;
    host_snprintf(name, sizeof name, "removed-%u", generation);
    host_snprintf(mark, sizeof mark, "%s.pending", name);
    if (!join(trash, saves, name) || !host_mkdir(trash)) goto done;
    char intent[64];
    host_snprintf(intent, sizeof intent, "JA_REMOVE_1 %u %u\n", campaign, slot);
    if (!write_text(saves, mark, intent)) {
        host_rmdir(trash);
        goto done;
    }
    prepared = 1;
    if (slot)
        ok = unpublish_slot(campaign, slot, trash);
    else {
        char child[48] = "legacy";
        if (campaign) host_snprintf(child, sizeof child, "game%u", campaign);
        ok = join(target, trash, "campaign") && host_rename_child(saves, child, target) == 1;
    }
    if (ok) {
        if (!slot && active_campaign == campaign) {
            active_campaign = UnassignedCampaign;
            host_local_time(&campaign_started);
        }
        if (!slot && picked_campaign == campaign) picked_campaign = UnassignedCampaign;
    }
done:
    if (prepared) reclaim_removed(mark, 0, saves);
    if (current_lock) fclose(current_lock);
    if (restore_lock) fclose(restore_lock);
    fclose(sequence_lock);
    return ok;
}

/* Puts a tactical slot's set into the write folder (the game then restores quick.sav). */
static int put_tactical(unsigned slot)
{
    char folder[HOST_MAX_PATH];
    if (!slot_folder(folder, picked_campaign, slot)) return 0;
    host_mkdir(root());
    if (!restore_tactical_files(folder)) {
        fprintf(stderr, "Save slot %d could not be copied into %s\n", slot, root());
        return 0;
    }
    active_campaign = picked_campaign;
    remember_current(active_campaign, slot);
    fprintf(stderr, "Tactical save slot %d put in place for the game to restore\n", slot);
    return 1;
}

/* Copies an office slot's save to `name` in the write folder. */
static int put_office(int slot, const char *name)
{
    char folder[HOST_MAX_PATH], source[HOST_MAX_PATH], target[HOST_MAX_PATH];
    if (!slot_folder(folder, picked_campaign, slot) || !join(source, folder, office_file) || !in_root(target, name))
        return 0;
    host_mkdir(root());
    char temp[HOST_MAX_PATH], lock_path[HOST_MAX_PATH], saves[HOST_MAX_PATH];
    if (!saves_folder(saves) || !join(temp, saves, "restore-office.new") || !join(lock_path, saves, "restore.lock"))
        return 0;
    FILE *lock = host_try_file_lock(lock_path);
    if (!lock) return 0;
    int ok = host_copy_file(source, temp) && host_replace_file(temp, target);
    if (!ok) host_delete_file(temp);
    fclose(lock);
    if (!ok) {
        fprintf(stderr, "Save slot %d could not be copied to %s\n", slot, target);
        return 0;
    }
    active_campaign = picked_campaign;
    remember_current(active_campaign, slot);
    fprintf(stderr, "Office save slot %d put in place as %s\n", slot, name);
    return 1;
}

static int root_quick_exists(void)
{
    char path[HOST_MAX_PATH];
    return in_root(path, "quick.sav") && exists(path);
}

static int latest_slot(void)
{
    if (!import_legacy()) return 0;
    /* A completed publication writes its pointer last. A missing, stale or
     * interrupted pointer falls back to the slot metadata. */
    char folder[HOST_MAX_PATH], path[HOST_MAX_PATH];
    unsigned sequence = 0, saved_sequence = 0, campaign = 0, id = 0;
    if (saves_folder(folder) && join(path, folder, "sequence.txt")) {
        FILE *file = fopen(path, "r");
        if (file) {
            if (fscanf(file, "%u", &sequence) != 1) sequence = 0;
            fclose(file);
        }
        if (sequence && join(path, folder, "latest.txt") && (file = fopen(path, "r")) != NULL) {
            unsigned slot_sequence;
            int fields = fscanf(file, "%u %u %u %u", &saved_sequence, &campaign, &id, &slot_sequence);
            if (fields == 3) slot_sequence = saved_sequence;
            fclose(file);
            if (fields >= 3 && saved_sequence == sequence && campaign <= INT_MAX && id && id <= INT_MAX) {
                struct Slot saved = read_slot(campaign, id);
                if (saved.filled && saved.seq == slot_sequence) {
                    picked_campaign = campaign;
                    return (int)id;
                }
            }
        }
    }
    GroupList groups;
    int ok = scan_groups(&groups);
    int slot = 0;
    if (ok && groups.count) {
        picked_campaign = groups.entries[0].group.campaign;
        slot = (int)groups.entries[0].slot;
    }
    free(groups.entries);
    return slot;
}

static int saves_any(void) { return latest_slot() != 0; }

/* Game entry points for the office, tactical map and main menu. */
GUEST_LABEL(loc_22A039);   /* the sector */
GUEST_LABEL(loc_22A1F9);   /* campaign's Quick-Save Anytime choice */
GUEST_LABEL(loc_22979D);   /* enemy count in the nine-byte sector record */
GUEST_LABEL(loc_27D24);    /* native tactical message */
GUEST_LABEL(loc_99687);    /* native save error format */
GUEST_LABEL(loc_95678);    /* variable: the frame */
GUEST_LABEL(loc_92DCC);    /* the player's turn */
GUEST_LABEL(loc_92E74);    /* "abort this day": the tactical loop ends, loc_4FB94 reads OFFICE.SAV */
GUEST_LABEL(loc_92E75);    /* "restart this day" */
GUEST_LABEL(loc_92E4F);
GUEST_LABEL(loc_92DD4);
GUEST_LABEL(loc_93DBE);
GUEST_LABEL(loc_92DE0);
GUEST_LABEL(loc_92DE2);
GUEST_LABEL(loc_92DE5);
GUEST_LABEL(loc_284F06);
GUEST_LABEL(loc_229D48);
GUEST_LABEL(loc_229CDC);
GUEST_LABEL(loc_229CD8);
GUEST_LABEL(loc_229CC4);
GUEST_LABEL(loc_229CB8);
GUEST_LABEL(loc_28ECDC);   /* office list: 1 = nothing chosen */
GUEST_LABEL(loc_28EE19);   /* office list: the file name chosen (23 bytes) */
GUEST_LABEL(loc_93E60);    /* the office picture without the list */
GUEST_LABEL(loc_52AE0);
GUEST_LABEL(loc_67C54);
GUEST_LABEL(loc_67BF0);
GUEST_LABEL(loc_673AC);
GUEST_LABEL(loc_2C898);
GUEST_LABEL(loc_2D880);
GUEST_LABEL(loc_1CB78);
GUEST_LABEL(loc_682AC);
GUEST_LABEL(loc_674B0);

static int saves_mode;                          /* LoadMode or SaveMode */
static int saves_target;                        /* the slot the next tactical save goes into; 0: QuickSlot */
static int saves_quiet;                         /* 1 = do not ask "Save day in progress?" */
enum { ExitSaveIdle, ExitSaveWriting, ExitSaveFailed, ExitSaveStored };
static int exit_save;
unsigned HostDosWriteFailures(void);
static unsigned write_failures;                  /* HostDosWriteFailures() when the save now running began */
static HostFileInfo before;                     /* quick.sav before the game's save */
static int before_exists;
static int office_store;                        /* the slot the office save being written goes into */
static int office_quick;                        /* Alt-S in the office: publish through the quicksave rotation */
static int office_resume;                       /* a tactical save is in place: leave the office into it */

static void checkpoint(HookRegs *g)
{
    host_guest_checkpoint(g);
}

/* checkpoint, then the routine (ACTION_CALL, call loc_...) */
static void saves_game(HookRegs *g, uint32_t routine)
{
    checkpoint(g);
    host_guest_call(g, routine, 0, NULL);
}

/* The picker changes the candidate only. Losing focus, cancelling or failing
 * to install a selected slot leaves the active campaign untouched. */
static int saves_pick(const HookRegs *g)
{
    HookRegs p = *g;
    unsigned campaign = active_campaign, slot = 0;
    int fresh_campaign = saves_mode == SaveMode && campaign == UnassignedCampaign;
    create_only = 0;
    new_slot_offered = 0;
    if (saves_mode == SaveMode) {
        if (!ensure_campaign()) return 0;
        campaign = active_campaign;
    }
    saves_game(&p, GL(loc_67C54));
    saves_game(&p, GL(loc_67BF0));
    manual_name[0] = 0;
    int chosen = HostSlotScreenRun(&p, saves_mode == SaveMode, active_campaign, &campaign, &slot, manual_name);
    saves_game(&p, GL(loc_673AC));
    if (chosen <= 0 || !slot || slot > INT_MAX ||
        (saves_mode == SaveMode && (campaign != active_campaign || quick_number(slot)))) {
        char folder[HOST_MAX_PATH];
        if (fresh_campaign && group_folder(folder, active_campaign)) {
            char date[HOST_MAX_PATH];
            if (join(date, folder, "campaign.txt") && host_delete_file(date) && host_rmdir(folder))
                active_campaign = UnassignedCampaign;
        }
        return 0;
    }
    picked_campaign = campaign;
    create_only = saves_mode == SaveMode && slot == new_slot_offered;
    return (int)slot;
}

void HookSavesNewGame(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    import_legacy();
    host_local_time(&campaign_started);
    active_campaign = picked_campaign = UnassignedCampaign;
    office_store = office_quick = office_resume = saves_target = saves_quiet = create_only = 0;
}

/* Loads a slot on the tactical screen. 1: its tactical set is in place, the caller restores
 * quick.sav; 0: nothing to restore (an office save ends the day instead, or the slot failed). */
static int load_on_tactical(int slot)
{
    struct Slot saved = read_slot(picked_campaign, slot);
    if (!saved.filled) return 0;
    if (saved.kind == KindTactical) return put_tactical(slot);
    if (!put_office(slot, office_return)) return 0;
    G8(GL(loc_92E75)) = 0;
    G8(GL(loc_92E74)) = 1; /* "abort this day": back to the office, which reads OFFICE.SAV */
    return 0;
}

/* Draw the map view again: the game leaves its "Saving..." box on it, which would show through
 * the translucent message box. */
static void redraw_map(const HookRegs *r)
{
    HookRegs view = *r;
    G8(GL(loc_93DBE)) = 1;
    view.eax = G8(GL(loc_92DD4));
    saves_game(&view, GL(loc_1CB78));
}

/* The game's own message box (tactical and office): waits for a key or click. */
static void save_failed_message(const HookRegs *r, int tactical)
{
    HookRegs message = *r;
    if (tactical) redraw_map(r);
    message.eax = guest_addr(HostText("STR_JAP_SAVES_FAILED", "The game could not be saved!"));
    saves_game(&message, GL(loc_27D24));
}

/* Regular tactical saves obey the campaign setting. The original exit sequence offers
 * its own save even in a hostile sector and calls loc_2D880 directly. */
static int tactical_save_blocked(const HookRegs *r)
{
    unsigned sector = G8(GL(loc_22A039));
    if (G8(GL(loc_22A1F9)) || sector >= 60 || !G8(GL(loc_22979D) + sector * 9)) return 0;
    HookRegs message = *r;
    message.eax = guest_addr(HostText("STR_JAP_SAVES_HOSTILE_SECTOR", "Can't save in hostile sectors!"));
    saves_game(&message, GL(loc_27D24));
    return 1;
}

/* Return 1 when the picker closes without a choice, so Settings can resume its own menu. */
int HostSavesTacticalPicker(const HookRegs *r)
{
    HookRegs t = *r;
    int mode = r->eax ? SaveMode : LoadMode;
    saves_mode = mode;
    if (!G8(GL(loc_92DCC))) return 0;
    if (mode == SaveMode && tactical_save_blocked(r)) return 0;
    if (!root()) {   /* no write folder: the game's own quick save */
        if (mode == LoadMode) {
            t.eax = 1;
            saves_game(&t, GL(loc_2C898));
        } else {
            saves_game(&t, GL(loc_2D880));
        }
        return 0;
    }
    G8(GL(loc_92E4F)) = 1;
    t.eax = 0;
    t.ecx = (t.ecx & ~0xffu) | 1;
    t.eax = G8(GL(loc_92DD4));
    G8(GL(loc_93DBE)) = (uint8_t)t.ecx;
    saves_game(&t, GL(loc_1CB78));
    t.ecx = (t.ecx & ~0xff00u) | ((uint32_t)G8(GL(loc_92DE0)) << 8);
    uint8_t cl = (uint8_t)t.ecx, ch = (uint8_t)(t.ecx >> 8);
    if (!ch) {
        G8(GL(loc_92DE0)) = cl;
        G8(GL(loc_92DE2)) = cl;
        G8(GL(loc_92DE5)) = ch;
    }
    G8(GL(loc_284F06)) = 1;
    G32(GL(loc_229D48)) = 0x320;
    saves_game(&t, GL(loc_67BF0));
    t.ecx = G32(GL(loc_229CDC));
    t.ebx = G32(GL(loc_229CD8));
    t.edx = G32(GL(loc_229CC4));
    t.eax = G32(GL(loc_229CB8));
    saves_game(&t, GL(loc_682AC));
    t.eax = 0;
    saves_game(&t, GL(loc_674B0));
    int slot = saves_pick(&t);
    if (G8(GL(loc_92DE2))) G8(GL(loc_92DE0)) = 0;
    G8(GL(loc_92DE5)) = 0;
    G8(GL(loc_92DE2)) = 0;
    saves_game(&t, GL(loc_67BF0));
    t.ebx = 0x13f;
    t.edx = 0;
    t.ecx = 0xc7;
    t.eax = 0;
    saves_game(&t, GL(loc_682AC));
    G8(GL(loc_92E4F)) = 0;
    if (!slot) return 1;
    t.eax = 0;
    G8(GL(loc_93DBE)) = 1;
    t.eax = G8(GL(loc_92DD4));
    saves_game(&t, GL(loc_1CB78));
    if (mode == LoadMode) {
        if (load_on_tactical(slot)) {
            t.eax = 0;
            saves_game(&t, GL(loc_2C898));
        }
        return 0;
    }
    saves_target = slot;
    saves_quiet = 1;    /* choosing the slot was the answer to "Save day in progress?" */
    saves_game(&t, GL(loc_2D880));
    saves_quiet = 0;
    saves_target = 0;
    return 0;
}

/* loc_2D880 (the tactical save), before the game's save. */
void HookSavesBefore(HookRegs *r)
{
    char path[HOST_MAX_PATH];
    HOOK_COUNT();
    (void)r;
    write_failures = HostDosWriteFailures();
    before_exists = in_root(path, "quick.sav") && host_file_info(path, &before);
}

/* loc_2D880, after the game's save: the set into the slot chosen, else into the quick slot. The
 * routine returns with the flags the former "xor eax, eax" before this call left. */
void HookSavesAfter(HookRegs *r)
{
    char path[HOST_MAX_PATH];
    HostFileInfo after;
    HOOK_COUNT();
    r->eflags &= ~(uint32_t)(HOOK_CF | HOOK_AF | HOOK_SF | HOOK_OF);
    r->eflags |= HOOK_ZF | HOOK_PF;
    /* A failed open or fclose leaves its error in eax, a full disk is only counted. The previous
     * working copy may still exist and must never be published as a new save. HostSavesWriteOnQuit
     * reports its own failures. */
    if (r->eax != 0 || exit_save == ExitSaveFailed || HostDosWriteFailures() != write_failures) {
        fprintf(stderr, "Tactical save failed (%d, %u failed writes): no slot was changed\n", (int)r->eax,
                HostDosWriteFailures() - write_failures);
        if (exit_save == ExitSaveIdle) save_failed_message(r, 1);
        return;
    }
    if (!in_root(path, "quick.sav")) return;
    if (!host_file_info(path, &after)) {
        if (saves_quiet && exit_save == ExitSaveIdle) save_failed_message(r, 1);
        return;
    }
    /* the player answered "no" (a save that asked nothing is copied even when the time is
     * unchanged: the clock may be coarse, FAT or seconds only) */
    if (!saves_quiet && before_exists && before.modified == after.modified &&
        (uint32_t)before.size == (uint32_t)after.size) return;
    int stored = store_current(saves_target ? saves_target : QuickSlot, KindTactical, root(), G8(GL(loc_22A039)));
    if (exit_save == ExitSaveWriting && stored) exit_save = ExitSaveStored;
    if (exit_save == ExitSaveIdle && !stored) save_failed_message(r, 1);
}


int HostSavesWriteOnQuit(const HookRegs *r)
{
    HookRegs save = *r;
    exit_save = ExitSaveWriting;
    saves_quiet = 1;    /* the player has just answered the native save question */
    saves_game(&save, GL(loc_2D880));
    saves_quiet = 0;
    int stored = exit_save == ExitSaveStored;
    exit_save = ExitSaveIdle;
    if (!stored) {
        char error[128];
        redraw_map(r);
        host_snprintf(error, sizeof error, (const char *)guest_ptr(GL(loc_99687)), "QUICK.SAV");
        save.eax = guest_addr(error);
        saves_game(&save, GL(loc_27D24));
    }
    return stored;
}

/* A missing sector file normally ends the process. A failed Settings exit save instead
 * unwinds the native writer and leaves this campaign on the map. */
void HookSavesSectorError(HookRegs *r)
{
    HOOK_COUNT();
    int handled = exit_save == ExitSaveWriting || exit_save == ExitSaveFailed;
    if (handled) exit_save = ExitSaveFailed;
    hook_set_flag(r, HOOK_CF, handled);
}

/* In place of "Save day in progress?" (saves_question, in place of loc_278A0): ZF = 1 ask
 * (jz loc_278A0); ZF = 0 the slot list or Alt-S already asked, eax = 1 (yes). */
void HookSavesQuestion(HookRegs *r)
{
    HOOK_COUNT();
    if (saves_quiet) r->eax = 1;
    hook_set_flag(r, HOOK_ZF, !saves_quiet);
}

/* Direct F11 / F12 shortcuts return to the tactical map. */
void HookSavesTactical(HookRegs *r)
{
    HOOK_COUNT();
    HostSavesTacticalPicker(r);
}

/* Alt-S on the tactical screen (in place of call loc_2D880): quicksave without asking. */
void HookSavesQuick(HookRegs *r)
{
    HookRegs q = *r;
    HOOK_COUNT();
    if (tactical_save_blocked(r)) return;
    saves_target = QuickSlot;
    saves_quiet = root() != NULL;
    host_guest_call(&q, GL(loc_2D880), 0, NULL);
    saves_quiet = 0;
    saves_target = 0;
}

/* Alt-R and Alt-L restore the active campaign's newest quicksave. An office
 * quicksave ends the day and resumes the office. */
void HookSavesQuickRestore(HookRegs *r)
{
    HOOK_COUNT();
    if (!root()) {
        r->eax = 0;
        return;
    }
    picked_campaign = active_campaign;
    unsigned slot = active_campaign == UnassignedCampaign ? 0 : quick_load_slot(active_campaign);
    r->eax = slot ? (uint32_t)load_on_tactical(slot) : 0;
}

/* Options screen, after the test for quick.sav (eax): also 1 when a slot holds a save. */
void HookSavesOrAny(HookRegs *r)
{
    HOOK_COUNT();
    if (!r->eax) r->eax = (uint32_t)saves_any();
}

/* ---- the office --------------------------------------------------------------------------- */

/* In place of the game's office list loc_4D798 (eax = 1 save, 0 load). Leaves loc_28ECDC = 1 when
 * nothing is to be done, else 0 with the file name in loc_28EE19 for loc_4EBC8 / loc_4E964 (the
 * callers). Returns eax = 0 for "No saved games exist!" when loading with none. A tactical save
 * chosen for loading is put in place instead and the office is left (HookSavesOfficeResume). */
void HookSavesOffice(HookRegs *r)
{
    HookRegs o = *r;
    HOOK_COUNT();
    int mode = r->eax ? SaveMode : LoadMode, slot = 0;
    char file[HOST_MAX_PATH];
    G32(GL(loc_28ECDC)) = 1;
    office_store = 0;
    r->eax = 1;
    if (!root()) return;
    if (mode == SaveMode && office_quick) {
        office_quick = 0;
        slot = QuickSlot;
    } else {
        office_quick = 0;
        if (mode == LoadMode && !saves_any()) {
            r->eax = 0;
            return;
        }
        saves_mode = mode;
        slot = saves_pick(&o);
        /* the office picture as it was (loc_93E60) */
        const uint32_t back[2] = { 0x140, 0x140 };
        saves_game(&o, GL(loc_67BF0));
        o.eax = G32(GL(loc_95678));
        o.edx = G32(GL(loc_93E60));
        o.ebx = 0x140;
        o.ecx = 0xc8;
        checkpoint(&o);
        host_guest_call(&o, GL(loc_52AE0), 2, back);
        saves_game(&o, GL(loc_673AC));
    }
    if (!slot) return;
    if (mode == SaveMode) {
        /* Keep the previous failed save through a cancelled picker. Start a new guest write
         * with a clean temporary so its post-save hook cannot publish stale bytes. */
        if (!in_root(file, office_temp) || (exists(file) && !host_delete_file(file))) {
            save_failed_message(r, 0);
            return;
        }
        office_store = slot;
        write_failures = HostDosWriteFailures();
    } else {
        struct Slot saved = read_slot(picked_campaign, slot);
        if (!saved.filled) return;
        if (saved.kind == KindTactical) {
            office_resume = put_tactical(slot);
            return;
        }
        if (!put_office(slot, office_temp)) return;
    }
    memcpy(guest_ptr(GL(loc_28EE19)), office_temp, sizeof office_temp);
    G32(GL(loc_28ECDC)) = 0;
}

/* After loc_4EBC8 wrote the office save (loc_4F1CA): the file into its slot. */
void HookSavesOfficeStored(HookRegs *r)
{
    char file[HOST_MAX_PATH];
    HOOK_COUNT();
    int slot = office_store;
    office_store = 0;
    if (!slot || !in_root(file, office_temp)) return;
    unsigned failed = HostDosWriteFailures() - write_failures;
    if (failed) fprintf(stderr, "Office save failed (%u failed writes): no slot was changed\n", failed);
    if (!failed && store_current(slot, KindOffice, file, 0)) host_delete_file(file);
    else save_failed_message(r, 0);
}

/* Alt-S in the office, before the save button's code (loc_4F1CA): quicksave without the list. */
void HookSavesOfficeQuick(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    office_quick = 1;
}

/* After the office's load (loc_4E700): ZF = 0 a tactical save is in place, leave the office
 * (saves_office_resume returns 4, as the bed does). */
void HookSavesOfficeResume(HookRegs *r)
{
    char file[HOST_MAX_PATH];
    HOOK_COUNT();
    if (in_root(file, office_temp)) host_delete_file(file);
    hook_set_flag(r, HOOK_ZF, !office_resume);
}

/* loc_4FB94, after the office returned (ecx): ebx = 1 when it was left for a tactical save, so the
 * day loop resumes that day from quick.sav (loc_107BC(1)) instead of starting a new one. */
void HookSavesDayResume(HookRegs *r)
{
    HOOK_COUNT();
    if (!office_resume) return;
    office_resume = 0;
    if (r->ecx == 4) r->ebx = 1;
}

/* ---- the main menu ------------------------------------------------------------------------ */

/* In place of loc_4FDB8 (is there a save for Continue Game?): eax = 1 when a slot holds one or the
 * write folder has a quick.sav (a day in progress from before the slots). */
void HookSavesAnyGame(HookRegs *r)
{
    HOOK_COUNT();
    r->eax = (uint32_t)(root() ? saves_any() : root_quick_exists());
}

/* Continue Game, before loc_4FB94: puts the latest save in place. eax = 1 resume the day from
 * quick.sav; eax = 0 the office, edx = an office save for loc_4E964 to read first (0: none). */
void HookSavesContinue(HookRegs *r)
{
    HOOK_COUNT();
    r->edx = 0;
    r->eax = 0;
    int slot = root() ? latest_slot() : 0;
    if (!slot) {
        r->eax = root() ? 0u : (uint32_t)root_quick_exists();
        return;
    }
    if (read_slot(picked_campaign,slot).kind == KindTactical) {
        r->eax = (uint32_t)put_tactical(slot);
        return;
    }
    if (put_office(slot, office_temp)) r->edx = guest_addr(office_temp);
}
