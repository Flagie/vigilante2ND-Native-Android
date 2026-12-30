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
/* diag video: 0 potongan di disc, 1 potongan diambil game, 2 frame utuh diambil, 3 DMA MDEC masuk,
 * 4 DMA MDEC keluar, 5 keluar saat output kosong, 6 selesai DMA masuk, 7 selesai DMA keluar, 8 IRQ DMA video */
extern uint64_t nr_vd[9];
#endif
