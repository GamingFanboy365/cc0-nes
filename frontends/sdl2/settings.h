/*
 * Zerocart - desktop app settings, saved between runs
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_SETTINGS_H
#define ZEROCART_SETTINGS_H

#define SETTINGS_PATH_MAX 1024
#define SETTINGS_RECENT_MAX 10

/* NES buttons in the order of the controller's shift register. */
enum { BIND_A, BIND_B, BIND_SELECT, BIND_START, BIND_UP, BIND_DOWN, BIND_LEFT,
       BIND_RIGHT, BIND_COUNT };

/* App functions with a key of their own. */
enum { HOTKEY_MENU, HOTKEY_PAUSE, HOTKEY_RESET, HOTKEY_FAST_FORWARD,
       HOTKEY_SCREENSHOT, HOTKEY_FULLSCREEN, HOTKEY_COUNT };

/* PPU revision whose hue skew the palette models. */
enum { PPU_2C02G, PPU_2C02E, PPU_IDEAL, PPU_REVISION_COUNT };

/* What to plug into controller port 2. */
enum { PORT2_AUTO, PORT2_CONTROLLER, PORT2_PADDLE, PORT2_COUNT };

typedef struct settings {
    /* Video */
    int scale;          /* window size, multiples of 256x240 */
    int fullscreen;
    int hue;            /* degrees */
    int saturation;     /* percent */
    int ppu_revision;

    /* Sound */
    int volume;         /* percent */
    int mute;

    /* Controls: SDL scancodes for keys, SDL controller buttons for pads. */
    int key[BIND_COUNT];
    int pad[BIND_COUNT];
    int hotkey[HOTKEY_COUNT];
    int port2;

    /* Files */
    char last_dir[SETTINGS_PATH_MAX];
    char screenshot_dir[SETTINGS_PATH_MAX]; /* empty: next to the settings */
    char recent[SETTINGS_RECENT_MAX][SETTINGS_PATH_MAX];
    int recent_count;
} settings;

extern const char *const bind_names[BIND_COUNT];
extern const char *const hotkey_names[HOTKEY_COUNT];

void settings_default(settings *s);
void settings_default_video(settings *s);
void settings_default_controls(settings *s);

/* Unknown lines and values are ignored, so old or hand-edited files load. */
int settings_load(settings *s, const char *path);
int settings_save(const settings *s, const char *path);

/* Moves `path` to the top of the recent-games list. */
void settings_add_recent(settings *s, const char *path);
void settings_remove_recent(settings *s, int index);

#endif /* ZEROCART_SETTINGS_H */
