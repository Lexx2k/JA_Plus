/* The speech portrait's grow and shrink on the tactical map (patch-portrait-grow.ps1,
 * docs\portrait-grow.md).
 *
 * loc_29544 lays out a merc's speech: his small face (28 x 26) grows over his portrait box to the
 * large one (56 x 50) in four steps of 7 x 6 pixels, the text is shown (loc_28034), and the face
 * shrinks back in four steps. Each step is loc_29428: the box background back into a work area,
 * the large face scaled into it (loc_52B7C), its frame (loc_46C44), the work area into the frame,
 * and then loc_67250(30), a busy loop of 30 x [loc_933C8] passes. loc_67294 counts those passes
 * per millisecond once at start, before the game shows any picture.
 *
 * Every jump back and every call of the listing is a timer checkpoint (HostTick). At start the
 * checkpoints are cheap (no window yet), on the tactical map they are not, so in real time one
 * "millisecond" of loc_67250 lasts several: a 30 ms step took 59 to 223 ms, by how fast the
 * calibration happened to run (13,333 to 40,000 passes per ms measured), and the grow 250 to 750
 * ms. The window gets a picture only at a checkpoint every 16.7 ms (host.c), so each step stayed
 * on screen for 3, 4, 8, 10 or 14 frames, unevenly. Details: docs\portrait-grow.md.
 *
 * HookPortraitGrowStep stands in for that wait: it runs timer checkpoints (what the busy loop's
 * jumps were) until StepFrames more pictures went to the window, so each step is shown for exactly
 * StepFrames frames, 33 ms, as the game's 30 ms meant (with a time limit for a window that shows
 * nothing). Grow and shrink take about 125 ms each, whatever the calibration.
 *
 *   JA_PORTRAIT_GROW_FRAMES=<n>  frames per step; 0 = the game's own 30 ms wait, loc_67250 (diagnosis; host-delay.c)
 *   JA_PORTRAIT_GROW_LOG=1       each step with the virtual / real time and the frame count
 *   JA_PORTRAIT_GROW_TEST=<ms>   test aid, see HookPortraitGrowTest
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "host-clock.h"
#include "host-hook.h"
#include "host-platform.h"
#include "host-sys.h"

GUEST_LABEL(loc_67250);   /* the game's calibrated busy wait (eax = milliseconds) */
GUEST_LABEL(loc_299B8);   /* a merc speaks a field line */
GUEST_LABEL(loc_100958);  /* soldier pointers by slot */
GUEST_LABEL(loc_903AC);
GUEST_LABEL(loc_933C8);   /* loops of loc_67250 per millisecond (loc_67294) */
extern uint32_t host_present_count; /* host.c */

enum { StepFrames = 2, OriginalWait = 30 };

static int frames_setting(void)
{
    static int frames = -1;
    if (frames < 0) {
        const char *s = getenv("JA_PORTRAIT_GROW_FRAMES");
        frames = s && *s ? atoi(s) : StepFrames;
        if (frames < 0 || frames > 10) frames = StepFrames;
    }
    return frames;
}

static void log_step(const char *what)
{
    static int log = -1;
    if (log < 0) { const char *s = getenv("JA_PORTRAIT_GROW_LOG"); log = s && *s == '1'; }
    if (!log) return;
    uint64_t real_us = HostOsCounter() * 1000000 / HostOsCounterFrequency();
    fprintf(stderr, "Portrait grow: step %s at %llu us (virtual %llu us), presents %u, loops per ms %u\n", what,
            (unsigned long long)real_us, (unsigned long long)(host_virtual_ns / 1000), host_present_count, G32(GL(loc_933C8)));
}

/* in loc_29428 after the step is in the frame, in place of "mov eax, 0x1e / call loc_67250" */
void HookPortraitGrowStep(HookRegs *r)
{
    HOOK_COUNT();
    int frames = frames_setting();
    log_step("drawn");
    if (frames == 0) {
        host_guest_checkpoint(r);
        r->eax = OriginalWait;
        host_guest_call(r, GL(loc_67250), 0, NULL);
    } else {
        uint32_t start = host_present_count, began = host_ticks_ms();
        uint32_t limit = (uint32_t)frames * 17u + 50u;
        while (host_present_count - start < (uint32_t)frames && host_ticks_ms() - began < limit)
            host_guest_checkpoint(r);
    }
    log_step("waited");
}

/* Test aid: JA_PORTRAIT_GROW_TEST=<ms>[,<ms>...] makes the merc in slot 0 speak a field line
 * (loc_299B8, line kind 0) once each, that many milliseconds of the host clock (virtual in the
 * regression runs) after the tactical map first took input (loc_13490). */
void HookPortraitGrowTest(HookRegs *r)
{
    HOOK_COUNT();
    static int state = -1;
    static uint32_t times[8];
    static int count, next;
    static uint32_t first;
    if (state < 0) {
        const char *s = getenv("JA_PORTRAIT_GROW_TEST");
        state = s && *s ? 1 : 0;
        while (state && *s && count < 8) {
            times[count++] = (uint32_t)strtoul(s, (char **)&s, 10);
            while (*s == ',' || *s == ' ') ++s;
        }
    }
    if (!state || next >= count) return;
    if (state == 1) { first = host_ticks_ms(); state = 2; }
    if (host_ticks_ms() - first < times[next]) return;
    ++next;
    uint32_t soldier = G32(GL(loc_100958));
    if (!soldier) return;
    HookRegs g = *r;
    uint32_t args[1] = { 1 };
    g.eax = soldier;
    g.edx = 0;
    g.ebx = 0;
    g.ecx = GL(loc_903AC);
    if (getenv("JA_PORTRAIT_GROW_LOG")) fprintf(stderr, "Portrait grow test: speech at %u ms\n", host_ticks_ms());
    host_guest_call(&g, GL(loc_299B8), 1, args);
}
