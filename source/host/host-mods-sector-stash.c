#include "host-text.h"
/* Sector stash (patch-sector-stash.ps1): on the in-mission guard map, I (or the STASH button)
 * opens the preparation inventory screen with the ground items of the current sector in place of
 * the base stock; items move between the ground and the mercs' slots under the native slot rules,
 * and a ground item counts only when a deployed merc can walk to it. I over another sector shows
 * a read-only view of its known items (HostReadSectorStash). The functions below hold the rows,
 * the rules and the artwork; the stash's own loop on the screen and the hooks are at the end of
 * the file (once assembly of the patch script). */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "host-keybindings.h"
#include <stdio.h>
#include "host-png.h"
#include "host-sys.h"
#include "host-hook-flags.h"
#include "host-expanded-roster.h"

enum { Width = 320, Height = 200, GearAreaWidth = 44, GearAreaHeight = 15,
       GearX = 235, GearY = 176, Mercs = 8,
       SoldierSize = 0x200, ItemSize = 12, InventorySlots = 12,
       VestSlot = 6, FirstPocket = 7, StackCapacity = 5, ExtraConditions = 8,
       Cells = 56 * 56, TileSize = 8, GroundItems = 200, NoGroundItem = 255,
       Rows = 4, RowTop = 59, RowHeight = 19, GroundLink = 6, GroundVisible = 6,
       FooterTextureWidth = 84, FooterTextureHeight = 29,
       ReachUnknown = 0, ReachBlocked = 1, ReachOpen = 2,
       RemotePageSize = 30, SectorTileBytes = Cells * 5,
       RemoteCellWidth = 58, RemoteCellHeight = 18, RemoteWellX = 45,
       RemoteWellTop = 4, RemoteWellBottom = 14,
       MoneyItem = 111,
       InventoryPanelHeight = 143, FooterTop = 146, FooterHeight = Height - FooterTop };

extern unsigned char guest_item_pockets[];
extern unsigned char guest_items[];
extern unsigned char guest_like[];
extern unsigned char guest_weapons[];
extern unsigned char guest_stock[];
extern volatile unsigned char guest_group_rctrl;   /* Left Ctrl sampled with the latest mouse event. */
const char *HostModsDataDir(void);
const char *HostSettingText(const char *key);
int HostRegisterStashSound(unsigned int panel, const unsigned char *samples, unsigned int size);
int HostReadSectorStash(int sector, unsigned char *data, unsigned int size);
extern unsigned char guest_island_map_visible;
static int GuestStashSlotAllowed(unsigned char *merc, int slot, unsigned char *item);
static int GuestStashDropCell(int origin);
static int GuestStashCanReach(unsigned char *merc, int cell);
static void GuestStashEquipmentChanged(unsigned char *merc);
static void GuestStashCombineStack(unsigned char *record, unsigned char *item, int fits);
static void GuestStashRemoveStackPiece(unsigned char *record);
void HostSwapWeaponAttachment(unsigned char *hand, unsigned char *pointer);   /* host-mods-weapons.c */

unsigned char guest_stash_background[Width * Height];
unsigned char guest_stash_saved[Width * Height];
unsigned char guest_stash_footer[FooterHeight * Width];
static unsigned char inventory_stash_guard_footer[FooterHeight * Width];
static const unsigned char *stash_map_footer = guest_stash_saved + FooterTop * Width;
unsigned char guest_stash_composing;
unsigned char guest_stash_active;
int guest_stash_selected;
int guest_stash_sound_slots[2] = {-1, -1};
int guest_stash_sound_channel = -1;
int guest_stash_remote;
unsigned char guest_stash_map_keyboard;
unsigned char guest_guard_map_open;
char guest_stash_remote_title[40];

static unsigned char buttons[2][GearAreaWidth * GearAreaHeight];
static unsigned char flip_frames[3][FooterHeight * Width];
static int flip_ready[3];
static unsigned char button_rgba[2][GearAreaWidth * GearAreaHeight * 4];
static unsigned char button_palette[256 * 4];
static int button_width, button_height;
static unsigned char footer_texture[FooterTextureHeight][FooterTextureWidth];
static int artwork_loaded, colors_ready;
static unsigned char *actors, *tiles, *items, *held;
static int taken_cell = -1;   /* where the item on the pointer was taken from (-1 none) */
static const unsigned char *slots;
static int ground_cells[GroundItems], ground_count;
static int row_cells[GroundItems], row_amounts[GroundItems], row_count, first_row, by_quantity;
static int hostile_sector;
static unsigned char reachability[Cells];
static unsigned char remote_overlay[SectorTileBytes + GroundItems * ItemSize];
static unsigned char remote_items[GroundItems];
static unsigned char remote_cell[RemoteCellHeight][RemoteCellWidth];
static unsigned char remote_wood[Width * Height];
static int remote_wood_ready;
static int remote_count, remote_first;

static int word_at(const unsigned char *value)
{
    return value[0] | (value[1] << 8);
}

static unsigned char *selected(void)
{
    return actors + guest_stash_selected * SoldierSize;
}

static unsigned char *tile_at(int cell)
{
    return tiles + cell * TileSize;
}

static unsigned char *record_at(int index)
{
    return items + index * ItemSize;
}

static unsigned char *item_at(int cell)
{
    return record_at(tile_at(cell)[GroundLink]);
}

static int compare_cells(const void *left, const void *right)
{
    int a = *(const int *)left;
    int b = *(const int *)right;
    int difference = item_at(a)[0] - item_at(b)[0];
    if (!difference) difference = reachability[b] - reachability[a];
    return difference ? difference : a - b;
}

static int units(const unsigned char *item)
{
    /* units above the five pieces a record holds (99: written as a single item) are one piece */
    return guest_items[item[0] * ItemSize + 4] > 1 && item[1] && item[1] <= StackCapacity ? item[1] : 1;
}

static int deployed(int id)
{
    if (id < 0 || id >= Mercs) return 0;
    const unsigned char *merc = actors + id * SoldierSize;
    return merc[0x182] && merc[0x138] && merc[0x183] &&
           word_at(merc + 0x114) < Cells;
}

int HostMapTrapActive(unsigned int tile, unsigned int item);

static int can_reach(int cell)
{
    if (tile_at(cell)[GroundLink] < GroundItems && HostMapTrapActive((unsigned int)cell, item_at(cell)[0])) {
        reachability[cell] = ReachBlocked;
        return 0;
    }
    if (reachability[cell] != ReachUnknown) return reachability[cell] == ReachOpen;
    for (int offset = 0; offset < Mercs; ++offset) {
        int id = (guest_stash_selected + offset) % Mercs;
        if (!deployed(id)) continue;
        unsigned char *merc = actors + id * SoldierSize;
        if (merc[0x183] < 15 || merc[0x194] || merc[0x188]) continue;
        if (GuestStashCanReach(merc, cell)) {
            reachability[cell] = ReachOpen;
            return 1;
        }
    }
    reachability[cell] = ReachBlocked;
    return 0;
}

static unsigned char nearest_color(const unsigned char *pixel, const unsigned char *palette)
{
    unsigned char best = 0;
    int best_distance = 3 * 255 * 255 + 1;
    for (int i = 0; i < 256; ++i) {
        int distance = 0;
        for (int channel = 0; channel < 3; ++channel) {
            int difference = pixel[channel] - (palette[4 * i + channel] & 63) * 255 / 63;
            distance += difference * difference;
        }
        if (distance >= best_distance) continue;
        best = (unsigned char)i;
        best_distance = distance;
        if (!distance) break;
    }
    return best;
}

static int load_button(const char *folder, const char *file, int state)
{
    char path[HOST_MAX_PATH];
    HostPngInfo info;
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "menu" HOST_SEP "%s", folder, file) < 0 ||
        !HostInterfacePngDecode(path, HOST_PNG_RGBA, button_rgba[state], sizeof button_rgba[state], &info) ||
        info.width > GearAreaWidth || info.height > GearAreaHeight) return 0;
    if (!state) {
        button_width = (int)info.width;
        button_height = (int)info.height;
    }
    return info.width == (unsigned)button_width && info.height == (unsigned)button_height;
}

static uint32_t archive_word(const unsigned char *value)
{
    return value[0] | ((uint32_t)value[1] << 8) |
           ((uint32_t)value[2] << 16) | ((uint32_t)value[3] << 24);
}

static void load_panel_sounds(void)
{
    /* The tactical bank reuses the preparation bank's sound numbers. */
    static const char *const names[] = {"ROT.8", "SCR.8"};
    unsigned char *bank;
    size_t size;
    if (host_read_file("FX" HOST_SEP "MAINSND", 1024 * 1024, &bank, &size) != 1) return;
    if (size >= 32) {
        unsigned int entries = archive_word(bank + 20);
        for (unsigned int i = 0; i < entries && i < (size - 32) / 32; ++i) {
            const unsigned char *entry = bank + 32 + i * 32;
            unsigned int offset = archive_word(entry + 16);
            unsigned int length = archive_word(entry + 20);
            if (offset > size || !length || length > size - offset) continue;
            for (unsigned int panel = 0; panel < sizeof names / sizeof names[0]; ++panel) {
                if (guest_stash_sound_slots[panel] >= 0 || memcmp(entry, names[panel], 6) != 0) continue;
                unsigned char *samples = malloc(length);
                if (!samples) continue;
                memcpy(samples, bank + offset, length);
                guest_stash_sound_slots[panel] = HostRegisterStashSound(panel, samples, length);
            }
        }
    }
    free(bank);
}

unsigned char *HostModsInstalledPixels(const char *name, int *width, int *height, unsigned char palette[768]);

