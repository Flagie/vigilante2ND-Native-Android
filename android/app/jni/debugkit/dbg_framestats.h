#ifndef DBG_FRAMESTATS_H
#define DBG_FRAMESTATS_H

#include <stdlib.h>
#include "debugkit.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DBG_FS_WINDOW 120

static double g_dbg_fs_samples[DBG_FS_WINDOW];
static int g_dbg_fs_count = 0;

static int dbg_fs_cmp(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

/* Panggil sekali per frame dengan durasi frame dalam ms.
 * Setiap 120 frame, otomatis mencatat Average, P90, P99 (ms & FPS) ke dbg_log(). */
static inline void dbg_framestats_push(double frame_ms) {
    g_dbg_fs_samples[g_dbg_fs_count++] = frame_ms;
    if (g_dbg_fs_count < DBG_FS_WINDOW) return;

    double sorted[DBG_FS_WINDOW];
    double sum = 0.0;
    for (int i = 0; i < DBG_FS_WINDOW; i++) {
        sorted[i] = g_dbg_fs_samples[i];
        sum += sorted[i];
    }
    qsort(sorted, DBG_FS_WINDOW, sizeof(double), dbg_fs_cmp);

    double avg = sum / DBG_FS_WINDOW;
    double p90 = sorted[(int)(DBG_FS_WINDOW * 0.90)];
    double p99 = sorted[DBG_FS_WINDOW - 2]; /* ~99th percentile */

    dbg_log("fps", "avg=%.1fms(%.0f) P90=%.1fms(%.0f) P99=%.1fms(%.0f)",
            avg, avg > 0 ? 1000.0 / avg : 0.0,
            p90, p90 > 0 ? 1000.0 / p90 : 0.0,
            p99, p99 > 0 ? 1000.0 / p99 : 0.0);

    g_dbg_fs_count = 0;
}

#ifdef __cplusplus
}
#endif

#endif /* DBG_FRAMESTATS_H */
