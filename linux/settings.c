// Linux port: the settings screen shown before the game starts (the Android launcher's game page has the same choices). Driven by the gamepad (d-pad or left
// stick to move and change, A or Start to pick) or the keyboard (arrows, Enter, Esc). The choices are kept in <game folder>/settings.txt and become the host's
// switches before it starts:
//   Resolution        the window's size: Native (fullscreen at the display's size; under Steam's gamescope its game resolution), or a fixed size that the
//                     compositor scales to the screen. The swapchain, and so the present, follows it
//   Console mode      Docked (DM_OPMODE=1: the game's console render profile, Skyrim draws 1600x900) or Handheld (DM_OPMODE=0: 1280x720)
//   Resolution scale  DM_RES_SCALE: the game's render targets drawn larger or smaller than the game asks (dm/gfx/vk_android/vka_resscale.inc)
//   Scaler            the present's filter from the game's picture to the window: Bilinear, Nearest (DM_VK_PRESENT_NEAREST=1) or FSR 1 (DM_VK_FSR=1)
//   Rumble            DM_RUMBLE=0 turns the controller's vibration off
// DM_SKIP_SETTINGS=1 starts the game with the saved choices without showing the screen (scripted runs).
#include <SDL3/SDL.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name, *key, *const *vals; int n, cur; const char *note; } row_t;
static const char *const RES[] = {"Native", "1920x1080", "1600x900", "1280x720", "960x540"};
static const char *const MODE[] = {"Docked", "Handheld"};
static const char *const SCALE[] = {"0.5x", "0.75x", "1x", "1.25x", "1.5x", "2x"};
static const char *const SCALE_V[] = {"0.5", "0.75", "1", "1.25", "1.5", "2"};
static const char *const SCALER[] = {"Bilinear", "Nearest", "FSR 1"};
static const char *const ONOFF[] = {"On", "Off"};
static row_t g_rows[] = {
    {"Resolution", "resolution", RES, 5, 0, "The window's size. Native fills the screen (under Steam: its game resolution)."},
    {"Console mode", "mode", MODE, 2, 0, "Docked draws 1600x900, Handheld 1280x720, as the Switch does."},
    {"Resolution scale", "scale", SCALE, 6, 2, "The game's picture drawn larger or smaller. Above 1x: sharper, heavier."},
    {"Scaler", "scaler", SCALER, 3, 0, "How the picture is scaled to the window."},
    {"Rumble", "rumble", ONOFF, 2, 0, "Controller vibration."},
};
enum { NROWS = sizeof g_rows / sizeof *g_rows, ROW_START = NROWS, ROW_QUIT, NITEMS };

static void path_of(char *out, size_t n, const char *root) { snprintf(out, n, "%s/settings.txt", root); }
static void load(const char *root) {
    char p[PATH_MAX + 16], line[256]; path_of(p, sizeof p, root);
    FILE *f = fopen(p, "r"); if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0; char *eq = strchr(line, '='); if (!eq) continue; *eq = 0;
        for (int r = 0; r < NROWS; r++) if (!strcmp(line, g_rows[r].key)) for (int i = 0; i < g_rows[r].n; i++) if (!strcmp(eq + 1, g_rows[r].vals[i])) g_rows[r].cur = i;
    }
    fclose(f);
}
static void save(const char *root) {
    char p[PATH_MAX + 16]; path_of(p, sizeof p, root);
    FILE *f = fopen(p, "w"); if (!f) { fprintf(stderr, "[RED] linux settings: cannot write %s\n", p); return; }
    fprintf(f, "# Peanuts Native (Linux) settings, written by the settings screen\n");
    for (int r = 0; r < NROWS; r++) fprintf(f, "%s=%s\n", g_rows[r].key, g_rows[r].vals[g_rows[r].cur]);
    fclose(f);
}
// The host's switches from the choices (set before the host starts; a line for the same key in env.txt is read before this and is overridden)
static void apply(int *win_w, int *win_h, int *fullscreen) {
    const char *res = RES[g_rows[0].cur];
    if (!strcmp(res, "Native")) { *fullscreen = 1; *win_w = 1280; *win_h = 720; }
    else { *fullscreen = 0; sscanf(res, "%dx%d", win_w, win_h); }
    setenv("DM_OPMODE", g_rows[1].cur == 0 ? "1" : "0", 1);
    if (g_rows[2].cur != 2) setenv("DM_RES_SCALE", SCALE_V[g_rows[2].cur], 1); else unsetenv("DM_RES_SCALE");
    setenv("DM_VK_PRESENT_NEAREST", g_rows[3].cur == 1 ? "1" : "0", 1);
    setenv("DM_VK_FSR", g_rows[3].cur == 2 ? "1" : "0", 1);
    setenv("DM_RUMBLE", g_rows[4].cur == 0 ? "1" : "0", 1);
    fprintf(stderr, "linux settings: resolution %s, %s, resolution scale %s, scaler %s, rumble %s\n", res, MODE[g_rows[1].cur], SCALE[g_rows[2].cur], SCALER[g_rows[3].cur], ONOFF[g_rows[4].cur]);
}

