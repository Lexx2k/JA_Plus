#ifndef HOST_INPUT_TRACE_H
#define HOST_INPUT_TRACE_H

#include "host-platform.h"

enum { InputTraceKey = 'K', InputTraceMouse = 'M', InputTraceFault = 'F' };

typedef struct InputTraceEvent {
    unsigned int elapsed;
    char type;
    unsigned int a, b, c, d;
} InputTraceEvent;

int HostInputTraceOpen(const char *record_path, const char *replay_path, const char *save_root,
                       char replay_root[HOST_PATH]);
int HostInputTraceReplaying(void);
int HostIsCampaignFile(const char *name);
void HostInputTraceRecord(unsigned int elapsed, char type, unsigned int a, unsigned int b,
                          unsigned int c, unsigned int d);
int HostInputTraceReadDue(unsigned int elapsed, InputTraceEvent *event);

#endif
