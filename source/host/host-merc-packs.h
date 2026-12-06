#ifndef HOST_MERC_PACKS_H
#define HOST_MERC_PACKS_H

#include "host-hook.h"
#include <stddef.h>

void HostMercPacksReset(int keep_team);
void HostMercPacksClear(void);
void HostMercPacksSave(HookRegs *r);
int HostMercPacksLoad(HookRegs *r, unsigned length);
int HostMercPackBound(unsigned id);
int HostMercPackInstalled(unsigned id);
const char *HostMercPackShippedFolder(unsigned id);
const char *HostMercPackFolder(unsigned id);
int HostMercPackTeamMember(unsigned id);
const char *HostMercPackVoiceFolder(unsigned bank);
unsigned HostMercPackVoice(unsigned id);
int HostMercPackAsset(const char *path);
void HostMercPackRead(int asset, unsigned long offset, unsigned char *data, size_t length);

enum { MercPackVoiceFirst = 256, MercPackVoiceEnd = MercPackVoiceFirst + 256 };
#define MercPackSaveMark "JAMERCS\x01"

#endif
