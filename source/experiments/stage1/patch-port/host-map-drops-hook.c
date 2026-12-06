/* Stage 1 example: the C side of patch-map-drops.llasm.ps1 for an llasm build. llasm.js passes the
   CPU-independent arguments directly; "soldier" arrives as a host pointer (llasm converts the 32-bit
   guest address, adding the pointer offset in a -ptrofs build). The real logic is HostMapEnemyDropsImpl
   in src\host\host-maps.c, which takes the same three values. */
#include <stdint.h>
#include <stdio.h>

void HostMapEnemyDrops(uint32_t sector, void *soldier, uint32_t quest_item)
{
    const unsigned char *s = soldier;
    fprintf(stderr, "map_enemy_drops: sector %u soldier %p (actor %u) quest item %u\n",
            sector, soldier, s[0x17a], quest_item);
    /* HostMapEnemyDropsImpl(sector, soldier, quest_item); */
}
