/*
 * Zerocart - desktop front-end using SDL2 (zlib license, linked, not vendored)
 *
 *   zerocart [ROM] [--scale N] [--fullscreen] [--vsync] [--mute] [--frames N]
 *
 * Everything else is in the in-window menu (Esc, a right click, or the
 * gamepad's Guide button / Back+Start). Default keys: arrows = D-pad,
 * X = A, Z = B, Enter = Start, Right Shift = Select; P pause, F5 reset,
 * Tab (hold) fast-forward, F12 screenshot, F11 or Alt+Enter fullscreen.
 * All of them can be changed in Controls, and settings are saved between
 * runs. A ROM can also be dropped onto the window.
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "png.h"

/* NTSC: 1789772.7 CPU cycles per second / 29780.5 cycles per frame. */
#define FRAME_RATE 60.0988
#define FAST_FORWARD_SPEED 4

/* Audio: keep about 50 ms queued; nudge the sample rate to hold it there. */
#define AUDIO_RATE 48000
#define AUDIO_TARGET_QUEUE (AUDIO_RATE / 20)
#define AUDIO_MAX_QUEUE (AUDIO_RATE / 5)
#define AUDIO_MAX_ADJUST 0.005

#define TOAST_MS 2500
#define NAV_REPEAT_DELAY 350
#define NAV_REPEAT_RATE 70
#define STICK_THRESHOLD 20000

/* The console is ~200 KB, so the app state is static, not on the stack. */
static app g_app;

/* ------------------------------------------------------------------------ */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------ */

static unsigned char *read_file(const char *path, size_t *size)
{
    SDL_RWops *f = SDL_RWFromFile(path, "rb");
    unsigned char *data;
    Sint64 len;

    if (!f)
        return NULL;
    len = SDL_RWsize(f);
    if (len <= 0 || len > 64 * 1024 * 1024) {
        SDL_RWclose(f);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)len);
    if (data && SDL_RWread(f, data, 1, (size_t)len) != (size_t)len) {
        free(data);
        data = NULL;
    }
    SDL_RWclose(f);
    *size = (size_t)len;
    return data;
}

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    if (backslash && (!slash || backslash > slash))
        slash = backslash;
    return slash ? slash + 1 : path;
}

void app_toast(app *a, const char *line1, const char *line2)
{
    snprintf(a->toast, sizeof a->toast, "%s", line1);
    snprintf(a->toast2, sizeof a->toast2, "%s", line2 ? line2 : "");
    a->toast_until = SDL_GetTicks() + TOAST_MS;
}

static void update_title(app *a)
{
    char title[320];
    if (a->rom)
        snprintf(title, sizeof title, "Zerocart - %s%s", a->rom_name,
                 a->paused ? " (paused)" : "");
    else
        snprintf(title, sizeof title, "Zerocart");
    SDL_SetWindowTitle(a->window, title);
}

/* Writes the settings file. A value given on the command line is only for
 * this run, so while it is still in effect the file keeps its old value. */
static void save_settings(app *a)
{
    static settings out;
    if (a->settings_path[0]) {
        out = a->cfg;
        if (a->saved_scale >= 0 && out.scale == a->cfg_cli_scale)
            out.scale = a->saved_scale;
        if (a->saved_fullscreen >= 0 && out.fullscreen == 1)
            out.fullscreen = a->saved_fullscreen;
        if (a->saved_mute >= 0 && out.mute == 1)
            out.mute = a->saved_mute;
        settings_save(&out, a->settings_path);
    }
    a->cfg_dirty = 0;
}

/* ------------------------------------------------------------------------ */
/* ROMs                                                                      */
/* ------------------------------------------------------------------------ */

void app_apply_port2(app *a)
{
    if (!a->rom)
        return;
    nes_plug_default_inputs(&a->console);
    if (a->cfg.port2 == PORT2_CONTROLLER) {
        nes_set_input(&a->console, NES_PORT_2, NES_INPUT_STANDARD);
        nes_set_input(&a->console, NES_PORT_EXPANSION, NES_INPUT_NONE);
    } else if (a->cfg.port2 == PORT2_PADDLE) {
        nes_set_input(&a->console, NES_PORT_2, NES_INPUT_VAUS);
    }
}

