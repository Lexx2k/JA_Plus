/* Flags as an x86 test leaves them, for hooks (host-hook.h) that replace assembly whose last
 * flag-setting instruction is read by the listing after the hook line. The compare is
 * hook_flags_cmp of host-hook-util.h.
 *
 *     hook_flags_test(r, v, 32)      flags of "test v, v" (and, or, xor alike: CF = OF = 0, AF = 0)
 */
#ifndef HOST_HOOK_FLAGS_H
#define HOST_HOOK_FLAGS_H
#include "host-hook-util.h"

static inline void hook_flags_test(HookRegs *r, uint32_t value, unsigned bits)
{
    uint32_t mask = bits >= 32 ? 0xffffffffu : (1u << bits) - 1u;
    uint32_t low = value & 0xffu;
    int parity = 1;
    value &= mask;
    for (; low; low &= low - 1u) parity = !parity;
    hook_set_flag(r, HOOK_CF, 0);
    hook_set_flag(r, HOOK_OF, 0);
    hook_set_flag(r, HOOK_AF, 0);
    hook_set_flag(r, HOOK_ZF, value == 0);
    hook_set_flag(r, HOOK_SF, (value & (1u << (bits - 1u))) != 0);
    hook_set_flag(r, HOOK_PF, parity);
}
#endif
