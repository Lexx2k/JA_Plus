#ifndef HOST_KEYBINDINGS_H
#define HOST_KEYBINDINGS_H
#include <stddef.h>
#include <limits.h>

enum { KeyNum9 = 0xc9, KeyNum3 = 0xd1 }; /* physical keypad IDs, distinct from PgUp and PgDn */
enum { KeyBindingSlots = 2 };
enum KeyContext { KeysField, KeysInventory, KeysPrep, KeysStash, KeysGuard, KeysAim,
    KeysOffice, KeysOptions, KeysSlots, KeysPrompt, KeysMessage, KeysWizard, KeysWizardConfirm,
    KeysMenu, KeysTraversal, KeysIntro, KeysSlotPrompt, KeysAmount, KeysGlobal, KeysDeveloper, KeysDeployment, KeysCampaigns, KeysSlotLists, KeysMenuFlip, KeysSectorMaps, KeysMenuRows, KeysCloseMenu, KeysFieldInventory, KeysMenuPages, KeysVersion, KeysQuickSave, KeysReplay, KeysAnswer, KeysDecline, KeysActivate, KeysMercSlots };
int KeyActionCount(void);
enum { KeyOverviewSpacer = INT_MIN };
/* Each section starts with a spacer and a negative heading ID. The last entry is Restore All. */
const int *KeyOverviewRows(int *count);
const char *KeyOverviewTitle(int heading);
const char *KeyActionLabel(int action);
const char *KeyActionHelp(int action);
const char *KeyActionContext(int action);
int KeyCount(int action);
int KeyAt(int action, int index);
int KeyChord(unsigned scan, unsigned mods);
void KeyBindingLabel(int action, int index, char *out, size_t size);
void KeyLabel(int chord, char *out, size_t size);
int KeyReserved(int action, int chord);
int KeyConflict(int action, int chord);
int KeyChange(int action, int index, int chord);
int KeyResetAll(void);
int KeyRestoreAction(int action);
int KeyConflictCount(int action, int chord);
int KeyOpensSaveSlot(unsigned scan,unsigned mods);
int KeyScreenshot(unsigned scan, unsigned mods);
int KeyUsesSystemChord(unsigned scan, unsigned mods);
int HostControlsCapturing(void);
/* Return zero when an old shortcut has been removed. */
int KeyTranslate(enum KeyContext context, unsigned *scan, unsigned *character, unsigned *mods);
void KeyTranslateGuest(enum KeyContext ctx);
int HostLayoutChord(unsigned ascii);
void HostLayoutKeyName(unsigned scan, char *out, size_t size);
#endif
