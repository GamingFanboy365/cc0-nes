/*
 * Zerocart - desktop app settings, saved between runs
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * The file is plain text, one "name = value" per line, so people can read
 * and edit it. Keys and gamepad buttons are stored by SDL's names for them
 * ("X", "Left Shift", "dpup"), not by number, so the file survives SDL
 * renumbering anything.
 */
#include "settings.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const bind_names[BIND_COUNT] = {
    "A", "B", "Select", "Start", "Up", "Down", "Left", "Right"
};

const char *const hotkey_names[HOTKEY_COUNT] = {
    "Menu", "Pause", "Reset", "Fast-forward", "Screenshot", "Fullscreen"
};

/* Names used in the file. */
static const char *const bind_ids[BIND_COUNT] = {
    "a", "b", "select", "start", "up", "down", "left", "right"
};
static const char *const hotkey_ids[HOTKEY_COUNT] = {
    "menu", "pause", "reset", "fast_forward", "screenshot", "fullscreen"
};

void settings_default_video(settings *s)
{
    s->scale = 3;
    s->fullscreen = 0;
    s->hue = 0;
    s->saturation = 100;
    s->ppu_revision = PPU_2C02G;
}

void settings_default_controls(settings *s)
{
    static const int keys[BIND_COUNT] = {
        SDL_SCANCODE_X, SDL_SCANCODE_Z, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_RETURN,
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT
    };
    /* Physical layout: the NES's A is the right face button. */
    static const int pads[BIND_COUNT] = {
        SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_A,
        SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START,
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT
    };
    static const int hotkeys[HOTKEY_COUNT] = {
        SDL_SCANCODE_ESCAPE, SDL_SCANCODE_P, SDL_SCANCODE_F5, SDL_SCANCODE_TAB,
        SDL_SCANCODE_F12, SDL_SCANCODE_F11
    };
    memcpy(s->key, keys, sizeof keys);
    memcpy(s->pad, pads, sizeof pads);
    memcpy(s->hotkey, hotkeys, sizeof hotkeys);
    s->port2 = PORT2_AUTO;
}

void settings_default(settings *s)
{
    memset(s, 0, sizeof *s);
    settings_default_video(s);
    settings_default_controls(s);
    s->volume = 100;
    s->mute = 0;
}

