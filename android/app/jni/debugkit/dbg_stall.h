/* Deteksi macet: kalau game hampir tidak menggambar selama satu jendela waktu,
 * catat SEKALI: alamat kode (PC) yang paling sering muncul, lalu status mesin.
 * Header saja, tidak bergantung pada mesin game. Panggil dari thread loop game. */
#ifndef DBG_STALL_H
#define DBG_STALL_H

#include "debugkit.h"

#define DBG_STALL_PCS 32

typedef void (*dbg_stall_dump_fn)(void *user, unsigned pc); /* pc = yang tersering */

typedef struct {
    double window_ms;          /* panjang jendela, mis. 10000 */
    unsigned long long min_work; /* gambar kurang dari ini per jendela = macet */
    double start_ms;
    unsigned long long start_work;
    unsigned pc[DBG_STALL_PCS], hit[DBG_STALL_PCS], other;
    int n, started, reported;
} dbg_stall;

static inline void dbg_stall_init(dbg_stall *s, double window_ms, unsigned long long min_work) {
    static const dbg_stall zero;
    *s = zero;
    s->window_ms = window_ms;
    s->min_work = min_work;
}

/* Panggil sekali per frame. work = hitungan gambar yang terus bertambah. */
static inline void dbg_stall_tick(dbg_stall *s, unsigned long long work, unsigned pc,
                                  dbg_stall_dump_fn dump, void *user) {
    double now;
    int i, best = 0;
    if (!dbg_enabled()) return;
    now = dbg_now_ms();
    if (!s->started) { s->started = 1; s->start_ms = now; s->start_work = work; }

    for (i = 0; i < s->n && s->pc[i] != pc; i++) {}
    if (i < s->n) s->hit[i]++;
    else if (s->n < DBG_STALL_PCS) { s->pc[s->n] = pc; s->hit[s->n++] = 1; }
    else s->other++;

    if (now - s->start_ms < s->window_ms) return;

    if (work - s->start_work >= s->min_work) {
        s->reported = 0; /* game bergerak lagi: macet berikutnya dicatat lagi */
    } else if (!s->reported) {
        s->reported = 1;
        dbg_log("stall", "gambar=%llu dalam %.0f detik", work - s->start_work, (now - s->start_ms) / 1000.0);
        for (i = 1; i < s->n; i++) if (s->hit[i] > s->hit[best]) best = i;
        for (i = 0; i < s->n; i++)
            if (s->hit[i] >= 3 || i == best) dbg_log("stall", "pc=%08X x%u", s->pc[i], s->hit[i]);
        dbg_log("stall", "pc lain (tabel penuh) x%u", s->other);
        if (dump) dump(user, s->pc[best]);
    }
    s->start_ms = now;
    s->start_work = work;
    s->n = 0;
    s->other = 0;
}

#endif /* DBG_STALL_H */
