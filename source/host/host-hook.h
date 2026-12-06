/* Hooks: patch logic in C, called from one line in the game's listing.
 *
 * A patch script puts
 *     HOST_HOOK HookName
 * at its anchor in the listing (macro in source\listing\host-hooks.inc) and declares
 * "extern _HookName". The C side is
 *     void HookName(HookRegs *r)
 * It runs on a stack of its own, reads and changes the game's registers and flags through r, and
 * returns; the listing then continues after the hook line with those registers and flags. A
 * decision the listing has to act on comes back in a register or a flag, followed by an ordinary
 * conditional jump after the hook line (for example HOOK_ZF and "jz").
 *
 * The game's memory is reached through the G8/G16/G32 accessors with the game's addresses, and
 * labels of the listing through GUEST_LABEL / GL: the build (source\build\export-guest-labels.ps1)
 * exports every label named in a GUEST_LABEL(...) line of a host C file. In the x86 build a game
 * address is the host address; a 64-bit or llasm build only changes guest_ptr() and the way the
 * labels are exported, not the hooks.
 *
 * This keeps the patches portable: when the listing becomes llasm (stage 3 of
 * docs\portable-source-plan.md), only the HOST_HOOK line and the jumps around it are re-anchored. */
#ifndef HOST_HOOK_H
#define HOST_HOOK_H
#include <stdint.h>

typedef struct HookRegs {
    uint32_t edi, esi, ebp;
    uint32_t esp_;              /* not restored; the game's esp at the hook line is HOOK_ESP(r) */
    uint32_t ebx, edx, ecx, eax;
    uint32_t eflags;
} HookRegs;

enum { HOOK_CF = 0x001, HOOK_PF = 0x004, HOOK_AF = 0x010, HOOK_ZF = 0x040, HOOK_SF = 0x080, HOOK_OF = 0x800 };

/* The game's esp at the HOST_HOOK line (the thunk pushed eflags, a return address, the function). */
#define HOOK_ESP(r) ((r)->esp_ + 12)
/* The i-th 32-bit value on the game's stack at the hook line (0: [esp]). */
#define HOOK_STACK(r, i) G32(HOOK_ESP(r) + 4u * (i))

static inline void hook_set_flag(HookRegs *r, uint32_t flag, int on)
{
    r->eflags = on ? (r->eflags | flag) : (r->eflags & ~flag);
}

/* Calls a routine of the game (its address, e.g. GL(loc_53660)) with the registers in r and count
 * stack arguments (args[0] at [esp], the one the game pushes last); afterwards r holds the registers
 * and flags the routine returned with. Usable from a hook (startup.asm). */
void host_guest_call(HookRegs *r, uint32_t routine, unsigned count, const uint32_t *args);

/* A timer checkpoint (what an ACTION_ line of the listing does: the virtual clock, the game's
 * timer callback and mouse events) with the registers of r, for hooks that stand in for assembly
 * that had one. x86: host-hook.c (SR_CheckTimer through host_guest_call); llasm: host-llasm.c. */
void host_guest_checkpoint(HookRegs *r);

/* ---- the game's memory ----------------------------------------------------------------------- */

static inline void *guest_ptr(uint32_t address) { return (void *)(uintptr_t)address; }
static inline uint32_t guest_addr(const void *pointer) { return (uint32_t)(uintptr_t)pointer; }

#define G8(a)  (*(uint8_t *)guest_ptr(a))
#define G16(a) (*(uint16_t *)guest_ptr(a))
#define G32(a) (*(uint32_t *)guest_ptr(a))
#define GS8(a)  (*(int8_t *)guest_ptr(a))
#define GS16(a) (*(int16_t *)guest_ptr(a))
#define GS32(a) (*(int32_t *)guest_ptr(a))

/* GUEST_LABEL(loc_92DCB); at file scope, then GL(loc_92DCB) is that label's game address. */
#define GUEST_LABEL(name) extern unsigned char gl_##name[]
#define GL(name) guest_addr(gl_##name)

/* ---- coverage ------------------------------------------------------------------------------- */

/* HOOK_COUNT(); as the first line of a hook counts its calls; with JA_HOOK_LOG set the counts of
 * all hooks that ran are written to the log when the game ends (host-hook.c). The regression
 * runs use it to see which converted patches a scenario reaches. */
typedef struct HookCounter {
    const char *name;
    unsigned long calls;
    struct HookCounter *next;
} HookCounter;
void host_hook_count(HookCounter *counter);
void HostHookReport(void);
#define HOOK_COUNT() do { static HookCounter hook_counter_ = { __func__, 0, 0 }; host_hook_count(&hook_counter_); } while (0)
#endif
