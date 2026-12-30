/* Frontend Android: gambar (software), suara, tombol sentuh dan gamepad. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdlib.h>
#include "app/app.h"
#include "common/paths.h"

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

static void draw(SDL_Renderer *ren, SDL_Texture *tex, int pw, int ph, u16 down, float fps)
{
    int w, h, i;
    SDL_FRect src = { 0, 0, (float)pw, (float)ph }, dst;
    SDL_GetRenderOutputSize(ren, &w, &h);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    dst.h = (float)h; dst.w = h * 4.0f / 3.0f;
    if (dst.w > w) { dst.w = (float)w; dst.h = w * 0.75f; }
    dst.x = (w - dst.w) / 2; dst.y = (h - dst.h) / 2;
    if (tex) SDL_RenderTexture(ren, tex, &src, &dst);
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
    SDL_SetRenderScale(ren, 3, 3);
    SDL_RenderDebugTextFormat(ren, w / 6.0f - 24, 2, "%.0f fps", fps);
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

    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "NASCAR Rumble",
        "Pilih file .bin disc NASCAR Rumble USA (SLUS-01068) milik kamu.", NULL);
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
#endif

int main(int argc, char **argv)
{
    static nr_app a;
    static s16 pcm[4096 * 2];
    char disc[1024], logf[1024];
    char *args[2];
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
    bool run = true;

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
    (void)argc; (void)argv;
    win = SDL_CreateWindow("NASCAR Rumble", 960, 540, SDL_WINDOW_FULLSCREEN);
    ren = win ? SDL_CreateRenderer(win, NULL) : NULL;
    if (!ren) { SDL_Quit(); return 1; }
#ifdef __ANDROID__
    if (!SDL_GetPathInfo(disc, NULL) && !import_disc(ren, home, disc)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NASCAR Rumble", "Disc belum dipilih atau bukan file .bin yang valid. Buka lagi untuk mencoba.", NULL);
        SDL_Quit();
        return 1;
    }
#endif
    SDL_snprintf(logf, sizeof(logf), "%s/nrengine.log", home);
    nr_paths_init();
    nr_log_set_file(logf);
    nr_options_default(&a.opt);
    args[0] = "nrengine"; args[1] = disc;
    if (!nr_options_parse(&a.opt, 2, args) || !nr_app_start(&a)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NASCAR Rumble", "Game gagal dimulai: disc tidak cocok atau rusak. Buka lagi untuk memilih disc.", NULL);
#ifdef __ANDROID__
        SDL_RemovePath(disc); /* supaya bisa memilih ulang */
#endif
        nr_app_shutdown(&a);
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    au = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (au) SDL_ResumeAudioStreamDevice(au);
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
            else if (e.type == SDL_EVENT_WILL_ENTER_BACKGROUND) hle_flush_memcards(a.p);
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && e.gdevice.which == SDL_GetGamepadID(pad)) { SDL_CloseGamepad(pad); pad = NULL; }
        }
        SDL_GetRenderOutputSize(ren, &w, &h);
        down = read_touch(w, h) | read_gamepad(pad);
        a.pad_pressed[0] = down;
        { extern bool nr_ws_hud_corners; nr_ws_hud_corners = (pad != NULL); }
        nr_app_frame(&a);
        /* Android bisa mematikan aplikasi kapan saja: simpan memory card tiap ~2 detik
         * (hanya menulis kalau isinya berubah) */
        if (a.frame % 120 == 0) hle_flush_memcards(a.p);

        n = spu_pull_audio(a.p, pcm, 4096);
        /* buang sampel kalau antrean lebih dari ~150 ms agar suara tidak telat */
        if (au && n && SDL_GetAudioStreamQueued(au) < 44100 * 4 * 15 / 100) SDL_PutAudioStreamData(au, pcm, (int)n * 4);

        px = nr_app_picture(&a, &pw, &ph, &nh);
        if (px && pw > 0 && ph > 0) {
            if (pw > tw || ph > th) {
                if (tex) SDL_DestroyTexture(tex);
                tw = pw > 1024 ? pw : 1024; th = ph > 512 ? ph : 512;
                tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XBGR8888, SDL_TEXTUREACCESS_STREAMING, tw, th);
            }
            if (tex) { SDL_Rect r = { 0, 0, pw, ph }; SDL_UpdateTexture(tex, &r, px, pw * 4); }
        }
        draw(ren, tex, pw, ph, down, fps);

        now = SDL_GetTicksNS();
        if (++frames == 60) { fps = (float)(60e9 / (double)(now - mark)); mark = now; frames = 0; NR_INFO("perf", "%.1f fps", fps); }
        next += step;
        if (now < next) SDL_DelayNS(next - now);
        else if (now - next > 250000000u) next = now;
    }
    if (au) SDL_DestroyAudioStream(au);
    nr_app_shutdown(&a);
    SDL_Quit();
    return 0;
}