void HostStashLoad(void)
{
    const char *folder = HostModsDataDir();
    artwork_loaded = folder && load_button(folder, "gear-normal.png", 0) &&
                     load_button(folder, "gear-pressed.png", 1);
    if (artwork_loaded) load_panel_sounds();
    if (!folder) return;
    unsigned char panel_palette[768];
    int panel_width, panel_height;
    unsigned char *panel = HostModsInstalledPixels("ASSPAN.PCC", &panel_width, &panel_height, panel_palette);
    remote_wood_ready = panel && HostLoadMenuTexture("sector-stash-wood.png", remote_wood, Width, Height,
                                                    0, panel_palette);
    free(panel);
    char cell_path[HOST_MAX_PATH];
    HostPngInfo cell_info;
    if (host_snprintf(cell_path, sizeof cell_path, "%s" HOST_SEP "menu" HOST_SEP "sector-stash-cell.png", folder) < 0 ||
        !HostInterfacePngDecode(cell_path, HOST_PNG_INDEX8, remote_cell[0], sizeof remote_cell, &cell_info) ||
        cell_info.width != RemoteCellWidth || cell_info.height != RemoteCellHeight) {
        for (int y = 0; y < RemoteCellHeight; ++y) {
            for (int x = 0; x < RemoteCellWidth; ++x) {
                unsigned char color = x < RemoteWellX ? 10 : 9;
                if (!y || x == 0 || x == RemoteWellX) color = 6;
                else if (y == RemoteCellHeight - 1 || x == RemoteWellX - 1 || x == RemoteCellWidth - 1)
                    color = 43;
                if (x >= RemoteWellX && y == RemoteWellTop) color = 6;
                if (x >= RemoteWellX && y == RemoteWellBottom - 1) color = 43;
                remote_cell[y][x] = color;
            }
        }
    }
    for (int frame = 0; frame < 3; ++frame) {
        char path[HOST_MAX_PATH];
        HostPngInfo info;
        if (host_snprintf(path, sizeof path, "%s" HOST_SEP "menu" HOST_SEP "stash-flip-%d.png",
                          folder, frame + 1) < 0) continue;
        flip_ready[frame] = HostInterfacePngDecode(path, HOST_PNG_INDEX8, flip_frames[frame],
                                                sizeof flip_frames[frame], &info) &&
                            info.width == Width && info.height == FooterHeight;
    }
}

static void project_footer(unsigned char *target, const unsigned char *source,
                           int top, int bottom, int top_inset, int bottom_inset)
{
    int height = bottom - top;
    int top_width = Width - 2 * top_inset;
    int bottom_width = Width - 2 * bottom_inset;
    /* The frame supplies the original surround and bevel. Paint only the
     * interior of the face, using the same bounds as the frame artwork. */
    for (int y = top; y <= bottom; ++y) {
        int step = y - top;
        int inset = (top_inset * (height - step) + bottom_inset * step + height / 2) / height;
        int width = Width - inset * 2;
        int sy = 5 + step * bottom_width * (FooterHeight - 11) /
                 ((height - step) * top_width + step * bottom_width);
        const unsigned char *line = source + sy * Width;
        unsigned char *out = target + y * Width + inset;
        for (int x = 0; x < width; ++x) out[x] = line[4 + x * (Width - 8) / width];
    }
}

void HostStashFlipFrame(int frame)
{
    if (frame < 1 || frame > 3 || !flip_ready[frame - 1]) return;
    unsigned char *footer = guest_stash_background + FooterTop * Width;
    const unsigned char *map_footer = stash_map_footer;
    memcpy(footer, flip_frames[frame - 1], FooterHeight * Width);
    switch (frame) {
    case 1:
        project_footer(footer, map_footer, 18, 50, 6, 23);
        break;
    case 2:
        project_footer(footer, guest_stash_footer, 3, 21, 32, 4);
        project_footer(footer, map_footer, 36, 50, 5, 32);
        break;
    case 3:
        project_footer(footer, guest_stash_footer, 7, 41, 22, 4);
        break;
    }
}

static int stash_button(unsigned char *frame, int left, int top, int x, int y, int left_down,
                        const unsigned char *palette)
{
    if (!artwork_loaded) return 0;
    int hit = x >= left && x < left + button_width && y >= top && y < top + button_height;
    if (frame) {
        if (!colors_ready || memcmp(button_palette, palette, sizeof button_palette)) {
            for (int state = 0; state < 2; ++state)
                for (int i = 0; i < button_width * button_height; ++i)
                    buttons[state][i] = nearest_color(button_rgba[state] + 4 * i, palette);
            memcpy(button_palette, palette, sizeof button_palette);
            colors_ready = 1;
        }
        const unsigned char *art = buttons[hit && left_down];
        for (int row = 0; row < button_height; ++row)
            memcpy(frame + (top + row) * Width + left, art + row * button_width, (size_t)button_width);
    }
    return hit;
}

static void clamp_first_row(void)
{
    if (first_row > row_count - Rows) first_row = row_count - Rows;
    if (first_row < 0) first_row = 0;
}

static void refresh_ground(void)
{
    unsigned char seen[GroundItems] = {0};
    ground_count = 0;
    for (int cell = 0; cell < Cells; ++cell) {
        int index = tile_at(cell)[GroundLink];
        if (index >= GroundItems || seen[index]) continue;
        const unsigned char *record = record_at(index);
        /* Closed containers and concealed, armed objects stay in the field. */
        if (!record[0] || (signed char)record[GroundVisible] <= 0 || record[2] >= 128) continue;
        seen[index] = 1;
        if (hostile_sector) reachability[cell] = ReachBlocked;
        else can_reach(cell);
        ground_cells[ground_count++] = cell;
    }
    qsort(ground_cells, ground_count, sizeof ground_cells[0], compare_cells);
    row_count = 0;
    for (int i = 0; i < ground_count; ++i) {
        int cell = ground_cells[i];
        const unsigned char *item = item_at(cell);
        if (by_quantity && row_count && item_at(row_cells[row_count - 1])[0] == item[0] &&
            reachability[row_cells[row_count - 1]] == reachability[cell]) {
            row_amounts[row_count - 1] += units(item);
            continue;
        }
        row_amounts[row_count] = units(item);
        row_cells[row_count++] = cell;
    }
    clamp_first_row();
}

int HostStashBegin(unsigned char *soldiers, unsigned char *map, unsigned char *ground,
                   unsigned char *cursor, const unsigned char *slot_positions, int preferred,
                   int quantity_mode, int hostile)
{
    actors = soldiers;
    tiles = map;
    items = ground;
    held = cursor;
    slots = slot_positions;
    hostile_sector = hostile;
    by_quantity = quantity_mode;
    if (held[0]) return 0;
    guest_stash_selected = preferred;
    if (!deployed(preferred)) {
        for (guest_stash_selected = 0; guest_stash_selected < Mercs; ++guest_stash_selected)
            if (deployed(guest_stash_selected)) break;
        if (guest_stash_selected == Mercs) return 0;
    }
    first_row = 0;
    taken_cell = -1;
    memset(reachability, ReachUnknown, sizeof reachability);
    refresh_ground();
    guest_stash_active = 1;
    return 1;
}

const unsigned char *HostStashRow(int row)
{
    int index = first_row + row;
    if (index < 0 || index >= row_count) return NULL;
    return item_at(row_cells[index]);
}

int HostStashMapSector(int x, int y, int current)
{
    if (x < 3 || x >= 313 || y < 3 || y >= 141) return current;
    return (y - 3) / 23 * 10 + (x - 3) / 31;
}

static void remote_title(void)
{
    if (!remote_count)
        snprintf(guest_stash_remote_title, sizeof guest_stash_remote_title,
                 HostTextFormat("STR_JAP_STASH_SECTOR_D_NO_KNOWN_ITEMS", "SECTOR %d - NO KNOWN ITEMS"), guest_stash_remote);
    else if (remote_count > RemotePageSize)
        snprintf(guest_stash_remote_title, sizeof guest_stash_remote_title, HostTextFormat("STR_JAP_STASH_SECTOR_D_ITEMS_D_D", "SECTOR %d ITEMS   %d/%d"),
                 guest_stash_remote, remote_first / RemotePageSize + 1,
                 (remote_count - 1) / RemotePageSize + 1);
    else
        snprintf(guest_stash_remote_title, sizeof guest_stash_remote_title, HostTextFormat("STR_JAP_STASH_SECTOR_D_ITEMS", "SECTOR %d ITEMS"),
                 guest_stash_remote);
}

/* Native save/load (loc_4E740/loc_4E840) uses this byte in each sector record. */
GUEST_LABEL(loc_222C1D);

int HostStashRemoteBegin(int sector)
{
    if (sector < 0 || sector >= 60) return 0;
    guest_stash_remote = sector + 1;
    guest_stash_active = 1;
    remote_first = remote_count = 0;
    if (G8(GL(loc_222C1D) + sector * 177) && HostReadSectorStash(sector, remote_overlay, sizeof remote_overlay)) {
        unsigned char seen[GroundItems] = {0};
        for (int cell = 0; cell < Cells; ++cell) {
            unsigned int index = remote_overlay[cell * 5 + 4];
            if (index >= GroundItems || seen[index]) continue;
            const unsigned char *item = remote_overlay + SectorTileBytes + index * ItemSize;
            if (!item[0] || (signed char)item[GroundVisible] <= 0 || item[2] >= 128) continue;
            seen[index] = 1;
            remote_items[remote_count++] = (unsigned char)index;
        }
    }
    remote_title();
    return 1;
}

const unsigned char *HostStashRemoteItem(int slot)
{
    int index = remote_first + slot;
    return index < remote_count ? remote_overlay + SectorTileBytes + remote_items[index] * ItemSize : NULL;
}

int HostStashRemotePage(int x, int y)
{
    if (y < 166 || y >= 183) return 0;
    if (x >= 16 && x < 36 && remote_first > 0)
        remote_first -= RemotePageSize;
    else if (x >= 42 && x < 62 && remote_first + RemotePageSize < remote_count)
        remote_first += RemotePageSize;
    else
        return 0;
    remote_title();
    return 1;
}

int HostStashRemoteArrows(void)
{
    return remote_count > RemotePageSize;
}

int HostStashRowAmount(int row)
{
    return row_amounts[first_row + row];
}

static int item_row(int x, int y)
{
    if (x < 29 || x >= 71 || y < RowTop || y >= RowTop + RowHeight * Rows) return -1;
    if ((y - RowTop) % RowHeight >= 16) return -1;
    int index = first_row + (y - RowTop) / RowHeight;
    return index < row_count ? index : -1;
}

