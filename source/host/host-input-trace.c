#define _CRT_SECURE_NO_WARNINGS
#include "host-input-trace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char trace_header[] = "JA_INPUT_TRACE_1\n";
static const size_t trace_limit = 32u * 1024 * 1024;
static FILE *record_file, *replay_file;
static size_t recorded_bytes;
static InputTraceEvent upcoming;

static void read_next_event(void)
{
    char line[128], extra;
    InputTraceEvent next = { 0 };
    if (fgets(line, sizeof line, replay_file)) {
        int fields = sscanf(line, "%10u %c %10u %10u %10u %10u %c", &next.elapsed,
                            &next.type, &next.a, &next.b, &next.c, &next.d, &extra);
        if (fields == 6 && next.elapsed >= upcoming.elapsed &&
            (next.type == InputTraceKey || next.type == InputTraceMouse || next.type == InputTraceFault)) {
            upcoming = next;
            return;
        }
        fprintf(stderr, "Input replay stopped at an incomplete or invalid event\n");
    } else {
        fprintf(stderr, "Input replay finished\n");
    }
    fclose(replay_file);
    replay_file = NULL;
}
#ifdef _WIN32
#define name_compare _stricmp
#define path_prefix_compare _strnicmp
#else
#include <strings.h>
#define name_compare strcasecmp
#define path_prefix_compare strncmp
#endif

enum SaveLevel { LooseSaves, SlotIndex, CampaignGroup, SlotContents };
typedef struct CopyJob { const char *source, *target; enum SaveLevel level; int copied; } CopyJob;

int HostIsCampaignFile(const char *name)
{
    const char *component = strrchr(name, '\\');
    if (component) name = component + 1;
    component = strrchr(name, '/');
    if (component) name = component + 1;
    if (name[0] && name[1] == ':') name += 2;
    const char *extension = strrchr(name, '.');
    if ((extension && name_compare(extension, ".sav") == 0) || name_compare(name, "replay.rec") == 0) return 1;
    return strlen(name) == 9 && (name[0] | 32) == 's' && (name[1] | 32) == 'e' &&
        (name[2] | 32) == 'c' && name[3] >= '0' && name[3] <= '9' &&
        name[4] >= '0' && name[4] <= '9' && name_compare(name + 5, ".tmp") == 0;
}

static int numbered_dir(const char *name, const char *prefix, int allow_old)
{
    size_t n = strlen(prefix);
    if (path_prefix_compare(name, prefix, n) != 0) return 0;
    const char *digits = name + n;
    n = strspn(digits, "0123456789");
    return n && (!digits[n] || (allow_old && name_compare(digits + n, ".old") == 0));
}

static int copy_one_save(const char *name, int is_dir, void *context)
{
    CopyJob *job = context;
    enum SaveLevel child_level = SlotContents;
    const char *suffix = strrchr(name, '.');
    if (job->level != LooseSaves && suffix &&
        (name_compare(suffix, ".lock") == 0 || name_compare(suffix, ".new") == 0)) return 1;
    if (is_dir) {
        if (job->level == SlotIndex && (name_compare(name, "legacy") == 0 || numbered_dir(name, "game", 0)))
            child_level = CampaignGroup;
        else if (((job->level == SlotIndex || job->level == CampaignGroup) && numbered_dir(name, "slot", 1)) ||
                 (job->level == CampaignGroup &&
                  (name_compare(name, "quick2") == 0 || name_compare(name, "quick3") == 0 ||
                   name_compare(name, "quick2.old") == 0 || name_compare(name, "quick3.old") == 0)))
            child_level = SlotContents;
        else return 1;
    } else if (job->level == LooseSaves) {
        if (!HostIsCampaignFile(name) && name_compare(name, "ja-settings.json") != 0 &&
            name_compare(name, "ja-zoom.txt") != 0 && name_compare(name, "window-placement.txt") != 0) return 1;
    } else if (job->level == SlotIndex) {
        if (name_compare(name, "slots-merged.txt") != 0 && name_compare(name, "campaigns-merged.txt") != 0 &&
            name_compare(name, "current.txt") != 0 && name_compare(name, "latest.txt") != 0 &&
            name_compare(name, "sequence.txt") != 0 && name_compare(name, "campaign-id.txt") != 0) return 1;
    } else if (job->level == CampaignGroup && name_compare(name, "campaign.txt") != 0) return 1;
    char from[HOST_PATH], to[HOST_PATH];
    if (!HostPathJoin(from, sizeof from, job->source, name) || !HostPathJoin(to, sizeof to, job->target, name)) {
        fprintf(stderr, "Could not snapshot save %s in %s\n", name, job->source);
        job->copied = 0;
        return 0;
    }
    if (is_dir) {
#ifdef _WIN32
        long attributes = HostPathAttributes(from);
        if (attributes >= 0 && (attributes & 0x400)) return 1; /* skip junctions, as with POSIX symlinks */
#endif
        CopyJob child = { from, to, child_level, 1 };
        job->copied = HostPathMakeDir(to) && HostPathList(from, "*", copy_one_save, &child) && child.copied;
        return job->copied;
    }
    if (!HostPathCopy(from, to, 1)) {
        fprintf(stderr, "Could not copy starting save %s: %lu\n", from, HostOsLastError());
        job->copied = 0;
        return 0;
    }
    return 1;
}

