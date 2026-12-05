/*
 * Zerocart - the desktop app's menu screens
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Each screen is a function that lists its items through the ui toolkit
 * (frontends/common/ui.h) every frame and reacts to what was chosen.
 */
#include "app.h"

#include <stdio.h>
#include <string.h>

#define HINT_LIST "Enter/A: choose   Esc/B: back"
#define HINT_ADJUST "Left/Right: change   Esc/B: back"

/* ------------------------------------------------------------------------ */
/* Names                                                                     */
/* ------------------------------------------------------------------------ */

static const char *key_label(int scancode)
{
    const char *n = scancode == SDL_SCANCODE_UNKNOWN ? ""
                  : SDL_GetScancodeName((SDL_Scancode)scancode);
    return n[0] ? n : "(none)";
}

/* Names that describe where a button is, since every brand labels them
 * differently. */
static const char *pad_label(int button)
{
    switch (button) {
    case SDL_CONTROLLER_BUTTON_A: return "Bottom face";
    case SDL_CONTROLLER_BUTTON_B: return "Right face";
    case SDL_CONTROLLER_BUTTON_X: return "Left face";
    case SDL_CONTROLLER_BUTTON_Y: return "Top face";
    case SDL_CONTROLLER_BUTTON_BACK: return "Back/Select";
    case SDL_CONTROLLER_BUTTON_GUIDE: return "Guide";
    case SDL_CONTROLLER_BUTTON_START: return "Start";
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "Left stick";
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "Right stick";
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "Left bumper";
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "Right bumper";
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return "D-pad up";
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "D-pad down";
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "D-pad left";
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "D-pad right";
    case SDL_CONTROLLER_BUTTON_INVALID: return "(none)";
    default: {
        const char *n = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)button);
        return n ? n : "(none)";
    }
    }
}

/* Shows the end of a long path, which is the part that matters. */
static void path_tail(char *out, size_t size, const char *path, size_t max_chars)
{
    size_t n = strlen(path);
    if (n <= max_chars)
        snprintf(out, size, "%s", path);
    else
        snprintf(out, size, "...%s", path + n - (max_chars - 3));
}

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    if (backslash && (!slash || backslash > slash))
        slash = backslash;
    return slash ? slash + 1 : path;
}

/* ------------------------------------------------------------------------ */
/* Opening and closing                                                       */
/* ------------------------------------------------------------------------ */

/* The top of the folder tree has no ".." row. */
static int at_top(const char *dir)
{
#ifdef _WIN32
    return dir[0] == '\0';
#else
    return strcmp(dir, "/") == 0;
#endif
}

static void browse(app *a, const char *dir, const char *select_name)
{
    int i;
    snprintf(a->browse_dir, sizeof a->browse_dir, "%s", dir);
    files_free(&a->browse);
    a->browse_ok = files_list(a->browse_dir, &a->browse);
    ui_reset(&a->ui);
    a->menu_generation++;
    if (select_name) {
        for (i = 0; i < a->browse.count; i++) {
            if (strcmp(a->browse.entries[i].name, select_name) == 0) {
                a->ui.cursor = i + (at_top(a->browse_dir) ? 0 : 1);
                break;
            }
        }
    }
}

void menu_open(app *a, screen s)
{
    a->screen = s;
    a->waiting = WAIT_NONE;
    ui_reset(&a->ui);
    a->menu_generation++;
    if (s == SCREEN_FILES) {
        char dir[SETTINGS_PATH_MAX];
        if (a->cfg.last_dir[0])
            snprintf(dir, sizeof dir, "%s", a->cfg.last_dir);
        else
            files_current_dir(dir, sizeof dir);
        browse(a, dir, NULL);
        if (!a->browse_ok && a->cfg.last_dir[0]) { /* folder gone: start over */
            files_current_dir(dir, sizeof dir);
            browse(a, dir, NULL);
        }
    }
}

void menu_show(app *a)
{
    a->dialog = 0;
    menu_open(a, SCREEN_MAIN);
}

void menu_open_dialog(app *a, screen s)
{
    a->dialog = 1;
    a->dialog_root = s;
    menu_open(a, s);
}

void menu_close(app *a)
{
    if (!a->rom && !a->dialog && !menubar_visible(a)) {
        menu_open(a, SCREEN_MAIN); /* fullscreen with no game: nothing behind it */
        return;
    }
    a->screen = SCREEN_NONE;
    a->dialog = 0;
    a->waiting = WAIT_NONE;
    files_free(&a->browse);
    if (a->cfg_dirty)
        app_save_settings(a);
}

