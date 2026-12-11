// A single write per event to a private inherited descriptor. Benchmark only.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static inline void gb_event(char kind)
{
    const char *fd = getenv("GB_TRACE_FD");
    if (!fd) return;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    char line[64];
    int n = snprintf(line, sizeof line, "%c %lld%09ld\n", kind,
                     (long long)ts.tv_sec, (long)ts.tv_nsec);
    if (write(atoi(fd), line, n) != n) _exit(74);
    // Only the VI producer sees 'V'. Terminate before any interactive play
    // or shutdown saves. The runner gives each child disposable storage.
    static unsigned vi;
    if (kind == 'V' && ++vi == strtoul(getenv("GB_END_VI"), NULL, 10))
        _exit(0);
}