/* The item a right click at (x, y) describes: an open ground row (*ground = 1), or an equipped
 * item of the selected merc (slots as stash_click hits them; slot InventorySlots is the weapon's
 * attachment, merc + 3, as on the preparation screen). NULL: nothing to describe there. */
const unsigned char *HostStashInspect(int x, int y, int *ground)
{
    int row = item_row(x, y);
    *ground = 1;
    if (row >= 0) return reachability[row_cells[row]] == ReachOpen ? item_at(row_cells[row]) : NULL;
    *ground = 0;
    for (int i = 0; i <= InventorySlots; ++i) {
        int left = word_at(slots + i * 4);
        int top = word_at(slots + i * 4 + 2);
        if (x >= left - 2 && x < left + 51 && y >= top - 1 && y < top + 18) {
            const unsigned char *item = selected() + (i == InventorySlots ? 3 : i * ItemSize);
            return item[0] ? item : NULL;
        }
    }
    return NULL;
}

static void stash_shade(const unsigned char *panel_atlas, int left, int top, int width)
{
    /* The stock panel atlas carries the same disabled checkerboard. */
    const unsigned char *pattern = panel_atlas + 2 * Width + 242;
    for (int y = 0; y < 16; ++y) {
        unsigned char *line = guest_stash_background + (top + y) * Width + left;
        for (int x = 0; x < width; ++x) {
            unsigned char color = pattern[y * Width + x % 18];
            if (color) line[x] = color == 27 ? 112 : color;
        }
    }
}

void HostStashShadeRow(int row, const unsigned char *panel_atlas)
{
    if (reachability[row_cells[first_row + row]] == ReachOpen) return;
    stash_shade(panel_atlas, 11, RowTop + row * RowHeight, 60);
}

void HostStashCaptureInventoryBackground(void)
{
    const unsigned char *frame = guest_stash_background;
    for (int y = 0; y < FooterTextureHeight; ++y)
        memcpy(footer_texture[y], frame + (108 + y) * Width + 224, FooterTextureWidth);
}

void HostStashFooter(void)
{
    unsigned char *frame = guest_stash_background;
    /* Replace the preparation finance fields using the unpainted panel texture. */
    for (int y = 153; y < 192; ++y) {
        unsigned char *line = frame + y * Width;
        const unsigned char *sample = footer_texture[(y - 153) % FooterTextureHeight];
        for (int x = 137; x < 310; ++x) line[x] = sample[(x - 137) % FooterTextureWidth];
    }
}

static void paint_remote_wood(int left, int top, int right, int bottom)
{
    for (int y = top; y < bottom; ++y) {
        int offset = y * Width + left;
        unsigned char *line = guest_stash_background + offset;
        if (remote_wood_ready) memcpy(line, remote_wood + offset, right - left);
        else memset(line, 11, right - left);
    }
}

void HostStashRemoteBackground(void)
{
    paint_remote_wood(7, 7, 313, 139);
    paint_remote_wood(8, 153, 312, 192);
}

void HostStashRemoteCell(int x, int y)
{
    for (int row = 0; row < RemoteCellHeight; ++row) {
        int width = row >= RemoteWellTop && row < RemoteWellBottom ? RemoteCellWidth : RemoteWellX;
        memcpy(guest_stash_background + (y + row) * Width + x, remote_cell[row], width);
    }
}

void HostStashSectorField(void)
{
    /* Reuse the guard map's label and recessed well. */
    enum { Left = 278, Right = 307, Top = 154, Bottom = 173 };
    for (int y = Top; y < Bottom; ++y) {
        int offset = y * Width + Left;
        memcpy(guest_stash_background + offset, stash_map_footer + offset - FooterTop * Width, Right - Left);
    }
}

const char *HostStashRemoteCondition(unsigned int value)
{
    static char text[4];
    snprintf(text, sizeof text, "%u", value);
    return text;
}

static void switch_merc(int direction)
{
    int slot = guest_stash_selected;
    for (int step = 1; step < Mercs; ++step) {
        slot = (slot + direction + Mercs) % Mercs;
        if (deployed(slot)) {
            guest_stash_selected = slot;
            return;
        }
    }
}

void HostStashControl(int control, int quantity_mode)
{
    switch (control) {
    case 10:
    case 11:
        switch_merc(control == 10 ? -1 : 1);
        return;
    case 12:
    case 13:
        first_row += control == 12 ? -1 : 1;
        clamp_first_row();
        return;
    case 14:
        by_quantity = quantity_mode;
        first_row = 0;
        refresh_ground();
        break;
    }
}

static int free_cell(int cell)
{
    return cell >= 0 && cell < Cells && tile_at(cell)[GroundLink] == NoGroundItem && can_reach(cell);
}

/* Where a dropped item goes: the game's spot next to the merc (loc_3FB6C); when an item already lies
 * there, the cell the item on the pointer was taken from, if it is still free; else the nearest free
 * reachable cell around the merc (rings up to DropRadius). -1 when there is none. */
static int drop_cell(void)
{
    enum { DropRadius = 8, Side = 56 };
    int origin = word_at(selected() + 0x114);
    int cell = GuestStashDropCell(origin);
    if (free_cell(cell)) return cell;
    if (free_cell(taken_cell)) return taken_cell;
    if (origin < 0 || origin >= Cells) return -1;
    int ox = origin % Side, oy = origin / Side;
    for (int radius = 0; radius <= DropRadius; ++radius)
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx) {
                if ((dx < 0 ? -dx : dx) != radius && (dy < 0 ? -dy : dy) != radius) continue;
                int x = ox + dx, y = oy + dy;
                if (x < 0 || y < 0 || x >= Side || y >= Side) continue;
                if (free_cell(y * Side + x)) return y * Side + x;
            }
    return -1;
}

static int drop(unsigned char *item)
{
    int free_record;
    for (free_record = 0; free_record < GroundItems; ++free_record)
        if (!record_at(free_record)[0]) break;
    if (free_record == GroundItems) return 4;

    int cell = drop_cell();
    if (cell < 0) return 4;

    unsigned char *record = record_at(free_record);
    memcpy(record, item, ItemSize);
    record[GroundVisible] = 1;
    tile_at(cell)[GroundLink] = (unsigned char)free_record;
    memset(item, 0, ItemSize);
    refresh_ground();
    for (int row = 0; row < row_count; ++row) {
        if (by_quantity) {
            if (item_at(row_cells[row])[0] != record[0] || reachability[row_cells[row]] != reachability[cell])
                continue;
        } else if (row_cells[row] != cell) continue;
        if (row < first_row) first_row = row;
        if (row >= first_row + Rows) first_row = row - Rows + 1;
        break;
    }
    return 1;
}

static void remove_units(int cell, int amount)
{
    unsigned char *link = tile_at(cell) + GroundLink;
    unsigned char *record = record_at(*link);
    int remaining = units(record) - amount;
    if (remaining > 0) {
        record[1] = (unsigned char)remaining;
        record[2] = record[ExtraConditions + amount - 1];
        memmove(record + ExtraConditions, record + ExtraConditions + amount, remaining - 1);
        memset(record + ExtraConditions + remaining - 1, 0, StackCapacity - remaining);
    } else {
        memset(record, 0, ItemSize);
        *link = NoGroundItem;
    }
}

static void append_stack(unsigned char *target, const unsigned char *source, int amount)
{
    int previous = units(target);
    target[ExtraConditions + previous - 1] = source[2];
    memcpy(target + ExtraConditions + previous, source + ExtraConditions, amount - 1);
    target[1] = (unsigned char)(previous + amount);
}

static int stack_room(const unsigned char *target, const unsigned char *source, int limit)
{
    if (limit <= 1 || target[0] != source[0] || memcmp(target + 3, source + 3, 3) ||
        target[7] != source[7]) return 0;
    return limit - units(target);
}

static int take(int cell, int whole_stack)
{
    const unsigned char *record = item_at(cell);
    if (HostMapTrapActive((unsigned int)cell, record[0])) return 0;
    int count = units(record);
    int amount = by_quantity && !whole_stack ? 1 : count;
    memcpy(held, record, ItemSize);
    if (amount < count) {
        held[1] = 1;
        memset(held + ExtraConditions, 0, ItemSize - ExtraConditions);
    }
    remove_units(cell, amount);
    taken_cell = cell;
    int limit = guest_items[held[0] * ItemSize + 4];
    if (limit > StackCapacity) limit = StackCapacity;
    /* Shift fills a native stack from compatible ground records. Keep
     * individual records when combining them would discard item details. */
    if (by_quantity && whole_stack && amount < limit) {
        for (int i = 0; i < ground_count && amount < limit; ++i) {
            int candidate = ground_cells[i];
            if (candidate == cell || reachability[candidate] != ReachOpen) continue;
            const unsigned char *item = item_at(candidate);
            if (HostMapTrapActive((unsigned int)candidate, item[0])) continue;
            if (item[0] != held[0] || memcmp(item + 3, held + 3, ExtraConditions - 3)) continue;
            int count_to_add = units(item);
            if (count_to_add > limit - amount) count_to_add = limit - amount;
            append_stack(held, item, count_to_add);
            remove_units(candidate, count_to_add);
            amount += count_to_add;
        }
    }
    refresh_ground();
    return 1;
}

static int vest_pockets_in_use(const unsigned char *merc, const unsigned char *replacement)
{
    int pockets = replacement[0] ? guest_item_pockets[replacement[0]] : 0;
    for (int slot = FirstPocket + pockets; slot < InventorySlots; ++slot)
        if (merc[slot * ItemSize]) return 1;
    return 0;
}

