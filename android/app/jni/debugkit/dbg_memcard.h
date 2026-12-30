#ifndef DBG_MEMCARD_H
#define DBG_MEMCARD_H

#include <sys/stat.h>
#include "debugkit.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int dbg_memcard_check(int slot, const char *path) {
    if (!path || !path[0]) {
        dbg_log("memcard", "slot=%d MISSING path kosong", slot);
        return 0;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        dbg_log("memcard", "slot=%d NOT_FOUND path=%s", slot, path);
        return 0;
    }
    dbg_log("memcard", "slot=%d OK size=%ld path=%s", slot, (long)st.st_size, path);
    return 1;
}

static inline void dbg_memcard_io(int slot, const char *op, int ok, int bytes) {
    dbg_log("memcard", "slot=%d op=%s status=%s bytes=%d",
            slot, op ? op : "?", ok ? "OK" : "FAIL", bytes);
}

#ifdef __cplusplus
}
#endif

#endif /* DBG_MEMCARD_H */
