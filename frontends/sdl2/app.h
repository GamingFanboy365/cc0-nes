/*
 * Zerocart - desktop app state shared by its source files
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_APP_H
#define ZEROCART_APP_H

#include <SDL.h>

#include "files.h"
#include "nes.h"
#include "palette.h"
#include "settings.h"
#include "ui.h"

typedef enum screen {
    SCREEN_NONE,      /* menu closed: playing */
    SCREEN_MAIN,
    SCREEN_FILES,
    SCREEN_RECENT,
    SCREEN_VIDEO,
    SCREEN_SOUND,
    SCREEN_CONTROLS,
    SCREEN_KEYS,
    SCREEN_PAD,
    SCREEN_HOTKEYS
} screen;

/* While a binding screen waits for a key or button. */
typedef enum waiting {
    WAIT_NONE, WAIT_KEY, WAIT_PAD, WAIT_HOTKEY
} waiting;

typedef struct app {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    SDL_GameController *pads[2];
    SDL_AudioDeviceID audio;

    nes console;
    unsigned char *rom;
    size_t rom_size;
    char rom_path[SETTINGS_PATH_MAX];
    char rom_name[256];

    uint32_t palette[PALETTE_SIZE];
    uint32_t pixels[PPU_WIDTH * PPU_HEIGHT];

    int paused;
    int running;

    /* Settings, and where they're saved (empty: don't save). */
    settings cfg;
    char settings_path[SETTINGS_PATH_MAX];
    int cfg_dirty;
    /* Values from the settings file that command-line options replaced for
     * this run; -1 when no option overrode that setting. */
    int saved_scale, saved_fullscreen, saved_mute;
    int cfg_cli_scale;

    /* Menu. */
    screen screen;
    ui ui;
    int menu_generation;  /* bumped whenever a screen starts fresh */
    ui_input in;          /* collected from events until the next frame */
    waiting waiting;
    int waiting_index;
    char browse_dir[SETTINGS_PATH_MAX];
    file_list browse;
    int browse_ok;

    /* Short message shown over the picture. */
    char toast[160];
    char toast2[160];
    Uint32 toast_until;

    /* Gamepad menu navigation repeat. */
    int nav_dir;          /* 0 none, else which direction is held */
    Uint32 nav_next;

    /* Arkanoid paddle. */
    int paddle_position;
    int mouse_fire;
} app;

/* main.c */
int app_load_rom(app *a, const char *path);
void app_apply_video(app *a);   /* window size, fullscreen, palette */
void app_apply_port2(app *a);
void app_screenshot(app *a);
void app_toast(app *a, const char *line1, const char *line2);
void app_power_cycle(app *a);

/* menu.c */
void menu_open(app *a, screen s);
void menu_close(app *a);
void menu_frame(app *a);        /* builds and draws the current screen */
/* Feeds a key or button to a binding screen that is waiting for one.
 * Returns 1 if it was used. */
int menu_capture_key(app *a, SDL_Scancode key);
int menu_capture_pad(app *a, SDL_GameControllerButton button);

#endif /* ZEROCART_APP_H */