static int quick_take(int cell)
{
    unsigned char *merc = selected();
    unsigned char *item = item_at(cell);
    if (HostMapTrapActive((unsigned int)cell, item[0])) return 0;
    int limit = guest_items[item[0] * ItemSize + 4];
    if (limit > StackCapacity) limit = StackCapacity;
    int moved = 0;
    for (int slot = FirstPocket; item[0] && limit > 1 && slot < InventorySlots; ++slot) {
        unsigned char *pocket = merc + slot * ItemSize;
        int amount = stack_room(pocket, item, limit);
        if (amount <= 0 || GuestStashSlotAllowed(merc, slot, item) != 1) continue;
        int available = units(item);
        if (amount > available) amount = available;
        append_stack(pocket, item, amount);
        remove_units(cell, amount);
        moved = 1;
    }
    for (int slot = FirstPocket; item[0] && slot < InventorySlots; ++slot) {
        unsigned char *pocket = merc + slot * ItemSize;
        if (pocket[0] || GuestStashSlotAllowed(merc, slot, item) != 1) continue;
        memcpy(pocket, item, ItemSize);
        remove_units(cell, units(item));
        moved = 1;
    }
    if (moved) {
        refresh_ground();
        GuestStashEquipmentChanged(merc);
    }
    return moved;
}

static int quick_drop(int slot)
{
    if (slot == InventorySlots) return 0;
    unsigned char *merc = selected();
    unsigned char *item = merc + slot * ItemSize;
    if (!item[0] || GuestStashSlotAllowed(merc, slot, held) != 1) return 0;
    if (slot == VestSlot && vest_pockets_in_use(merc, held)) return 5;
    int result = drop(item);
    if (result == 1) GuestStashEquipmentChanged(merc);
    return result;
}

static int exchange(int slot, int whole_stack)
{
    unsigned char *merc = selected();
    if (slot == InventorySlots) {
        if (!merc[0] || (!held[0] && !merc[3])) return 0;
        int allowed = GuestStashSlotAllowed(merc, slot, held);
        if (allowed <= 0) return 0;
        if (allowed > 1) memset(held, 0, ItemSize);
        if (allowed == 1 || allowed == 4) HostSwapWeaponAttachment(merc, held);
        GuestStashEquipmentChanged(merc);
        return 1;
    }
    unsigned char *record = merc + slot * ItemSize;
    if ((!held[0] && !record[0]) || GuestStashSlotAllowed(merc, slot, held) <= 0) return 0;
    if (slot == VestSlot && vest_pockets_in_use(merc, held)) return 5;
    unsigned weapon = record[0];
    unsigned kind = weapon >= 0x88 ? guest_like[weapon] : weapon;
    int limit = guest_items[weapon * ItemSize + 4];
    /* The native inventory reloads an empty gun before considering a slot swap. */
    if (weapon && kind <= 0x0e && !record[1] && held[0] &&
        held[0] == guest_weapons[weapon * 6 + 1]) {
        record[1] = guest_items[weapon * ItemSize + 3];
        if (units(held) > 1) GuestStashRemoveStackPiece(held);
        else memset(held, 0, ItemSize);
    } else if (!whole_stack && record[0] && limit > 1 && !held[0] && units(record) > 1) {
        memcpy(held, record, ItemSize);
        held[1] = 1;
        memset(held + ExtraConditions, 0, ItemSize - ExtraConditions);
        GuestStashRemoveStackPiece(record);
    } else if (!whole_stack && slot != 3 && record[0] && record[0] == held[0] && limit > 1) {
        int equipped = units(record);
        int incoming = units(held);
        if (limit > StackCapacity) limit = StackCapacity;
        if (equipped >= limit || (slot >= 2 && slot <= 6 && equipped + incoming > limit)) return 0;
        record[1] = (unsigned char)equipped;
        held[1] = (unsigned char)incoming;
        GuestStashCombineStack(record, held, equipped + incoming <= limit);
    } else {
        unsigned char swap[ItemSize];
        memcpy(swap, record, ItemSize);
        memcpy(record, held, ItemSize);
        memcpy(held, swap, ItemSize);
    }
    GuestStashEquipmentChanged(merc);
    return 1;
}

/* A held item stays on the pointer across portrait changes. Closing, like
 * the preparation screen, requires placing it in a slot or on the ground. */
static int stash_click(int x, int y, int whole_stack)
{
    if (x < 0) return held[0] ? 3 : 2;
    int quick = !held[0] && guest_group_rctrl;
    int row = item_row(x, y);
    if (row >= 0 && reachability[row_cells[row]] == ReachBlocked && !(held[0] && hostile_sector)) return 0;
    if (held[0] && x >= 8 && x < 76 && y >= RowTop && y < RowTop + RowHeight * Rows)
        return drop(held);
    if (row >= 0) {
        return quick ? quick_take(row_cells[row]) : take(row_cells[row], whole_stack);
    }
    for (int i = 0; i <= InventorySlots; ++i) {
        int left = word_at(slots + i * 4);
        int top = word_at(slots + i * 4 + 2);
        if (x >= left - 2 && x < left + 51 && y >= top - 1 && y < top + 18)
            return quick ? quick_drop(i) : exchange(i, whole_stack);
    }
    if (held[0] && x >= 159 && x < 213 && y >= 116 && y < 135) return drop(held);
    return 0;
}

/* ---- the game's side (patch-sector-stash.ps1) ----------------------------------------------
 *
 * Translated from the assembly of patch-sector-stash.ps1, register by register (HookRegs g: the
 * registers the assembly had; pushad / popad became a copy), so that every game routine is called
 * with the registers it was called with before. The bridges GuestStash* (once assembly that the
 * functions above called directly) use the registers of the hook that runs (stash_regs). */

GUEST_LABEL(loc_FA958);    /* the soldier records (0x200 bytes each) */
GUEST_LABEL(loc_100A18);   /* the map cells (8 bytes each) */
GUEST_LABEL(loc_EB160);    /* the ground item records (12 bytes each) */
GUEST_LABEL(loc_222B50);   /* the item on the pointer */
GUEST_LABEL(loc_229C78);   /* head of the preparation stock list */
GUEST_LABEL(loc_284F21);   /* native Shift-click stack flag */
GUEST_LABEL(loc_51A24);    /* take an item from preparation stock */
GUEST_LABEL(loc_51CB0);    /* return one record to preparation stock */
GUEST_LABEL(loc_94A72);    /* the preparation screen's slot positions (14 dwords) */
GUEST_LABEL(loc_949F2);    /* the slot positions in use */
GUEST_LABEL(loc_93EA4);    /* the preparation list's quantity mode */
GUEST_LABEL(loc_284F11);   /* the merc who gets the orders */
GUEST_LABEL(loc_22979D);   /* enemy count in each nine-byte sector record */
GUEST_LABEL(loc_22A039);   /* the current sector */
GUEST_LABEL(loc_229D00);   /* pointer x, y (frame) */
GUEST_LABEL(loc_229D04);
GUEST_LABEL(loc_229CF4);   /* mouse buttons (1 left, 2 right) */
GUEST_LABEL(loc_22A46C);   /* key modifiers */
GUEST_LABEL(loc_95678);    /* the frame (320 x 200) */
GUEST_LABEL(loc_93E60);    /* the picture the screens draw into */
GUEST_LABEL(loc_229D18);
GUEST_LABEL(loc_EDA08);    /* the palette */
GUEST_LABEL(loc_93454);    /* the preparation panel atlas */
GUEST_LABEL(loc_93458);    /* the preparation buttons (10 bytes each: ..., x, y) */
GUEST_LABEL(loc_9345A);
GUEST_LABEL(loc_92F44);
GUEST_LABEL(loc_90BA0);
GUEST_LABEL(loc_90B7C);
GUEST_LABEL(loc_90B98);
GUEST_LABEL(loc_22A3FC);
GUEST_LABEL(loc_22A010);   /* the guard map's sector field */
GUEST_LABEL(loc_94100);
GUEST_LABEL(loc_97887);    /* "... holding an item" message */
GUEST_LABEL(loc_32EEB8);   /* sound channel handles */
GUEST_LABEL(loc_67BF0);    /* pointer off */
GUEST_LABEL(loc_673AC);    /* pointer on */
GUEST_LABEL(loc_6742C);
GUEST_LABEL(loc_67444);
GUEST_LABEL(loc_6782C);
GUEST_LABEL(loc_67478);    /* pointer shape */
GUEST_LABEL(loc_678E8);    /* poll */
GUEST_LABEL(loc_67C54);    /* wait for the button to be released */
GUEST_LABEL(loc_67C68);
GUEST_LABEL(loc_67CD8);    /* the preparation button was clicked */
GUEST_LABEL(loc_67F90);
GUEST_LABEL(loc_5616C);    /* key waiting? */
GUEST_LABEL(loc_560F4);    /* read key */
GUEST_LABEL(loc_5C8A0);    /* button click sound */
GUEST_LABEL(loc_5C880);
GUEST_LABEL(loc_5C900);
GUEST_LABEL(loc_5CB34);    /* play a sound */
GUEST_LABEL(loc_786F6);    /* stop a sound */
GUEST_LABEL(loc_47CF4);    /* the preparation screen of a merc */
GUEST_LABEL(loc_47B68);    /* its opening animation */
GUEST_LABEL(loc_46BF4);    /* the picture to the screen */
GUEST_LABEL(loc_47040);
GUEST_LABEL(loc_51264);    /* flip the lower panel */
GUEST_LABEL(loc_25B84);    /* dollar value of a cash stack */
GUEST_LABEL(loc_25D20);    /* item description box */
GUEST_LABEL(loc_27D24);    /* message box */
GUEST_LABEL(loc_476B8);
GUEST_LABEL(loc_469F0);
GUEST_LABEL(loc_46750);    /* item picture */
GUEST_LABEL(loc_36090);    /* number */
GUEST_LABEL(loc_51E78);    /* condition bar */
GUEST_LABEL(loc_358D0);    /* text */
GUEST_LABEL(loc_35F64);    /* guard map field */
GUEST_LABEL(loc_35B60);    /* preparation button */
GUEST_LABEL(loc_532BC);    /* decode a picture */
GUEST_LABEL(loc_90A48);    /* MAP.PCC */
GUEST_LABEL(loc_90A64);    /* GUARDPAN.PCC */
GUEST_LABEL(loc_36010);
GUEST_LABEL(loc_4A464);    /* the slot is locked */
GUEST_LABEL(loc_4A838);    /* the item fits the slot */
GUEST_LABEL(loc_17C88);    /* the merc's equipment changed */
GUEST_LABEL(loc_538A0);    /* stack operations: combine, */
GUEST_LABEL(loc_470B0);    /* clear the emptied item, */
GUEST_LABEL(loc_53A34);    /* combine what fits, */
GUEST_LABEL(loc_535E8);    /* take one piece */
GUEST_LABEL(loc_3FB6C);    /* a free cell to drop an item near */
GUEST_LABEL(loc_72578);    /* a route to the tile exists (probe) */
extern unsigned char guest_main_dir[];                   /* host-mods.c */
/* The preparation screen's closing rotation, copied from loc_4A325 by patch-sector-stash.ps1. */
extern unsigned char guest_stash_close_rotation[];

