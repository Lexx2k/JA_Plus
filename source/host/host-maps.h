#ifndef HOST_MAPS_H
#define HOST_MAPS_H

#include <stddef.h>

typedef unsigned int HostMapAsset;
enum { HostMapAssetNone, HostMapAssetTerrain, HostMapAssetCampaign, HostMapAssetEnemies };

void HostMapsLoad(void);
void HostMapResetPatrols(void);
enum { HostPatrolSaveBytes = 13 };
size_t HostMapSavePatrols(unsigned char data[HostPatrolSaveBytes]);
size_t HostMapLoadPatrols(const unsigned char *data, size_t size);
enum { HostTrapSaveBytes = 4 + 59 * 7 };
size_t HostMapSaveTraps(unsigned char data[HostTrapSaveBytes]);
size_t HostMapLoadTraps(const unsigned char *data, size_t size);
int HostMapTrapActive(unsigned int tile, unsigned int item);
HostMapAsset HostMapsIdentify(const char *dos_path);
void HostMapsApplyRead(HostMapAsset asset, unsigned long offset, unsigned char *buffer, size_t length);

#endif