/* Leaves a screen for `parent`. A dialog closes instead when it's back where
 * it started, since dialogs have no main menu behind them. */
static void menu_up(app *a, screen parent)
{
    if (a->dialog && (a->screen == a->dialog_root || parent == SCREEN_MAIN))
        menu_close(a);
    else
        menu_open(a, parent);
}

/* ------------------------------------------------------------------------ */
/* Screens                                                                   */
/* ------------------------------------------------------------------------ */

static void screen_main(app *a)
{
    ui *u = &a->ui;
    ui_begin(u, a->rom ? a->rom_name : "Zerocart");
    ui_hint(u, HINT_LIST);

    if (a->rom && ui_button(u, "Resume")) {
        menu_close(a);
        return;
    }
    if (ui_button(u, "Open ROM...")) {
        menu_open(a, SCREEN_FILES);
        return;
    }
    if (a->cfg.recent_count && ui_button(u, "Recent games")) {
        menu_open(a, SCREEN_RECENT);
        return;
    }
    if (a->rom) {
        if (ui_button(u, "Reset")) {
            nes_reset(&a->console);
            app_toast(a, "Reset", NULL);
            menu_close(a);
            return;
        }
        if (ui_button(u, "Power cycle")) {
            app_power_cycle(a);
            app_toast(a, "Power cycled", NULL);
            menu_close(a);
            return;
        }
        if (ui_button(u, "Take screenshot"))
            app_screenshot(a);
    }
    if (ui_button(u, "Video")) {
        menu_open(a, SCREEN_VIDEO);
        return;
    }
    if (ui_button(u, "Sound")) {
        menu_open(a, SCREEN_SOUND);
        return;
    }
    if (ui_button(u, "Controls")) {
        menu_open(a, SCREEN_CONTROLS);
        return;
    }
    if (ui_button(u, "Quit")) {
        a->running = 0;
        return;
    }
    if (ui_back(u) && a->rom)
        menu_close(a);
}

static void screen_files(app *a)
{
    ui *u = &a->ui;
    char title[64], label[260];
    int i;
    if (a->browse_dir[0])
        path_tail(title, sizeof title, a->browse_dir, 40);
    else
        snprintf(title, sizeof title, "Drives");
    ui_begin(u, title);
    ui_hint(u, "Enter/A: open   Esc/B: back");

    if (!at_top(a->browse_dir) && ui_button(u, ".. (up one folder)")) {
        char from[256], dir[SETTINGS_PATH_MAX];
        snprintf(from, sizeof from, "%s", base_name(a->browse_dir));
        snprintf(dir, sizeof dir, "%s", a->browse_dir);
        files_parent(dir);
        browse(a, dir, from);
        return;
    }
    if (!a->browse_ok)
        ui_item(u, "(this folder can't be read)", NULL, 0);
    else if (a->browse.count == 0)
        ui_item(u, "(no folders or .nes files here)", NULL, 0);

    for (i = 0; i < a->browse.count; i++) {
        const file_entry *e = &a->browse.entries[i];
        snprintf(label, sizeof label, "%s%s", e->name, e->is_dir ? "/" : "");
        if (ui_button(u, label)) {
            char path[SETTINGS_PATH_MAX];
            files_join(path, sizeof path, a->browse_dir, e->name);
            if (e->is_dir)
                browse(a, path, NULL);
            else
                app_load_rom(a, path); /* closes the menu on success */
            return;
        }
    }
    if (ui_back(u))
        menu_up(a, SCREEN_MAIN);
}

static void screen_recent(app *a)
{
    ui *u = &a->ui;
    int i;
    ui_begin(u, "Recent games");
    ui_hint(u, HINT_LIST);
    for (i = 0; i < a->cfg.recent_count; i++) {
        if (ui_button(u, base_name(a->cfg.recent[i]))) {
            char path[SETTINGS_PATH_MAX];
            snprintf(path, sizeof path, "%s", a->cfg.recent[i]);
            app_load_rom(a, path);
            return;
        }
    }
    if (ui_button(u, "Clear this list")) {
        a->cfg.recent_count = 0;
        a->cfg_dirty = 1;
        menu_up(a, SCREEN_MAIN);
        return;
    }
    if (ui_back(u))
        menu_up(a, SCREEN_MAIN);
}