static HookRegs stash_regs;   /* the registers of the hook that runs */

#define SG(p) guest_addr(p)
#define SFRAME() G32(GL(loc_93E60))

static void stash_call(HookRegs *g, uint32_t routine)
{
    host_guest_call(g, routine, 0, NULL);
}

static void stash_call_args(HookRegs *g, uint32_t routine, unsigned count, const uint32_t *args)
{
    host_guest_call(g, routine, count, args);
}

/* Uses the native equipment / locked-pocket rules for the real soldier records. */
static int GuestStashSlotAllowed(unsigned char *merc, int slot, unsigned char *item)
{
    HookRegs g = stash_regs;
    g.eax = SG(merc);
    g.edx = (uint32_t)slot;
    stash_call(&g, GL(loc_4A464));
    if (g.eax) return 0;
    g.eax = SG(merc);
    g.edx = (uint32_t)slot;
    g.ebx = SG(item);
    g.ecx = G8(g.eax + 0x17a);
    stash_call(&g, GL(loc_4A838));
    return (int)g.eax;
}

/* Stack operations keep each piece's condition: the game's own combine (loc_538A0, then
 * loc_470B0 for the emptied item; loc_53A34 when only part fits) and remove-one-piece
 * (loc_535E8) routines. */
static void GuestStashCombineStack(unsigned char *record, unsigned char *item, int fits)
{
    HookRegs g = stash_regs;
    g.eax = SG(record);
    g.edx = SG(item);
    if (fits) {
        stash_call(&g, GL(loc_538A0));
        g.eax = SG(item);
        stash_call(&g, GL(loc_470B0));
    } else {
        stash_call(&g, GL(loc_53A34));
    }
}

static void GuestStashRemoveStackPiece(unsigned char *record)
{
    HookRegs g = stash_regs;
    g.eax = SG(record);
    stash_call(&g, GL(loc_535E8));
}

static int prep_take(HookRegs *g, unsigned char *merc, unsigned char *hand, int exact)
{
    unsigned char query[ItemSize] = {0};
    memcpy(query, hand, 3);
    unsigned int item = query[0];
    int limit = guest_items[item * ItemSize + 4];
    if (limit > StackCapacity) limit = StackCapacity;
    if (limit < 1) limit = 1;
    int remaining = exact ? 1 : limit;
    int moved = 0;
    uint8_t shift = G8(GL(loc_284F21));
    G8(GL(loc_284F21)) = 0; /* Withdraw one piece per call so only pieces with room leave stock. */
    for (int empty = 0; empty <= 1 && remaining; ++empty) {
        for (int slot = FirstPocket; slot < InventorySlots && remaining; ++slot) {
            unsigned char *pocket = merc + slot * ItemSize;
            if ((!pocket[0]) != empty) continue;
            int room = empty ? limit : stack_room(pocket, query, limit);
            if (room <= 0) continue;
            memcpy(hand, query, ItemSize);
            if (GuestStashSlotAllowed(merc, slot, hand) != 1) continue;
            for (; room > 0 && remaining && guest_stock[item] && G32(GL(loc_229C78)); --room) {
                memcpy(hand, query, ItemSize);
                g->eax = GL(loc_222B50);
                g->edx = (uint32_t)exact;
                g->ebx = 0;
                g->ecx = 1;
                stash_call(g, GL(loc_51A24));
                if (!g->eax) break;
                if (pocket[0]) append_stack(pocket, hand, 1);
                else memcpy(pocket, hand, ItemSize);
                --remaining;
                moved = 1;
            }
        }
    }
    G8(GL(loc_284F21)) = shift;
    memset(hand, 0, ItemSize);
    return moved;
}

static int prep_put_piece(HookRegs *g, unsigned int item, unsigned int count, unsigned int condition)
{
    g->eax = item;
    g->edx = count;
    g->ebx = condition;
    stash_call(g, GL(loc_51CB0));
    return g->eax != 0;
}

static int prep_return(HookRegs *g, unsigned char *merc, int slot, unsigned char *hand)
{
    unsigned char *record = merc + slot * ItemSize;
    unsigned int item = record[0], attached = record[3];
    if (!item || GuestStashSlotAllowed(merc, slot, hand) != 1) return 0;
    if (slot == VestSlot && vest_pockets_in_use(merc, hand)) return 0;
    /* Base stock holds an attached item as its own record, as in the native return path. */
    if (guest_stock[item] + units(record) + (attached == item) > 99 ||
        (attached && guest_stock[attached] >= 99)) return 0;
    int moved = 0;
    if (attached) {
        unsigned int count = guest_items[attached * ItemSize + 4] > 1 ? 1 : record[4];
        if (!prep_put_piece(g, attached, count, record[5])) return 0;
        memset(record + 3, 0, 3);
        moved = 1;
    }
    int stackable = guest_items[item * ItemSize + 4] > 1;
    while (record[0]) {
        if (!prep_put_piece(g, item, stackable ? 1 : record[1], record[2])) break;
        if (units(record) > 1) GuestStashRemoveStackPiece(record);
        else memset(record, 0, ItemSize);
        moved = 1;
    }
    return moved;
}

static void prep_transfer_redraw(HookRegs *g, uint32_t merc)
{
    GuestStashEquipmentChanged((unsigned char *)guest_ptr(merc));
    g->eax = merc;
    g->edx = 0;
    stash_call(g, GL(loc_47CF4));
}

/* The stock row has already populated the native withdrawal query on the pointer. */
void HookPrepQuickTake(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_CF, 0);
    if (!guest_group_rctrl) return;
    HookRegs g = *r, outer = stash_regs;
    stash_regs = g;
    unsigned char *hand = (unsigned char *)guest_ptr(GL(loc_222B50));
    if (hand[0] && prep_take(&g, (unsigned char *)guest_ptr(r->ebp), hand, r->edx != 0))
        prep_transfer_redraw(&g, r->ebp);
    stash_regs = outer;
    hook_set_flag(r, HOOK_CF, 1);
}

/* ---- the mouse wheel over the item list (patch-sector-stash.ps1) -----------------------------
 * The list (QTY / AVAILABLE, four rows) of the preparation screen and of the stash scrolls one row
 * per notch while the pointer is over it; elsewhere on these screens a notch does nothing (host.c
 * keeps it from zooming the map while HostListScreenSeen is recent). */
void HostListScreenSeen(void);   /* host.c */
int HostListWheelTake(void);
static int prep_wheel_row;

static int over_list(void)
{
    int x = (int)G32(GL(loc_229D00)), y = (int)G32(GL(loc_229D04));
    return x >= 8 && x < 75 && y >= 57 && y < RowTop + RowHeight * Rows + 2;
}

/* The preparation loop (loc_489FA, every pass, edi = 0): ZF clear with eax = 12 (up) or 13 (down)
 * sends the pass down the path of a click on that arrow button (jump table loc_48908). */
int HostRosterGearWheel(void);

