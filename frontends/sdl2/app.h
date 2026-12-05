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
    SCREEN_HOTKEYS,
    SCREEN_ABOUT
} screen;

/* Size of a dialog window, in menu pixels (at most). */
#define DIALOG_W 256
#define DIALOG_H 240

/* Menu bar height in menu pixels. */
#define MENUBAR_H 12

/*
 * Where things go in the window, worked out every frame. Menus are drawn in
 * "menu pixels", each `ui_scale` x `ui_scale` output pixels, so the pixel
 * font stays sharp at any window size.
 */
typedef struct layout {
    int out_w, out_h;       /* renderer output, in real pixels */
    int ui_scale;
    int menu_w, menu_h;     /* the output size in menu pixels */
    int bar_h;              /* menu bar height in menu pixels (0: hidden) */
    SDL_Rect picture;       /* where the game picture goes, real pixels */
    SDL_Rect dialog;        /* the dialog window, in menu pixels */
    float mouse_to_out;     /* window (mouse) coordinates to real pixels */
} layout;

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
    int minimized;        /* window minimized or hidden: the game waits */
    int running;

    /* Settings, and where they're saved (empty: don't save). */
    settings cfg;
    char settings_path[SETTINGS_PATH_MAX];
    int cfg_dirty;
    /* Values from the settings file that command-line options replaced for
     * this run; -1 when no option overrode that setting. */
    int saved_scale, saved_fullscreen, saved_mute;
    int cfg_cli_scale;

    /* Layout and the layer menus are drawn on (ARGB, menu pixels). */
    layout lay;
    uint32_t *overlay;
    int overlay_size;
    SDL_Texture *overlay_texture;
    int overlay_texture_w, overlay_texture_h;

    /* Menu screens: full-screen over the picture, or in a dialog window. */
    screen screen;
    int dialog;
    screen dialog_root;   /* the screen the dialog was opened on */
    uint32_t dialog_pixels[DIALOG_W * DIALOG_H];
    ui ui;
    int menu_generation;  /* bumped whenever a screen starts fresh */
    ui_input in;          /* collected from events until the next frame */
    waiting waiting;
    int waiting_index;
    char browse_dir[SETTINGS_PATH_MAX];
    file_list browse;
    int browse_ok;

    /* Menu bar: which menu and submenu are open (-1: none), and the
     * highlighted row in each (-1: none). */
    int bar_menu, bar_row;
    int bar_sub, bar_sub_row;
    int bar_alt;          /* Alt is down with no other key pressed yet */
    int mouse_x, mouse_y; /* last pointer position in menu pixels */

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
void app_reset(app *a);
void app_toggle_pause(app *a);
void app_toggle_fullscreen(app *a);
void app_save_settings(app *a);

/* menu.c */
void menu_show(app *a);                    /* the full-screen main menu */
void menu_open_dialog(app *a, screen s);   /* one screen in a dialog window */
void menu_open(app *a, screen s);          /* go to a screen, same style */
void menu_close(app *a);
void menu_frame(app *a);        /* builds and draws the current screen */
/* Feeds a key or button to a binding screen that is waiting for one.
 * Returns 1 if it was used. */
int menu_capture_key(app *a, SDL_Scancode key);
int menu_capture_pad(app *a, SDL_GameControllerButton button);

/* The classic menu bar along the top of the window (not in fullscreen). */
int menubar_visible(const app *a);
int menubar_is_open(const app *a);
void menubar_open(app *a, int menu);
void menubar_close(app *a);
void menubar_draw(app *a);
/* Return 1 when the menu bar used the event. Positions are menu pixels. */
int menubar_mouse_move(app *a, int x, int y);
int menubar_mouse_down(app *a, int x, int y, int button);
int menubar_key(app *a, const SDL_KeyboardEvent *k);
int menubar_key_up(app *a, const SDL_KeyboardEvent *k);

#endif /* ZEROCART_APP_H */
