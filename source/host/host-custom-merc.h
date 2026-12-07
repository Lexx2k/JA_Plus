#ifndef HOST_CUSTOM_MERC_H
#define HOST_CUSTOM_MERC_H
#include <stdint.h>
#include <stddef.h>

enum { CustomMercId = 98, CustomMercFee = 3600, CustomMercBudget = 440, CustomMercStatMax = 85, CustomMercStartingClass = 1 };
/* Independent archive/subtitle rows, outside the playable roster. */
enum { CustomVoiceFirst = 99, CustomVoiceEnd = 255, CustomVoiceNone = 255, CustomVoiceKeySize = 64 };
static inline int HostIsCustomVoice(unsigned id)
{
    return id >= CustomVoiceFirst && id < CustomVoiceEnd;
}
const char *HostCustomMercVoiceKey(unsigned int id);
int HostCustomMercVoiceFolder(unsigned int id, const char *voices, char *out, unsigned int size);
int HostCustomMercFindVoice(int gender, const char *key);
enum { CustomMercHairColourCount = 6 };
/* Preserve the numeric slots in old saves. Discovered names use host-only IDs. */
enum { CustomPortraitFirst = 200, CustomPortraitLegacyEnd = 222,
       CustomPortraitSlate = 255, CustomPortraitNone = 0, CustomPortraitNamedFirst = 256,
       CustomPortraitLegacyCount = CustomPortraitLegacyEnd - CustomPortraitFirst + 1,
       CustomPortraitCount = 128, CustomPortraitKeySize = 64 };
static inline unsigned HostCustomPortraitId(unsigned index)
{
    if (index < CustomPortraitLegacyCount - 1) return CustomPortraitFirst + index;
    if (index == CustomPortraitLegacyCount - 1) return CustomPortraitSlate;
    return CustomPortraitNamedFirst + index - CustomPortraitLegacyCount;
}
static inline unsigned HostCustomPortraitIndex(unsigned id)
{
    if (id >= CustomPortraitFirst && id < CustomPortraitLegacyEnd) return id - CustomPortraitFirst;
    if (id == CustomPortraitSlate) return CustomPortraitLegacyCount - 1;
    return id >= CustomPortraitNamedFirst ? id - CustomPortraitNamedFirst + CustomPortraitLegacyCount : CustomPortraitCount;
}
static inline int HostIsCustomPortrait(unsigned id)
{
    return HostCustomPortraitIndex(id) < CustomPortraitCount;
}
int HostCustomPortraitMatches(unsigned id, int gender);
int HostCustomPortraitPath(char *path, size_t capacity, unsigned id, const char *suffix);
const char *HostCustomPortraitKey(unsigned id);
int HostCustomPortraitFind(const char *key);

enum { MercHealth, MercAgility, MercDexterity, MercWisdom, MercMarksmanship, MercMedical,
       MercExplosives, MercMechanical, MercStatCount };
typedef struct CustomMercDraft {
    char name[30], nickname[10];
    unsigned char gender, stats[MercStatCount], quirk, voice, map_colour, body_picture;
    int portrait;
} CustomMercDraft;

int HostCustomMercCreate(CustomMercDraft *draft);
int HostCustomMercVisible(void);
const uint32_t *HostCustomMercPicture(int width, int height);
void HostCustomMercMouse(unsigned event, int x, int y);
void HostCustomMercKey(unsigned scan, unsigned character, unsigned modifiers);
int HostCustomMercPointsUsed(const CustomMercDraft *draft);

int HostCustomMercVoiceStep(int gender, int current_id, int direction);
int HostCustomMercPortraitStep(int gender, int current_id, int direction);
int HostModsHasCustomPortrait(int id);
void HostModsSelectCustomFace(int id);
int HostCustomMercPortraitNumber(int gender, int roster_id);
const char *HostCustomMercVoiceName(int voice_id);
enum { MercSheetWidth = 148, MercSheetHeight = 69 };
int HostModsPortraitSheet(int id, uint32_t pixels[MercSheetWidth * MercSheetHeight]);
int HostPreviewPcmPlaying(void);
int HostCustomMercBodyPicture(int gender, int health);
uint32_t HostCustomMercMapColour(int id);
void HostCustomMercPreviewVoice(int voice_id);
#endif