int app_load_rom(app *a, const char *path)
{
    static cart probe; /* checks the file without disturbing the running game */
    char dir[SETTINGS_PATH_MAX];
    size_t size = 0;
    unsigned char *data = read_file(path, &size);
    cart_result r;

    if (!data) {
        app_toast(a, "Can't read this file", base_name(path));
        return 0;
    }
    r = cart_load(&probe, data, size);
    if (r != CART_OK) {
        char why[128];
        if (r == CART_ERR_UNSUPPORTED_MAPPER)
            snprintf(why, sizeof why, "Mapper %u isn't supported yet", probe.mapper);
        else
            snprintf(why, sizeof why, "%s", cart_result_string(r));
        fprintf(stderr, "%s: %s\n", path, why);
        app_toast(a, base_name(path), why);
        free(data);
        return 0;
    }

    nes_init(&a->console);
    nes_load_rom(&a->console, data, size);
    nes_power(&a->console);
    nes_set_sample_rate(&a->console, AUDIO_RATE);
    if (a->audio)
        SDL_ClearQueuedAudio(a->audio);
    free(a->rom);
    a->rom = data;
    a->rom_size = size;
    snprintf(a->rom_path, sizeof a->rom_path, "%s", path);
    snprintf(a->rom_name, sizeof a->rom_name, "%s", base_name(path));
    a->paused = 0;
    a->paddle_position = (int)NES_PADDLE_RANGE / 2;
    app_apply_port2(a);

    settings_add_recent(&a->cfg, path);
    snprintf(dir, sizeof dir, "%s", path);
    files_parent(dir);
    snprintf(a->cfg.last_dir, sizeof a->cfg.last_dir, "%s", dir);
    a->cfg_dirty = 1;
    menu_close(a); /* also saves the settings */
    update_title(a);
    return 1;
}

void app_power_cycle(app *a)
{
    if (!a->rom)
        return;
    nes_power(&a->console);
    a->paddle_position = (int)NES_PADDLE_RANGE / 2;
}

/* ------------------------------------------------------------------------ */
/* Video                                                                     */
/* ------------------------------------------------------------------------ */

