/*
 * Zerocart - a small menu toolkit drawn inside the game picture
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Portable C99 with no platform code, so every front-end (desktop, handheld,
 * console homebrew) can share it. It draws into a 32-bit pixel buffer,
 * normally the 256x240 console picture, and takes abstract input: the
 * front-end turns keys, gamepad buttons and the mouse into a ui_input.
 *
 * It's "immediate mode": every frame, a screen is built by calling the item
 * functions in order. They draw the item and return what the user did to it.
 *
 *     ui_begin(&u, "Sound");
 *     ui_toggle(&u, "Mute", &mute);
 *     ui_range(&u, "Volume", &volume, 0, 100, 10, "%");
 *     if (ui_button(&u, "Back") || ui_back(&u)) ...
 *     ui_end(&u);
 */
#ifndef ZEROCART_UI_H
#define ZEROCART_UI_H

#include "font.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the user did this frame. Directions count presses (key repeat is up
 * to the front-end); the pointer is in target pixels, or -1 when absent. */
typedef struct ui_input {
    int up, down, left, right;
    int page_up, page_down;
    int accept, back;
    int pointer_x, pointer_y;
    int pointer_moved;
    int click;
    int wheel; /* positive = away from the user (scroll up) */
} ui_input;

#define UI_ROW_HEIGHT 10
#define UI_TOP 22
#define UI_BOTTOM_MARGIN 16

typedef struct ui {
    font_target target;
    ui_input in;

    /* Kept between frames for the current screen. */
    int cursor, scroll;
    int count_last;     /* items on the previous frame */

    /* Built during a frame. */
    int count;
    int visible_rows;
    int back_pressed;
    const char *hint;

    /* Set by the front-end: 0 draws the menu over a darkened picture (the
     * full-screen menu), 1 on a plain background (a dialog window). */
    int solid;
} ui;

/* Item results. */
#define UI_NONE 0
#define UI_ACTIVATE 1
#define UI_DECREASE 2
#define UI_INCREASE 3

/* Colors (0x00RRGGBB). */
#define UI_COLOR_PANEL     0x0E1424u
#define UI_COLOR_WINDOW    0x1A2236u
#define UI_COLOR_HIGHLIGHT 0x2C4C9Cu
#define UI_COLOR_TEXT      0xF0F0F0u
#define UI_COLOR_DIM       0x98A0B0u
#define UI_COLOR_TITLE     0xF8C048u

/* Call when switching to another screen, so it starts at the top. */
void ui_reset(ui *u);

/* Starts a frame: dims what's in the target and draws the title. */
void ui_begin(ui *u, const char *title);

/* A selectable row with an optional value shown on the right (may be NULL).
 * If `adjustable`, left/right (and clicks on the value) change it. */
int ui_item(ui *u, const char *label, const char *value, int adjustable);

int ui_button(ui *u, const char *label);
int ui_toggle(ui *u, const char *label, int *value);
int ui_range(ui *u, const char *label, int *value, int min, int max, int step,
             const char *unit);
int ui_choice(ui *u, const char *label, int *value, const char *const *names, int count);

/* True if the user asked to go back (Esc, B, right-click) this frame. */
int ui_back(const ui *u);

/* Index of the selected row, for screens that need it. */
int ui_selected(const ui *u);

/* Sets the help line shown at the bottom for this frame. */
void ui_hint(ui *u, const char *text);

/* Finishes the frame: scroll bar, help line. */
void ui_end(ui *u);

/* A centred box with one or two lines of text, drawn over anything. */
void ui_message(const font_target *t, const char *line1, const char *line2);

/* The same box near the bottom, above the help line, for short notices that
 * shouldn't hide the menu rows. */
void ui_toast(const font_target *t, const char *line1, const char *line2);

/* Helpers for front-ends. */
void ui_fill_rect(const font_target *t, int x, int y, int w, int h, uint32_t color);
void ui_dim(const font_target *t);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_UI_H */