void HookPrepWheel(HookRegs *r)
{
    HOOK_COUNT();
    if (HostRosterGearWheel()) {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    HostListScreenSeen();
    int step = HostListWheelTake();
    if (!step || !over_list()) {
        hook_set_flag(r, HOOK_ZF, 1);
        return;
    }
    /* The arrow paths present the list rectangle themselves. Equipment edits can be
       drawn directly to the screen, so copying the work picture would erase them. */
    prep_wheel_row = 1;
    r->eax = step > 0 ? 12u : 13u;
    hook_set_flag(r, HOOK_ZF, 0);
}

/* After "xor edx, edx" in the four arrow blocks (loc_493D0, loc_49463, loc_494A7, loc_4952A): they
 * move the list until edx reaches 4 (a page); for a wheel notch edx starts at 3 (one row). */
void HookPrepWheelRows(HookRegs *r)
{
    HOOK_COUNT();
    if (!prep_wheel_row) return;
    prep_wheel_row = 0;
    r->edx = 3;
}

/* The preparation loop has already resolved the clicked slot in eax. */
void HookPrepQuickReturn(HookRegs *r)
{
    HOOK_COUNT();
    hook_set_flag(r, HOOK_CF, 0);
    if (!guest_group_rctrl || r->eax >= InventorySlots || G8(GL(loc_222B50))) return;
    HookRegs g = *r, outer = stash_regs;
    stash_regs = g;
    if (prep_return(&g, (unsigned char *)guest_ptr(r->ebp), (int)r->eax,
                    (unsigned char *)guest_ptr(GL(loc_222B50)))) {
        prep_transfer_redraw(&g, r->ebp);
        stash_call(&g, GL(loc_5C880));
    }
    stash_call(&g, GL(loc_67C54));
    stash_regs = outer;
    hook_set_flag(r, HOOK_CF, 1);
}

static void GuestStashEquipmentChanged(unsigned char *merc)
{    HookRegs g = stash_regs;
    g.eax = SG(merc);
    stash_call(&g, GL(loc_17C88));
}

static int GuestStashDropCell(int origin)
{
    HookRegs g = stash_regs;
    g.eax = (uint32_t)origin;
    g.ebx = 0;
    g.edx = 0;
    stash_call(&g, GL(loc_3FB6C));
    return (int)g.eax;
}

/* Probes the walk order without committing movement. */
static int GuestStashCanReach(unsigned char *merc, int cell)
{
    HookRegs g = stash_regs;
    g.eax = SG(merc);
    g.edx = (uint32_t)cell;
    if ((uint16_t)g.edx == G16(g.eax + 0x114)) return 1;
    stash_call(&g, GL(loc_72578));
    return (int)(g.eax & 0xffu);
}

static int stash_button_at(uint32_t frame, int left, int top, int left_down)
{
    return stash_button(frame ? guest_ptr(frame) : NULL, left, top, GS32(GL(loc_229D00)),
                        GS32(GL(loc_229D04)), left_down, guest_ptr(GL(loc_EDA08)));
}

int HostRosterStashButton(uint32_t frame, int center_x, int center_y, int left_down)
{
    return stash_button_at(frame, center_x - button_width / 2, center_y - button_height / 2, left_down);
}

static int stash_gear(uint32_t frame, int left_down)
{
    return stash_button_at(frame, GearX + (GearAreaWidth - button_width) / 2,
                           GearY + (GearAreaHeight - button_height) / 2, left_down);
}

/* stash_draw_gear: the button art with the pointer off. eax comes back as HostStashGear's. */
static void stash_draw_gear(HookRegs *g)
{
    uint32_t pressed = g->eax;
    stash_call(g, GL(loc_67BF0));
    g->eax = (uint32_t)stash_gear(G32(GL(loc_95678)), (int)pressed);
    pressed = g->eax;
    stash_call(g, GL(loc_673AC));
    g->eax = pressed;
}

/* stash_stop_transition_sound: slots 4 and 5 belong to the current bank; the stash plays private
 * copies of the preparation samples while the tactical bank is live. No register changes. */
static void stash_stop_sound(const HookRegs *in)
{
    HookRegs g = *in;
    g.eax = (uint32_t)guest_stash_sound_channel;
    guest_stash_sound_channel = -1;
    if ((int32_t)g.eax < 0) return;
    uint32_t args[1] = { G32(GL(loc_32EEB8) + g.eax * 4u) };
    stash_call_args(&g, GL(loc_786F6), 1, args);
}

/* stash_draw_preparation_button: esi = the native preparation button index. */
static void stash_draw_button(HookRegs *g)
{
    g->eax = g->esi * 10u;
    g->ecx = (uint32_t)(int32_t)GS16(GL(loc_93458) + 2u + g->eax);
    uint32_t args[1] = { (uint32_t)(int32_t)GS16(GL(loc_9345A) + 2u + g->eax) };
    g->eax = g->esi;
    g->edx = SFRAME();
    g->ebx = 320;
    stash_call_args(g, GL(loc_35B60), 1, args);
}

/* stash_draw_sector_field: the inspected sector with native guard-map field 15. */
static void stash_draw_sector_field(HookRegs *g)
{
    HostStashSectorField();
    uint32_t field = G32(GL(loc_22A010));
    g->eax = (uint32_t)guest_stash_remote;
    if (!g->eax) g->eax = (uint32_t)G8(GL(loc_22A039)) + 1u;
    G32(GL(loc_22A010)) = g->eax;
    g->eax = SFRAME();
    g->ebx = 15;
    g->ecx = (uint32_t)((int32_t)G32(GL(loc_94100)) >> 16);
    g->edx = 320;
    stash_call(g, GL(loc_35F64));
    G32(GL(loc_22A010)) = field;
}

/* stash_present_inventory: the picture to the screen unless the opening is still composed. */
static void stash_present(HookRegs *g)
{
    if (!guest_stash_composing) stash_call(g, GL(loc_46BF4));
}

/* stash_draw_remote: the remote view uses the original wood frame and item art, with no roster
 * or equipment. */
static void stash_draw_remote(HookRegs *g)
{
    uint32_t args[6];
    args[0] = 320;
    g->ebx = GL(loc_90BA0);
    g->edx = guest_addr(guest_main_dir);
    g->ecx = SFRAME();
    g->eax = G32(GL(loc_92F44));
    stash_call_args(g, GL(loc_532BC), 1, args);
    args[0] = 0x1e;
    g->ecx = 0x1b;
    g->ebx = 320;
    g->eax = GL(loc_90B7C);
    g->edx = SFRAME();
    stash_call_args(g, GL(loc_36010), 1, args);
    HostStashRemoteBackground();
    stash_draw_sector_field(g);
    {
        uint32_t text[6] = { 10, 1, 0x27, 5, 0, 300 };
        g->eax = guest_addr(guest_stash_remote_title);
        g->edx = SFRAME();
        g->ebx = 320;
        g->ecx = 160;
        stash_call_args(g, GL(loc_358D0), 6, text);
    }
    for (g->esi = 0; g->esi < 30; ++g->esi) {
        g->eax = g->esi / 5u;
        g->edx = g->esi % 5u;
        g->ecx = 5;
        g->edi = g->eax * 19u + 23u;
        g->ebp = g->edx * 61u + 9u;
        HostStashRemoteCell((int)g->ebp, (int)g->edi);
        const unsigned char *item = HostStashRemoteItem((int)g->esi);
        if (!item) continue;
        int condition = (signed char)item[2];
        uint32_t picture[2] = { g->edi + 1u, 8 };   /* loc_46750 pops these two; the condition */
        g->eax = guest_items[item[0] * 12 + 2];     /* stays on the stack for the C call below */
        g->ecx = g->ebp + 2u;
        g->edx = SFRAME();
        g->ebx = 320;
        stash_call_args(g, GL(loc_46750), 2, picture);
        uint32_t text[6] = { g->edi + 7u, 1, 0x27, 5, 0, 300 };
        g->eax = guest_addr(HostStashRemoteCondition((unsigned int)condition));
        g->ecx = g->ebp + 51u;
        g->edx = SFRAME();
        g->ebx = 320;
        stash_call_args(g, GL(loc_358D0), 6, text);
        stash_shade(guest_ptr(G32(GL(loc_93454))), (int)g->ebp + 1,
                    (int)g->edi + 1, RemoteWellX - 2);
    }
    g->esi = 7;
    stash_draw_button(g);
    if (HostStashRemoteArrows()) {
        uint32_t y[1] = { 166 };
        g->ecx = 16;
        g->eax = 12;
        g->ebx = 320;
        g->edx = SFRAME();
        stash_call_args(g, GL(loc_35B60), 1, y);
        g->ecx = 42;
        g->eax = 13;
        g->ebx = 320;
        g->edx = SFRAME();
        stash_call_args(g, GL(loc_35B60), 1, y);
    }
    stash_call(g, GL(loc_67BF0));
    stash_present(g);
    stash_call(g, GL(loc_673AC));
}

static void stash_flip_back(HookRegs *g)
{
    g->ecx = -1u;
    g->ebx = 3;
    g->edx = 3;
    g->eax = GL(loc_90B98);
    stash_call(g, GL(loc_51264));
}

/* stash_open (and stash_open_remote from .checked on): the stash's own loop on the inventory
 * screen. begun = HostStashBegin's or HostStashRemoteBegin's result. */
static void stash_open(HookRegs *g, int begun, int from_inventory)
{
    enum { Saved = 14 };
    uint32_t saved_slots[Saved], saved_229D18, saved_picture;
    g->eax = (uint32_t)begun;
    if (!g->eax) return;

    stash_call(g, GL(loc_67BF0));
    saved_picture = SFRAME();
    saved_229D18 = G32(GL(loc_229D18));
    memcpy(saved_slots, guest_ptr(GL(loc_949F2)), sizeof saved_slots);
    memcpy(guest_ptr(GL(loc_949F2)), guest_ptr(GL(loc_94A72)), sizeof saved_slots);
    memcpy(guest_stash_saved, guest_ptr(G32(GL(loc_95678))), sizeof guest_stash_saved);
    unsigned char divider[(FooterTop - InventoryPanelHeight) * Width];
    memcpy(divider, guest_stash_saved + InventoryPanelHeight * Width, sizeof divider);
    stash_map_footer = guest_stash_saved + FooterTop * Width;
    if (from_inventory) {
        /* The separator is the bottom edge of MAP.PCC, above the guard
         * footer. Use the same artwork as the map and keep the saved inventory
         * intact for the return transition. */
        uint32_t stride = Width;
        g->eax = G32(GL(loc_92F44));
        g->ebx = GL(loc_90A48);
        g->edx = guest_addr(guest_main_dir);
        g->ecx = guest_addr(guest_stash_background);
        stash_call_args(g, GL(loc_532BC), 1, &stride);
        if ((int32_t)g->eax >= 0)
            memcpy(divider, guest_stash_background + InventoryPanelHeight * Width, sizeof divider);

        g->eax = G32(GL(loc_92F44));
        g->ebx = GL(loc_90A64);
        g->edx = guest_addr(guest_main_dir);
        g->ecx = guest_addr(inventory_stash_guard_footer);
        stash_call_args(g, GL(loc_532BC), 1, &stride);
        if ((int32_t)g->eax >= 0) stash_map_footer = inventory_stash_guard_footer;
    }
    memcpy(guest_stash_background + InventoryPanelHeight * Width, divider, sizeof divider);
    SFRAME() = guest_addr(guest_stash_background);
    guest_stash_composing = 1;

    for (;;) {
        /* .redraw */
        if (!guest_stash_remote) {
            g->eax = (uint32_t)guest_stash_selected * 0x200u + GL(loc_FA958);
            g->edx = 0;
            stash_call(g, GL(loc_47CF4));
        } else {
            stash_draw_remote(g);
        }
        if (guest_stash_composing) {
            /* .animation */
            guest_stash_composing = 0;
            memcpy(guest_stash_footer, guest_stash_background + FooterTop * Width, sizeof guest_stash_footer);
            stash_call(g, GL(loc_47B68));
            stash_stop_sound(g);
            stash_call(g, GL(loc_67F90));
            stash_call(g, GL(loc_67BF0));
            stash_call(g, GL(loc_46BF4));
            stash_call(g, GL(loc_673AC));
        }
        g->eax = G8(GL(loc_222B50));
        stash_call(g, GL(loc_67478));

        int result;
        for (;;) {
            /* .input */
            int x = 0, y = 0, whole = 0, keyboard = 0;
            g->eax = 0;
            stash_call(g, GL(loc_678E8));
            /* .wheel: one row per notch while the pointer is over the list */
            HostListScreenSeen();
            int notch = HostListWheelTake();
            if (notch && !guest_stash_remote && over_list()) {
                HostStashControl(notch > 0 ? 12 : 13, (int)G32(GL(loc_93EA4)));
                result = -1;
                break;
            }
            stash_call(g, GL(loc_5616C));
            if (g->eax) {
                KeyTranslateGuest(KeysStash);
                stash_call(g, GL(loc_560F4));
                uint8_t key = (uint8_t)g->eax;
                if (!key) {
                    stash_call(g, GL(loc_560F4));
                    key = (uint8_t)g->eax;
                    if (!guest_stash_remote) {
                        int prior = guest_stash_selected;
                        if (key == 0x4b || key == 0x4d) switch_merc(key == 0x4b ? -1 : 1);
                        else if (key >= 0x3b && key < 0x3b + Mercs && deployed(key - 0x3b))
                            guest_stash_selected = key - 0x3b;
                        if (guest_stash_selected != prior) {
                            stash_call(g, GL(loc_5C880));
                            result = -1;
                            break;
                        }
                    }
                } else if (key == 27 || key == 13) keyboard = 1;
                else {
                    key |= 0x20;
                    g->eax = (g->eax & 0xffffff00u) | key;
                    if (key == 'i') keyboard = 1;
                }
            }
            if (!keyboard) {
                /* .mouse */
                if (!(G8(GL(loc_229CF4)) & 1)) {
                    /* .inspect */
                    if (guest_stash_remote || !(G8(GL(loc_229CF4)) & 2)) continue;
                    int ground;
                    const unsigned char *item = HostStashInspect((int)G32(GL(loc_229D00)), (int)G32(GL(loc_229D04)), &ground);
                    if (!item) {
                        stash_call(g, GL(loc_67C68));
                        continue;
                    }
                    stash_call(g, GL(loc_5C880));             /* the click the preparation screen plays */
                    uint32_t args[3];
                    g->esi = SG(item);
                    g->eax = item[0];
                    g->edx = g->eax;
                    g->ebp = (uint32_t)guest_stash_selected << 9;
                    g->eax = G8(g->ebp + GL(loc_FA958) + 0x179);
                    args[2] = 1;
                    if (ground && G32(GL(loc_93EA4))) {
                        args[1] = 0;
                        args[0] = 0;
                        g->ebx = 0x63;
                        g->ecx = 0x14;
                    } else {
                        args[1] = 1;
                        args[0] = 1;
                        g->ebx = (uint32_t)(int32_t)(int8_t)item[1];
                        g->ecx = (uint32_t)(int32_t)(int8_t)item[2];
                    }
                    if (item[0] == MoneyItem) {
                        args[1] = 1;
                        args[0] = 1;
                        HookRegs cash = *g;
                        cash.eax = g->esi;
                        stash_call(&cash, GL(loc_25B84));
                        g->ecx = cash.eax;
                    }
                    stash_call_args(g, GL(loc_25D20), 3, args);
                    stash_call(g, GL(loc_67C68));
                    result = -1;
                    break;
                }
                g->eax = 7;                                   /* guard map OK */
                g->edx = 1;
                stash_call(g, GL(loc_67CD8));
                if (g->eax & 0xffu) keyboard = 1;
                else if (guest_stash_remote) {
                    /* .remote_page */
                    g->eax = (uint32_t)HostStashRemotePage((int)G32(GL(loc_229D00)), (int)G32(GL(loc_229D04)));
                    uint32_t page = g->eax;
                    stash_call(g, GL(loc_67C54));
                    g->eax = page;
                    if (!page) continue;
                    stash_call(g, GL(loc_5C880));
                    result = -1;
                    break;
                } else {
                    for (g->esi = 10; g->esi < 15; ++g->esi) {
                        g->eax = g->esi;
                        g->edx = 1;
                        stash_call(g, GL(loc_67CD8));
                        if (g->eax & 0xffu) break;
                    }
                    if (g->esi < 15) {
                        /* .control_clicked */
                        HostStashControl((int)g->esi, (int)G32(GL(loc_93EA4)));
                        result = -1;
                        break;
                    }
                    x = (int)G32(GL(loc_229D00));
                    y = (int)G32(GL(loc_229D04));
                    whole = G16(GL(loc_22A46C)) & 3;
                }
            }
            if (keyboard) {
                /* .keyboard_close */
                if (guest_stash_remote) { result = 2; break; }
                x = -1;
                y = -1;
                whole = 0;
            }
            /* .click */
            g->eax = (uint32_t)stash_click(x, y, whole);
            uint32_t click = g->eax;
            stash_call(g, GL(loc_67C54));
            g->eax = click;
            if (!click) continue;
            result = (int)click;
            break;
        }
        if (result == 2) break;
        if (result == 3 || result == 4 || result == 5) {
            g->eax = result == 3 ? GL(loc_97887) : result == 4 ? SG(HostText("STR_JAP_STASH_STASH_NO_GROUND_SPACE", "There is no room to drop the item nearby.")) : SG(HostText("STR_JAP_STASH_STASH_EMPTY_POCKETS", "Empty the vest pockets first."));
            stash_call(g, GL(loc_27D24));
        } else if (result > 0) {
            stash_call(g, GL(loc_5C880));
        }
    }

    /* .close */
    memcpy(guest_stash_footer, guest_stash_background + FooterTop * Width, sizeof guest_stash_footer);
    g->eax = 0xc9;
    stash_call(g, GL(loc_67478));
    SFRAME() = guest_addr(guest_stash_saved);
    stash_call(g, guest_addr(guest_stash_close_rotation));
    stash_stop_sound(g);
    stash_call(g, GL(loc_67BF0));
    SFRAME() = guest_addr(guest_stash_background);
    stash_flip_back(g);
    /* The final flip frame is already visible. The hold below should be silent. */
    stash_stop_sound(g);
    g->edx = GL(loc_22A3FC);
    g->ebx = 1;
    for (;;) {
        g->eax = g->edx;
        stash_call(g, GL(loc_47040));
        if ((int32_t)g->eax >= 0x3c) break;
        g->eax = g->ebx;
        stash_call(g, GL(loc_678E8));
    }
    stash_map_footer = guest_stash_saved + FooterTop * Width;

    /* .restore_map */
    stash_call(g, GL(loc_67BF0));
    guest_stash_active = 0;
    guest_stash_remote = 0;
    memcpy(guest_ptr(GL(loc_949F2)), saved_slots, sizeof saved_slots);
    G32(GL(loc_229D18)) = saved_229D18;
    SFRAME() = saved_picture;
    memcpy(guest_ptr(G32(GL(loc_95678))), guest_stash_saved, sizeof guest_stash_saved);
    g->eax = 0;
    stash_call(g, GL(loc_67478));
    stash_call(g, GL(loc_673AC));
}

/* stash_open: the stash of the current sector. */
static void stash_open_local(HookRegs *g, int preferred, int from_inventory)
{
    HookRegs outer = stash_regs;
    stash_regs = *g;
    unsigned sector = G8(GL(loc_22A039));
    int hostile = sector < 60 && G8(GL(loc_22979D) + sector * 9);
    int begun = HostStashBegin((unsigned char *)guest_ptr(GL(loc_FA958)), (unsigned char *)guest_ptr(GL(loc_100A18)),
                               (unsigned char *)guest_ptr(GL(loc_EB160)), (unsigned char *)guest_ptr(GL(loc_222B50)),
                               (const unsigned char *)guest_ptr(GL(loc_94A72)), preferred, (int)G32(GL(loc_93EA4)), hostile);
    stash_open(g, begun, from_inventory);
    stash_regs = outer;
}

/* The merc inventory may show a different merc from the one selected on the field. */
void HookInventoryStash(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    stash_open_local(&g, G8(r->esi + 0x17a), 1);
}

static void stash_open_read_only(HookRegs *g, int sector)
{
    HookRegs outer = stash_regs;
    stash_regs = *g;
    stash_open(g, HostStashRemoteBegin(sector), 0);
    stash_regs = outer;
}

/* ---- the hooks -------------------------------------------------------------------------------- */

/* The guard map's footer is drawn (after loc_36010): the GEAR button. Registers and flags kept. */
void HookStashPaintGear(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    stash_gear(G32(GL(loc_95678)), 0);
}

/* loc_429EC, every pass of the guard map: a left click on the GEAR button shows it pressed until
 * the release, then opens the stash. eax = 1 when it was clicked (the listing goes on at loc_42F2F). */
void HookStashMapClick(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    g.eax = 0;
    if ((G8(GL(loc_229CF4)) & 1) && (g.eax = (uint32_t)stash_gear(0, 0)) != 0) {
        stash_call(&g, GL(loc_5C8A0));
        g.eax = 1;
        stash_draw_gear(&g);
        if (g.eax) {
            stash_call(&g, GL(loc_6742C));
            do stash_call(&g, GL(loc_6782C)); while (G8(GL(loc_229CF4)) & 1);
            stash_call(&g, GL(loc_67444));
            g.eax = 0;
            stash_draw_gear(&g);
            stash_call(&g, GL(loc_5C900));
            stash_open_local(&g, G8(GL(loc_284F11)), 0);
            g.eax = 1;
        }
    }
    r->eax = g.eax;
}

/* Both island maps read keys through loc_426D0. Before deployment, I opens a read-only
 * stash for the sector under the pointer. The guard map uses the sector under the pointer and
 * lets the squad transfer items in its current sector. M and Escape close the guard map.
 * CF = 1: handled (the listing jumps to loc_42735). */
void HookStashMapKey(HookRegs *r)
{
    HOOK_COUNT();
    uint8_t key = (uint8_t)r->eax;
    hook_set_flag(r, HOOK_CF, 0);
    if (!guest_stash_map_keyboard) {
        if (guest_island_map_visible && (key == 'i' || key == 'I')) {
            int sector = HostStashMapSector(GS32(GL(loc_229D00)), GS32(GL(loc_229D04)), -1);
            if (sector >= 0 && !G8(GL(loc_222B50))) {
                HookRegs g = *r;
                stash_open_read_only(&g, sector);
                hook_set_flag(r, HOOK_CF, 1);
            }
        }
        return;
    }
    if (key == 27 || key == 'm' || key == 'M') {
        r->eax = (r->eax & 0xffffff00u) | 13;
        return;
    }
    if (key != 'i' && key != 'I') return;
    HookRegs g = *r;
    g.eax = (uint32_t)HostStashMapSector((int)G32(GL(loc_229D00)), (int)G32(GL(loc_229D04)), G8(GL(loc_22A039)));
    if ((uint8_t)g.eax == G8(GL(loc_22A039))) {
        stash_open_local(&g, G8(GL(loc_284F11)), 0);
    } else if (!G8(GL(loc_222B50))) {
        stash_open_read_only(&g, (int)g.eax);
    }
    hook_set_flag(r, HOOK_CF, 1);
}

/* loc_51648 while the stash is open (stash_draw_rows): after the native INVMAP background and the
 * merc's equipment, the ground list, the footer and the controls instead of the preparation rows.
 * Registers and flags kept. */
void HookStashDrawRows(HookRegs *r)
{
    HOOK_COUNT();
    HookRegs g = *r;
    HookRegs outer = stash_regs;
    stash_regs = g;
    g.eax = (uint32_t)guest_stash_selected * 0x200u + GL(loc_FA958);
    stash_call(&g, GL(loc_476B8));
    HostStashFooter();
    stash_draw_sector_field(&g);
    g.esi = 7;
    stash_draw_button(&g);
    for (g.esi = 12; g.esi < 14; ++g.esi) stash_draw_button(&g);
    for (g.esi = 0; g.esi < 4; ++g.esi) {
        const unsigned char *row = HostStashRow((int)g.esi);
        if (!row) continue;
        g.edi = SG(row);
        g.ebp = g.esi * 19u + 59u;
        uint32_t well[1] = { g.ebp };
        g.eax = 0x32;
        g.ecx = 29;
        g.edx = SFRAME();
        g.ebx = 320;
        stash_call_args(&g, GL(loc_469F0), 1, well);
        if (G32(GL(loc_93EA4))) {
            uint32_t picture[2] = { g.ebp + 1u, 8 };
            g.eax = guest_items[G8(g.edi) * 12u + 2u];
            g.ebx = 320;
            g.ecx = 30;
            g.edx = SFRAME();
            stash_call_args(&g, GL(loc_46750), 2, picture);
            g.eax = (uint32_t)HostStashRowAmount((int)g.esi);
            uint32_t number[6] = { 15, g.ebp + 7u, 0x27, 0x32, 0, 11 };
            g.edx = 2;
            g.ebx = SFRAME();
            g.ecx = 320;
            stash_call_args(&g, GL(loc_36090), 6, number);
        } else {
            /* .condition */
            uint32_t bar[1] = { g.ebp + 2u };
            g.eax = 0x34;
            g.ecx = 12;
            g.edx = SFRAME();
            g.ebx = 320;
            stash_call_args(&g, GL(loc_469F0), 1, bar);
            g.eax = g.edi;
            g.edx = g.esi + 14u;
            stash_call(&g, GL(loc_51E78));
        }
        HostStashShadeRow((int)g.esi, (const unsigned char *)guest_ptr(G32(GL(loc_93454))));
    }
    uint32_t title[6] = { 158, 1, 0x27, 5, 0, 300 };
    g.eax = SG(HostText("STR_JAP_STASH_STASH_TITLE", "SECTOR STASH"));
    g.edx = SFRAME();
    g.ebx = 320;
    g.ecx = 195;
    stash_call_args(&g, GL(loc_358D0), 6, title);
    stash_regs = outer;
}

/* After the preparation background is decoded (before HookMickyPrepBackground): the panel texture
 * for the footer while the stash is open. Registers and flags kept. */
void HookStashCaptureBackground(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    if (guest_stash_active) HostStashCaptureInventoryBackground();
}

/* stash_opening_footer (the opening animation's loc_36010 while the stash is open): the guard
 * map's footer instead of the finance numbers. The listing returns with ret 4. */
void HookStashOpeningFooter(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    memcpy((unsigned char *)guest_ptr(SFRAME()) + FooterTop * Width, guest_stash_footer, sizeof guest_stash_footer);
}

/* stash_transition_sound (loc_5CB34 of the panel animations while the stash is open): the
 * private copy of the preparation sample eax (4 or 5), its channel kept for stopping it. eax as
 * loc_5CB34 returns it. */
void HookStashTransitionSound(HookRegs *r)
{
    HOOK_COUNT();
    stash_stop_sound(r);
    HookRegs g = *r;
    g.eax = (uint32_t)guest_stash_sound_slots[g.eax - 4u];
    if ((int32_t)g.eax < 0) {
        r->eax = g.eax;
        hook_flags_test(r, g.eax, 32);
        return;
    }
    stash_call(&g, GL(loc_5CB34));
    guest_stash_sound_channel = (int)g.eax;
    hook_take_regs(r, &g);
}

/* Update the separator with the footer so the inventory stays intact until
 * the first flip frame is visible. The same strip covers the entire slide. */
void HookStashPresentDivider(HookRegs *r)
{
    (void)r;
    unsigned offset = InventoryPanelHeight * Width;
    memcpy(guest_ptr(G32(GL(loc_95678)) + offset), guest_stash_background + offset,
           (FooterTop - InventoryPanelHeight) * Width);
}

/* After each flip frame of the panel animation is decoded (stash_flip_frame): ebp = the frame. */
void HookStashFlipFrame(HookRegs *r)
{
    HOOK_COUNT();
    if (guest_stash_active) HostStashFlipFrame((int)r->ebp);
}

/* ---- repair duty goes on to teammates off duty (patch-sector-stash.ps1) ------------------------
 * A merc on REPAIR duty (assignment 5) runs loc_48684: with a Tool Kit in his main hand he gets
 * repair points (loc_4882C) and spends them on his other hand and pockets (slots 1, 7-11): an
 * item the item table marks repairable (byte 7) is unjammed first (units byte negative, 2 points),
 * then every point raises a condition by 1 up to 100, for each piece of a stack (the first piece's
 * condition at +2, the others' at +8 on). After that loop edx = the points left and [esp+0x1c] =
 * the points used (which also wear the Tool Kit). Spend the remaining points on every inventory
 * slot of active teammates off duty (nonzero assignment), in roster and then inventory order.
 * With repairBaseStock enabled, spare points then go to the base pool. Each node represents one
 * physical item and has its own condition, independent of ammunition or stack size. */
enum { RepairMax = 100, RecordUnits = 1, RecordCondition = 2, Assignment = 0x17e,
       MercActive = 0x182 };

static int repairable(int item)
{
    return item && guest_items[item * ItemSize + 7];
}

static void repair_condition(uint32_t at, int *points, int *used)
{
    while (*points > 0 && (int8_t)G8(at) < RepairMax) {
        G8(at) = (uint8_t)(G8(at) + 1);
        --*points;
        ++*used;
    }
}

/* one 12-byte item record, as loc_48684 does it */
static void repair_record(uint32_t record, int *points, int *used)
{
    int item = G8(record);
    if (!repairable(item)) return;
    int8_t count = (int8_t)G8(record + RecordUnits);
    if (count < 0 && *points >= 2) {
        count = (int8_t)-count;
        G8(record + RecordUnits) = (uint8_t)count;
        *points -= 2;
        *used += 2;
    }
    repair_condition(record + RecordCondition, points, used);
    if (guest_items[item * ItemSize + 4] > 1)
        for (int piece = 0; piece < count - 1 && piece < StackCapacity - 1; ++piece)
            repair_condition(record + ExtraConditions + (uint32_t)piece, points, used);
}

void HookRepairStock(HookRegs *r)
{
    HOOK_COUNT();
    int points = (int)r->edx;
    if (points <= 0) return;
    uint32_t used_at = HOOK_ESP(r) + 0x1c;
    int used = (int)G32(used_at), before = points;

    unsigned capacity = HostRosterCapacity();
    for (unsigned slot = 0; slot < capacity && points > 0; ++slot) {
        uint32_t merc = HostRosterRecord(slot);
        if (merc == r->ebp || !G8(merc + MercActive) || !G8(merc + Assignment)) continue;
        for (int place = 0; place < InventorySlots && points > 0; ++place)
            repair_record(merc + (uint32_t)place * ItemSize, &points, &used);
    }
    int after_team = points;
    if (points > 0) {
        const char *setting = HostSettingText("repairBaseStock");
        if (setting && (*setting == 't' || atoi(setting) != 0)) {
            for (uint32_t node = G32(GL(loc_229C78)); node && points > 0; node = G32(node + 3u)) {
                if (repairable(G8(node)))
                    repair_condition(node + RecordCondition, &points, &used);
            }
        }
    }
    if (points == before) return;
    fprintf(stderr, "Repair: merc at %#x, %d points left after his own items: %d on teammates off duty, %d on the base stock\n",
            r->ebp, before, before - after_team, after_team - points);
    r->edx = (uint32_t)points;
    G32(used_at) = (uint32_t)used;
}

/* ---- drinking in the tactical inventory (patch-sector-stash.ps1) ----------------------------
 * With a canteen (65) or the six-pack (79) on the pointer the game makes the merc drink when the
 * click lands on the head of the silhouette, a 48 x 24 box (loc_67C0C(0x6c, 0x3e, 0x9c, 0x56) in
 * the inventory click code, before loc_15960 and the drink). A click on the merc's portrait
 * picture at the top left of the inventory counts as well while a drink is on the pointer.
 * eax = 1 inside. */
void HookDrinkArea(HookRegs *r)
{
    HOOK_COUNT();
    int x = (int)G32(GL(loc_229D00)), y = (int)G32(GL(loc_229D04));
    int item = G8(GL(loc_222B50));
    int head = x >= 0x6c && x <= 0x9c && y >= 0x3e && y <= 0x56;
    int portrait = (item == 65 || item == 79) && x >= 68 && x <= 103 && y >= 27 && y <= 58;
    r->eax = head || portrait ? 1u : 0u;
}
