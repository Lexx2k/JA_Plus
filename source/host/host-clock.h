/* Virtual clock for repeatable test runs.
 *
 * JA_VIRTUAL_CLOCK=<nanoseconds> (read by host.c at start) makes every clock of the host
 * (HostOsTicks, HostOsCounter, HostOsLocalTime, host_ticks_ms, host_local_time) read
 * host_virtual_ns instead of the real time. Only the game's timer checkpoints advance it, by the
 * given nanoseconds each (HostTickImpl), and the sound mixer runs on it instead of on the sound
 * device's thread. A run with the same input, settings and files is then the same run: the same
 * timer callbacks at the same points of the game code, the same frames, the same random numbers.
 * That makes frame captures of two builds comparable byte for byte. The game passes about 600,000
 * checkpoints a second of real time, so about 1600 ns keeps virtual and real time similar.
 *
 * The date and time the game sees start at 2026-01-05 (a Monday) 12:00:00. */
#ifndef HOST_CLOCK_H
#define HOST_CLOCK_H
#include <stdint.h>

extern uint32_t host_virtual_step_ns;   /* 0: the real clocks */
extern uint64_t host_virtual_ns;        /* virtual nanoseconds since the start */

/* HostOsCounter on the virtual clock, the same on every system: 10 MHz (Windows' usual counter
 * frequency) in whole microseconds, as the Windows build always counted, whatever the real
 * counter's frequency is. Timer periods and due times are rounded in these units, so a different
 * unit would move timer callbacks to other checkpoints and change the runs. */
#define HOST_VIRTUAL_COUNTER_HZ 10000000u
static inline uint64_t host_virtual_counter(void) { return host_virtual_ns / 1000 * 10; }

/* local date and time, for the real clock (HostOsLocalTime, host_local_time) and the virtual one */
typedef struct HostTime {
    unsigned int year, month, day, day_of_week, hour, minute, second, millisecond;
} HostTime;

/* fills *time from the virtual clock and returns 1; returns 0 when the real clocks are in use */
int host_virtual_local_time(HostTime *time);

#endif
