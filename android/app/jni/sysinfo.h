/* Status panas dan frekuensi CPU untuk log. Diambil saat jalan, jadi aman di Android lama. */
#ifndef NR_SYSINFO_H
#define NR_SYSINFO_H
#ifdef __linux__
#include <dlfcn.h>
#include <sched.h>
#include <stdio.h>

static inline long nr_cpu_khz(int cpu, const char *name)
{
    char path[96];
    long v = -1;
    FILE *f;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/%s", cpu, name);
    f = fopen(path, "r");
    if (f) { if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); }
    return v;
}

/* status: 0 normal .. 6 kritis, -1 tidak tersedia (perlu Android 11).
 * headroom: 1.0 = ambang throttling berat, -1 tidak tersedia (perlu Android 12). */
static inline void nr_thermal(int *status, float *headroom)
{
    static void *mgr;
    static int (*get_status)(void *);
    static float (*get_room)(void *, int);
    static int ready;
    if (!ready) {
        void *lib = dlopen("libandroid.so", RTLD_NOW);
        ready = 1;
        if (lib) {
            void *(*acquire)(void) = (void *(*)(void))dlsym(lib, "AThermal_acquireManager");
            get_status = (int (*)(void *))dlsym(lib, "AThermal_getCurrentThermalStatus");
            get_room = (float (*)(void *, int))dlsym(lib, "AThermal_getThermalHeadroom");
            if (acquire) mgr = acquire();
        }
    }
    *status = mgr && get_status ? get_status(mgr) : -1;
    *headroom = mgr && get_room ? get_room(mgr, 0) : -1.0f;
    if (*headroom != *headroom) *headroom = -1.0f; /* NaN */
}
#endif
#endif
