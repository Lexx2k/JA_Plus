
#include "host-platform.h"
#include <stdint.h>
#include <stdio.h>
#include "host-timer.h"

typedef struct GuestTimer {
    void (*callback)(unsigned int);
    uint64_t period, due;
    int running;
} GuestTimer;

static GuestTimer timers[32];
static uint64_t clock_frequency;
static uint64_t next_deadline = UINT64_MAX;
static unsigned int next_timer, dispatch_count;
void (*guest_timer_callback)(unsigned int);
int guest_timer_active;

static uint64_t clock_ticks(void) { return HostOsCounter(); }

static GuestTimer *get_timer(int handle)
{
    if (handle < 0 || handle >= (int)(sizeof(timers) / sizeof(timers[0]))) return NULL;
    return timers[handle].callback ? &timers[handle] : NULL;
}

static void update_deadline(void)
{
    next_deadline = UINT64_MAX;
    for (unsigned int i = 0; i < sizeof(timers) / sizeof(timers[0]); ++i)
        if (timers[i].running && timers[i].due < next_deadline) next_deadline = timers[i].due;
}

void HostTimerInitialize(void)
{
    clock_frequency = HostOsCounterFrequency();
}

int HostRegisterTimer(void (*callback)(unsigned int))
{
    if (!callback) return -1;
    for (unsigned int i = 0; i < sizeof(timers) / sizeof(timers[0]); ++i) {
        if (!timers[i].callback) {
            timers[i] = (GuestTimer){ callback, clock_frequency / 18, 0, 0 };
            return (int)i;
        }
    }
    return -1;
}

void HostSetTimerPeriod(int handle, unsigned int microseconds)
{
    GuestTimer *timer = get_timer(handle);
    if (!timer || !microseconds) return;
    timer->period = (clock_frequency * microseconds) / 1000000;
    if (!timer->period) timer->period = 1;
    if (timer->running) {
        timer->due = clock_ticks() + timer->period;
        update_deadline();
    }
    fprintf(stderr, "Guest timer %d interval %u us\n", handle, microseconds);
}

void HostSetTimerFrequency(int handle, unsigned int hertz)
{
    if (hertz) HostSetTimerPeriod(handle, 1000000 / hertz);
}

void HostStartTimer(int handle)
{
    GuestTimer *timer = get_timer(handle);
    if (timer && !timer->running) {
        timer->running = 1;
        timer->due = clock_ticks() + timer->period;
        update_deadline();
    }
}

void HostReleaseTimer(int handle)
{
    GuestTimer *timer = get_timer(handle);
    if (timer) {
        *timer = (GuestTimer){ 0 };
        update_deadline();
    }
}

void HostTimerPoll(void)
{
    if (guest_timer_active || guest_timer_callback || next_deadline == UINT64_MAX) return;
    uint64_t now = clock_ticks();
    if (now < next_deadline) return;
    unsigned int size = sizeof(timers) / sizeof(timers[0]);
    for (unsigned int i = 0; i < size; ++i) {
        unsigned int index = (next_timer + i) % size;
        GuestTimer *timer = &timers[index];
        if (!timer->running || now < timer->due) continue;
        timer->due += timer->period;
        if (now > timer->due && now - timer->due > 4 * timer->period)
            timer->due = now + timer->period;
        guest_timer_callback = timer->callback;
        next_timer = (index + 1) % size;
        ++dispatch_count;
        update_deadline();
        return;
    }
}

unsigned int HostTimerDispatchCount(void)
{
    return dispatch_count;
}
