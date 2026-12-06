#include "host-hook.h"
#include "host-sys.h"
#include "host-zoom.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

GUEST_LABEL(loc_22A035); /* active terrain tileset at +3 */
extern unsigned char guest_zoom_pic[];
const char *HostModsDataDir(void);
const char *HostSettingText(const char *key);
int HostSettingWrite(const char *key, const char *text);

enum {
    Tilesets = 10, FirstTree = 42, TreeCount = 13, StumpWidth = 32, StumpRows = 8,
    PictureStride = HostZoomPictureStride, PictureRows = HostZoomPictureRows, Transparent = 255
};

unsigned char guest_tree_stumps;
static unsigned char stump_pixels[Tilesets][TreeCount][StumpRows][StumpWidth];
static int stumps_loaded;

static int load_stumps(void)
{
    const char *root = HostModsDataDir();
    char path[HOST_MAX_PATH + 32];
    unsigned char *file = NULL;
    size_t size = 0;
    const size_t header_size = 8;
    if (!root || host_snprintf(path, sizeof path, "%s" HOST_SEP "tree-stumps.bin", root) < 0 ||
        host_read_file(path, header_size + sizeof stump_pixels, &file, &size) != 1)
        return 0;
    const int valid = size == header_size + sizeof stump_pixels && !memcmp(file, "JA1STMP1", header_size);
    if (valid) memcpy(stump_pixels, file + header_size, sizeof stump_pixels);
    free(file);
    return valid;
}

static int set_tree_stumps(int enabled)
{
    if (enabled && !stumps_loaded) {
        stumps_loaded = load_stumps();
        if (!stumps_loaded) {
            fprintf(stderr, "Tree view: could not load tree-stumps.bin\n");
            return 0;
        }
    }
    guest_tree_stumps = (unsigned char)enabled;
    return 1;
}

void HostModsLoadTreeView(void)
{
    const char *value = HostSettingText("treeStumps");
    if (value && (!strcmp(value, "true") || !strcmp(value, "1"))) set_tree_stumps(1);
}

void HostSetTreeStumps(int enabled)
{
    if (set_tree_stumps(enabled)) HostSettingWrite("treeStumps", enabled ? "true" : "false");
}

void HookTreeViewToggle(HookRegs *r)
{
    (void)r;
    HOOK_COUNT();
    HostSetTreeStumps(!guest_tree_stumps);
}

void HookTreeStumpDraw(HookRegs *r)
{
    const unsigned int tileset = G8(GL(loc_22A035) + 3);
    if (tileset >= Tilesets) return;
    const unsigned char (*sprite)[StumpWidth] = stump_pixels[tileset][r->eax - FirstTree];
    /* The original call draws the right half at edx, ebx. The cut sprites occupy
       the last eight rows of the complete 32 x 28 image. */
    const int left = (int32_t)r->edx - 16;
    const int top = (int32_t)r->ebx + 6;
    for (int y = 0; y < StumpRows; ++y) {
        if ((unsigned)(top + y) >= PictureRows) continue;
        unsigned char *row = guest_zoom_pic + (top + y) * PictureStride;
        for (int x = 0; x < StumpWidth; ++x)
            if (sprite[y][x] != Transparent && (unsigned)(left + x) < PictureStride)
                row[left + x] = sprite[y][x];
    }
}
