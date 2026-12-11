/* The game's delay routine loc_67250 (patch-delay.ps1, docs\game-delays.md).
 *
 * loc_67250(eax = milliseconds) is a busy loop of ms x [loc_933C8] passes. loc_67294 sets
 * loc_933C8 once at start (from loc_102C3, before any window exists) by timing 2,000,000 passes of
 * the same loop with the DOS clock: passes per millisecond. On DOS the calibration and the waits ran
 * at the same speed. Here every jump back and every call of the listing is a timer checkpoint
 * (SR_CheckTimer -> HostTickImpl), two per pass. At start a checkpoint does almost nothing (no
 * window yet); on the tactical map it polls the timers, the mouse and the input replay and every
 * 16.7 ms presents a picture, so in real time a pass costs several times more: every delay of the
 * game lasted 2 to 7 times its nominal length, and by a factor that changed from start to start
 * (loc_933C8 13,333..40,000 measured; a 30 ms wait took 59 to 223 ms).
 *
 * HookGameDelay replaces the routine's body. It runs timer checkpoints, as the loop's jumps did (the
 * game timer, sound, mouse and pictures keep going during the wait), until the nominal time has
 * passed on the host's clock. On the virtual clock (JA_VIRTUAL_CLOCK, regression runs) the old
 * loop was already exact, because there every checkpoint is the same fixed time at start and on
 * the map: there the hook runs the old loop's count of checkpoints, 2 x ms x [loc_933C8], so those
 * runs stay identical to the builds before.
 *
 * While a delay has more than 2 ms to go, and while a loop of the game does nothing but ask for input
 * (HookInputPoll, patch-idle-poll.ps1), the host gives the processor back for 1 ms at a time. Never
 * on the virtual clock.
 *
 *   JA_IDLE_SLEEP=0    never (diagnosis)
 *   JA_IDLE_STATS=1    the polls and the sleeps of every 2 seconds, by caller
 *   JA_GAME_DELAY=0    the game's calibrated busy loop count on the real clock too (diagnosis)
 *   JA_GAME_DELAY_LOG=1  every delay with its nominal and its real length and the caller
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host-clock.h"
#include "host-hook.h"
#include "host-platform.h"
#include "host-sys.h"

GUEST_LABEL(loc_933C8);   /* passes of loc_67250 per millisecond (loc_67294) */
GUEST_LABEL(loc_67C54);   /* the two waits for a released button ... */
GUEST_LABEL(loc_67CD8);   /* ... and the routine after them */
GUEST_LABEL(loc_67250);   /* for the log: the map's address of it gives the load offset */

static int setting(const char *name, int fallback)
{
    const char *s = getenv(name);
    return s && *s ? atoi(s) : fallback;
}

/* JA_GAME_DELAY_LOG: the lines are kept in memory and written after a pause between delays (or when
 * the buffer is full, or at exit), because writing each line at once (stderr to a file or pipe)
 * took longer than a 1 ms step itself and slowed the animations being measured. */
static char log_buffer[1 << 16];
static size_t log_used;

static void log_flush(void)
{
    if (log_used) fwrite(log_buffer, 1, log_used, stderr);
    log_used = 0;
}

static void log_line(uint64_t began, uint64_t now, uint64_t frequency, const char *format, ...)
{
    static uint64_t last;
    static int registered;
    if (!registered) { atexit(log_flush); registered = 1; }
    if (began - last > frequency / 10 || log_used > sizeof log_buffer - 256) log_flush();
    last = now;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(log_buffer + log_used, sizeof log_buffer - log_used, format, args);
    va_end(args);
    if (n > 0 && (size_t)n < sizeof log_buffer - log_used) log_used += (size_t)n;
}

static int may_sleep(void)
{
    static int on = -1;
    if (on < 0) on = setting("JA_IDLE_SLEEP", 1) != 0;
    return on && !host_virtual_step_ns;
}

/* JA_IDLE_STATS */
static void poll_stats(uint32_t caller, uint64_t now, uint64_t frequency, int slept)
{
    static struct { uint32_t caller; unsigned polls, slept; } at[32];
    static uint64_t since;
    for (int i = 0; i < 32; ++i) {
        if (at[i].polls && at[i].caller != caller) continue;
        at[i].caller = caller;
        ++at[i].polls;
        at[i].slept += (unsigned)slept;
        break;
    }
    if (now - since < 2 * frequency) return;
    fprintf(stderr, "Input polls (return address, loc_67250 at %08X):", GL(loc_67250));
    for (int i = 0; i < 32 && at[i].polls; ++i) {
        fprintf(stderr, " %08X %u/%u", at[i].caller, at[i].polls, at[i].slept);
        at[i].polls = at[i].slept = 0;
    }
    fprintf(stderr, "\n");
    since = now;
}

