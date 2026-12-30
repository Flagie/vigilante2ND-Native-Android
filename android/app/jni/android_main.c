/* Frontend Android: gambar (software), suara, tombol sentuh dan gamepad. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* sched_getcpu */
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdlib.h>
#ifdef __ANDROID__
#include <jni.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/types.h>
#endif
#include "app/app.h"
#include "common/prof.h"
#include "sysinfo.h"
#include "common/paths.h"
#include "common/crash.h"
#include "render/rlist.h"
#include "render/gpu_replay.h"
#include "platform/video.h"
#include "ui/font.h"
#include "debugkit.h"
#include "dbg_audio.h"
#include "dbg_memory.h"
#include "dbg_memcard.h"
#include "dbg_framestats.h"
#include "dbg_stall.h"

static void stall_kode(psx *p, const char *judul, u32 awal, int n)
{
    char teks[96];
    int i;
    dbg_log("stall", "== %s %08X", judul, awal);
    for (i = 0; i < n; i++) {
        u32 a = awal + (u32)(i * 4), w = psx_ram_r32(p, a);
        cpu_disasm(a, w, teks, sizeof(teks));
        dbg_log("stall", "%08X %08X %s", a, w, teks);
    }
}

static void stall_dump(void *user, unsigned pc)
{
    psx *p = (psx *)user;
    u32 ra = p->cpu.r[31], sp = p->cpu.r[29];
    int i, ketemu = 0;
    dbg_log("stall", "reg pc=%08X ra=%08X sp=%08X v0=%08X a0=%08X", pc, ra, sp, p->cpu.r[2], p->cpu.r[4]);
    dbg_log("stall", "cd cmd=%02X stage=%d stat=%02X mode=%02X irq=%02X/%02X lba=%u setloc=%u(%d) read=%d seek=%d play=%d busy=%d pend=%d resp2=%d",
            p->cd.cmd, p->cd.cmd_stage, p->cd.stat, p->cd.mode, p->cd.irq_flags, p->cd.irq_enable,
            p->cd.cur_lba, p->cd.setloc_lba, (int)p->cd.setloc_pending,
            (int)p->cd.reading, (int)p->cd.seeking, (int)p->cd.playing,
            (int)p->cd.busy, (int)p->cd.has_pending_sector, (int)p->cd.resp2_valid);
    dbg_log("stall", "cd ev=%d read_ev=%d cyc=%llu mdec_dec=%u",
            p->ev_time[EV_CDROM] != ~(u64)0, p->ev_time[EV_CDROM_READ] != ~(u64)0,
            (unsigned long long)p->cycles, p->mdec.decodes);
    stall_kode(p, "loop", pc - 96, 48);
    stall_kode(p, "pemanggil ra", ra - 96, 32);
    for (i = 0; i < 64 && ketemu < 5; i++) { /* alamat kembali di stack */
        u32 v = psx_ram_r32(p, sp + (u32)(i * 4));
        if (v < 0x80010000u || v >= 0x80200000u || (v & 3)) continue;
        if ((psx_ram_r32(p, v - 8) >> 26) != 3) continue; /* harus sesudah jal */
        ketemu++;
        stall_kode(p, "stack", v - 64, 20);
    }
    for (i = 0; i < 16; i++) /* variabel yang dibaca loop */
        dbg_log("stall", "data %08X = %08X", 0x801EDEE0u + (u32)(i * 4), psx_ram_r32(p, 0x801EDEE0u + (u32)(i * 4)));
    stall_kode(p, "callback event", 0x801EBF30u, 48);
    hle_dump_state(p); /* event dan panggilan BIOS */
}

extern bool nr_ws_menu_stretch;
extern int nr_ws_num, nr_ws_den; /* src/psx/gpu.c */
extern bool nr_pgxp_light;        /* src/psx/gpu.c */
extern float nr_pgxp_far;         /* src/psx/gpu.c */
extern bool nr_gpu_skip_sw;      /* src/psx/gpu.c */
static float wide_ar = 16.0f / 9.0f;
static bool stretch;
static bool skip_intro; /* menu Mods */
static bool inf_health; /* menu Mods: darah tak terbatas (ELBICNIVNI) */
static bool inf_ammo;   /* menu Mods: peluru tak terbatas */
static bool fast_reload;/* menu Mods: reload cepat (RAPID_FIRE) */
static bool unlock_chars; /* menu Mods: buka semua karakter */
static bool unlock_maps;  /* menu Mods: buka semua map */

#define FPS (53693175.0 / (3413.0 * 263.0))

typedef struct { u16 bit; const char *name; float x, y; } button; /* x,y: pecahan layar */
static const button B[] = {
    { PAD_UP, "UP", .11f, .55f }, { PAD_DOWN, "DN", .11f, .87f },
    { PAD_LEFT, "LT", .04f, .71f }, { PAD_RIGHT, "RT", .18f, .71f },
    { PAD_TRIANGLE, "TRI", .89f, .55f }, { PAD_CROSS, "X", .89f, .87f },
    { PAD_SQUARE, "SQ", .82f, .71f }, { PAD_CIRCLE, "O", .96f, .71f },
    { PAD_L2, "L2", .05f, .10f }, { PAD_L1, "L1", .05f, .30f },
    { PAD_R2, "R2", .95f, .10f }, { PAD_R1, "R1", .95f, .30f },
    { PAD_SELECT, "SEL", .40f, .94f }, { PAD_START, "STA", .60f, .94f },
};
#define NB ((int)SDL_arraysize(B))

/* ---- statistik performa: dirangkum tiap 60 frame ---- */
typedef struct { Uint64 sum, max; } stat_ns;
static struct {
    stat_ns emu, img, pres, work, exec;
    int slow, starved;
    Uint64 prims, flips, cmds;
} st;

static void stat_add(stat_ns *s, Uint64 v) { s->sum += v; if (v > s->max) s->max = v; }
#define AVG_MS(s) ((double)(s).sum / 60e6)
#define MAX_MS(s) ((double)(s).max / 1e6)