static void screen_video(app *a)
{
    static const char *const revisions[PPU_REVISION_COUNT] = {
        "2C02G", "2C02E", "Ideal (no skew)"
    };
    ui *u = &a->ui;
    settings *c = &a->cfg;
    int changed = 0;

    ui_begin(u, "Video");
    ui_hint(u, HINT_ADJUST);
    changed |= ui_range(u, "Window size", &c->scale, 1, 8, 1, "x");
    changed |= ui_toggle(u, "Fullscreen", &c->fullscreen);
    changed |= ui_range(u, "Hue", &c->hue, -30, 30, 1, " deg");
    changed |= ui_range(u, "Saturation", &c->saturation, 0, 200, 5, "%");
    changed |= ui_choice(u, "PPU revision", &c->ppu_revision, revisions, PPU_REVISION_COUNT);
    if (ui_button(u, "Restore defaults")) {
        settings_default_video(c);
        changed = 1;
    }
    if (changed) {
        a->cfg_dirty = 1;
        app_apply_video(a);
    }
    if (ui_button(u, "Back") || ui_back(u))
        menu_up(a, SCREEN_MAIN);
}

static void screen_sound(app *a)
{
    ui *u = &a->ui;
    ui_begin(u, "Sound");
    ui_hint(u, HINT_ADJUST);
    a->cfg_dirty |= ui_range(u, "Volume", &a->cfg.volume, 0, 100, 5, "%");
    a->cfg_dirty |= ui_toggle(u, "Mute", &a->cfg.mute);
    if (ui_button(u, "Back") || ui_back(u))
        menu_up(a, SCREEN_MAIN);
}

static void screen_controls(app *a)
{
    static const char *const port2[PORT2_COUNT] = {
        "Auto", "Controller", "Arkanoid paddle"
    };
    ui *u = &a->ui;
    ui_begin(u, "Controls");
    ui_hint(u, HINT_LIST);
    if (ui_button(u, "Keyboard (player 1)")) {
        menu_open(a, SCREEN_KEYS);
        return;
    }
    if (ui_button(u, "Gamepad buttons")) {
        menu_open(a, SCREEN_PAD);
        return;
    }
    if (ui_button(u, "Hotkeys")) {
        menu_open(a, SCREEN_HOTKEYS);
        return;
    }
    if (ui_choice(u, "Port 2", &a->cfg.port2, port2, PORT2_COUNT)) {
        a->cfg_dirty = 1;
        app_apply_port2(a);
    }
    if (ui_button(u, "Restore defaults")) {
        settings_default_controls(&a->cfg);
        a->cfg_dirty = 1;
        app_apply_port2(a);
    }
    if (ui_button(u, "Back") || ui_back(u))
        menu_up(a, SCREEN_MAIN);
}

static void screen_bindings(app *a, const char *title, waiting kind)
{
    ui *u = &a->ui;
    int i, count = kind == WAIT_HOTKEY ? HOTKEY_COUNT : BIND_COUNT;

    ui_begin(u, title);
    ui_hint(u, "Enter/A: change   Esc/B: back");
    for (i = 0; i < count; i++) {
        const char *name = kind == WAIT_HOTKEY ? hotkey_names[i] : bind_names[i];
        const char *value = kind == WAIT_KEY ? key_label(a->cfg.key[i])
                          : kind == WAIT_PAD ? pad_label(a->cfg.pad[i])
                          : key_label(a->cfg.hotkey[i]);
        if (ui_item(u, name, value, 0) == UI_ACTIVATE) {
            a->waiting = kind;
            a->waiting_index = i;
        }
    }
    if (kind == WAIT_PAD)
        ui_item(u, "(the left stick always moves too)", NULL, 0);
    if (ui_button(u, "Back") || (ui_back(u) && a->waiting == WAIT_NONE))
        menu_up(a, SCREEN_CONTROLS);
}

static void screen_about(app *a)
{
    static const char *const lines[] = {
        "Zerocart runs NES and Famicom games.",
        "",
        "Written from hardware documentation",
        "and dedicated to the public domain",
        "(CC0 1.0): free to use for anything.",
        "",
        "Not affiliated with, sponsored or",
        "endorsed by Nintendo.",
        ""
    };
    ui *u = &a->ui;
    int i;
    ui_begin(u, "About Zerocart");
    ui_hint(u, "Enter/A or Esc/B: close");
    for (i = 0; i < (int)(sizeof lines / sizeof lines[0]); i++)
        ui_item(u, lines[i], NULL, 0);
    if (u->count_last == 0)
        u->cursor = i; /* start on OK */
    if (ui_button(u, "OK") || ui_back(u))
        menu_up(a, SCREEN_MAIN);
}

