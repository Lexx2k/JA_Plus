#include "host-text.h"
#include "host-custom-merc.h"
#include "host-campaign-save.h"
#include "host-hook.h"
#include "host-mods-fields.h"
#include <string.h>

extern unsigned char guest_profiles[];
void HostCustomMercSetAppearance(int portrait_id, int voice_id);

GUEST_LABEL(loc_229FC4);
GUEST_LABEL(loc_229FA4);
GUEST_LABEL(loc_22A03D);
GUEST_LABEL(loc_FA958);
GUEST_LABEL(loc_21B74);
GUEST_LABEL(loc_51178);
GUEST_LABEL(loc_22A02C);
GUEST_LABEL(loc_1FEB0);
GUEST_LABEL(loc_286C4);
GUEST_LABEL(loc_275E4);
GUEST_LABEL(loc_27D24);
GUEST_LABEL(loc_94452);

enum { ProfileSize = 90, SoldierSize = 512 };
/* Explicit values keep the appended save record independent of compiler struct layout. */
enum { Available = 0, LegacyDeclined = 1, Created = 2, AlreadyHired = 3 };
static unsigned char offer, gender;
static int portrait;
static char voice_key[CustomVoiceKeySize], portrait_key[CustomPortraitKeySize];
static unsigned char previous_profile[ProfileSize];
unsigned char guest_custom_merc_active;

static unsigned char *profile(void) { return guest_profiles + CustomMercId * ProfileSize; }

static void reset(unsigned char state)
{
    if (guest_custom_merc_active) memcpy(profile(), previous_profile, ProfileSize);
    guest_custom_merc_active = 0;
    offer = state;
    portrait = gender = 0;
    memset(voice_key, 0, sizeof voice_key);
    memset(portrait_key, 0, sizeof portrait_key);
    HostCustomMercSetAppearance(-1, -1);
}

void HookCustomMercNew(HookRegs *r)
{
    HOOK_COUNT();
    (void)r;
    reset(Available);
}

void HookCustomMercLaptop(HookRegs *r)
{
    HOOK_COUNT();
    if (offer != Available) return;
    /* Native checkout increments the campaign's hire count after confirming the order. */
    if (G8(GL(loc_22A03D))) {
        offer = AlreadyHired;
        return;
    }
    for (unsigned i = 0; i < 8; ++i)
        if (G8(GL(loc_FA958) + i * SoldierSize + 0x182)) return;
    HookRegs dialog = *r;
    if (GS32(GL(loc_229FC4)) < CustomMercFee) {
        dialog.eax = guest_addr(HostText("STR_JAP_CAMPAIGN_A_CUSTOM_MERCENARY_COSTS_3_600", "A custom mercenary costs $3,600."));
        host_guest_call(&dialog, GL(loc_27D24), 0, NULL);
        return;
    }
    /* Keep the laptop prompt and restore its background. Neither answer runs an exit sequence. */
    const uint32_t dialog_args[] = { 1, 1, 0 };
    dialog.eax = guest_addr(HostText("STR_JAP_CAMPAIGN_CREATE_A_CUSTOM_MERCENARY_FOR_A_ONE_TIME_FEE_OF_3_600", "Create a custom mercenary for a one-time fee of $3,600?"));
    dialog.edx = GL(loc_94452);
    dialog.ebx = 0;
    dialog.ecx = 0;
    host_guest_call(&dialog, GL(loc_275E4), 3, dialog_args);
    if (!dialog.eax) return;

    CustomMercDraft d = {0};
    if (!HostCustomMercCreate(&d)) return;
    if (GS32(GL(loc_229FC4)) < CustomMercFee || !d.stats[MercHealth] ||
        !d.name[0] || !d.nickname[0] || HostCustomMercPointsUsed(&d) > CustomMercBudget) return;

    unsigned char *p = profile();
    memcpy(previous_profile, p, ProfileSize);
    /* The template's last ten bytes supply the starting kit to the native hire routine. */
    memset(p, 0, MERC_EQUIPMENT_OFFSET);
    memcpy(p, d.nickname, sizeof d.nickname - 1);
    memcpy(p + 10, d.name, sizeof d.name - 1);
    static const unsigned char offsets[] = {42, 44, 66, 46, 45, 64, 67, 65};
    for (unsigned i = 0; i < MercStatCount; ++i) p[offsets[i]] = d.stats[i];
    p[43] = 100;
    p[47] = d.quirk;
    p[54] = p[55] = p[56] = p[57] = 101;
    p[58] = p[59] = p[60] = p[76] = p[77] = p[79] = 99;
    p[68] = CustomMercStartingClass;
    p[72] = d.map_colour;
    p[73] = d.body_picture;
    p[75] = 100; /* accepted hire (50 is the unconfirmed laptop shopping list) */
    const char *key = HostCustomMercVoiceKey(d.voice);
    memcpy(voice_key, key, strlen(key) + 1);
    p[78] = CustomMercId;
    portrait = d.portrait;
    key = HostCustomPortraitKey(portrait);
    memcpy(portrait_key, key, strlen(key) + 1);
    gender = d.gender;
    guest_custom_merc_active = 1;
    HostCustomMercSetAppearance(portrait, d.voice);

    HookRegs args = *r;
    args.eax = GL(loc_FA958);
    args.edx = guest_addr(p);
    args.ebx = 0;
    args.ecx = CustomMercId;
    host_guest_call(&args, GL(loc_21B74), 0, NULL);
    G8(GL(loc_FA958) + 0x19d) = 0; /* committed immediately, cannot be cancelled at checkout */
    G8(GL(loc_FA958) + 0x1e5) = G8(GL(loc_229FA4)) + 1;
    ++G8(GL(loc_22A03D));
    ++G16(GL(loc_22A02C));
    GS32(GL(loc_229FC4)) -= CustomMercFee;
    offer = Created;
    host_guest_call(&args, GL(loc_51178), 0, NULL);
    args.eax = 0;
    args.edx = CustomMercId;
    host_guest_call(&args, GL(loc_286C4), 0, NULL);
    args.eax = 0;
    host_guest_call(&args, GL(loc_1FEB0), 0, NULL);
}

