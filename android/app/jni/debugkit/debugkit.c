#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* sched_getcpu */
#endif
#include "debugkit.h"
#include "common/common.h"
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif

static struct {
    const char *name;
    double start, sum, max, frame;
    unsigned calls;
} sec[DBG_MAX_SECTIONS];
static int nsec, frames, slow, dbg_on;
static double mark, work_sum, work_max;
static char summary[96];

double dbg_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

void dbg_open(const char *path)
{
    dbg_close();
    dbg_on = (path != NULL);
    mark = dbg_now_ms();
    frames = slow = 0;
    work_sum = work_max = 0;
}

void dbg_close(void) { dbg_on = 0; }
int dbg_enabled(void) { return dbg_on; }

void dbg_log(const char *tag, const char *fmt, ...)
{
    char msg[512];
    va_list ap;
    if (!dbg_on) return;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "debugkit", "%s %s", tag, msg);
#endif
    nr_log(NR_LOG_INFO, tag ? tag : "dbg", "t=%.3f %s", dbg_now_ms() / 1000.0, msg);
}

int dbg_section(const char *name)
{
    if (nsec >= DBG_MAX_SECTIONS) return -1;
    sec[nsec].name = name;
    return nsec++;
}

void dbg_begin(int id) { if (id >= 0 && id < nsec) sec[id].start = dbg_now_ms(); }

void dbg_end(int id)
{
    if (id < 0 || id >= nsec) return;
    sec[id].frame += dbg_now_ms() - sec[id].start;
    sec[id].calls++;
}

void dbg_frame(double work_ms, double budget_ms)
{
    int i;
    double now, fps;
    work_sum += work_ms;
    if (work_ms > work_max) work_max = work_ms;
    if (work_ms > budget_ms) slow++;
    for (i = 0; i < nsec; i++) {
        sec[i].sum += sec[i].frame;
        if (sec[i].frame > sec[i].max) sec[i].max = sec[i].frame;
        sec[i].frame = 0;
    }
    if (++frames < 60) return;

    now = dbg_now_ms();
    fps = now > mark ? 60000.0 / (now - mark) : 0;
    snprintf(summary, sizeof(summary), "%.0f fps %.1f ms lambat %d", fps, work_sum / 60, slow);
    if (dbg_on) {
        for (i = 0; i < nsec; i++) {
            dbg_log("bagian", "%s rata/maks %.2f/%.2f ms, %u panggilan/frame",
                    sec[i].name, sec[i].sum / 60, sec[i].max, sec[i].calls / 60);
            sec[i].sum = sec[i].max = 0;
            sec[i].calls = 0;
        }
    } else {
        for (i = 0; i < nsec; i++) {
            sec[i].sum = sec[i].max = 0;
            sec[i].calls = 0;
        }
    }
    mark = now;
    frames = slow = 0;
    work_sum = work_max = 0;
}

const char *dbg_summary(void) { return summary; }
