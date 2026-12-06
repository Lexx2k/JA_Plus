/* Hook coverage counts (host-hook.h). */
#include <stdio.h>
#include <stdlib.h>
#include "host-hook.h"
#include "host-clock.h"

static HookCounter *counters;

#ifndef JA_LLASM
/* startup.asm: SR_CheckTimer, which keeps every register and flag; called like a game routine. */
extern unsigned char host_timer_checkpoint[];
void host_guest_checkpoint(HookRegs *r)
{
    host_guest_call(r, guest_addr(host_timer_checkpoint), 0, NULL);
}
#endif

/* JA_HOOK_TRACE=<file>: every hook call with the virtual time (host-clock.h: timer checkpoints and retrace reads) (the
 * first two million), for finding where two builds' runs part (llasm against x86). */
static FILE *trace;
static int trace_state;
static unsigned long trace_lines;

static void trace_open(void)
{
    if (trace_state == 0) {
        const char *path = getenv("JA_HOOK_TRACE");
        trace = path ? fopen(path, "w") : NULL;
        trace_state = trace ? 1 : 2;
    }
}

/* host.c: interrupts in the same trace */
void host_hook_trace_interrupt(unsigned int number, uint32_t eax)
{
    trace_open();
    if (trace_state == 1 && trace_lines++ < 2000000) fprintf(trace, "int%02X/%04X %llu\n", number, eax & 0xffff, (unsigned long long)host_virtual_ns);
}

void host_hook_count(HookCounter *counter)
{
    trace_open();
    if (trace_state == 1 && trace_lines++ < 2000000) fprintf(trace, "%s %llu\n", counter->name, (unsigned long long)host_virtual_ns);
    if (!counter->calls++) {
        counter->next = counters;
        counters = counter;
    }
}

void HostHookReport(void)
{
    if (!getenv("JA_HOOK_LOG")) return;
    for (const HookCounter *c = counters; c; c = c->next) fprintf(stderr, "Hook %s: %lu calls\n", c->name, c->calls);
}