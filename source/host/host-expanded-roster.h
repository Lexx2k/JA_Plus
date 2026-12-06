#ifndef HOST_EXPANDED_ROSTER_H
#define HOST_EXPANDED_ROSTER_H

#include "host-hook.h"

enum { RosterFieldSlots = 8, RosterReserveSlots = 8, RosterFirstReserve = 48,
       RosterTotalSlots = RosterFieldSlots + RosterReserveSlots,
       RosterRecordBytes = 0x200, RosterSkillBytes = 18 };

uint32_t HostRosterRecord(unsigned index);
unsigned HostRosterActorSlot(unsigned index);
unsigned HostRosterCapacity(void);
unsigned HostRosterCount(void);
int HostRosterExpanded(void);
int HostRosterHasReserves(void);
int HostRosterCanJoinDuty(uint32_t merc);
void HostRosterEnsureFaces(HookRegs *r);
void HostDetailedPortraitSwapCaches(unsigned field, unsigned reserve);

extern unsigned char guest_roster_skill[RosterReserveSlots][RosterSkillBytes];
extern const unsigned char RosterReserveSaveMark[8];
void HostRosterReserveReset(void);
void HostRosterReserveSave(HookRegs *r);
int HostRosterReserveLoad(HookRegs *r, uint32_t length);

#endif
