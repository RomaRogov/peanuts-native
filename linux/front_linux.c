// Linux port: the front end on SDL3, in place of the Android launcher (android/app: GameActivity, nxlaunch.c) and front_android.c. It runs under gamescope on
// Linux handhelds (Armada, SteamOS-like sessions; started from Steam so Steam Input gives it the built-in controls) or in any Wayland / X11 desktop session.
//   peanuts-linux <game folder>
// The folder holds what the Android launcher keeps for a game: the game itself (a .nup, or a dump folder) and its pack in android-pack/ (scripts/pack_android.py's
// output, peanuts_build.py on a computer). What the launcher does at a game's start (GameActivity.start), done here:
//   - the paths the host reads: DM_ROMFS and the DLC links (pack.tsv's romfs / aoc rows), DM_SAVE, DM_TEMP, DM_ROOT, DM_CTL (live control lines), env.txt's
//     KEY=VALUE switches, and the log in <folder>/log.txt (the run before in log.prev.txt)
//   - one fullscreen Vulkan window (SDL_WINDOW_VULKAN) handed to the replay with nxhost_set_window, as the launcher hands its Surface (android_shim.c)
//   - the host's main (dm/host/main.c, built as dm_host_main) with {"nxhost", <pack>} on a thread with a 64 MB stack mapped here (nxlaunch.c's HOST_STACK)
//   - gamepads through the host's Android input interface (input_android.h): SDL3's buttons as Android key codes and its axes as MotionEvent axes, so the host's
//     own mapping (by position, DM_PAD_MAP, dead zone) applies; a keyboard as a second device for tests
//   - a settings screen first (settings.c: resolution, console mode, resolution scale, scaler, rumble)
//   - rumble on SDL's gamepad rumble, and a controller's gyroscope / accelerometer (SDL gamepad sensors) as the player's six-axis sensor
//   - Back + Start held for two seconds ends the game (the launcher's in-game panel has a quit; there is no panel here)
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../dm/host/android/input_android.h"
#include "../dm/gfx/vk_android/vk_android.h"
#include <android/native_window.h>

int dm_host_main(int argc, char **argv);   // dm/host/main.c, compiled with -Dmain=dm_host_main (linux/build.py)
ANativeWindow *dm_linux_window_wrap(SDL_Window *w);   // android_shim.c

static char g_root[PATH_MAX], g_pack[PATH_MAX + 32], g_name[256] = "Peanuts Native";
int dm_linux_settings(const char *root, const char *title, int *win_w, int *win_h, int *fullscreen);   // settings.c
static SDL_Window *g_win;

// ---- front.h, as front_android.c answers it ----
extern int g_swkbd_min_chars;   // hle_swkbd.c
int android_text_input(const char *title, const char *sub, const char *guide, const char *initial, int max_chars, int min_chars, char *out, int out_cap);
int android_user_select(const char *const *names, const int *offered, int n, int def);
int android_controller_support(const void *arg, int *count);
void front_run(void (*guest)(void)) { vka_pso_prepare_launch(); fprintf(stderr, "front end (Linux): the guest runs on this thread; presents go to the SDL window\n"); guest(); }
void *front_metal_layer(void) { return NULL; }
int front_screen_max_fps(void) { return 0; }
int front_screen_variable_refresh(void) { return 0; }
void front_screen_match(int fps) { (void)fps; }   // gamescope sets the panel's rate
void front_progress(const char *title, long done, long total) { (void)title; (void)done; (void)total; }
int front_text_input(const char *title, const char *sub, const char *guide, const char *initial, int max_chars, char *out, int out_cap) {
    return android_text_input(title, sub, guide, initial, max_chars, g_swkbd_min_chars > 0 ? g_swkbd_min_chars : 0, out, out_cap);
}
int front_user_select(const char *const *names, const int *offered, int n, int def) { return android_user_select(names, offered, n, def); }
int front_controller_support(const void *arg, int *count) { return android_controller_support(arg, count); }
// The software keyboard: no on-screen keyboard yet. The game's own text is taken as typed (Skyrim asks only for its character's name); DM_TEXT_INPUT names another
static int text_input(void *ctx, const char *title, const char *sub, const char *guide, const char *initial, int max_chars, int min_chars, char *out, int out_cap) {
    (void)ctx; (void)sub; (void)guide; (void)max_chars; (void)min_chars;
    const char *t = getenv("DM_TEXT_INPUT"); if (!t || !*t) t = initial && *initial ? initial : "Dovahkiin";
    fprintf(stderr, "linux: text entry \"%s\" answered with \"%s\" (no keyboard yet; DM_TEXT_INPUT sets the answer)\n", title ? title : "", t);
    snprintf(out, (size_t)out_cap, "%s", t); return 1;
}