/* at the start of loc_678E8, which reads the mouse and keys once per pass of every waiting loop.
 * Two polls from the same place less than a millisecond apart: the loop had nothing to do in
 * between, and it would spin thousands of times until the next picture. A loop that polls from
 * several places (the tactical map: three) rests once per pass. Every register is kept.
 *
 * A poll takes one mouse event off the game's queue, and an event nearly always arrives during the
 * rest: the poll after it has to be the one that answers clicks. loc_67C54 and loc_67C68 wait until
 * a button is up and drop what they read, and the tactical loop calls both in every pass. There the
 * host rests only while the button is down (they poll again themselves). And
 * the first checkpoint after the rest is the one that reads the window's messages; a click needs a
 * few more until it is in the queue, so they run here, before the poll looks. Without this a third
 * of the clicks on the map were lost. */
void HookInputPoll(HookRegs *r)
{
    HOOK_COUNT();
    static int stats = -1;
    static struct { uint32_t caller; uint64_t at; } since_rest[8];   /* who polled after the last rest */
    static unsigned next;
    static uint32_t last_caller;
    if (stats < 0) stats = setting("JA_IDLE_STATS", 0) == 1;
    if (!stats && !may_sleep()) return;
    uint32_t caller = HOOK_STACK(r, 0);
    uint64_t now = HostOsCounter(), frequency = HostOsCounterFrequency();
    int release = caller > GL(loc_67C54) && caller < GL(loc_67CD8);
    unsigned i = 0;
    while (i < 8 && since_rest[i].caller != caller) ++i;
    int rest = may_sleep() && i < 8 && now - since_rest[i].at < frequency / 1000 &&
               (!release || caller == last_caller);
    if (i == 8) i = next++ % 8;
    if (rest) {
        HostOsSleep(1);
        for (int k = 0; k < 8; ++k) host_guest_checkpoint(r);
        memset(since_rest, 0, sizeof since_rest);
    }
    if (stats) poll_stats(caller, now, frequency, rest);
    last_caller = caller;
    since_rest[i].caller = caller;
    since_rest[i].at = rest ? HostOsCounter() : now;
}

/* in place of loc_67250's body: eax = milliseconds; every register is kept */
void HookGameDelay(HookRegs *r)
{
    HOOK_COUNT();
    static int timed = -1, log = -1;
    if (timed < 0) { timed = setting("JA_GAME_DELAY", 1) != 0; log = setting("JA_GAME_DELAY_LOG", 0) == 1; }
    int32_t ms = (int32_t)r->eax;
    uint64_t began = HostOsCounter(), frequency = HostOsCounterFrequency();
    if (host_virtual_step_ns || !timed) {
        /* the old loop: ms x [loc_933C8] passes of two checkpoints (none when the product is not positive) */
        int32_t passes = (int32_t)((uint32_t)ms * G32(GL(loc_933C8)));
        for (int32_t i = 0; i < passes; ++i) {
            host_guest_checkpoint(r);
            host_guest_checkpoint(r);
        }
    } else if (ms > 0) {
        /* An animation calls the delay once per step from the same place. Its steps are paced
         * against a running deadline (step k ends k x ms after the first), so the time the game
         * takes to draw a step is not added to the wait, as on DOS, where drawing a curtain column
         * cost next to nothing. A wait from another place, or one that follows the last after a
         * pause, starts from now; a sequence that has fallen far behind starts again from now. */
        static uint32_t last_caller;
        static uint64_t last_until, last_end;
        uint32_t caller = HOOK_STACK(r, 0);
        uint64_t length = (uint64_t)ms * frequency / 1000, until = began + length;
        if (caller == last_caller && began - last_end < frequency / 10) {
            until = last_until + length;
            if (until + frequency / 20 < began) until = began + length;
        }
        for (uint64_t now; (now = HostOsCounter()) < until;) {
            host_guest_checkpoint(r);
            if (until - now > frequency / 500 && may_sleep()) HostOsSleep(1);
        }
        last_caller = caller;
        last_until = until;
        last_end = HostOsCounter();
    }
    if (log) {
        uint64_t now = HostOsCounter();
        log_line(began, now, frequency, "Game delay: %d ms (return to %08X, loc_67250 at %08X) took %llu us, ended at %llu us\n", ms,
                 HOOK_STACK(r, 0), GL(loc_67250), (unsigned long long)((now - began) * 1000000 / frequency),
                 (unsigned long long)(now * 1000000 / frequency));
    }
}