#ifdef __ANDROID__
/* tombol sentuh digambar di Java (RumbleTouchOverlay); bit aktif-rendah */
static SDL_AtomicInt touch_mask;
static SDL_AtomicInt want_profile; /* tombol "Profil 10 detik" di menu Debug */

JNIEXPORT void JNICALL
Java_org_libsdl_app_GameActivity_nativeDebugProfile(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    SDL_SetAtomicInt(&want_profile, 1);
}

/* Android Performance Hint API (ADPF, API 31+), dimuat dinamis agar tetap jalan di API lama */
typedef struct APerformanceHintManager APerformanceHintManager;
typedef struct APerformanceHintSession APerformanceHintSession;
typedef APerformanceHintManager *(*pfn_adpf_getManager)(void);
typedef APerformanceHintSession *(*pfn_adpf_createSession)(APerformanceHintManager *, const int32_t *, size_t, int64_t);
typedef int (*pfn_adpf_report)(APerformanceHintSession *, int64_t);
typedef void (*pfn_adpf_close)(APerformanceHintSession *);

static struct {
    APerformanceHintSession *session;
    pfn_adpf_report report;
    pfn_adpf_close close;
} adpf;

static void adpf_init(int64_t target_ns)
{
    void *lib = dlopen("libandroid.so", RTLD_LAZY);
    pfn_adpf_getManager get_mgr;
    pfn_adpf_createSession create;
    APerformanceHintManager *mgr;
    int32_t tid;
    if (!lib) return;
    get_mgr = (pfn_adpf_getManager)dlsym(lib, "APerformanceHint_getManager");
    create = (pfn_adpf_createSession)dlsym(lib, "APerformanceHint_createSession");
    adpf.report = (pfn_adpf_report)dlsym(lib, "APerformanceHint_reportActualWorkDuration");
    adpf.close = (pfn_adpf_close)dlsym(lib, "APerformanceHint_closeSession");
    if (!get_mgr || !create || !adpf.report) return;
    mgr = get_mgr();
    if (!mgr) return;
    tid = (int32_t)gettid();
    adpf.session = create(mgr, &tid, 1, target_ns);
    if (adpf.session) NR_INFO("perf", "ADPF performance hint session aktif (target %.2f ms)", (double)target_ns / 1e6);
}

static void adpf_report(Uint64 work_ns)
{
    if (adpf.session && adpf.report && work_ns > 0) adpf.report(adpf.session, (int64_t)work_ns);
}

static void adpf_shutdown(void)
{
    if (adpf.session && adpf.close) adpf.close(adpf.session);
    adpf.session = NULL;
}

JNIEXPORT void JNICALL
Java_org_libsdl_app_GameActivity_nativeTouchInput(JNIEnv *env, jclass cls, jint mask, jint x, jint y)
{
    (void)env; (void)cls; (void)x; (void)y;
    SDL_SetAtomicInt(&touch_mask, ~mask & 0xFFFF);
}
#else
static u16 read_touch(int w, int h)
{
    u16 m = 0;
    int nd = 0, nf, d, f, i;
    float r = h * 0.095f;
    SDL_TouchID *dev = SDL_GetTouchDevices(&nd);
    for (d = 0; d < nd; d++) {
        SDL_Finger **fg = SDL_GetTouchFingers(dev[d], &nf);
        for (f = 0; fg && f < nf; f++)
            for (i = 0; i < NB; i++) {
                float dx = fg[f]->x * w - B[i].x * w, dy = fg[f]->y * h - B[i].y * h;
                if (dx * dx + dy * dy < r * r) m |= B[i].bit;
            }
        SDL_free(fg);
    }
    SDL_free(dev);
    return m;
}
#endif

static u16 read_gamepad(SDL_Gamepad *g)
{
    static const struct { SDL_GamepadButton s; u16 bit; } map[] = {
        { SDL_GAMEPAD_BUTTON_SOUTH, PAD_CROSS }, { SDL_GAMEPAD_BUTTON_EAST, PAD_CIRCLE },
        { SDL_GAMEPAD_BUTTON_WEST, PAD_SQUARE }, { SDL_GAMEPAD_BUTTON_NORTH, PAD_TRIANGLE },
        { SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
        { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT },
        { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L1 }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R1 },
        { SDL_GAMEPAD_BUTTON_START, PAD_START }, { SDL_GAMEPAD_BUTTON_BACK, PAD_SELECT },
    };
    u16 m = 0;
    int i;
    Sint16 x;
    if (!g) return 0;
    for (i = 0; i < (int)SDL_arraysize(map); i++)
        if (SDL_GetGamepadButton(g, map[i].s)) m |= map[i].bit;
    x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
    if (x < -12000) m |= PAD_LEFT;
    if (x > 12000) m |= PAD_RIGHT;
    if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000) m |= PAD_L2;
    if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000) m |= PAD_R2;
    return m;
}

/* "Info di layar": baris pengaturan dan baris performa */
static bool show_info;
static char info_cfg[40], info_perf[40];
static int info_rev;

static void draw(SDL_Renderer *ren, SDL_Texture *tex, int pw, int ph, bool wide, u16 down, float fps)
{
    int w, h, i;
    SDL_FRect src = { 0, 0, (float)pw, (float)ph }, dst;
    SDL_GetRenderOutputSize(ren, &w, &h);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    /* 3D balapan 16:9; menu dan video tetap 4:3 supaya tidak gepeng */
    float ar = wide ? wide_ar : 4.0f / 3.0f;
    dst.h = (float)h; dst.w = h * ar;
    if (dst.w > w) { dst.w = (float)w; dst.h = w / ar; }
    dst.x = (w - dst.w) / 2; dst.y = (h - dst.h) / 2;
    if (stretch) { dst.x = 0; dst.y = 0; dst.w = (float)w; dst.h = (float)h; }
    if (tex) SDL_RenderTexture(ren, tex, &src, &dst);
#ifndef __ANDROID__
    for (i = 0; i < NB; i++) {
        float s = h * 0.12f, scale = h / 300.0f;
        SDL_FRect r = { B[i].x * w - s / 2, B[i].y * h - s / 2, s, s };
        SDL_SetRenderDrawColor(ren, 255, 255, 255, (down & B[i].bit) ? 120 : 45);
        SDL_RenderFillRect(ren, &r);
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 200);
        SDL_SetRenderScale(ren, scale, scale);
        SDL_RenderDebugText(ren, B[i].x * w / scale - 4.0f * SDL_strlen(B[i].name), B[i].y * h / scale - 4, B[i].name);
        SDL_SetRenderScale(ren, 1, 1);
    }