// ---- input: SDL3 gamepads → Android key codes and MotionEvent axes ----
static int sdl_key(SDL_GamepadButton b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return AK_BUTTON_A; case SDL_GAMEPAD_BUTTON_EAST: return AK_BUTTON_B;   // Android names the face buttons by position as an Xbox pad
    case SDL_GAMEPAD_BUTTON_WEST: return AK_BUTTON_X; case SDL_GAMEPAD_BUTTON_NORTH: return AK_BUTTON_Y;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return AK_BUTTON_L1; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return AK_BUTTON_R1;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return AK_BUTTON_THUMBL; case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return AK_BUTTON_THUMBR;
    case SDL_GAMEPAD_BUTTON_START: return AK_BUTTON_START; case SDL_GAMEPAD_BUTTON_BACK: return AK_BUTTON_SELECT; case SDL_GAMEPAD_BUTTON_GUIDE: return AK_BUTTON_MODE;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return AK_DPAD_UP; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return AK_DPAD_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return AK_DPAD_LEFT; case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return AK_DPAD_RIGHT;
    default: return -1;
    }
}
static int sdl_axis(SDL_GamepadAxis a) {
    switch (a) {
    case SDL_GAMEPAD_AXIS_LEFTX: return AA_X; case SDL_GAMEPAD_AXIS_LEFTY: return AA_Y; case SDL_GAMEPAD_AXIS_RIGHTX: return AA_Z; case SDL_GAMEPAD_AXIS_RIGHTY: return AA_RZ;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return AA_LTRIGGER; case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return AA_RTRIGGER;
    default: return -1;
    }
}
// Android: sticks -1..1 with y down (as SDL), triggers 0..1. Steam's virtual gamepad stops short of the axis's end: the Retroid Pocket 5's sticks reached
// about ±30,700 of 32,767 pushed all the way round (the input trace), so full tilt was 94% and, after the dead zone, about 90%: the camera and walking felt slow.
// DM_PAD_STICK_FULL (default 30000) is the value taken as full tilt
static float axis_value(SDL_GamepadAxis a, Sint16 v) {
    if (a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) return v <= 0 ? 0.f : v / 32767.f;
    static float full = 0; if (!full) { const char *e = getenv("DM_PAD_STICK_FULL"); full = e && atof(e) > 1000 ? (float)atof(e) : 30000.f; }
    float f = v / full; return f > 1 ? 1.f : f < -1 ? -1.f : f;
}
// The input trace (DM_PAD_TRACE=0 turns it off): each button change and each new extreme of an axis, as SDL gives them, at most 400 lines a run
static int trace_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_PAD_TRACE"); v = !(e && !atoi(e)); } return v; }
static int g_trace_n;
static void trace_button(int id, int b, int down) { if (trace_on() && g_trace_n < 400) { g_trace_n++; fprintf(stderr, "linux: pad %d button %s %s\n", id, SDL_GetGamepadStringForButton((SDL_GamepadButton)b), down ? "down" : "up"); } }
static void trace_axis(int id, int a, Sint16 v) {
    static int lo[SDL_GAMEPAD_AXIS_COUNT], hi[SDL_GAMEPAD_AXIS_COUNT];
    if (!trace_on() || a < 0 || a >= SDL_GAMEPAD_AXIS_COUNT || g_trace_n >= 400) return;
    if (v < lo[a] - 1500 || (v < lo[a] && v <= -32000)) { lo[a] = v; g_trace_n++; fprintf(stderr, "linux: pad %d axis %s new low %d\n", id, SDL_GetGamepadStringForAxis((SDL_GamepadAxis)a), v); }
    if (v > hi[a] + 1500 || (v > hi[a] && v >= 32000)) { hi[a] = v; g_trace_n++; fprintf(stderr, "linux: pad %d axis %s new high %d\n", id, SDL_GetGamepadStringForAxis((SDL_GamepadAxis)a), v); }
}
static uint64_t g_quit_since; static int g_back, g_start;
static void quit_check(void) {
    uint64_t now = SDL_GetTicks();
    if (g_back && g_start) { if (!g_quit_since) g_quit_since = now; else if (now - g_quit_since > 2000) { fprintf(stderr, "linux: quit (Back + Start)\n"); _exit(0); } }
    else g_quit_since = 0;
}
// The open gamepads, for rumble (by the player the host gave each) and motion (the last accelerometer sample, sent with each gyroscope one)
static _Atomic int g_motion_dev = -1;   // the SDL id of player 1's gamepad: the device whose player gets the Deck controller's motion (deck_motion_thread)
enum { NPADS = 8 };
static struct { SDL_JoystickID id; SDL_Gamepad *p; float acc[3]; int has_acc; } g_pads[NPADS];
static SDL_Mutex *g_pads_mu;
// Rumble (input_android.h nxhost_rumble_callback): the host's HD Rumble, already reduced to an intensity and a sharpness per player, as SDL's two motors:
// the low-frequency one takes the intensity less what is sharp, the high-frequency one the intensity weighted to the sharp part. Under Steam the virtual
// gamepad passes it to InputPlumber, which drives the handheld's motor. DM_RUMBLE=0 turns it off (input_android.c)
static void rumble(void *ctx, int player, float intensity, float sharpness) {
    (void)ctx; static int said;
    SDL_LockMutex(g_pads_mu);
    for (int i = 0; i < NPADS; i++) if (g_pads[i].p && nxhost_input_device_player((int)g_pads[i].id) == player) {
        float lo = intensity * (1.f - 0.5f * sharpness), hi = intensity * (0.5f + 0.5f * sharpness);
        bool ok = SDL_RumbleGamepad(g_pads[i].p, (Uint16)(lo * 65535.f), (Uint16)(hi * 65535.f), intensity > 0 ? 10000 : 0);
        if (!said++) fprintf(stderr, "linux: rumble player %d: %s%s\n", player + 1, ok ? "sent to " : "refused: ", ok ? SDL_GetGamepadName(g_pads[i].p) : SDL_GetError());
    }
    SDL_UnlockMutex(g_pads_mu);
}
static void pad_added(SDL_JoystickID id) {
    SDL_Gamepad *p = SDL_OpenGamepad(id); if (!p) return;
    SDL_LockMutex(g_pads_mu);
    for (int i = 0; i < NPADS; i++) if (!g_pads[i].p || g_pads[i].id == id) { g_pads[i].id = id; g_pads[i].p = p; g_pads[i].has_acc = 0; break; }
    SDL_UnlockMutex(g_pads_mu);
    // Motion: the controller's own gyroscope and accelerometer when SDL sees them (Steam Deck-class controllers read through hidapi; Steam's virtual gamepad has none)
    int gyro = SDL_GamepadHasSensor(p, SDL_SENSOR_GYRO), acc = SDL_GamepadHasSensor(p, SDL_SENSOR_ACCEL);
    if (gyro) SDL_SetGamepadSensorEnabled(p, SDL_SENSOR_GYRO, true);
    if (acc) SDL_SetGamepadSensorEnabled(p, SDL_SENSOR_ACCEL, true);
    SDL_PropertiesID pr = SDL_GetGamepadProperties(p);
    fprintf(stderr, "linux: gamepad motion: gyroscope %s, accelerometer %s; rumble %s\n", gyro ? "yes" : "no", acc ? "yes" : "no",
            SDL_GetBooleanProperty(pr, SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false) ? "yes" : "no");
    const char *n = SDL_GetGamepadName(p);
    // The first gamepad is player 1: a handheld game reads player 1 only, and one with more controllers than it wants opens the controller applet again and
    // again (Skyrim: "0 to 1 players wanted, 2 connected" while the keyboard held player 1)
    static int first = 1; if (first) atomic_store(&g_motion_dev, (int)id);
    int player = first ? nxhost_input_device_first((int)id, n ? n : "gamepad") : nxhost_input_device_added((int)id, n ? n : "gamepad", 0); first = 0;
    fprintf(stderr, "linux: gamepad %s (device %d) is player %d\n", n ? n : "?", (int)id, player + 1);
    char *map = SDL_GetGamepadMapping(p); fprintf(stderr, "linux: gamepad mapping %s\n", map ? map : "(none)"); SDL_free(map);
}
// Keyboard (a desktop session, tests), as device 0x7fff0000 once a key of it is pressed: WASD left stick, arrows right stick, K/J/I/U = Xbox A/B/X/Y positions, Q/E = L1/R1, Z/C = L2/R2,
// Enter = Start, Backspace = Select, Tab/R = the stick buttons, T/G/F/H = the d-pad
enum { KBD = 0x7fff0000 };
static int kbd_key(SDL_Scancode s) {
    switch (s) {
    case SDL_SCANCODE_K: return AK_BUTTON_A; case SDL_SCANCODE_J: return AK_BUTTON_B; case SDL_SCANCODE_U: return AK_BUTTON_X; case SDL_SCANCODE_I: return AK_BUTTON_Y;
    case SDL_SCANCODE_Q: return AK_BUTTON_L1; case SDL_SCANCODE_E: return AK_BUTTON_R1; case SDL_SCANCODE_Z: return AK_BUTTON_L2; case SDL_SCANCODE_C: return AK_BUTTON_R2;
    case SDL_SCANCODE_RETURN: return AK_BUTTON_START; case SDL_SCANCODE_BACKSPACE: return AK_BUTTON_SELECT; case SDL_SCANCODE_TAB: return AK_BUTTON_THUMBL; case SDL_SCANCODE_R: return AK_BUTTON_THUMBR;
    case SDL_SCANCODE_T: return AK_DPAD_UP; case SDL_SCANCODE_G: return AK_DPAD_DOWN; case SDL_SCANCODE_F: return AK_DPAD_LEFT; case SDL_SCANCODE_H: return AK_DPAD_RIGHT;
    default: return -1;
    }
}
static void kbd_sticks(void) {
    const bool *k = SDL_GetKeyboardState(NULL);
    int ax[4] = {AA_X, AA_Y, AA_Z, AA_RZ};
    float v[4] = {(float)(k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A]), (float)(k[SDL_SCANCODE_S] - k[SDL_SCANCODE_W]),
                  (float)(k[SDL_SCANCODE_RIGHT] - k[SDL_SCANCODE_LEFT]), (float)(k[SDL_SCANCODE_DOWN] - k[SDL_SCANCODE_UP])};
    nxhost_input_axes(KBD, ax, v, 4);
}