void app_apply_video(app *a)
{
    palette_settings p = palette_default_settings();
    int fullscreen = (SDL_GetWindowFlags(a->window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;

    p.hue = a->cfg.hue;
    p.saturation = a->cfg.saturation / 100.0;
    p.phase_skew = a->cfg.ppu_revision == PPU_2C02E ? PALETTE_SKEW_2C02E
                 : a->cfg.ppu_revision == PPU_IDEAL ? 0.0 : PALETTE_SKEW_2C02G;
    palette_generate(a->palette, &p);

    if (fullscreen != a->cfg.fullscreen)
        SDL_SetWindowFullscreen(a->window, a->cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (!a->cfg.fullscreen) {
        int w, h;
        SDL_GetWindowSize(a->window, &w, &h);
        if (w != PPU_WIDTH * a->cfg.scale || h != PPU_HEIGHT * a->cfg.scale)
            SDL_SetWindowSize(a->window, PPU_WIDTH * a->cfg.scale, PPU_HEIGHT * a->cfg.scale);
    }
}

static void toggle_fullscreen(app *a)
{
    a->cfg.fullscreen = !a->cfg.fullscreen;
    a->cfg_dirty = 1;
    app_apply_video(a);
}

/* The game's picture in 0x00RRGGBB, without any menu on top. */
static void game_picture(const app *a, uint32_t *out)
{
    unsigned i;
    for (i = 0; i < PPU_WIDTH * PPU_HEIGHT; i++)
        out[i] = a->palette[a->console.ppu.framebuffer[i] & 0x1FFu];
}

void app_screenshot(app *a)
{
    static uint32_t shot[PPU_WIDTH * PPU_HEIGHT];
    char dir[SETTINGS_PATH_MAX], name[300], path[SETTINGS_PATH_MAX + 320];
    char stem[256], stamp[32], *dot;
    time_t now = time(NULL);
    int n;

    if (!a->rom) {
        app_toast(a, "No game running", NULL);
        return;
    }
    if (a->cfg.screenshot_dir[0]) {
        snprintf(dir, sizeof dir, "%s", a->cfg.screenshot_dir);
    } else {
        char *pref = SDL_GetPrefPath("cc0-nes", "Zerocart");
        if (!pref) {
            app_toast(a, "Screenshot failed", "no folder to save into");
            return;
        }
        files_join(dir, sizeof dir, pref, "screenshots");
        SDL_free(pref);
    }
    if (!files_make_dir(dir)) {
        app_toast(a, "Screenshot failed", "can't create the folder");
        return;
    }

    snprintf(stem, sizeof stem, "%s", a->rom_name);
    dot = strrchr(stem, '.');
    if (dot)
        *dot = '\0';
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&now));
    for (n = 1; n < 100; n++) {
        FILE *f;
        if (n == 1)
            snprintf(name, sizeof name, "%s-%s.png", stem, stamp);
        else
            snprintf(name, sizeof name, "%s-%s-%d.png", stem, stamp, n);
        files_join(path, sizeof path, dir, name);
        f = fopen(path, "rb");
        if (!f)
            break;
        fclose(f);
    }

    game_picture(a, shot);
    if (png_write_rgb(path, shot, PPU_WIDTH, PPU_HEIGHT) != 0) {
        app_toast(a, "Screenshot failed", "can't write the file");
        return;
    }
    fprintf(stderr, "screenshot: %s\n", path);
    app_toast(a, "Screenshot saved", name);
}

static void draw_frame(app *a)
{
    if (a->rom) {
        game_picture(a, a->pixels);
    } else {
        unsigned i;
        for (i = 0; i < PPU_WIDTH * PPU_HEIGHT; i++)
            a->pixels[i] = 0x080C18u;
    }

    if (a->screen != SCREEN_NONE) {
        menu_frame(a);
    } else if (a->paused) {
        font_target t;
        t.pixels = a->pixels;
        t.width = PPU_WIDTH;
        t.height = PPU_HEIGHT;
        ui_fill_rect(&t, 0, 0, 48, 12, UI_COLOR_PANEL);
        font_draw(&t, 3, 2, "PAUSED", -1, UI_COLOR_TITLE);
    }

    if (a->toast[0] && SDL_TICKS_PASSED(SDL_GetTicks(), a->toast_until))
        a->toast[0] = '\0';
    if (a->toast[0]) {
        font_target t;
        t.pixels = a->pixels;
        t.width = PPU_WIDTH;
        t.height = PPU_HEIGHT;
        ui_toast(&t, a->toast, a->toast2[0] ? a->toast2 : NULL);
    }

    SDL_RenderClear(a->renderer);
    SDL_UpdateTexture(a->texture, NULL, a->pixels, PPU_WIDTH * (int)sizeof(uint32_t));
    SDL_RenderCopy(a->renderer, a->texture, NULL, NULL);
    SDL_RenderPresent(a->renderer);
}

/* ------------------------------------------------------------------------ */
/* Input                                                                     */
/* ------------------------------------------------------------------------ */

/*
 * Keys are tracked from events, not polled once per frame, so a tap shorter
 * than a frame still reaches the game: `tapped` keeps a press alive until the
 * next frame has seen it.
 */
static uint8_t keys_held, keys_tapped;

static uint8_t key_buttons(const app *a, SDL_Scancode key)
{
    uint8_t mask = 0;
    int i;
    if (key == SDL_SCANCODE_UNKNOWN)
        return 0;
    for (i = 0; i < BIND_COUNT; i++)
        if (a->cfg.key[i] == (int)key)
            mask |= (uint8_t)(1u << i); /* bind order = NES button bits */
    return mask;
}

static uint8_t keyboard_buttons(void)
{
    uint8_t b = (uint8_t)(keys_held | keys_tapped);
    keys_tapped = 0;
    return b;
}

static uint8_t pad_buttons(const app *a, SDL_GameController *pad)
{
    uint8_t b = 0;
    Sint16 x, y;
    int i;

    if (!pad)
        return 0;
    for (i = 0; i < BIND_COUNT; i++) {
        int button = a->cfg.pad[i];
        if (button != SDL_CONTROLLER_BUTTON_INVALID
            && SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)button))
            b |= (uint8_t)(1u << i);
    }
    x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    if (x < -STICK_THRESHOLD) b |= NES_BUTTON_LEFT;
    if (x > STICK_THRESHOLD) b |= NES_BUTTON_RIGHT;
    if (y < -STICK_THRESHOLD) b |= NES_BUTTON_UP;
    if (y > STICK_THRESHOLD) b |= NES_BUTTON_DOWN;
    return b;
}