#else
    (void)down; (void)i;
#endif
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 200);
    SDL_SetRenderScale(ren, h / 360.0f, h / 360.0f);
    SDL_RenderDebugTextFormat(ren, 12, 4, "%.0f FPS %s", fps, SDL_GetRendererName(ren)); /* pojok kiri atas */
    if (show_info) {
        SDL_RenderDebugText(ren, 12, 14, info_cfg);
        SDL_RenderDebugText(ren, 12, 24, info_perf);
    }
    SDL_SetRenderScale(ren, 1, 1);
    SDL_RenderPresent(ren);
}

#ifdef __ANDROID__
static SDL_AtomicInt picked;
static char picked_path[2048];

static void SDLCALL on_pick(void *user, const char *const *files, int filter)
{
    (void)user; (void)filter;
    if (files && files[0]) SDL_strlcpy(picked_path, files[0], sizeof(picked_path));
    SDL_SetAtomicInt(&picked, 1);
}

static void status(SDL_Renderer *ren, const char *msg, int mb)
{
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    SDL_SetRenderScale(ren, 3, 3);
    SDL_RenderDebugTextFormat(ren, 10, 30, "%s %d MB", msg, mb);
    SDL_SetRenderScale(ren, 1, 1);
    SDL_RenderPresent(ren);
}

/* Pertama kali dibuka: pilih file .bin, salin ke aplikasi, buat game.cue */
static bool import_disc(SDL_Renderer *ren, const char *home, const char *cue)
{
    static const char text[] = "FILE \"game.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
    static Uint8 buf[1 << 20];
    char dir[1024], bin[1100], tmp[1100];
    SDL_IOStream *in, *out;
    SDL_Event e;
    Sint64 total = 0;
    size_t n;
    bool ok = true;

    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Vigilante 8 2nd Offense",
        "Pilih file .bin disc Vigilante 8 2nd Offense (PS1) milik kamu.", NULL);
    SDL_SetAtomicInt(&picked, 0);
    picked_path[0] = 0;
    SDL_ShowOpenFileDialog(on_pick, NULL, NULL, NULL, 0, NULL, false);
    while (!SDL_GetAtomicInt(&picked)) {
        while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_QUIT) return false;
        SDL_Delay(50);
    }
    if (!picked_path[0]) return false;

    SDL_snprintf(dir, sizeof(dir), "%s/disc", home);
    SDL_snprintf(bin, sizeof(bin), "%s/game.bin", dir);
    SDL_snprintf(tmp, sizeof(tmp), "%s/game.tmp", dir);
    SDL_CreateDirectory(dir);
    in = SDL_IOFromFile(picked_path, "rb");
    out = in ? SDL_IOFromFile(tmp, "wb") : NULL;
    if (!out) { if (in) SDL_CloseIO(in); return false; }
    while ((n = SDL_ReadIO(in, buf, sizeof(buf))) > 0) {
        if (SDL_WriteIO(out, buf, n) != n) { ok = false; break; }
        total += (Sint64)n;
        SDL_PumpEvents();
        status(ren, "Menyalin disc...", (int)(total >> 20));
    }
    if (SDL_GetIOStatus(in) != SDL_IO_STATUS_EOF) ok = false;
    SDL_CloseIO(in);
    if (!SDL_CloseIO(out)) ok = false;
    if (!ok || !total || total % 2352 || !SDL_RenamePath(tmp, bin) || !SDL_SaveFile(cue, text, sizeof(text) - 1)) {
        SDL_RemovePath(tmp);
        return false;
    }
    return true;
}

/* Disc US (17 track) yang diimpor sebagai satu .bin gabungan: tulis ulang
 * game.cue supaya 16 track musiknya terdaftar. Ukuran lain dibiarkan. */
static void fix_cue(const char *home, const char *cue)
{
    static const Uint32 len[17] = { /* sektor per track, dari ukuran file .bin asli */
        147316, 13956, 10376, 10058, 9238, 9390, 9840, 10796, 9875,
        9578, 9629, 9905, 9526, 9796, 10480, 8955, 6622 };
    char bin[1100], text[2048];
    SDL_PathInfo info;
    Uint32 lba = 0, a;
    int i, n;

    SDL_snprintf(bin, sizeof(bin), "%s/disc/game.bin", home);
    if (!SDL_GetPathInfo(bin, &info) || info.size != (Uint64)305336 * 2352) return;
    n = SDL_snprintf(text, sizeof(text), "FILE \"game.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n");
    for (i = 1; i < 17; i++) {
        lba += len[i - 1];
        a = lba + 150; /* jeda 2 detik sebelum musik */
        n += SDL_snprintf(text + n, sizeof(text) - n,
            "  TRACK %02d AUDIO\n    INDEX 00 %02u:%02u:%02u\n    INDEX 01 %02u:%02u:%02u\n", i + 1,
            (unsigned)(lba / 4500), (unsigned)(lba / 75 % 60), (unsigned)(lba % 75),
            (unsigned)(a / 4500), (unsigned)(a / 75 % 60), (unsigned)(a % 75));
    }
    SDL_SaveFile(cue, text, (size_t)n);
}
#endif

int main(int argc, char **argv)
{
    static nr_app a;
    static s16 pcm[4096 * 2];
    char disc[1024], logf[1024];
    char *args[24];
    int nargs = 2, i;
    bool sharp = false, gpu = false, synced = false;
    nr_vbackend vb;
    nr_canvas cv = { 0 };
    const char *api = NULL;
    const char *home;
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex = NULL;
    SDL_AudioStream *au;
    SDL_Gamepad *pad = NULL;
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, 44100 };
    int tw = 0, th = 0, frames = 0;
    float fps = 0;
    Uint64 next, mark, step = (Uint64)(1e9 / FPS);
    bool run = true, info_done = false;
    Uint64 t0, t1, t2, t3;

    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1"); /* Back tidak menutup game */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return 1;
