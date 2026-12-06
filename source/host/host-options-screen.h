#ifndef HOST_OPTIONS_SCREEN_H
#define HOST_OPTIONS_SCREEN_H

#include "host-hook.h"

/* Groups and manual saves are supplied newest first. The caller frees each list. */
typedef struct HostSlotGroup {
    unsigned campaign, latest, count;      /* latest save's in-game day */
    unsigned year, month, date, hour, minute;  /* campaign creation date */
    unsigned revision;                        /* latest slot sequence */
} HostSlotGroup;

enum { HostSaveNameCapacity = 32 };

typedef struct HostSlotRow {
    unsigned slot, quicksave;
    int usable, filled, office;
    unsigned day, sector, has_time, date, month, hour, minute;
    unsigned revision;
    char name[HostSaveNameCapacity];
} HostSlotRow;

int HostSaveGroups(HostSlotGroup **out);
int HostSaveGroupInfo(unsigned campaign, HostSlotGroup *out);
int HostSaveRows(unsigned campaign, int save, HostSlotRow **out);
/* Guard against changes since the confirmation was shown. A zero slot selects the whole group. */
int HostSaveDelete(unsigned campaign, unsigned slot, unsigned revision, unsigned count);

/* Returns 1 with the chosen campaign and slot, 0 to cancel, -1 if unavailable. */
int HostSlotScreenRun(const HookRegs *r, int save, unsigned current, unsigned *campaign, unsigned *slot,
                      char name[HostSaveNameCapacity]);
/* eax = 1 for Save, 0 for Load. Returns 1 when the picker exits without a selection. */
int HostSavesTacticalPicker(const HookRegs *r);

#endif