// ---- motion from the Steam Deck controller InputPlumber emulates ----
// Under Steam the game's gamepad is Steam's virtual one, an Xbox pad with no motion sensors (SDL reports none), and SDL does not take InputPlumber's
// emulated Deck controller as a gamepad (uhid, 28de:12f0, "Generic Steam Controller"). Steam reads the handheld's gyroscope from that device's reports, so
// this does too, beside Steam (hidraw reads are not exclusive), and gives it to player 1 as the six-axis sensor: the Deck's state report (type 0x09, 64
// bytes, about 450 a second) holds the accelerometer at +24 and the gyroscope at +30 (int16 x, y, z), 16384 per g and 16.384 per degree a second, in the
// Deck's frame, which SDL's Steam Deck driver turns into its own as (x, z, -y): the same is done here. DM_DECK_MOTION=0 turns it off
static void *deck_motion_thread(void *a) {
    (void)a; char path[64] = "";
    for (int i = 0; i < 16 && !path[0]; i++) {   // the hidraw node of a Valve device that is not a keyboard or mouse
        char ue[96], line[256]; snprintf(ue, sizeof ue, "/sys/class/hidraw/hidraw%d/device/uevent", i);
        FILE *f = fopen(ue, "r"); if (!f) continue;
        int valve = 0; while (fgets(line, sizeof line, f)) if (!strncmp(line, "HID_ID=", 7) && strstr(line, ":000028DE:")) valve = 1;
        fclose(f); if (valve) snprintf(path, sizeof path, "/dev/hidraw%d", i);
    }
    if (!path[0]) { fprintf(stderr, "linux: no Steam controller hidraw device: no motion from it\n"); return NULL; }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { fprintf(stderr, "[RED] linux: motion: cannot open %s: %s\n", path, strerror(errno)); return NULL; }
    fprintf(stderr, "linux: motion from the Steam Deck controller's reports (%s)\n", path);
    uint8_t b[64]; uint64_t n = 0, sat = 0; int said = 0;
    const float G = 9.80665f / 16384.f, R = (float)(3.14159265358979 / 180.0) / 16.384f;
    for (;;) {
        ssize_t k = read(fd, b, sizeof b);
        if (k < 0) { if (errno == EINTR) continue; fprintf(stderr, "[RED] linux: motion: read %s: %s\n", path, strerror(errno)); break; }
        if (k < 36 || b[2] != 0x09) continue;
        int16_t v[6]; memcpy(v, b + 24, sizeof v);
        float acc[3] = {v[0] * G, v[2] * G, -v[1] * G}, gyr[3] = {v[3] * R, v[5] * R, -v[4] * R};
        if ((v[0] == -32768 || v[0] == 32767) && (v[1] == -32768 || v[1] == 32767)) sat++;
        if (++n == 2000 && sat > 1800 && !said++)
            fprintf(stderr, "[RED] linux: motion: the Deck controller's accelerometer sits at its limits: its values are converted twice (rp5-imu-bridge's RP5_IMU_UNITS=deck under "
                            "InputPlumber 0.83+, which converts to the Deck's units itself: RP5_IMU_UNITS=si in /var/lib/rp5-sensors/imu.conf)\n");
        int dev = atomic_load(&g_motion_dev);
        if (dev >= 0) nxhost_input_motion(dev, acc, gyr);
    }
    close(fd); return NULL;
}

