#ifndef HOST_CAMPAIGN_SAVE_H
#define HOST_CAMPAIGN_SAVE_H
#include "host-hook.h"

/* Historical MICKY payload: fixed history, 16-bit count, three bytes per stock node,
 * then optional SEL tag, patience, stock and demand. */
enum { CampaignHistoryBytes = 16, CampaignMaxStockNodes = 4000, CampaignSellingBytes = 516 };
unsigned HostMickyEncode(unsigned char *payload);
void HostMickyResetSave(void);
void HostMickyDecode(HookRegs *r, const unsigned char *payload, unsigned count, const unsigned char *selling);
int HostCampaignRead(HookRegs *r, unsigned char *bytes, unsigned size);
int HostCampaignWrite(HookRegs *r, unsigned char *bytes, unsigned size);
#define CampaignLockMark "JALOCKS\x01"
void HostLockDamageReset(void);
void HostLockDamageSave(HookRegs *r);
int HostLockDamageLoad(HookRegs *r, uint32_t length);
#define CampaignVegMark "JAVEGET\x01"
void HostWpnVegReset(void);
void HostWpnVegSave(HookRegs *r);
void HostWpnVegLoad(HookRegs *r, uint32_t length);
#define CampaignRelMark "JARELAT\x01"
void HostRelVoicesReset(void);
void HostRelVoicesSave(HookRegs *r);
int HostRelVoicesLoad(HookRegs *r, uint32_t length);
int HostCustomMercSave(HookRegs *r);
int HostCustomMercLoad(HookRegs *r);
#endif