static void open_pads(app *a)
{
    int i, slot = 0;
    for (i = 0; i < 2; i++) {
        if (a->pads[i]) {
            SDL_GameControllerClose(a->pads[i]);
            a->pads[i] = NULL;
        }
    }
    for (i = 0; i < SDL_NumJoysticks() && slot < 2; i++) {
        if (SDL_IsGameController(i)) {
            a->pads[slot] = SDL_GameControllerOpen(i);
            if (a->pads[slot])
                slot++;
        }
    }
}

static int paddle_plugged_in(const app *a)
{
    return nes_get_input(&a->console, NES_PORT_2) == NES_INPUT_VAUS
        || nes_get_input(&a->console, NES_PORT_EXPANSION) == NES_INPUT_VAUS_FAMICOM;
}

/* Feeds the controllers for one frame. */
static void update_input(app *a)
{
    uint8_t pad1 = (uint8_t)(keyboard_buttons() | pad_buttons(a, a->pads[0]));
    nes_set_buttons(&a->console, 0, pad1);
    nes_set_buttons(&a->console, 1, pad_buttons(a, a->pads[1]));

    if (paddle_plugged_in(a)) {
        /* Without a mouse, left/right turn the knob and A/B fire. */
        if (pad1 & NES_BUTTON_LEFT)
            a->paddle_position -= 3;
        if (pad1 & NES_BUTTON_RIGHT)
            a->paddle_position += 3;
        if (a->paddle_position < 0)
            a->paddle_position = 0;
        if (a->paddle_position > (int)NES_PADDLE_RANGE)
            a->paddle_position = (int)NES_PADDLE_RANGE;
        nes_set_paddle(&a->console, (unsigned)a->paddle_position,
                       a->mouse_fire || (pad1 & (NES_BUTTON_A | NES_BUTTON_B)));
    }
}

static void toggle_menu(app *a)
{
    if (a->screen == SCREEN_NONE) {
        keys_held = 0;
        menu_open(a, SCREEN_MAIN);
    } else {
        menu_close(a);
    }
}

static void toggle_pause(app *a)
{
    a->paused = !a->paused;
    update_title(a);
}

/* Directions on menus: 1 up, 2 down, 3 left, 4 right. */
static void nav_press(app *a, int dir)
{
    switch (dir) {
    case 1: a->in.up++; break;
    case 2: a->in.down++; break;
    case 3: a->in.left++; break;
    case 4: a->in.right++; break;
    default: break;
    }
}

static int pad_nav_dir(SDL_GameControllerButton b)
{
    switch (b) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return 2;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return 3;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return 4;
    default: return 0;
    }
}