static int copy_starting_saves(const char *source, const char *library, const char *target, int allow_missing)
{
    if (source && HostPathIsDir(source)) {
        CopyJob loose = { source, target, LooseSaves, 1 };
        if (!HostPathList(source, "*", copy_one_save, &loose) || !loose.copied) return 0;
    } else if (!allow_missing) {
        fprintf(stderr, "Could not enumerate starting saves in %s: %lu\n", source, HostOsLastError());
        return 0;
    }
    char original[HOST_PATH], copy[HOST_PATH], pending[HOST_PATH];
    if (!library || !*library) {
        if (!source || !*source) return 1;
        if (!HostPathJoin(original, sizeof original, source, "saves")) return 0;
        library = original;
    }
    if (HostPathAttributes(library) < 0) return 1;   /* old flat snapshots and new installations */
    if (!HostPathJoin(pending, sizeof pending, library, "restore.pending") || HostPathIsFile(pending) ||
        !HostPathJoin(copy, sizeof copy, target, "saves") || !HostPathMakeDir(copy)) return 0;
    CopyJob slots = { library, copy, SlotIndex, 1 };
    return HostPathList(library, "*", copy_one_save, &slots) && slots.copied;
}

static int snapshot_paths(const char *trace, char folder[HOST_PATH], char complete[HOST_PATH])
{
    char absolute[HOST_PATH];
    return HostPathFull(trace, absolute, HOST_PATH) &&
        snprintf(folder, HOST_PATH, "%s.saves", absolute) < HOST_PATH &&
        snprintf(complete, HOST_PATH, "%s" HOST_SLASH_TEXT "snapshot.complete", folder) < HOST_PATH;
}

const char *HostSettingsDir(void);

static int copy_settings(const char *source, const char *target)
{
    char from[HOST_PATH], to[HOST_PATH];
    if (!source) return 1;
    const char *names[] = { "settings.json", "keybindings.json" };
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if (!HostPathJoin(from,sizeof from,source,names[i]) || !HostPathJoin(to,sizeof to,target,names[i])) return 0;
        if (HostPathIsFile(from) && !HostPathCopy(from,to,1)) return 0;
    }
    return 1;
}

static void snapshot_starting_saves(const char *trace, const char *save_root)
{
    char folder[HOST_PATH], marker[HOST_PATH], settings[HOST_PATH];
    if (!snapshot_paths(trace, folder, marker) || !HostPathMakeDir(folder) ||
        !copy_starting_saves(save_root, getenv("JA_SAVE_LIBRARY"), folder, 1) ||
        !HostPathJoin(settings, sizeof settings, folder, "replay-settings") ||
        !HostPathMakeDir(settings) || !copy_settings(HostSettingsDir(), settings)) {
        fprintf(stderr, "Could not complete starting save snapshot for %s\n", trace);
        return;
    }
    FILE *complete = fopen(marker, "wbx");
    if (!complete) {
        fprintf(stderr, "Could not mark starting save snapshot complete: %lu\n", HostOsLastError());
        return;
    }
    fclose(complete);
    fprintf(stderr, "Starting saves captured in %s\n", folder);
}

static int outside_tree(const char *parent, const char *tree)
{
    if (!tree || !*tree || !HostPathIsDir(tree)) return 1;
    char boundary[HOST_PATH];
    if (!HostPathPhysicalDir(tree, boundary, sizeof boundary)) return 0;
    size_t n = strlen(boundary);
    return path_prefix_compare(parent, boundary, n) != 0 ||
        (boundary[n - 1] != HOST_SLASH && parent[n] != '\0' && parent[n] != HOST_SLASH);
}

static int create_replay_dir(const char *parent, const char *prefix, const char *live, const char *source,
                             char replay_root[HOST_PATH])
{
    char physical[HOST_PATH];
    if (!parent || !HostPathPhysicalDir(parent, physical, sizeof physical) ||
        !outside_tree(physical, live) || !outside_tree(physical, getenv("JA_SAVE_LIBRARY")) ||
        !outside_tree(physical, source)) return 0;
    for (unsigned int i = 0; i < 10; ++i) {
        char name[HOST_PATH];
        if (snprintf(name, sizeof name, "%s.replay-%lu-%u", prefix, HostOsProcessId(), i) >= (int)sizeof name ||
            !HostPathJoin(replay_root, HOST_PATH, parent, name)) return 0;
        if (HostPathMakeDir(replay_root)) return 1;
        if (HostPathAttributes(replay_root) < 0) break;
    }
    return 0;
}

