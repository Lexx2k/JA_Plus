#ifndef JA_HOST_TIMER_H
#define JA_HOST_TIMER_H

void HostTimerInitialize(void);
void HostTimerPoll(void);
unsigned int HostTimerDispatchCount(void);
int HostRegisterTimer(void (*callback)(unsigned int));
void HostSetTimerPeriod(int handle, unsigned int microseconds);
void HostSetTimerFrequency(int handle, unsigned int hertz);
void HostStartTimer(int handle);
void HostReleaseTimer(int handle);

#endif