void menu_frame(app *a)
{
    int generation = a->menu_generation;

    if (a->dialog) {
        a->ui.target.pixels = a->dialog_pixels;
        a->ui.target.width = a->lay.dialog.w;
        a->ui.target.height = a->lay.dialog.h;
    } else {
        a->ui.target.pixels = a->pixels;
        a->ui.target.width = PPU_WIDTH;
        a->ui.target.height = PPU_HEIGHT;
    }
    a->ui.solid = a->dialog;
    a->ui.in = a->in;
    if (a->waiting != WAIT_NONE) {
        /* The binding screen is waiting: ignore menu input this frame. */
        memset(&a->ui.in, 0, sizeof a->ui.in);
        a->ui.in.pointer_x = a->ui.in.pointer_y = -1;
    }

    switch (a->screen) {
    case SCREEN_MAIN: screen_main(a); break;
    case SCREEN_FILES: screen_files(a); break;
    case SCREEN_RECENT: screen_recent(a); break;
    case SCREEN_VIDEO: screen_video(a); break;
    case SCREEN_SOUND: screen_sound(a); break;
    case SCREEN_CONTROLS: screen_controls(a); break;
    case SCREEN_KEYS: screen_bindings(a, "Keyboard (player 1)", WAIT_KEY); break;
    case SCREEN_PAD: screen_bindings(a, "Gamepad buttons", WAIT_PAD); break;
    case SCREEN_HOTKEYS: screen_bindings(a, "Hotkeys", WAIT_HOTKEY); break;
    case SCREEN_ABOUT: screen_about(a); break;
    case SCREEN_NONE: return;
    }
    if (a->screen == SCREEN_NONE)
        return; /* closed during this frame; the game is drawn next frame */

    if (a->menu_generation != generation) {
        /* A new screen or folder started during this frame: finish drawing,
         * then forget this frame's rows so it starts where it chose. */
        int cursor = a->ui.cursor;
        ui_end(&a->ui);
        ui_reset(&a->ui);
        a->ui.cursor = cursor;
    } else {
        ui_end(&a->ui);
    }

    if (a->waiting != WAIT_NONE) {
        char line[64];
        const char *what = a->waiting == WAIT_HOTKEY ? hotkey_names[a->waiting_index]
                         : bind_names[a->waiting_index];
        snprintf(line, sizeof line, a->waiting == WAIT_PAD
                 ? "Press a gamepad button for %s" : "Press a key for %s", what);
        ui_message(&a->ui.target, line,
                   a->waiting == WAIT_PAD ? "Esc or Guide: cancel"
                                          : "Esc: cancel   Backspace: none");
    }
}

/* ------------------------------------------------------------------------ */
/* Capturing a new binding                                                   */
/* ------------------------------------------------------------------------ */

int menu_capture_key(app *a, SDL_Scancode key)
{
    int *slot;
    if (a->waiting == WAIT_NONE)
        return 0;
    if (key == SDL_SCANCODE_ESCAPE || a->waiting == WAIT_PAD) {
        if (key == SDL_SCANCODE_ESCAPE)
            a->waiting = WAIT_NONE;
        return 1;
    }
    slot = a->waiting == WAIT_KEY ? &a->cfg.key[a->waiting_index]
                                  : &a->cfg.hotkey[a->waiting_index];
    if (key == SDL_SCANCODE_BACKSPACE || key == SDL_SCANCODE_DELETE)
        *slot = SDL_SCANCODE_UNKNOWN;
    else
        *slot = (int)key;
    a->waiting = WAIT_NONE;
    a->cfg_dirty = 1;
    return 1;
}

int menu_capture_pad(app *a, SDL_GameControllerButton button)
{
    if (a->waiting == WAIT_NONE)
        return 0;
    if (button == SDL_CONTROLLER_BUTTON_GUIDE) {
        a->waiting = WAIT_NONE;
        return 1;
    }
    if (a->waiting == WAIT_PAD) {
        a->cfg.pad[a->waiting_index] = (int)button;
        a->waiting = WAIT_NONE;
        a->cfg_dirty = 1;
    }
    return 1;
}