static int prepare_replay_saves(const char *trace, const char *live, char replay_root[HOST_PATH])
{
    char folder[HOST_PATH], marker[HOST_PATH], working[HOST_PATH], merged[HOST_PATH];
    if (!snapshot_paths(trace, folder, marker)) return 0;
    const char *source = folder;
    const char *loose, *library = NULL;
    int captured = HostPathIsFile(marker);
    if (!captured) {
        source = getenv("JA_REPLAY_START_SAVES");
        if (!source || !*source || !HostPathIsDir(source)) {
            fprintf(stderr, "No complete starting save snapshot for %s\n", trace);
            return 0;
        }
    }
    loose = source;
    /* A caller may supply a copy of the installed library as an older trace's starting state. */
    if (!captured && HostPathJoin(working, sizeof working, source, "working") &&
        HostPathJoin(merged, sizeof merged, source, "campaigns-merged.txt") &&
        HostPathIsDir(working) && HostPathIsFile(merged)) {
        loose = working;
        library = source;
    }

    char parent[HOST_PATH], settings[HOST_PATH];
    strcpy(parent, folder);
    char *slash = strrchr(parent, HOST_SLASH);
    if (!slash) return 0;
    size_t name_at = (size_t)(slash - parent) + 1;
    if (slash == parent || (slash - parent == 2 && parent[1] == ':')) slash[1] = '\0';
    else *slash = '\0';
    if (!create_replay_dir(parent, folder + name_at, live, source, replay_root)) {
#ifdef _WIN32
        const char *temp = getenv("TEMP");
        if (!temp || !*temp) temp = getenv("TMP");
#else
        const char *temp = getenv("TMPDIR");
        if (!temp || !*temp) temp = "/tmp";
#endif
        if (!create_replay_dir(temp, "ja-input", live, source, replay_root)) return 0;
    }
    if (!copy_starting_saves(loose, library, replay_root, 0) ||
        !HostPathJoin(settings, sizeof settings, source, "replay-settings") ||
        !copy_settings(HostPathIsDir(settings) ? settings : HostSettingsDir(), replay_root)) return 0;
    fprintf(stderr, "Replay saves copied from %s to %s\n", source, replay_root);
    return 1;
}

int HostInputTraceOpen(const char *record_path, const char *replay_path, const char *save_root,
                       char replay_root[HOST_PATH])
{
    if (replay_path && *replay_path) {
        if ((replay_file = fopen(replay_path, "r")) != NULL) {
            char header[sizeof trace_header + 2];
            if (fgets(header, sizeof header, replay_file) && strcmp(header, trace_header) == 0) {
                if (prepare_replay_saves(replay_path, save_root, replay_root)) {
                    fprintf(stderr, "Replaying game input from %s\n", replay_path);
                    read_next_event();
                    return 1;
                }
                fprintf(stderr, "Could not prepare replay saves for %s\n", replay_path);
            } else {
                fprintf(stderr, "Invalid input replay header in %s\n", replay_path);
            }
            fclose(replay_file);
            replay_file = NULL;
        } else {
            fprintf(stderr, "Could not read input replay %s\n", replay_path);
        }
        return 0;
    }
    if (!record_path || !*record_path || strcmp(record_path, "0") == 0) return 1;
    if ((record_file = fopen(record_path, "wbx")) == NULL) {
        fprintf(stderr, "Could not create input trace %s\n", record_path);
        return 1;
    }
    if (setvbuf(record_file, NULL, _IONBF, 0) != 0 || fputs(trace_header, record_file) == EOF) {
        fclose(record_file);
        record_file = NULL;
        fprintf(stderr, "Could not initialize input trace %s\n", record_path);
        return 1;
    }
    recorded_bytes = sizeof trace_header - 1;
    fprintf(stderr, "Recording game input to %s\n", record_path);
    snapshot_starting_saves(record_path, save_root);
    return 1;
}

int HostInputTraceReplaying(void)
{
    return replay_file != NULL;
}

void HostInputTraceRecord(unsigned int elapsed, char type, unsigned int a, unsigned int b,
                          unsigned int c, unsigned int d)
{
    if (!record_file) return;
    char line[128];
    int length = snprintf(line, sizeof line, "%u %c %u %u %u %u\n", elapsed, type, a, b, c, d);
    if (length > 0 && recorded_bytes + (size_t)length <= trace_limit && fputs(line, record_file) != EOF) {
        recorded_bytes += (size_t)length;
        return;
    }
    fprintf(stderr, "Input recording stopped at the size limit or a write failure\n");
    fclose(record_file);
    record_file = NULL;
}

int HostInputTraceReadDue(unsigned int elapsed, InputTraceEvent *event)
{
    if (!replay_file || upcoming.elapsed > elapsed) return 0;
    *event = upcoming;
    read_next_event();
    return 1;
}