static void menu_key(app *a, SDL_Scancode sc)
{
    switch (sc) {
    case SDL_SCANCODE_UP: a->in.up++; break;
    case SDL_SCANCODE_DOWN: a->in.down++; break;
    case SDL_SCANCODE_LEFT: a->in.left++; break;
    case SDL_SCANCODE_RIGHT: a->in.right++; break;
    case SDL_SCANCODE_PAGEUP: a->in.page_up++; break;
    case SDL_SCANCODE_PAGEDOWN: a->in.page_down++; break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE:
        a->in.accept = 1;
        break;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE:
        a->in.back = 1;
        break;
    default:
        /* The player's own buttons work in menus too. */
        if (key_buttons(a, sc) & NES_BUTTON_UP) a->in.up++;
        if (key_buttons(a, sc) & NES_BUTTON_DOWN) a->in.down++;
        if (key_buttons(a, sc) & NES_BUTTON_LEFT) a->in.left++;
        if (key_buttons(a, sc) & NES_BUTTON_RIGHT) a->in.right++;
        if (key_buttons(a, sc) & NES_BUTTON_A) a->in.accept = 1;
        if (key_buttons(a, sc) & NES_BUTTON_B) a->in.back = 1;
        break;
    }
}

static void handle_key_down(app *a, const SDL_KeyboardEvent *k)
{
    SDL_Scancode sc = k->keysym.scancode;
    const int *hot = a->cfg.hotkey;

    if (menu_capture_key(a, sc))
        return;
    if (sc == SDL_SCANCODE_RETURN && (k->keysym.mod & KMOD_ALT)) {
        if (!k->repeat)
            toggle_fullscreen(a);
        return;
    }

    if (a->screen != SCREEN_NONE) {
        if (!k->repeat && (int)sc == hot[HOTKEY_MENU] && sc != SDL_SCANCODE_ESCAPE) {
            menu_close(a);
            return;
        }
        if (!k->repeat && (int)sc == hot[HOTKEY_FULLSCREEN]) {
            toggle_fullscreen(a);
            return;
        }
        if (!k->repeat && (int)sc == hot[HOTKEY_SCREENSHOT]) {
            app_screenshot(a);
            return;
        }
        menu_key(a, sc);
        return;
    }

    if (k->repeat)
        return;
    if (!(k->keysym.mod & KMOD_ALT)) {
        uint8_t b = key_buttons(a, sc);
        keys_held |= b;
        keys_tapped |= b;
    }
    if ((int)sc == hot[HOTKEY_MENU]) {
        toggle_menu(a);
    } else if ((int)sc == hot[HOTKEY_PAUSE]) {
        toggle_pause(a);
    } else if ((int)sc == hot[HOTKEY_RESET]) {
        nes_reset(&a->console);
        app_toast(a, "Reset", NULL);
    } else if ((int)sc == hot[HOTKEY_SCREENSHOT]) {
        app_screenshot(a);
    } else if ((int)sc == hot[HOTKEY_FULLSCREEN]) {
        toggle_fullscreen(a);
    }
}

static void handle_pad_button(app *a, SDL_GameControllerButton b)
{
    SDL_GameController *pad = a->pads[0] ? a->pads[0] : a->pads[1];

    if (menu_capture_pad(a, b))
        return;
    if (b == SDL_CONTROLLER_BUTTON_GUIDE) {
        toggle_menu(a);
        return;
    }
    if (a->screen == SCREEN_NONE) {
        /* Back + Start together also opens the menu. */
        if (pad && ((b == SDL_CONTROLLER_BUTTON_START
                     && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK))
                    || (b == SDL_CONTROLLER_BUTTON_BACK
                        && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START))))
            toggle_menu(a);
        return;
    }

    switch (b) {
    case SDL_CONTROLLER_BUTTON_A:
    case SDL_CONTROLLER_BUTTON_START:
        a->in.accept = 1;
        break;
    case SDL_CONTROLLER_BUTTON_B:
        a->in.back = 1;
        break;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
        a->in.page_up++;
        break;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
        a->in.page_down++;
        break;
    default:
        if (pad_nav_dir(b)) {
            nav_press(a, pad_nav_dir(b));
            a->nav_dir = pad_nav_dir(b);
            a->nav_next = SDL_GetTicks() + NAV_REPEAT_DELAY;
        }
        break;
    }
}

