#ifndef HOST_CAMPAIGN_SCRIPTS_H
#define HOST_CAMPAIGN_SCRIPTS_H

#include <stddef.h>
#include "host-hook.h"

void HostCampaignScriptsLoad(void);
unsigned HostCampaignScriptAsset(const char *path, char *source, size_t source_size);
void HostCampaignScriptRead(unsigned asset, unsigned long offset, unsigned char *data, size_t size);
void HostCampaignScriptsReset(void);
void HostCampaignScriptsSave(HookRegs *r);
int HostCampaignScriptsRestore(HookRegs *r, unsigned size);
extern const unsigned char CampaignScriptSaveMark[8];

#endif