static const unsigned char mark[8] = {'J','A','C','M','E','R','C',1};
enum { SaveLength = 8 + 4 + ProfileSize };

int HostCustomMercSave(HookRegs *r)
{
    unsigned char bytes[SaveLength] = {0};
    memcpy(bytes, mark, sizeof mark);
    bytes[8] = offer;
    if (portrait >= 0 && portrait < CustomPortraitNamedFirst) bytes[9] = (unsigned char)portrait;
    /* Byte 10 was a numeric voice in version 1. */
    bytes[11] = gender;
    if (offer == Created) {
        memcpy(bytes + 12, profile(), ProfileSize);
        bytes[7] = 3;
    }
    if (!HostCampaignWrite(r, bytes, sizeof bytes)) return 0;
    return offer != Created || (HostCampaignWrite(r, (unsigned char *)voice_key, sizeof voice_key) &&
                               HostCampaignWrite(r, (unsigned char *)portrait_key, sizeof portrait_key));
}

int HostCustomMercLoad(HookRegs *r)
{
    unsigned char bytes[SaveLength];
    reset(Available);
    if (!HostCampaignRead(r, bytes, sizeof bytes) ||
        memcmp(bytes, mark, 7) || (bytes[7] < 1 || bytes[7] > 3) || bytes[8] > AlreadyHired) return 0;
    offer = bytes[8] == LegacyDeclined ? Available : bytes[8];
    if (offer != Created) return 1;
    portrait = bytes[9];
    gender = bytes[11];
    if (bytes[7] >= 2) {
        if (!HostCampaignRead(r, (unsigned char *)voice_key, sizeof voice_key) ||
            !memchr(voice_key, 0, sizeof voice_key))
            memset(voice_key, 0, sizeof voice_key);
    }
    if (bytes[7] >= 3) {
        if (!HostCampaignRead(r, (unsigned char *)portrait_key, sizeof portrait_key) ||
            !memchr(portrait_key, 0, sizeof portrait_key)) {
            reset(Available);
            return 0;
        }
        if (*portrait_key) {
            portrait = HostCustomPortraitFind(portrait_key);
            if (portrait < 0) portrait = HostCustomMercPortraitStep(gender, -1, 1);
        }
    } else {
        const char *key = HostCustomPortraitKey(portrait);
        memcpy(portrait_key, key, strlen(key) + 1);
    }
    memcpy(previous_profile, profile(), ProfileSize);
    memcpy(profile(), bytes + 12, ProfileSize);
    profile()[78] = CustomMercId;
    guest_custom_merc_active = 1;
    HostCustomMercSetAppearance(portrait, HostCustomMercFindVoice(gender, voice_key));
    return 1;
}
