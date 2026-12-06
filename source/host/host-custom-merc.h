#ifndef HOST_CUSTOM_MERC_H
#define HOST_CUSTOM_MERC_H
#include <stdint.h>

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
/* Portrait-only IDs persisted in the existing one-byte campaign field. */
enum { CustomPortraitFirst = 200, CustomPortraitEnd = 222 };
static inline int HostIsCustomPortrait(unsigned id)
{
    return id >= CustomPortraitFirst && id < CustomPortraitEnd;
}
/* New choices are appended so the portrait numbers in existing saves stay valid. */
static inline int HostIsFemaleCustomPortrait(unsigned id)
{
    return (id >= 208 && id <= 215) || (id >= 219 && id <= 221);
}
enum { MercHealth, MercAgility, MercDexterity, MercWisdom, MercMarksmanship, MercMedical,
       MercExplosives, MercMechanical, MercStatCount };
typedef struct CustomMercDraft {
    char name[30], nickname[10];
    unsigned char gender, stats[MercStatCount], quirk, portrait, voice, map_colour, body_picture;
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