static void handle_event(app *a, const SDL_Event *e)
{
    switch (e->type) {
    case SDL_QUIT:
        a->running = 0;
        break;
    case SDL_WINDOWEVENT:
        if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST)
            keys_held = 0; /* don't leave buttons stuck down */
        break;
    case SDL_DROPFILE:
        app_load_rom(a, e->drop.file);
        SDL_free(e->drop.file);
        break;
    case SDL_CONTROLLERDEVICEADDED:
    case SDL_CONTROLLERDEVICEREMOVED:
        open_pads(a);
        break;
    case SDL_KEYDOWN:
        handle_key_down(a, &e->key);
        break;
    case SDL_KEYUP:
        keys_held &= (uint8_t)~key_buttons(a, e->key.keysym.scancode);
        break;
    case SDL_MOUSEMOTION:
        /* With a logical render size, SDL reports positions in console pixels. */
        a->in.pointer_x = e->motion.x;
        a->in.pointer_y = e->motion.y;
        a->in.pointer_moved = 1;
        a->paddle_position = e->motion.x * (int)NES_PADDLE_RANGE / PPU_WIDTH;
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (a->waiting != WAIT_NONE) {
            if (e->button.button == SDL_BUTTON_RIGHT)
                a->waiting = WAIT_NONE;
        } else if (a->screen != SCREEN_NONE) {
            a->in.pointer_x = e->button.x;
            a->in.pointer_y = e->button.y;
            if (e->button.button == SDL_BUTTON_LEFT)
                a->in.click = 1;
            else if (e->button.button == SDL_BUTTON_RIGHT)
                a->in.back = 1;
        } else if (e->button.button == SDL_BUTTON_LEFT) {
            a->mouse_fire = 1;
        } else if (e->button.button == SDL_BUTTON_RIGHT) {
            toggle_menu(a);
        }
        break;
    case SDL_MOUSEBUTTONUP:
        if (e->button.button == SDL_BUTTON_LEFT)
            a->mouse_fire = 0;
        break;
    case SDL_MOUSEWHEEL:
        a->in.wheel += e->wheel.y;
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        handle_pad_button(a, (SDL_GameControllerButton)e->cbutton.button);
        break;
    case SDL_CONTROLLERBUTTONUP:
        if (pad_nav_dir((SDL_GameControllerButton)e->cbutton.button) == a->nav_dir)
            a->nav_dir = 0;
        break;
    case SDL_CONTROLLERAXISMOTION:
        /* The left stick steps through menus, one step per push. */
        if (a->screen != SCREEN_NONE && e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
            static int last_y;
            int y = e->caxis.value < -STICK_THRESHOLD ? -1 : e->caxis.value > STICK_THRESHOLD ? 1 : 0;
            if (y != last_y && y != 0)
                nav_press(a, y < 0 ? 1 : 2);
            last_y = y;
        }
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------------ */
/* Audio                                                                     */
/* ------------------------------------------------------------------------ */

static void open_audio(app *a)
{
    SDL_AudioSpec want, have;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        return;
    memset(&want, 0, sizeof want);
    want.freq = AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    a->audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!a->audio) {
        fprintf(stderr, "no audio: %s\n", SDL_GetError());
        return;
    }
    SDL_PauseAudioDevice(a->audio, 0);
}

/*
 * Moves the samples of the last frame to the device. The emulator and the
 * sound card run on different clocks, so the queue slowly drifts; adjusting
 * the emulator's output rate by a fraction of a percent keeps it steady
 * without audible pitch change.
 */
