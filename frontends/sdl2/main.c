/*
 * Zerocart - desktop front-end using SDL2 (zlib license, linked, not vendored)
 *
 *   zerocart ROM [--scale N] [--fullscreen] [--vsync] [--frames N]
 *
 * Keyboard: arrows = D-pad, X = A, Z = B, Enter = Start, Right Shift = Select
 *           P = pause, Ctrl+R = reset, Tab (hold) = fast-forward,
 *           F11 or Alt+Enter = fullscreen, Esc = quit
 * Gamepads: any controller SDL knows; buttons follow the physical layout
 *           (bottom face button = B, right face button = A).
 * A ROM can also be dropped onto the window.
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

#include "nes.h"
#include "palette.h"

/* NTSC: 1789772.7 CPU cycles per second / 29780.5 cycles per frame. */
#define FRAME_RATE 60.0988
#define FAST_FORWARD_SPEED 4

typedef struct app {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    SDL_GameController *pads[2];

    nes console;
    unsigned char *rom;
    size_t rom_size;
    char rom_name[256];

    uint32_t palette[PALETTE_SIZE];
    uint32_t pixels[PPU_WIDTH * PPU_HEIGHT];

    int paused;
    int fullscreen;
    int running;
} app;

/* The console is ~200 KB, so the app state is static, not on the stack. */
static app g_app;

/* ------------------------------------------------------------------------ */
/* ROM loading                                                               */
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

static void update_title(app *a)
{
    char title[320];
    if (a->rom)
        snprintf(title, sizeof title, "Zerocart - %s%s", a->rom_name,
                 a->paused ? " (paused)" : "");
    else
        snprintf(title, sizeof title, "Zerocart - drop a ROM file here");
    SDL_SetWindowTitle(a->window, title);
}

static int load_rom(app *a, const char *path)
{
    static cart probe; /* checks the file without disturbing the running game */
    size_t size = 0;
    unsigned char *data = read_file(path, &size);
    cart_result r;

    if (!data) {
        fprintf(stderr, "cannot read %s\n", path);
        return 0;
    }
    r = cart_load(&probe, data, size);
    if (r != CART_OK) {
        char msg[512];
        snprintf(msg, sizeof msg, "%s: %s (mapper %u)", base_name(path),
                 cart_result_string(r), probe.mapper);
        fprintf(stderr, "%s\n", msg);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Cannot load ROM", msg, a->window);
        free(data);
        return 0;
    }

    nes_init(&a->console);
    nes_load_rom(&a->console, data, size);
    nes_power(&a->console);
    free(a->rom);
    a->rom = data;
    a->rom_size = size;
    snprintf(a->rom_name, sizeof a->rom_name, "%s", base_name(path));
    a->paused = 0;
    update_title(a);
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Input                                                                     */
/* ------------------------------------------------------------------------ */

static uint8_t key_to_button(SDL_Scancode key)
{
    switch (key) {
    case SDL_SCANCODE_X: return NES_BUTTON_A;
    case SDL_SCANCODE_Z: return NES_BUTTON_B;
    case SDL_SCANCODE_RSHIFT: return NES_BUTTON_SELECT;
    case SDL_SCANCODE_RETURN: return NES_BUTTON_START;
    case SDL_SCANCODE_UP: return NES_BUTTON_UP;
    case SDL_SCANCODE_DOWN: return NES_BUTTON_DOWN;
    case SDL_SCANCODE_LEFT: return NES_BUTTON_LEFT;
    case SDL_SCANCODE_RIGHT: return NES_BUTTON_RIGHT;
    default: return 0;
    }
}

/*
 * Keys are tracked from events, not polled once per frame, so a tap shorter
 * than a frame still reaches the game: `tapped` keeps a press alive until the
 * next frame has seen it.
 */
static uint8_t keys_held, keys_tapped;

static uint8_t keyboard_buttons(void)
{
    uint8_t b = (uint8_t)(keys_held | keys_tapped);
    keys_tapped = 0;
    return b;
}

static uint8_t pad_buttons(SDL_GameController *pad)
{
    const Sint16 dead_zone = 16000;
    uint8_t b = 0;
    Sint16 x, y;

    if (!pad)
        return 0;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B)) b |= NES_BUTTON_A;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A)) b |= NES_BUTTON_B;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) b |= NES_BUTTON_SELECT;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)) b |= NES_BUTTON_START;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) b |= NES_BUTTON_UP;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) b |= NES_BUTTON_DOWN;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) b |= NES_BUTTON_LEFT;
    if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) b |= NES_BUTTON_RIGHT;

    x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    if (x < -dead_zone) b |= NES_BUTTON_LEFT;
    if (x > dead_zone) b |= NES_BUTTON_RIGHT;
    if (y < -dead_zone) b |= NES_BUTTON_UP;
    if (y > dead_zone) b |= NES_BUTTON_DOWN;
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

