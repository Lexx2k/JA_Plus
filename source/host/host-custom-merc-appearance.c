/* Portrait choices and voice choices for the campaign's custom mercenary. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-custom-merc.h"
#include "host-hook.h"
#include "host-sys.h"

enum { FIRST_ADDED = 67, LAST_DONOR = 75, PROFILE_BYTES = 90,
       PREVIEW_RATE = 22050 };

extern unsigned char guest_profiles[], guest_main_dir[];
extern unsigned char guest_voice_lines[][8], guest_voice_own[];
unsigned char guest_custom_battle_muted;
const unsigned char *HostModsArchiveEntry(const unsigned char *archive, size_t archive_size, const char *name, size_t *size);
void HostPreviewPcm(const unsigned char *bytes, unsigned int length, unsigned int rate);

static int selected_portrait = -1, selected_voice = -1;
static char portrait_entry[4];

static int is_donor(int id)
{
    return (id >= 0 && id < 60) || (id >= FIRST_ADDED && id <= LAST_DONOR);
}

/* This list is only for new hires. Saved campaigns may still have a roster portrait. */
static int portrait_choices(int gender, unsigned char *ids)
{
    int count = 0;
    for (int id = CustomPortraitFirst; id < CustomPortraitEnd; ++id)
        if (HostIsFemaleCustomPortrait(id) == (gender == 1) && HostModsHasCustomPortrait(id))
            ids[count++] = (unsigned char)id;
    return count;
}

enum { MaxPortraitChoices = CustomPortraitEnd - CustomPortraitFirst };

int HostCustomMercPortraitStep(int gender, int current_id, int direction)
{
    unsigned char ids[MaxPortraitChoices];
    int count = portrait_choices(gender, ids);
    for (int i = 0; i < count; ++i)
        if (ids[i] == current_id) return ids[(i + count + (direction < 0 ? -1 : 1)) % count];
    return count ? ids[0] : -1;
}

int HostCustomMercPortraitNumber(int gender, int id)
{
    unsigned char ids[MaxPortraitChoices];
    int count = portrait_choices(gender, ids);
    for (int i = 0; i < count; ++i)
        if (ids[i] == id) return i + 1;
    return 0;
}

int HostCustomMercBodyPicture(int gender, int health)
{
    if (gender == 1) return health >= 75 ? 6 : 4;
    if (health >= 78) return 8;
    return health >= 60 ? 7 : 5;
}

uint32_t HostCustomMercMapColour(int id)
{
    /* Sample hair pixel 2 through JAGGED.DAT's six hair remaps and TILE4.PAL.
     * Remaps 7 and 8 reuse hair colours and also recolour the body. */
    static const uint32_t swatches[] = {
        0x5d4828, 0x915024, 0xface59, 0xea6100, 0xdecaaa, 0xff9550
    };
    _Static_assert(sizeof swatches / sizeof swatches[0] == CustomMercHairColourCount,
                   "The picker must have one swatch per hair colour");
    return id >= 1 && id <= CustomMercHairColourCount ? swatches[id - 1] : swatches[1];
}

static unsigned int borrowed_voice(unsigned int donor)
{
    if (donor < FIRST_ADDED) return donor;
    unsigned int fallback = guest_profiles[donor * PROFILE_BYTES + 78];
    return fallback < 60u ? fallback : 0;
}

/* PLAY and the selector arrows audition the sector-clear line. */
void HostCustomMercPreviewVoice(int voice_id)
{
    HostPreviewPcm(NULL, 0, PREVIEW_RATE);
    if (!HostIsCustomVoice(voice_id)) return;
    char root[HOST_MAX_PATH], path[HOST_MAX_PATH], name[16];
    size_t length = host_getenv("JA_ASSET_CACHE", root, sizeof root);
    if (!length || length >= sizeof root) return;
    size_t archive_size = 0, size = 0;
    unsigned char *archive = NULL;
    if (host_snprintf(path, sizeof path, "%s" HOST_SEP "DAY" HOST_SEP "%d", root, voice_id) < 0 ||
        host_read_file(path, 32u << 20, &archive, &archive_size) != 1) return;
    host_snprintf(name, sizeof name, "%dDAY22.8", voice_id);
    const unsigned char *entry = HostModsArchiveEntry(archive, archive_size, name, &size);
    if (entry && size) HostPreviewPcm(entry, (unsigned int)size, PREVIEW_RATE);
    free(archive);
}

void HostCustomMercSetAppearance(int portrait_id, int voice_id)
{
    selected_voice = voice_id;
    guest_custom_battle_muted = voice_id >= 0 &&
        (!HostIsCustomVoice(voice_id) || !(guest_voice_own[voice_id] & 0x10));
    selected_portrait = portrait_id;
    if (HostModsHasCustomPortrait(portrait_id)) HostModsSelectCustomFace(portrait_id);
    else if (!is_donor(portrait_id)) selected_portrait = is_donor(selected_voice) ? selected_voice : -1;
    if (selected_portrait >= 0)
        host_snprintf(portrait_entry, sizeof portrait_entry, "%d", selected_portrait);
}

unsigned int HostCustomMercPortraitAlias(unsigned int merc)
{
    return merc == CustomMercId && selected_portrait >= 0 ? (unsigned int)selected_portrait : merc;
}

unsigned int HostCustomMercVoiceAlias(unsigned int merc)
{
    return merc == CustomMercId && selected_voice >= 0 ? (unsigned int)selected_voice : merc;
}

/* Main archive image loader. The other callers use named artwork or other archives. */
void HookCustomMercPortraitEntry(HookRegs *r)
{
    if (selected_portrait < 0 || r->edx != guest_addr(guest_main_dir)) return;
    const char *name = guest_ptr(r->ebx);
    if (name && name[0] == '9' && name[1] == '8' && name[2] == '\0') {
        HOOK_COUNT();
        r->ebx = guest_addr(portrait_entry);
    }
}

void HookCustomMercSmallPortrait(HookRegs *r)
{
    if (r->esi != CustomMercId || selected_portrait < 0) return;
    HOOK_COUNT();
    if (!HostIsCustomPortrait(selected_portrait)) r->esi = (unsigned)selected_portrait;
}

void HookCustomMercFaceByte(HookRegs *r)
{
    unsigned int donor = HostCustomMercPortraitAlias(r->esi);
    if (donor == r->esi) return;
    if (HostIsCustomPortrait(donor)) {
        /* JAGGED.DAT supplies the tactical blink's row. Each 28x29 custom
           sheet has two 28x2 eyelid strips below its 28x25 portrait.
           Stock entries 0 and 5 supply rows 10 and 9 respectively. */
        switch (donor) {
        case 200: case 201: case 206: case 209: case 212:
        case 213: case 214: case 216: case 217: r->esi = 0; break;
        default: r->esi = 5; break;
        }
        return;
    }
    r->esi = borrowed_voice(donor);
}

/* Called only for the active custom merc. CF indicates a recorded field line. */
void HookCustomMercVoiceLine(HookRegs *r)
{
    HOOK_COUNT();
    int own = HostIsCustomVoice(selected_voice) && r->esi == 1 && r->ebx < 33 &&
        (guest_voice_lines[selected_voice * 3 + 1][r->ebx >> 3] & (1u << (r->ebx & 7)));
    if (own) {
        r->edx = selected_voice * 33;
        HOOK_STACK(r, 5) = selected_voice;
    }
    hook_set_flag(r, HOOK_CF, own);
}
