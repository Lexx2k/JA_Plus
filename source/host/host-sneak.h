#ifndef HOST_SNEAK_H
#define HOST_SNEAK_H
#include <stddef.h>
#include <stdint.h>
enum { SneakSaveBytes = 13 }; /* SNK1, eight profile IDs plus one, Shift-order mask */
size_t HostSneakSave(unsigned char *out);
void HostSneakLoad(const unsigned char *data, size_t size);
void HostSneakTick(void);
int HostSneakIndicator(uint32_t merc);
int HostGroupMember(uint32_t slot);
uint32_t HostGroupSelectedSoldier(unsigned slot);
int HostGroupSneakFollower(unsigned slot, uint16_t destination);
#endif
