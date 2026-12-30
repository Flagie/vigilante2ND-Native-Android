/* DebugKit: log, pengukur waktu, ringkasan tiap 60 frame. Tidak bergantung pada mesin game.
 * Panggil semua fungsi (kecuali dbg_log) dari SATU thread, yaitu loop game. */
#ifndef DEBUGKIT_H
#define DEBUGKIT_H

#define DBG_MAX_SECTIONS 16

/* path NULL = log mati; semua fungsi tetap aman dipanggil. File lama ditimpa. */
void dbg_open(const char *path);
void dbg_close(void);
int  dbg_enabled(void);
void dbg_log(const char *tag, const char *fmt, ...);

/* daftarkan bagian yang mau diukur, mis. "logika", "unggah", "gambar". Hasil: id, -1 kalau penuh. */
int  dbg_section(const char *name);
void dbg_begin(int id);
void dbg_end(int id);

/* panggil sekali per frame. work_ms = waktu kerja frame ini (tanpa menunggu vsync),
 * budget_ms = batas, mis. 16.7. */
void dbg_frame(double work_ms, double budget_ms);

/* ringkasan 60 frame terakhir, untuk ditampilkan di layar ("Info di layar") */
const char *dbg_summary(void);
double dbg_now_ms(void);

#endif
