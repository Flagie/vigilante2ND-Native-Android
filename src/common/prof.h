/* Pengukur waktu ringan untuk log performa (hanya aktif di Android). */
#ifndef NR_PROF_H
#define NR_PROF_H
#include <stdint.h>
#ifdef __ANDROID__
#include <time.h>
static inline uint64_t nr_prof_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
#else
static inline uint64_t nr_prof_now(void) { return 0; }
#endif
/* nanodetik terkumpul: gambar konsol, suara, render software (SSAA/widescreen) */
extern uint64_t nr_prof_gpu, nr_prof_spu, nr_prof_swr, nr_prof_mdec, nr_str_frames, nr_cd_lost;
#endif
