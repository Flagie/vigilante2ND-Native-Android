#ifndef DBG_MEMORY_H
#define DBG_MEMORY_H

#include <stdio.h>
#include <string.h>
#include "debugkit.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline void dbg_memory_log(const char *tag) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) {
        dbg_log(tag ? tag : "mem", "gagal buka /proc/self/status");
        return;
    }
    char line[128];
    long rss_kb = -1, vms_kb = -1;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "VmRSS:", 6) == 0) sscanf(line + 6, "%ld", &rss_kb);
        else if (strncmp(line, "VmSize:", 7) == 0) sscanf(line + 7, "%ld", &vms_kb);
    }
    fclose(f);
    dbg_log(tag ? tag : "mem", "VmRSS=%.1fMB VmSize=%.1fMB", rss_kb / 1024.0, vms_kb / 1024.0);
}

#ifdef __cplusplus
}
#endif

#endif /* DBG_MEMORY_H */