#ifdef __ANDROID__
    home = SDL_GetAndroidInternalStoragePath();
    setenv("HOME", home, 1);
    SDL_snprintf(disc, sizeof(disc), "%s/disc/game.cue", home);
#else
    home = ".";
    SDL_strlcpy(disc, argc > 1 ? argv[1] : "disc/game.cue", sizeof(disc));
#endif
    win = SDL_CreateWindow("Vigilante 8 2nd Offense", 960, 540, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OPENGL);
    /* API penampil gambar dari menu; kalau HP tidak mendukung, pakai otomatis */
    for (i = 1; i + 1 < argc; i++)
        if (!SDL_strcmp(argv[i], "--present")) api = argv[i + 1];
    ren = win ? SDL_CreateRenderer(win, api) : NULL;
    if (!ren && win && api) ren = SDL_CreateRenderer(win, NULL);
    if (!ren) { SDL_Quit(); return 1; }
#ifdef __ANDROID__
    if (!SDL_GetPathInfo(disc, NULL) && !import_disc(ren, home, disc)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Vigilante 8 2nd Offense", "Disc belum dipilih atau bukan file .bin yang valid. Buka lagi untuk mencoba.", NULL);
        SDL_Quit();
        return 1;
    }
    fix_cue(home, disc);
#endif
    SDL_SetWindowFullscreen(win, true); /* pulihkan setelah pemilih file */
    SDL_snprintf(logf, sizeof(logf), "%s/nrengine.log", home);
    nr_paths_init();
    /* log ke file hanya kalau Log debug = On di launcher */
    for (i = 1; i < argc; i++)
        if (!SDL_strcmp(argv[i], "--log")) {
            nr_log_set_file(logf);
            nr_crash_init("nrengine", home); /* laporan crash: nrengine-crash-*.txt */
            dbg_open(logf); /* DebugKit menulis ke log yang sama */
        }
    NR_INFO("render", "display API: %s", SDL_GetRendererName(ren));
    nr_options_default(&a.opt);
    dbg_stall macet;
    dbg_stall_init(&macet, 10000, 10);
    int dbg_sec_emu = dbg_section("emu");
    int dbg_sec_img = dbg_section("gambar");
    dbg_memory_log("mem");
    {
        char card[600];
        SDL_snprintf(card, sizeof(card), "%s/memcard1.mcd", home);
        dbg_memcard_check(1, card);
    }
    args[0] = "nrengine"; args[1] = disc;
    bool fps30 = false;   /* gambar layar tiap 2 frame; emulasi tetap 60 */
    bool freesync = false; /* present adaptif: lewati frame duplikat */
    bool has_presented = false;
    u64 last_flips = 0, last_prims = 0;
    u32 last_mdec = 0;
    int last_win_w = -1, last_win_h = -1;
    bool last_pillar = false;
    unsigned since_flip = 0;
    unsigned skip_pres = 0, skip_streak = 0;
    unsigned tick = 0;
    u32 vid_cmd = 0, vid_ticks = 0;
    double vid_min = 0, vid_max = 0;
    unsigned shown = 0;   /* gambar yang benar-benar ditampilkan */
    for (i = 1; i < argc && nargs < 24; i++) {
        if (!SDL_strcmp(argv[i], "--sharp")) sharp = true; /* khusus Android */
        else if (!SDL_strcmp(argv[i], "--stretch")) stretch = true;
        else if (!SDL_strcmp(argv[i], "--skip-intro")) skip_intro = true;
        else if (!SDL_strcmp(argv[i], "--inf-health")) inf_health = true;
        else if (!SDL_strcmp(argv[i], "--inf-ammo")) inf_ammo = true;
        else if (!SDL_strcmp(argv[i], "--fast-reload")) fast_reload = true;
        else if (!SDL_strcmp(argv[i], "--unlock-chars")) unlock_chars = true;
        else if (!SDL_strcmp(argv[i], "--unlock-maps")) unlock_maps = true;
        else if (!SDL_strcmp(argv[i], "--fps30")) fps30 = true; /* khusus Android */
        else if (!SDL_strcmp(argv[i], "--freesync")) freesync = true; /* present adaptif */
        else if (!SDL_strcmp(argv[i], "--info")) show_info = true;
        else if (!SDL_strcmp(argv[i], "--pgxp-light")) nr_pgxp_light = true;
        else if (!SDL_strncmp(argv[i], "--pgxp-far=", 11)) nr_pgxp_far = (float)SDL_atoi(argv[i] + 11);
        else if (!SDL_strcmp(argv[i], "--gpu")) { gpu = true; nr_gpu_skip_sw = true; }
        else if (!SDL_strcmp(argv[i], "--log")) continue; /* sudah dipakai di atas */
        else if (!SDL_strcmp(argv[i], "--present") && i + 1 < argc) i++; /* sudah dipakai di atas */
        else if (!SDL_strcmp(argv[i], "--wide-aspect") && i + 1 < argc) {
            int n = SDL_atoi(argv[++i]);
            if (n == 15) { nr_ws_num = 8; nr_ws_den = 9; wide_ar = 3.0f / 2.0f; }
            else if (n == 10) { nr_ws_num = 5; nr_ws_den = 6; wide_ar = 16.0f / 10.0f; }
            else if (n == 20) { nr_ws_num = 3; nr_ws_den = 5; wide_ar = 20.0f / 9.0f; }
            else if (n == 21) { nr_ws_num = 4; nr_ws_den = 7; wide_ar = 21.0f / 9.0f; }
        }
        else args[nargs++] = argv[i];
    }
    if (!nr_options_parse(&a.opt, nargs, args) || !nr_app_start(&a)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Vigilante 8 2nd Offense", "Game gagal dimulai: disc tidak cocok atau rusak. Buka lagi untuk memilih disc.", NULL);
#ifdef __ANDROID__
        SDL_RemovePath(disc); /* supaya bisa memilih ulang */
#endif
        nr_app_shutdown(&a);
        SDL_Quit();
        return 1;
    }
    /* pasang setelan gambar: tanpa ini resolusi, widescreen, PGXP, dll. diabaikan */
    if (gpu) {
        /* renderer GPU (OpenGL ES 3): menggantikan SDL_Renderer di jendela ini */
        char err[700] = "";
        SDL_DestroyRenderer(ren);
        ren = NULL;
        a.opt.gfx.vsync = false; /* kecepatan sudah diatur loop di bawah */
        if (sharp) a.opt.gfx.scaling = GFX_SCALE_NEAREST;
        nr_video_stretch = stretch;
        nr_ws_menu_stretch = stretch;
        nr_video_wide_ar = a.opt.gfx.widescreen ? wide_ar : 0.0f;
        nr_vb_opengl_create(&vb);
        if (vb.init(&vb, win, &a.opt.gfx, err, sizeof(err))) {
            a.gpu_backend = true;
            NR_INFO("render", "GPU renderer: %s", vb.description);
        } else {
            NR_ERR("render", "GPU renderer gagal, pakai CPU: %s", err);
            if (vb.impl) vb.shutdown(&vb);
            gpu = false;
            ren = SDL_CreateRenderer(win, NULL);
            if (!ren) { nr_app_shutdown(&a); SDL_Quit(); return 1; }
        }
    }
    nr_app_set_gfx(&a, &a.opt.gfx);
    if (gpu) nr_app_enable_recording(&a, true);
    else SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    au = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (au) { SDL_ResumeAudioStreamDevice(au); dbg_audio_init(spec.freq, spec.channels, 4096); }
    else dbg_audio_error(SDL_GetError(), -1);
    next = mark = SDL_GetTicksNS();

    while (run && !a.p->halted) {
        SDL_Event e;
        int w, h, pw, ph, nh;
        u32 n;
        u16 down;
        const u32 *px;
        Uint64 now;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) run = false;
            else if (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND) { NR_INFO("app", "ke latar belakang (frame %u)", (unsigned)a.frame); hle_flush_memcards(a.p); hle_dump_state(a.p); /* ringkasan panggilan BIOS */ }
            else if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND) { NR_INFO("app", "kembali ke layar (frame %u)", (unsigned)a.frame); has_presented = false; }
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && e.gdevice.which == SDL_GetGamepadID(pad)) { SDL_CloseGamepad(pad); pad = NULL; }
        }
        SDL_GetWindowSizeInPixels(win, &w, &h);