// ---- setup ----
static void env_file(const char *path) {   // KEY=VALUE per line (# comments), as the launcher's env.txt
    FILE *f = fopen(path, "r"); char line[2048];
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *e = line + strlen(line); while (e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
        if (!line[0] || line[0] == '#') continue;
        char *eq = strchr(line, '='); if (!eq) continue; *eq = 0;
        setenv(line, eq + 1, 1);
    }
    fclose(f);
}
static void sub(char *out, size_t n, const char *leaf) { snprintf(out, n, "%s/%s", g_root, leaf); }
// pack.tsv: the RomFS (a folder or "<file>.nup:<selector>/romfs", relative to the game folder) and the DLC ("aoc <index> <path>"), as Pack.java reads them
static int read_pack(void) {
    char p[PATH_MAX + 64]; snprintf(p, sizeof p, "%s/pack.tsv", g_pack);
    FILE *f = fopen(p, "r"); if (!f) { fprintf(stderr, "[RED] linux: no %s: the game folder needs its pack in android-pack/ (scripts/pack_android.py)\n", p); return 0; }
    char line[4096], aoc[PATH_MAX + 16]; sub(aoc, sizeof aoc, "aoc"); mkdir(aoc, 0700);
    int romfs = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *t1 = strchr(line, '\t'); if (!t1) continue; *t1++ = 0;
        if (!strcmp(line, "name")) snprintf(g_name, sizeof g_name, "%s", t1);
        else if (!strcmp(line, "romfs")) { char v[PATH_MAX * 2]; snprintf(v, sizeof v, "%s/%s", g_root, t1); setenv("DM_ROMFS", v, 0); romfs = 1; }
        else if (!strcmp(line, "aoc")) {   // DM_AOC_DIR/<index>.nup → the .nup, or DM_AOC_DIR/<index> → a DLC's RomFS folder (Pack.aocLinks)
            char *t2 = strchr(t1, '\t'); if (!t2) continue; *t2++ = 0;
            char *colon = strstr(t2, ".nup:"), target[PATH_MAX * 2], at[PATH_MAX * 2];
            if (colon) { colon[4] = 0; snprintf(at, sizeof at, "%s/%s.nup", aoc, t1); } else snprintf(at, sizeof at, "%s/%s", aoc, t1);
            snprintf(target, sizeof target, "%s/%s", g_root, t2);
            unlink(at); if (symlink(target, at)) fprintf(stderr, "[RED] linux: DLC %s: cannot link %s -> %s: %s\n", t1, at, target, strerror(errno));
        }
    }
    fclose(f); setenv("DM_AOC_DIR", aoc, 0);
    return romfs;
}
static void setup_paths(const char *root) {
    char p[PATH_MAX + 64], prev[PATH_MAX + 64];
    if (!realpath(root, g_root)) snprintf(g_root, sizeof g_root, "%s", root);
    sub(p, sizeof p, "log.txt"); sub(prev, sizeof prev, "log.prev.txt"); rename(p, prev);
    if (!getenv("DM_LOG_STDERR")) { if (!freopen(p, "w", stderr)) fprintf(stdout, "cannot write %s\n", p); else dup2(fileno(stderr), 1); }
    setvbuf(stderr, NULL, _IONBF, 0); setvbuf(stdout, NULL, _IOLBF, 0);
    sub(g_pack, sizeof g_pack, "android-pack");
    sub(p, sizeof p, "save"); mkdir(p, 0700); setenv("DM_SAVE", p, 0);
    sub(p, sizeof p, "temp"); mkdir(p, 0700); setenv("DM_TEMP", p, 0);
    sub(p, sizeof p, "root"); mkdir(p, 0700); setenv("DM_ROOT", p, 0);
    sub(p, sizeof p, "ctl.txt"); setenv("DM_CTL", p, 0);   // live control lines (android/TESTING.md "Live control"); DM_CTL= in env.txt turns it off
    sub(p, sizeof p, "env.txt"); env_file(p);
    if (!read_pack()) fprintf(stderr, "[RED] linux: pack.tsv names no RomFS\n");
}
static void *host_thread(void *a) {
    (void)a;
    char *argv[] = {"nxhost", g_pack, NULL};
    int rc = dm_host_main(2, argv);
    fprintf(stderr, "linux: the host returned %d: the game ended\n", rc);
    _exit(rc);
}
static void start_host(void) {   // a 64 MB stack mapped here with a guard page below it, as nxlaunch.c's host thread (svcQueryMemory reports exactly this range)
    size_t ssz = 64u << 20, guard = 64u << 10;
    uint8_t *stk = mmap(NULL, ssz + guard, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    pthread_attr_t at; pthread_attr_init(&at);
    if (stk != MAP_FAILED) { mprotect(stk, guard, PROT_NONE); pthread_attr_setstack(&at, stk + guard, ssz); } else pthread_attr_setstacksize(&at, ssz);
    pthread_t t; if (pthread_create(&t, &at, host_thread, NULL)) { fprintf(stderr, "[RED] linux: cannot start the host thread\n"); exit(1); }
    pthread_detach(t); pthread_attr_destroy(&at);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <game folder>  (the game's .nup or dump folder, and its pack in android-pack/)\n", argv[0]); return 2; }
    setup_paths(argv[1]);
    if (!getenv("SDL_VIDEO_DRIVER") && !getenv("SDL_VIDEODRIVER")) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO | SDL_INIT_EVENTS)) { fprintf(stderr, "[RED] SDL_Init: %s\n", SDL_GetError()); return 1; }
    if (!SDL_Vulkan_LoadLibrary("libvulkan.so.1")) fprintf(stderr, "[RED] SDL_Vulkan_LoadLibrary: %s\n", SDL_GetError());
    int ww = 1280, wh = 720, full = 1;
    if (!dm_linux_settings(g_root, g_name, &ww, &wh, &full)) { fprintf(stderr, "linux: quit from the settings screen\n"); return 0; }
    if (getenv("DM_WINDOWED") && atoi(getenv("DM_WINDOWED"))) full = 0;
    g_win = SDL_CreateWindow(g_name, ww, wh, SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY | (full ? SDL_WINDOW_FULLSCREEN : 0));
    if (!g_win) { fprintf(stderr, "[RED] SDL_CreateWindow: %s\n", SDL_GetError()); return 1; }
    SDL_HideCursor();
    { int w = 0, h = 0; SDL_GetWindowSizeInPixels(g_win, &w, &h);
      fprintf(stderr, "Peanuts Native on Linux (SDL %d.%d.%d, %s): window %dx%d, game folder %s, pack %s, RomFS %s\n", SDL_VERSIONNUM_MAJOR(SDL_GetVersion()),
              SDL_VERSIONNUM_MINOR(SDL_GetVersion()), SDL_VERSIONNUM_MICRO(SDL_GetVersion()), SDL_GetCurrentVideoDriver(), w, h, g_root, g_pack, getenv("DM_ROMFS")); }
    g_pads_mu = SDL_CreateMutex();
    nxhost_rumble_callback(rumble, NULL);
    nxhost_text_input_callback(text_input, NULL);
    // The host's radial dead zone stays at its 0.1 (DM_PAD_DEADZONE): 0.05 let the Retroid's sticks drift (the camera turned by itself)
    nxhost_set_window(dm_linux_window_wrap(g_win));
    { int n = 0; SDL_JoystickID *ids = SDL_GetGamepads(&n); for (int i = 0; ids && i < n; i++) pad_added(ids[i]); SDL_free(ids);
      if (!n) { int nj = 0; SDL_JoystickID *js = SDL_GetJoysticks(&nj);
        for (int i = 0; js && i < nj; i++) fprintf(stderr, "linux: joystick %s (no gamepad mapping)\n", SDL_GetJoystickNameForID(js[i]));
        SDL_free(js); fprintf(stderr, "[RED] linux: no gamepad: start the game from Steam (Add a Non-Steam Game: the launcher script) so Steam Input gives it the controls\n"); } }
    { const char *e = getenv("DM_DECK_MOTION"); pthread_t t;
      if (!(e && !atoi(e)) && !pthread_create(&t, NULL, deck_motion_thread, NULL)) pthread_detach(t); }
    start_host();
    for (;;) {   // the main thread: SDL's events; the host and the replay have threads of their own
        SDL_Event ev; int kbd_moved = 0;
        while (SDL_WaitEventTimeout(&ev, 8)) {
            switch (ev.type) {
            case SDL_EVENT_QUIT: fprintf(stderr, "linux: quit (window closed)\n"); _exit(0);
            case SDL_EVENT_GAMEPAD_ADDED: pad_added(ev.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: {
                SDL_LockMutex(g_pads_mu);
                for (int i = 0; i < NPADS; i++) if (g_pads[i].p && g_pads[i].id == ev.gdevice.which) { SDL_CloseGamepad(g_pads[i].p); g_pads[i].p = NULL; }
                SDL_UnlockMutex(g_pads_mu);
                nxhost_input_device_removed((int)ev.gdevice.which); break; }
            case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:   // SDL's frame is Android's (X right, Y up, Z toward the player; m/s², rad/s): nxhost_input_motion takes it as it is
                for (int i = 0; i < NPADS; i++) if (g_pads[i].p && g_pads[i].id == ev.gsensor.which) {
                    if (ev.gsensor.sensor == SDL_SENSOR_ACCEL) { memcpy(g_pads[i].acc, ev.gsensor.data, sizeof g_pads[i].acc); g_pads[i].has_acc = 1; }
                    else if (ev.gsensor.sensor == SDL_SENSOR_GYRO) {
                        static const float g1[3] = {0, 9.80665f, 0};   // no accelerometer: the pad held level
                        nxhost_input_motion((int)ev.gsensor.which, g_pads[i].has_acc ? g_pads[i].acc : g1, ev.gsensor.data);
                    }
                }
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
                int down = ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN, k = sdl_key((SDL_GamepadButton)ev.gbutton.button);
                if (ev.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) g_back = down;
                if (ev.gbutton.button == SDL_GAMEPAD_BUTTON_START) g_start = down;
                trace_button((int)ev.gbutton.which, ev.gbutton.button, down);
                if (k >= 0) nxhost_input_key((int)ev.gbutton.which, k, down);
                break; }
            case SDL_EVENT_GAMEPAD_AXIS_MOTION: { int a = sdl_axis((SDL_GamepadAxis)ev.gaxis.axis); trace_axis((int)ev.gaxis.which, ev.gaxis.axis, ev.gaxis.value);
                if (a >= 0) { float v = axis_value((SDL_GamepadAxis)ev.gaxis.axis, ev.gaxis.value); nxhost_input_axes((int)ev.gaxis.which, &a, &v, 1); }
                break; }
            case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: { int k = kbd_key(ev.key.scancode);
                static int kbd_on; if (!kbd_on && k >= 0) { kbd_on = 1; nxhost_input_device_added(KBD, "keyboard", 0); }   // a player only once it is used
                if (k >= 0 && !ev.key.repeat) nxhost_input_key(KBD, k, ev.type == SDL_EVENT_KEY_DOWN);
                kbd_moved = 1; break; }
            case SDL_EVENT_WINDOW_FOCUS_LOST: nxhost_lifecycle(0); break;   // onPause: held buttons let go, the game told OutOfFocus; it keeps running (Steam's overlay)
            case SDL_EVENT_WINDOW_FOCUS_GAINED: nxhost_lifecycle(3); break;   // onResume: InFocus again
            default: break;
            }
        }
        if (kbd_moved) kbd_sticks();
        quit_check();
    }
}