static void text(SDL_Renderer *r, float x, float y, const char *s, Uint8 cr, Uint8 cg, Uint8 cb) { SDL_SetRenderDrawColor(r, cr, cg, cb, 255); SDL_RenderDebugText(r, x, y, s); }
static void draw(SDL_Renderer *r, int sel, const char *title) {
    const float W = 480, H = 270;   // the logical screen: SDL's 8x8 debug font, scaled up to the window
    SDL_SetRenderDrawColor(r, 12, 14, 18, 255); SDL_RenderClear(r);
    text(r, 24, 18, title, 230, 220, 190);
    text(r, 24, 30, "Settings", 140, 140, 150);
    float y = 56;
    for (int i = 0; i < NITEMS; i++, y += 16) {
        int on = i == sel;
        if (i == ROW_START) y += 6;   // a gap between the choices and the actions
        if (on) { SDL_SetRenderDrawColor(r, 60, 66, 80, 255); SDL_FRect b = {16, y - 4, W - 32, 15}; SDL_RenderFillRect(r, &b); }
        Uint8 c = on ? 255 : 200;
        if (i < NROWS) {
            char v[64]; snprintf(v, sizeof v, "<  %s  >", g_rows[i].vals[g_rows[i].cur]);
            text(r, 24, y, g_rows[i].name, c, c, c);
            text(r, 220, y, v, on ? 255 : 170, on ? 220 : 170, on ? 120 : 170);
        } else {
            text(r, 24, y, i == ROW_START ? "Start game" : "Quit", on ? 140 : 120, on ? 230 : 190, on ? 140 : 120);
        }
    }
    const char *note = sel < NROWS ? g_rows[sel].note : sel == ROW_START ? "Starts the game with these settings." : "Closes without starting.";
    text(r, 24, H - 40, note, 150, 150, 160);
    text(r, 24, H - 22, "D-pad: choose and change    A / Start: pick", 110, 110, 120);
}

// 1: start the game; 0: quit. win_w / win_h / fullscreen: the game window to make
int dm_linux_settings(const char *root, const char *title, int *win_w, int *win_h, int *fullscreen) {
    load(root);
    const char *skip = getenv("DM_SKIP_SETTINGS");
    if (skip && atoi(skip)) { apply(win_w, win_h, fullscreen); return 1; }
    SDL_Window *w = NULL; SDL_Renderer *r = NULL;
    if (!SDL_CreateWindowAndRenderer("Peanuts Native settings", 1280, 720, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY, &w, &r)) {
        fprintf(stderr, "[RED] linux settings: no window (%s): the saved settings are used\n", SDL_GetError()); apply(win_w, win_h, fullscreen); return 1; }
    SDL_SetRenderLogicalPresentation(r, 480, 270, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderVSync(r, 1); SDL_HideCursor();
    int n = 0; SDL_JoystickID *ids = SDL_GetGamepads(&n); SDL_Gamepad *pads[8] = {0};
    for (int i = 0; ids && i < n && i < 8; i++) pads[i] = SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
    int sel = ROW_START, done = -1; Uint64 next_move = 0;
    while (done < 0) {
        SDL_Event ev; int dy = 0, dx = 0, pick = 0;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) done = 0;
            else if (ev.type == SDL_EVENT_GAMEPAD_ADDED) { for (int i = 0; i < 8; i++) if (!pads[i]) { pads[i] = SDL_OpenGamepad(ev.gdevice.which); break; } }
            else if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) switch (ev.gbutton.button) {
                case SDL_GAMEPAD_BUTTON_DPAD_UP: dy = -1; break; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: dy = 1; break;
                case SDL_GAMEPAD_BUTTON_DPAD_LEFT: dx = -1; break; case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: dx = 1; break;
                case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_START: pick = 1; break;   // A on the Retroid (right, as on a Switch), or Start
                default: break; }
            else if (ev.type == SDL_EVENT_KEY_DOWN) switch (ev.key.scancode) {
                case SDL_SCANCODE_UP: dy = -1; break; case SDL_SCANCODE_DOWN: dy = 1; break; case SDL_SCANCODE_LEFT: dx = -1; break; case SDL_SCANCODE_RIGHT: dx = 1; break;
                case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: pick = 1; break; case SDL_SCANCODE_ESCAPE: done = 0; break;
                default: break; }
        }
        // the left stick, with a repeat while held
        Uint64 now = SDL_GetTicks();
        for (int i = 0; i < 8 && !dx && !dy; i++) if (pads[i] && now >= next_move) {
            int sx = SDL_GetGamepadAxis(pads[i], SDL_GAMEPAD_AXIS_LEFTX), sy = SDL_GetGamepadAxis(pads[i], SDL_GAMEPAD_AXIS_LEFTY);
            if (sy < -20000) dy = -1; else if (sy > 20000) dy = 1; else if (sx < -20000) dx = -1; else if (sx > 20000) dx = 1;
            if (dx || dy) next_move = now + 220;
        }
        if (dy) sel = (sel + dy + NITEMS) % NITEMS;
        if (dx && sel < NROWS) g_rows[sel].cur = (g_rows[sel].cur + dx + g_rows[sel].n) % g_rows[sel].n;
        if (pick) { if (sel == ROW_START) done = 1; else if (sel == ROW_QUIT) done = 0; else g_rows[sel].cur = (g_rows[sel].cur + 1) % g_rows[sel].n; }
        draw(r, sel, title);
        const char *shot = getenv("DM_SETTINGS_SHOT");   // a test: the first frame drawn into this BMP, then quit (SDL_VIDEO_DRIVER=offscreen)
        if (shot && *shot) { SDL_Surface *sf = SDL_RenderReadPixels(r, NULL); if (sf) { SDL_SaveBMP(sf, shot); SDL_DestroySurface(sf); } done = 0; }
        SDL_RenderPresent(r);
    }
    for (int i = 0; i < 8; i++) if (pads[i]) SDL_CloseGamepad(pads[i]);
    SDL_DestroyRenderer(r); SDL_DestroyWindow(w);
    save(root);
    if (done) apply(win_w, win_h, fullscreen);
    return done;
}