static void feed_audio(app *a, int keep)
{
    int16_t samples[4096];
    size_t n, i;
    Uint32 queued;
    double error, adjust;
    int volume = a->cfg.mute ? 0 : a->cfg.volume;

    if (!a->audio) {
        while (nes_read_samples(&a->console, samples, 4096) > 0)
            ;
        return;
    }
    while ((n = nes_read_samples(&a->console, samples, 4096)) > 0) {
        if (!keep)
            continue;
        if (volume != 100)
            for (i = 0; i < n; i++)
                samples[i] = (int16_t)(samples[i] * volume / 100);
        SDL_QueueAudio(a->audio, samples, (Uint32)(n * sizeof(int16_t)));
    }

    queued = SDL_GetQueuedAudioSize(a->audio) / (Uint32)sizeof(int16_t);
    if (getenv("ZEROCART_AUDIO_DEBUG"))
        fprintf(stderr, "audio queue %u\n", (unsigned)queued);
    if (queued > AUDIO_MAX_QUEUE) {
        SDL_ClearQueuedAudio(a->audio); /* we fell far behind; start fresh */
        queued = 0;
    }
    if (keep && queued < AUDIO_TARGET_QUEUE / 2) {
        /* Nearly empty (start-up or a stall): pad with silence back up to
         * the target, so normal timing jitter can't cause dropouts. */
        static const int16_t silence[AUDIO_TARGET_QUEUE] = { 0 };
        Uint32 pad = AUDIO_TARGET_QUEUE - queued;
        SDL_QueueAudio(a->audio, silence, pad * (Uint32)sizeof(int16_t));
        queued += pad;
    }
    error = ((double)AUDIO_TARGET_QUEUE - (double)queued) / AUDIO_TARGET_QUEUE;
    adjust = error * AUDIO_MAX_ADJUST;
    if (adjust > AUDIO_MAX_ADJUST) adjust = AUDIO_MAX_ADJUST;
    if (adjust < -AUDIO_MAX_ADJUST) adjust = -AUDIO_MAX_ADJUST;
    nes_set_sample_rate(&a->console, (unsigned)(AUDIO_RATE * (1.0 + adjust) + 0.5));
}

/* ------------------------------------------------------------------------ */
/* Main                                                                      */
/* ------------------------------------------------------------------------ */

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [ROM] [--scale N] [--fullscreen] [--vsync] [--mute] [--frames N]\n"
            "  --frames N   quit after N frames, using default settings and saving\n"
            "               nothing (for automated testing)\n",
            prog);
}

