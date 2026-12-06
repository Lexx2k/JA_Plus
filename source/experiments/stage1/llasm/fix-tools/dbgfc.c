#include <stdio.h>
#include <stdint.h>
static int reported;
void dbg_fc(uint32_t flags, uint32_t id)
{
    if ((flags & 0xFFFF0000u) && reported < 8) { ++reported; fprintf(stderr, "DBGFC bad eflags %08X after listing line %u\n", flags, id); }
}