static char *trim(char *str)
{
    char *end;
    while (*str == ' ' || *str == '\t')
        str++;
    end = str + strlen(str);
    while (end > str && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        *--end = '\0';
    return str;
}

static void read_int(const char *value, int *out, int min, int max)
{
    char *end;
    long v = strtol(value, &end, 10);
    if (end != value && v >= min && v <= max)
        *out = (int)v;
}

static void copy_path(char *dst, const char *src)
{
    size_t n = strlen(src);
    if (n >= SETTINGS_PATH_MAX)
        n = SETTINGS_PATH_MAX - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void set_value(settings *s, const char *name, const char *value)
{
    int i;
    if (strcmp(name, "scale") == 0) read_int(value, &s->scale, 1, 8);
    else if (strcmp(name, "fullscreen") == 0) read_int(value, &s->fullscreen, 0, 1);
    else if (strcmp(name, "hue") == 0) read_int(value, &s->hue, -60, 60);
    else if (strcmp(name, "saturation") == 0) read_int(value, &s->saturation, 0, 200);
    else if (strcmp(name, "ppu") == 0) {
        if (strcmp(value, "2C02G") == 0) s->ppu_revision = PPU_2C02G;
        else if (strcmp(value, "2C02E") == 0) s->ppu_revision = PPU_2C02E;
        else if (strcmp(value, "ideal") == 0) s->ppu_revision = PPU_IDEAL;
    }
    else if (strcmp(name, "volume") == 0) read_int(value, &s->volume, 0, 100);
    else if (strcmp(name, "mute") == 0) read_int(value, &s->mute, 0, 1);
    else if (strcmp(name, "port2") == 0) {
        if (strcmp(value, "auto") == 0) s->port2 = PORT2_AUTO;
        else if (strcmp(value, "controller") == 0) s->port2 = PORT2_CONTROLLER;
        else if (strcmp(value, "paddle") == 0) s->port2 = PORT2_PADDLE;
    }
    else if (strcmp(name, "last_dir") == 0) copy_path(s->last_dir, value);
    else if (strcmp(name, "screenshot_dir") == 0) copy_path(s->screenshot_dir, value);
    else if (strcmp(name, "recent") == 0) {
        if (s->recent_count < SETTINGS_RECENT_MAX && value[0])
            copy_path(s->recent[s->recent_count++], value);
    }
    else if (strncmp(name, "key.", 4) == 0) {
        for (i = 0; i < BIND_COUNT; i++) {
            if (strcmp(name + 4, bind_ids[i]) == 0) {
                SDL_Scancode sc = SDL_GetScancodeFromName(value);
                if (sc != SDL_SCANCODE_UNKNOWN || strcmp(value, "none") == 0)
                    s->key[i] = (int)sc;
            }
        }
    }
    else if (strncmp(name, "pad.", 4) == 0) {
        for (i = 0; i < BIND_COUNT; i++) {
            if (strcmp(name + 4, bind_ids[i]) == 0) {
                SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(value);
                if (b != SDL_CONTROLLER_BUTTON_INVALID || strcmp(value, "none") == 0)
                    s->pad[i] = (int)b;
            }
        }
    }
    else if (strncmp(name, "hotkey.", 7) == 0) {
        for (i = 0; i < HOTKEY_COUNT; i++) {
            if (strcmp(name + 7, hotkey_ids[i]) == 0) {
                SDL_Scancode sc = SDL_GetScancodeFromName(value);
                if (sc != SDL_SCANCODE_UNKNOWN || strcmp(value, "none") == 0)
                    s->hotkey[i] = (int)sc;
            }
        }
    }
}

int settings_load(settings *s, const char *path)
{
    char line[SETTINGS_PATH_MAX + 64];
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    s->recent_count = 0;
    while (fgets(line, sizeof line, f)) {
        char *eq, *name, *value;
        name = trim(line);
        if (name[0] == '#' || name[0] == '\0')
            continue;
        eq = strchr(name, '=');
        if (!eq)
            continue;
        *eq = '\0';
        value = trim(eq + 1);
        set_value(s, trim(name), value);
    }
    fclose(f);
    return 1;
}

static const char *key_name(int scancode)
{
    const char *n = scancode == SDL_SCANCODE_UNKNOWN ? "" : SDL_GetScancodeName((SDL_Scancode)scancode);
    return n[0] ? n : "none";
}

static const char *pad_name(int button)
{
    const char *n = button == SDL_CONTROLLER_BUTTON_INVALID ? NULL
                  : SDL_GameControllerGetStringForButton((SDL_GameControllerButton)button);
    return n ? n : "none";
}

int settings_save(const settings *s, const char *path)
{
    static const char *const ppu_ids[PPU_REVISION_COUNT] = { "2C02G", "2C02E", "ideal" };
    static const char *const port2_ids[PORT2_COUNT] = { "auto", "controller", "paddle" };
    FILE *f = fopen(path, "w");
    int i;
    if (!f)
        return 0;
    fprintf(f, "# Zerocart settings. Edit with care; unknown lines are ignored.\n\n");
    fprintf(f, "scale = %d\nfullscreen = %d\nhue = %d\nsaturation = %d\nppu = %s\n\n",
            s->scale, s->fullscreen, s->hue, s->saturation, ppu_ids[s->ppu_revision]);
    fprintf(f, "volume = %d\nmute = %d\n\n", s->volume, s->mute);
    for (i = 0; i < BIND_COUNT; i++)
        fprintf(f, "key.%s = %s\n", bind_ids[i], key_name(s->key[i]));
    for (i = 0; i < BIND_COUNT; i++)
        fprintf(f, "pad.%s = %s\n", bind_ids[i], pad_name(s->pad[i]));
    for (i = 0; i < HOTKEY_COUNT; i++)
        fprintf(f, "hotkey.%s = %s\n", hotkey_ids[i], key_name(s->hotkey[i]));
    fprintf(f, "port2 = %s\n\n", port2_ids[s->port2]);
    fprintf(f, "last_dir = %s\nscreenshot_dir = %s\n", s->last_dir, s->screenshot_dir);
    for (i = 0; i < s->recent_count; i++)
        fprintf(f, "recent = %s\n", s->recent[i]);
    return fclose(f) == 0;
}

void settings_remove_recent(settings *s, int index)
{
    if (index < 0 || index >= s->recent_count)
        return;
    memmove(s->recent[index], s->recent[index + 1],
            (size_t)(s->recent_count - index - 1) * SETTINGS_PATH_MAX);
    s->recent_count--;
}

void settings_add_recent(settings *s, const char *path)
{
    int i;
    for (i = 0; i < s->recent_count; i++) {
        if (strcmp(s->recent[i], path) == 0) {
            settings_remove_recent(s, i);
            break;
        }
    }
    if (s->recent_count == SETTINGS_RECENT_MAX)
        s->recent_count--;
    memmove(s->recent[1], s->recent[0], (size_t)s->recent_count * SETTINGS_PATH_MAX);
    copy_path(s->recent[0], path);
    s->recent_count++;
}