#ifdef __ANDROID__
        down = (u16)SDL_GetAtomicInt(&touch_mask) | read_gamepad(pad);
#else
        down = read_touch(w, h) | read_gamepad(pad);
#endif
        /* Mods: lewati cutscene intro otomatis dengan SELECT+START (berhenti jika intro selesai atau pengguna menekan tombol) */
        if (skip_intro && a.frame < 5400) {
            static u32 lalu, diam = 60, hitung;
            static bool pernah_mdec, selesai;
            u32 kini = a.p->mdec.decodes;
            if (down != 0) selesai = true;
            if (!selesai) {
                if (kini != lalu) {
                    pernah_mdec = true;
                    diam = 0;
                } else {
                    diam++;
                }
                lalu = kini;
                if (pernah_mdec && diam >= 180) {
                    selesai = true; /* semua video intro sudah selesai (~3 detik tanpa MDEC) */
                } else if (diam < 10 && hitung < 300) {
                    if (hitung % 24 < 6) down |= PAD_SELECT | PAD_START;
                    hitung++;
                }
            }
        }
        /* Mods: patch RAM PS1 NTSC-U (SLUS-00868) untuk Darah/Peluru/Reload/Unlock */
        if (a.p && a.frame > 60 && (inf_health || inf_ammo || fast_reload || unlock_chars || unlock_maps)) {
            u8 *ram = a.p->ram;
            if (inf_health || fast_reload || unlock_chars) {
                u16 cheat_mask = (u16)(ram[0x06A830] | (ram[0x06A831] << 8));
                if (inf_health) cheat_mask |= 0x0008u;   /* ELBICNIVNI (Invincible) */
                if (fast_reload) cheat_mask |= 0x0800u;  /* RAPID_FIRE (No firing delay) */
                if (unlock_chars) cheat_mask |= 0x0200u; /* All Characters Unlocked */
                ram[0x06A830] = (u8)(cheat_mask & 0xFFu);
                ram[0x06A831] = (u8)((cheat_mask >> 8) & 0xFFu);
            }
            if (unlock_chars) {
                for (u32 c = 0; c < 18u; c++) {
                    u32 off = 0x06BAF8u + c * 0x0Au;
                    ram[off] = 0xFFu;
                    ram[off + 1] = 0x01u;
                }
            }
            if (unlock_maps) {
                u16 mask2 = (u16)(ram[0x06A832] | (ram[0x06A833] << 8));
                mask2 |= 0x0010u; /* Open All Original V8 Levels */
                ram[0x06A832] = (u8)(mask2 & 0xFFu);
                ram[0x06A833] = (u8)((mask2 >> 8) & 0xFFu);
            }
            if (inf_ammo) {
                static const u32 ammo_addrs[] = {
                    0x04475Au, /* Interceptor Missiles */
                    0x0437B2u, /* Bull's Eye Rockets */
                    0x0468B6u, /* Sky Hammer Mortar */
                    0x0453A2u, /* Bruiser Cannon */
                    0x047BD6u, /* Roadkill Mines */
                    0x049076u, /* Brimstone Burner */
                };
                for (unsigned k = 0; k < SDL_arraysize(ammo_addrs); k++) {
                    u32 off = ammo_addrs[k];
                    ram[off] = 0x00u;
                    ram[off + 1] = 0x24u;
                }
            }
        }
        a.pad_pressed[0] = down;
        { extern bool nr_ws_hud_corners; nr_ws_hud_corners = (pad != NULL); }
        if (!info_done) {
            const nr_gfx_settings *g = &a.opt.gfx;
            NR_INFO("info", "renderer=%s skala=%dx AA=%dx filter=%d warna24=%d pgxp=%d widescreen=%d rasio=%.2f tajam=%d stretch=%d",
                    gpu ? "GPU" : "CPU", g->internal_scale, g->antialias, g->texture_filter, (int)g->true_color,
                    (int)g->pgxp, (int)g->widescreen, (double)wide_ar, (int)sharp, (int)stretch);
            NR_INFO("info", "layar=%dx%d core=%d RAM=%d MB", w, h, SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
            {
                char range[16] = "off";
                if (g->pgxp && nr_pgxp_far > 0) SDL_snprintf(range, sizeof(range), "%d", (int)nr_pgxp_far);
                else if (g->pgxp) SDL_strlcpy(range, "all", sizeof(range));
                SDL_snprintf(info_cfg, sizeof(info_cfg), "%dx %.2f PGXP%s:%s F%d AA%d", g->internal_scale,
                        (double)(g->widescreen ? wide_ar : 4.0f / 3.0f),
                        g->pgxp && nr_pgxp_light ? "-L" : "", range, g->texture_filter,
                        g->antialias > 1 ? g->antialias : 1);
                NR_INFO("info", "%s", info_cfg);
            }
            info_done = true;
        }
#ifdef __ANDROID__
        if (SDL_CompareAndSwapAtomicInt(&want_profile, 1, 0) && a.opt.prof_to <= (int)a.frame) {
            a.opt.prof_from = (int)a.frame;
            a.opt.prof_to = (int)a.frame + 600;
            NR_INFO("prof", "profil dimulai (600 frame)");
        }
#endif
        t0 = SDL_GetTicksNS();
        if (dbg_enabled()) dbg_begin(dbg_sec_emu);
        nr_app_frame(&a);
        { /* pengukur video: jarak antar gambar MDEC (ms) */
            static u32 seen;
            static Uint64 prev;
            if (a.p->mdec.decodes != seen) {
                Uint64 t = SDL_GetTicksNS();
                double gap = prev ? (t - prev) / 1e6 : 0.0;
                vid_cmd += a.p->mdec.decodes - seen;
                seen = a.p->mdec.decodes;
                prev = t;
                vid_ticks++;
                if (gap > 0 && gap < 500) { /* abaikan jeda antar video */
                    if (vid_min == 0 || gap < vid_min) vid_min = gap;
                    if (gap > vid_max) vid_max = gap;
                }
            }
        }
        dbg_stall_tick(&macet, a.p->gpu.prims, a.p->cpu.pc, stall_dump, a.p);
        if (dbg_enabled()) dbg_end(dbg_sec_emu);
        t1 = SDL_GetTicksNS();
        if (a.rec) st.cmds += a.rec->n;
        /* Android bisa mematikan aplikasi kapan saja: simpan memory card tiap ~2 detik
         * (hanya menulis kalau isinya berubah) */
        if (a.frame % 120 == 0) hle_flush_memcards(a.p);

        n = spu_pull_audio(a.p, pcm, 4096);
        if (au && SDL_GetAudioStreamQueued(au) == 0) st.starved++;
        /* buang sampel kalau antrean lebih dari ~150 ms agar suara tidak telat */
        if (au && n && SDL_GetAudioStreamQueued(au) < 44100 * 4 * 15 / 100) SDL_PutAudioStreamData(au, pcm, (int)n * 4);

        t2 = SDL_GetTicksNS();
        if (a.p->gpu.flips != last_flips) since_flip = 0;
        else if (since_flip < 1000) since_flip++;
        if (dbg_enabled()) dbg_begin(dbg_sec_img);
        if (gpu) {
            nr_vpresent pr;
            char text[32];
            bool is_rgb24 = (a.rec && a.rec->display.rgb24);
            bool pillar_now;
            bool floor_30 = (since_flip >= 10 && skip_streak >= 1);
            bool need_present, do_present;
            static int last_fps_int = -1, last_rev = -1;
            int fps_int = (int)(fps + 0.5f);
            bool overlay_dirty = (info_rev != last_rev);
            SDL_zero(pr);
            pr.win_w = w; pr.win_h = h;
            pr.frame = (u32)a.frame;
            if (!synced) { vb.sync(&vb, a.p->gpu.vram); synced = true; }
            else {
                Uint64 te = SDL_GetTicksNS();
                vb.execute(&vb, a.rec);
                stat_add(&st.exec, SDL_GetTicksNS() - te);
            }
            pillar_now = a.opt.gfx.widescreen && a.rec && a.rec->display.pillarbox;
            pr.pillarbox = pillar_now;
            need_present = !freesync || !has_presented || floor_30 ||
                           (a.p->mdec.decodes != last_mdec) ||
                           (a.p->gpu.flips != last_flips) ||
                           (w != last_win_w || h != last_win_h) ||
                           (pillar_now != last_pillar) ||
                           overlay_dirty ||
                           (skip_streak >= 15 && a.p->gpu.prims != last_prims);
            do_present = need_present && !(fps30 && (tick & 1));
            if (a.rec && !is_rgb24) {
                pr.use_hires = true;
                pr.display = &a.rec->display;
                pr.native_w = a.rec->display.width;
                pr.native_h = a.rec->display.height;
            } else if (do_present) { /* video 24-bit */
                pr.picture = nr_app_picture(&a, &pr.pic_w, &pr.pic_h, &nh);
                pr.native_w = pr.pic_w; pr.native_h = nh;
            }
            if (h > 0 && nr_canvas_resize(&cv, 256, 32)) {
                if (do_present && (fps_int != last_fps_int || overlay_dirty)) {
                    nr_canvas_clear(&cv);
                    SDL_snprintf(text, sizeof(text), "%d FPS GPU", fps_int);
                    nr_canvas_text(&cv, 0, 0, 1, 0xFFFFFFFFu, text);
                    if (show_info) {
                        nr_canvas_text(&cv, 0, 11, 1, 0xFFFFFFFFu, info_cfg);
                        nr_canvas_text(&cv, 0, 22, 1, 0xFFFFFFFFu, info_perf);
                    }
                    last_fps_int = fps_int;
                    last_rev = info_rev;
                    pr.overlay_unchanged = false;
                } else {
                    pr.overlay_unchanged = true;
                }
                pr.overlay = &cv;
                pr.overlay_x = (12 * h) / 360;
                pr.overlay_y = (4 * h) / 360;
                pr.overlay_w = (256 * h) / 360;
                pr.overlay_h = (32 * h) / 360;
            }
            if (do_present) {
                /* diagnosa: catat area gambar setiap kali berubah */
                static int lw = -1, lh = -1;
                int rx, ry, rw, rh;
                nr_video_frame_rect(&a.opt.gfx, &pr, w, h, pr.native_w, pr.native_h, &rx, &ry, &rw, &rh);
                if (rw != lw || rh != lh) {
                    NR_INFO("layar", "gambar %d,%d %dx%d jendela %dx%d stretch=%d menu43=%d",
                            rx, ry, rw, rh, w, h, (int)nr_video_stretch, (int)pr.pillarbox);
                    lw = rw; lh = rh;
                }
            }
            t3 = SDL_GetTicksNS();
            if (do_present) {
                vb.present(&vb, &pr);
                shown++;
                has_presented = true;
                last_flips = a.p->gpu.flips;
                last_prims = a.p->gpu.prims;
                last_mdec = a.p->mdec.decodes;
                last_win_w = w; last_win_h = h;
                last_pillar = pillar_now;
                skip_streak = 0;
            } else if (!need_present) {
                skip_pres++;
                skip_streak++;
            }
        } else {
        bool pillar_now = a.opt.gfx.widescreen && a.rec && a.rec->display.pillarbox;
        bool floor_30 = (since_flip >= 10 && skip_streak >= 1);
        bool need_present = !freesync || !has_presented || floor_30 ||
                            (a.p->mdec.decodes != last_mdec) ||
                            (a.p->gpu.flips != last_flips) ||
                            (w != last_win_w || h != last_win_h) ||
                            (pillar_now != last_pillar) ||
                            (skip_streak >= 15 && a.p->gpu.prims != last_prims);
        bool do_present = need_present && !(fps30 && (tick & 1));
        px = do_present ? nr_app_picture(&a, &pw, &ph, &nh) : NULL;
        if (do_present && px && pw > 0 && ph > 0) {
            if (pw > tw || ph > th) {
                if (tex) SDL_DestroyTexture(tex);
                tw = pw > 1024 ? pw : 1024; th = ph > 512 ? ph : 512;
                tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XBGR8888, SDL_TEXTUREACCESS_STREAMING, tw, th);
            }
            if (tex) { SDL_Rect r = { 0, 0, pw, ph }; SDL_UpdateTexture(tex, &r, px, pw * 4); SDL_SetTextureScaleMode(tex, sharp ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR); }
        }
        t3 = SDL_GetTicksNS();
        if (do_present) {
            draw(ren, tex, pw, ph, a.opt.gfx.widescreen && !(a.rec && a.rec->display.pillarbox), down, fps);
            shown++;
            has_presented = true;
            last_flips = a.p->gpu.flips;
            last_prims = a.p->gpu.prims;
            last_mdec = a.p->mdec.decodes;
            last_win_w = w; last_win_h = h;
            last_pillar = pillar_now;
            skip_streak = 0;
        } else if (!need_present) {
            skip_pres++;
            skip_streak++;
        }
        }

        if (dbg_enabled()) dbg_end(dbg_sec_img);
        now = SDL_GetTicksNS();
        {
            Uint64 work = (t1 - t0) + (now - t2);
            if (dbg_enabled()) {
                dbg_frame(work / 1e6, 16.7);
                dbg_framestats_push(work / 1e6);
            }
#ifdef __ANDROID__
            static bool adpf_tried;
            if (!adpf_tried) { adpf_tried = true; adpf_init((int64_t)step); }
            adpf_report(work);
#endif
            stat_add(&st.emu, t1 - t0);
            stat_add(&st.img, t3 - t2);
            stat_add(&st.pres, now - t3);
            stat_add(&st.work, work);
            if (work > step) st.slow++;
            if (work > 100000000ull) NR_INFO("lag", "frame %u: emu %.0f ms, gambar %.0f ms, tampil %.0f ms",
                    (unsigned)a.frame, (t1 - t0) / 1e6, (t3 - t2) / 1e6, (now - t3) / 1e6);
        }
        if (++frames == 60) {
            double secs = (double)(now - mark) / 1e9;
            fps = (float)((double)shown / secs);
            shown = 0;
            SDL_snprintf(info_perf, sizeof(info_perf), "game %.0f emu %.1fms lambat %d",
                    (double)(a.p->gpu.flips - st.flips) / secs, AVG_MS(st.emu), st.slow);
            info_rev++;
            {
                static u32 last_sectors;
                u32 now_sectors = (u32)a.p->cd.sectors_read;
                NR_INFO("disc", "sektor dibaca %u (total %u)", now_sectors - last_sectors, now_sectors);
                last_sectors = now_sectors;
            }
            if (dbg_enabled()) dbg_memory_log("mem");
            NR_INFO("perf", "%.1f fps | game %.1f fps | rata/maks ms: emu %.1f/%.1f gambar %.1f/%.1f tampil %.1f/%.1f total %.1f/%.1f | lambat %d/60 | prim %llu cmd %llu per frame | audio kosong %d",
                    fps, (double)(a.p->gpu.flips - st.flips) / secs,
                    AVG_MS(st.emu), MAX_MS(st.emu), AVG_MS(st.img), MAX_MS(st.img),
                    AVG_MS(st.pres), MAX_MS(st.pres), AVG_MS(st.work), MAX_MS(st.work), st.slow,
                    (unsigned long long)((a.p->gpu.prims - st.prims) / 60), (unsigned long long)(st.cmds / 60), st.starved);
            if (freesync) NR_INFO("adaptif", "present dilewati %u/60", skip_pres);
            skip_pres = 0;
            if (vid_cmd || nr_str_frames)
                NR_INFO("video", "perintah mdec %u, tick bergambar %u, jarak %.0f..%.0f ms, decode total %.1f ms, frame di disc %u, sektor tertimpa %u",
                        vid_cmd, vid_ticks, vid_min, vid_max, nr_prof_mdec / 1e6,
                        (unsigned)nr_str_frames, (unsigned)nr_cd_lost);
            if (nr_str_frames || vid_ticks || nr_vd[3] || nr_vd[4])
                NR_INFO("video2", "potongan disc %u diambil %u, frame utuh %u, dma-masuk %u/%u, dma-keluar %u/%u, keluar-kosong %u, irq %u",
                        (unsigned)nr_vd[0], (unsigned)nr_vd[1], (unsigned)nr_vd[2], (unsigned)nr_vd[3], (unsigned)nr_vd[6],
                        (unsigned)nr_vd[4], (unsigned)nr_vd[7], (unsigned)nr_vd[5], (unsigned)nr_vd[8]);
            SDL_zeroa(nr_vd);
            nr_str_frames = nr_cd_lost = 0;
            vid_cmd = vid_ticks = 0;
            vid_min = vid_max = 0;
            nr_prof_mdec = 0;
            {
                double g = nr_prof_gpu / 60e6, s = nr_prof_spu / 60e6, r = nr_prof_swr / 60e6;
                NR_INFO("rinci", "isi emu rata ms: gambar-konsol %.1f suara %.1f render-software %.1f cpu+lain %.1f",
                        g, s, r, AVG_MS(st.emu) - g - s - r);
                nr_prof_gpu = nr_prof_spu = nr_prof_swr = 0;
                if (gpu) {
                    NR_INFO("gpu", "per frame: draw %llu (opak %llu semi-tex %llu) salin-vram %llu [tex %llu clut %llu mask %llu copy %llu] (%llu ribu piksel)",
                            (unsigned long long)(nr_replay_draws / 60),
                            (unsigned long long)(nr_replay_opaque_draws / 60),
                            (unsigned long long)(nr_replay_semi_tex_draws / 60),
                            (unsigned long long)(nr_replay_copies / 60),
                            (unsigned long long)(nr_replay_copy_tex / 60),
                            (unsigned long long)(nr_replay_copy_clut / 60),
                            (unsigned long long)(nr_replay_copy_mask / 60),
                            (unsigned long long)(nr_replay_copy_rcopy / 60),
                            (unsigned long long)(nr_replay_copy_pixels / 60000));
                    {
                        /* per frame: ms (jumlah panggilan); "lain" = sisa waktu replay di CPU */
                        double ms[NR_DIAG_N], sum = 0.0;
                        int k;
                        for (k = 0; k < NR_DIAG_N; k++) { ms[k] = nr_diag_ns[k] / 60e6; sum += ms[k]; }
                        NR_INFO("diag", "replay %.1f/%.1f ms | gambar %.1f (%llu) unggah %.1f (%llu, %llu ribu px) isi %.1f (%llu) salin %.1f (%llu) baca-vram %.1f (%llu) lain %.1f",
                                AVG_MS(st.exec), MAX_MS(st.exec),
                                ms[NR_DIAG_DRAW], (unsigned long long)(nr_diag_count[NR_DIAG_DRAW] / 60),
                                ms[NR_DIAG_UPLOAD], (unsigned long long)(nr_diag_count[NR_DIAG_UPLOAD] / 60),
                                (unsigned long long)(nr_diag_up_pixels / 60000),
                                ms[NR_DIAG_FILL], (unsigned long long)(nr_diag_count[NR_DIAG_FILL] / 60),
                                ms[NR_DIAG_COPY], (unsigned long long)(nr_diag_count[NR_DIAG_COPY] / 60),
                                ms[NR_DIAG_REFRESH], (unsigned long long)(nr_diag_count[NR_DIAG_REFRESH] / 60),
                                AVG_MS(st.exec) - sum);
                        /* termasuk quad unggah/isi/salin, bukan hanya draw */
                        NR_INFO("diag", "rinci draw: buffer %.1f ms | DrawArrays %.1f ms",
                                nr_diag_vbuf_ns / 60e6, nr_diag_call_ns / 60e6);
                        nr_diag_vbuf_ns = nr_diag_call_ns = 0;
                        SDL_zeroa(nr_diag_ns); SDL_zeroa(nr_diag_count); nr_diag_up_pixels = 0;
                        SDL_zero(st.exec);
                    }
                    nr_replay_draws = nr_replay_opaque_draws = nr_replay_semi_tex_draws = nr_replay_copies = nr_replay_copy_pixels = 0;
                    nr_replay_copy_tex = nr_replay_copy_clut = nr_replay_copy_mask = nr_replay_copy_rcopy = 0;
                }
            }
#ifdef __linux__
            {
                static Uint64 last;
                static int status = -1;
                static float room = -1.0f;
                int cpu = sched_getcpu();
                if (!last || now - last >= 10000000000ull) { nr_thermal(&status, &room); last = now; }
                NR_INFO("panas", "status %d headroom %.2f | core %d di %ld/%ld MHz", status, (double)room, cpu,
                        nr_cpu_khz(cpu, "scaling_cur_freq") / 1000, nr_cpu_khz(cpu, "cpuinfo_max_freq") / 1000);
            }
#endif
            st.prims = a.p->gpu.prims; st.flips = a.p->gpu.flips;
            SDL_zero(st.emu); SDL_zero(st.img); SDL_zero(st.pres); SDL_zero(st.work);
            st.slow = st.starved = 0; st.cmds = 0;
            mark = now; frames = 0;
        }
        tick++;
        next += step;
        if (now < next) SDL_DelayNS(next - now);
        else if (now - next > 2 * step) next = now; /* telat lebih dari 2 frame: jangan dikejar */
    }
#ifdef __ANDROID__
    adpf_shutdown();
#endif
    if (au) SDL_DestroyAudioStream(au);
    if (gpu) { vb.shutdown(&vb); nr_canvas_free(&cv); }
    nr_app_shutdown(&a);
    dbg_close();
    SDL_Quit();
    return 0;
}
