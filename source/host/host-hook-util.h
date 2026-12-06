/* Small helpers for hooks (source\host\host-hook.h): what the listing's own instructions did to
 * flags and registers, for the sites where a later instruction still reads them. */
#ifndef HOST_HOOK_UTIL_H
#define HOST_HOOK_UTIL_H
#include "host-hook.h"

/* The registers and flags a game routine returned with (host_guest_call, in g) become the hook's,
 * as when the listing called the routine itself. The hook's esp_ stays. */
static inline void hook_take_regs(HookRegs *r, const HookRegs *g)
{
    r->edi = g->edi; r->esi = g->esi; r->ebp = g->ebp;
    r->ebx = g->ebx; r->edx = g->edx; r->ecx = g->ecx; r->eax = g->eax;
    r->eflags = g->eflags;
}

/* The flags "cmp a, b" leaves, for operands of 8, 16 or 32 bits (a and b are already of that width). */
static inline void hook_flags_cmp(HookRegs *r, uint32_t a, uint32_t b, unsigned bits)
{
    uint32_t mask = bits >= 32 ? 0xffffffffu : (1u << bits) - 1u;
    uint32_t sign = 1u << (bits - 1u);
    uint32_t result = (a - b) & mask;
    uint32_t low = result & 0xffu;
    int parity = 1;
    for (; low; low &= low - 1u) parity = !parity;
    hook_set_flag(r, HOOK_CF, (a & mask) < (b & mask));
    hook_set_flag(r, HOOK_ZF, result == 0);
    hook_set_flag(r, HOOK_SF, (result & sign) != 0);
    hook_set_flag(r, HOOK_OF, (((a ^ b) & (a ^ result)) & sign) != 0);
    hook_set_flag(r, HOOK_PF, parity);
    hook_set_flag(r, HOOK_AF, ((a ^ b ^ result) & 0x10u) != 0);
}
#endif