int main(int argc, char **argv)
{
    app *a = &g_app;
    const char *rom_path = NULL;
    int scale = 0, vsync = 0, start_fullscreen = 0, mute = 0, i;
    long max_frames = -1, frames = 0;
    Uint64 freq;
    double frame_ticks, next_frame;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            scale = atoi(argv[++i]);
            if (scale < 1 || scale > 8)
                scale = 0;
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            start_fullscreen = 1;
        } else if (strcmp(argv[i], "--vsync") == 0) {
            vsync = 1;
        } else if (strcmp(argv[i], "--mute") == 0) {
            mute = 1;
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            max_frames = atol(argv[++i]);
        } else if (argv[i][0] != '-' && !rom_path) {
            rom_path = argv[i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    /* Settings: loaded from the per-user folder, except in test runs. */
    settings_default(&a->cfg);
    if (max_frames < 0) {
        char *pref = SDL_GetPrefPath("cc0-nes", "Zerocart");
        if (pref) {
            files_join(a->settings_path, sizeof a->settings_path, pref, "settings.ini");
            SDL_free(pref);
            settings_load(&a->cfg, a->settings_path);
        }
    }
    /* Command-line options apply to this run only; save_settings() keeps the
     * file's values for them unless they are changed in the menu. */
    a->saved_scale = a->saved_fullscreen = a->saved_mute = -1;
    if (scale) {
        a->saved_scale = a->cfg.scale;
        a->cfg_cli_scale = a->cfg.scale = scale;
    }
    if (start_fullscreen) {
        a->saved_fullscreen = a->cfg.fullscreen;
        a->cfg.fullscreen = 1;
    }
    if (mute) {
        a->saved_mute = a->cfg.mute;
        a->cfg.mute = 1;
    }

    /* Keep pixels sharp when scaling. */
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    a->window = SDL_CreateWindow("Zerocart", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                 PPU_WIDTH * a->cfg.scale, PPU_HEIGHT * a->cfg.scale,
                                 SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!a->window) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    a->renderer = SDL_CreateRenderer(a->window, -1,
                                     vsync ? SDL_RENDERER_PRESENTVSYNC : 0);
    if (!a->renderer) {
        fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(a->window);
        SDL_Quit();
        return 1;
    }
    SDL_RenderSetLogicalSize(a->renderer, PPU_WIDTH, PPU_HEIGHT);
    a->texture = SDL_CreateTexture(a->renderer, SDL_PIXELFORMAT_ARGB8888,
                                   SDL_TEXTUREACCESS_STREAMING, PPU_WIDTH, PPU_HEIGHT);
    app_apply_video(a);
    open_pads(a);
    open_audio(a);

    a->in.pointer_x = a->in.pointer_y = -1;
    a->running = 1;
    update_title(a);
    if (!rom_path || !app_load_rom(a, rom_path))
        menu_open(a, SCREEN_MAIN);
    if (rom_path && !a->rom && max_frames >= 0) {
        SDL_Quit();
        return 1;
    }

    /* Run at the console's own frame rate, independent of the monitor. */
    freq = SDL_GetPerformanceFrequency();
    frame_ticks = (double)freq / FRAME_RATE;
    next_frame = (double)SDL_GetPerformanceCounter();

    while (a->running) {
        SDL_Event e;
        Uint64 now;
        int speed, k;
        const Uint8 *keys;

        while (SDL_PollEvent(&e))
            handle_event(a, &e);

        /* Held D-pad repeats in menus. */
        if (a->screen != SCREEN_NONE && a->nav_dir
            && SDL_TICKS_PASSED(SDL_GetTicks(), a->nav_next)) {
            nav_press(a, a->nav_dir);
            a->nav_next = SDL_GetTicks() + NAV_REPEAT_RATE;
        }

        keys = SDL_GetKeyboardState(NULL);
        speed = (a->cfg.hotkey[HOTKEY_FAST_FORWARD] != SDL_SCANCODE_UNKNOWN
                 && keys[a->cfg.hotkey[HOTKEY_FAST_FORWARD]]) ? FAST_FORWARD_SPEED : 1;
        if (a->rom && !a->paused && a->screen == SCREEN_NONE) {
            update_input(a);
            for (k = 0; k < speed; k++)
                nes_run_frame(&a->console);
            feed_audio(a, speed == 1); /* fast-forward plays no sound */
        }
        draw_frame(a);

        /* Menu input is used once; the pointer position carries over. */
        {
            int px = a->in.pointer_x, py = a->in.pointer_y;
            memset(&a->in, 0, sizeof a->in);
            a->in.pointer_x = px;
            a->in.pointer_y = py;
        }

        if (max_frames >= 0 && ++frames >= max_frames)
            break;

        /* Sleep until the next frame is due; resync if we fell behind. */
        next_frame += frame_ticks;
        now = SDL_GetPerformanceCounter();
        if ((double)now < next_frame) {
            double wait_ms = (next_frame - (double)now) * 1000.0 / (double)freq;
            if (wait_ms > 2.0)
                SDL_Delay((Uint32)(wait_ms - 1.0));
            while ((double)SDL_GetPerformanceCounter() < next_frame)
                ; /* final sub-millisecond wait */
        } else if ((double)now - next_frame > frame_ticks * 5.0) {
            next_frame = (double)now;
        }
    }

    if (max_frames >= 0)
        printf("ran %ld frames\n", frames);
    else if (a->cfg_dirty)
        save_settings(a);

    files_free(&a->browse);
    for (i = 0; i < 2; i++)
        if (a->pads[i])
            SDL_GameControllerClose(a->pads[i]);
    if (a->audio)
        SDL_CloseAudioDevice(a->audio);
    free(a->rom);
    SDL_DestroyTexture(a->texture);
    SDL_DestroyRenderer(a->renderer);
    SDL_DestroyWindow(a->window);
    SDL_Quit();
    return 0;
}
