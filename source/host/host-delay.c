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
 *   JA_GAME_DELAY=0    the game's calibrated busy loop count on the real clock too (diagnosis)
 *   JA_GAME_DELAY_LOG=1  every delay with its nominal and its real length and the caller
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "host-clock.h"
#include "host-hook.h"
#include "host-platform.h"
#include "host-sys.h"

GUEST_LABEL(loc_933C8);   /* passes of loc_67250 per millisecond (loc_67294) */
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
        while (HostOsCounter() < until) host_guest_checkpoint(r);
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
