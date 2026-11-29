#include "launch_log.h"
#include "colosseum3ds/launch_log.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifndef C3_BUILD_ID
#define C3_BUILD_ID "unknown"
#endif

#define LAUNCH_LOG_PATH "sdmc:/3ds/Colosseum3DS/launch-trace.log"

static int started;

static unsigned long uptime_ms(void)
{
    return (unsigned long)(svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000u));
}

void c3_launch_log_begin(void)
{
    /* Only the end of the old log matters: its last line. */
    static char old[512];
    size_t length = 0;
    FILE *file = fopen(LAUNCH_LOG_PATH, "rb");
    if (file) {
        long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
        long from = size > (long)sizeof old ? size - (long)sizeof old : 0;
        if (size > 0 && fseek(file, from, SEEK_SET) == 0) length = fread(old, 1, sizeof old, file);
        fclose(file);
    }
    const char *last = NULL;
    size_t last_length = c3_launch_last_line(old, length, &last);
    if (last_length > 160) { last += last_length - 160; last_length = 160; }
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/Colosseum3DS", 0777);
    file = fopen(LAUNCH_LOG_PATH, "w");
    if (!file) return;
    fprintf(file, "launch build=%s uptime_ms=%lu previous=\"%.*s\"\n", C3_BUILD_ID, uptime_ms(),
            last ? (int)last_length : 4, last ? last : "none");
    fclose(file);
    started = 1;
}

void c3_launch_step(const char *step)
{
    if (!started || !step) return;
    FILE *file = fopen(LAUNCH_LOG_PATH, "a");
    if (!file) return;
    fprintf(file, "%s uptime_ms=%lu\n", step, uptime_ms());
    fclose(file);
}