static void toggle_fullscreen(app *a)
{
    a->fullscreen = !a->fullscreen;
    SDL_SetWindowFullscreen(a->window, a->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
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
        load_rom(a, e->drop.file);
        SDL_free(e->drop.file);
        break;
    case SDL_CONTROLLERDEVICEADDED:
    case SDL_CONTROLLERDEVICEREMOVED:
        open_pads(a);
        break;
    case SDL_KEYUP:
        keys_held &= (uint8_t)~key_to_button(e->key.keysym.scancode);
        break;
    case SDL_KEYDOWN:
        if (e->key.repeat)
            break;
        if (!(e->key.keysym.mod & KMOD_ALT)) {
            uint8_t b = key_to_button(e->key.keysym.scancode);
            keys_held |= b;
            keys_tapped |= b;
        }
        switch (e->key.keysym.sym) {
        case SDLK_ESCAPE:
            a->running = 0;
            break;
        case SDLK_p:
        case SDLK_PAUSE:
            a->paused = !a->paused;
            update_title(a);
            break;
        case SDLK_r:
            if ((e->key.keysym.mod & KMOD_CTRL) && a->rom)
                nes_reset(&a->console);
            break;
        case SDLK_F11:
            toggle_fullscreen(a);
            break;
        case SDLK_RETURN:
            if (e->key.keysym.mod & KMOD_ALT)
                toggle_fullscreen(a);
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------------ */
/* Video                                                                     */
/* ------------------------------------------------------------------------ */

static void present(app *a)
{
    SDL_RenderClear(a->renderer);
    if (a->rom) {
        unsigned i;
        for (i = 0; i < PPU_WIDTH * PPU_HEIGHT; i++)
            a->pixels[i] = a->palette[a->console.ppu.framebuffer[i] & 0x1FFu];
        SDL_UpdateTexture(a->texture, NULL, a->pixels, PPU_WIDTH * (int)sizeof(uint32_t));
        SDL_RenderCopy(a->renderer, a->texture, NULL, NULL);
    }
    SDL_RenderPresent(a->renderer);
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [ROM] [--scale N] [--fullscreen] [--vsync] [--frames N]\n"
            "  --frames N   quit after N frames (for automated testing)\n",
            prog);
}

int main(int argc, char **argv)
{
    app *a = &g_app;
    const char *rom_path = NULL;
    int scale = 3, vsync = 0, start_fullscreen = 0, i;
    long max_frames = -1, frames = 0;
    Uint64 freq;
    double frame_ticks, next_frame;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            scale = atoi(argv[++i]);
            if (scale < 1 || scale > 16)
                scale = 3;
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            start_fullscreen = 1;
        } else if (strcmp(argv[i], "--vsync") == 0) {
            vsync = 1;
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
    /* Keep pixels sharp when scaling. */
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");

    a->window = SDL_CreateWindow("Zerocart", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                 PPU_WIDTH * scale, PPU_HEIGHT * scale,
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
    SDL_SetRenderDrawColor(a->renderer, 0, 0, 0, 255);
    a->texture = SDL_CreateTexture(a->renderer, SDL_PIXELFORMAT_ARGB8888,
                                   SDL_TEXTUREACCESS_STREAMING, PPU_WIDTH, PPU_HEIGHT);

    palette_generate(a->palette, NULL);
    for (i = 0; i < PALETTE_SIZE; i++)
        a->palette[i] |= 0xFF000000u;
    nes_init(&a->console);
    open_pads(a);
    if (start_fullscreen)
        toggle_fullscreen(a);
    update_title(a);
    if (rom_path && !load_rom(a, rom_path) && max_frames >= 0) {
        SDL_Quit();
        return 1;
    }

    /* Run at the console's own frame rate, independent of the monitor. */
    freq = SDL_GetPerformanceFrequency();
    frame_ticks = (double)freq / FRAME_RATE;
    next_frame = (double)SDL_GetPerformanceCounter();
    a->running = 1;

    while (a->running) {
        SDL_Event e;
        Uint64 now;
        int speed, k;

        while (SDL_PollEvent(&e))
            handle_event(a, &e);

        speed = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_TAB] ? FAST_FORWARD_SPEED : 1;
        if (a->rom && !a->paused) {
            nes_set_buttons(&a->console, 0, (uint8_t)(keyboard_buttons() | pad_buttons(a->pads[0])));
            nes_set_buttons(&a->console, 1, pad_buttons(a->pads[1]));
            for (k = 0; k < speed; k++)
                nes_run_frame(&a->console);
        }
        present(a);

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

    for (i = 0; i < 2; i++)
        if (a->pads[i])
            SDL_GameControllerClose(a->pads[i]);
    free(a->rom);
    SDL_DestroyTexture(a->texture);
    SDL_DestroyRenderer(a->renderer);
    SDL_DestroyWindow(a->window);
    SDL_Quit();
    return 0;
}
