/*
 * Zerocart - a small menu toolkit drawn inside the game picture
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include "ui.h"

#include <stdio.h>
#include <string.h>

#define TEXT_X 10
#define SCROLLBAR_W 3

void ui_fill_rect(const font_target *t, int x, int y, int w, int h, uint32_t color)
{
    int i, j;
    for (j = y; j < y + h; j++) {
        if (j < 0 || j >= t->height)
            continue;
        for (i = x; i < x + w; i++)
            if (i >= 0 && i < t->width)
                t->pixels[j * t->width + i] = color;
    }
}

/* Darkens the picture to a quarter so the menu stands out but the game is
 * still visible behind it. */
void ui_dim(const font_target *t)
{
    int i, n = t->width * t->height;
    for (i = 0; i < n; i++)
        t->pixels[i] = (t->pixels[i] >> 2) & 0x3F3F3Fu;
}

static void draw_centered(const font_target *t, int y, const char *text, uint32_t color)
{
    int max_chars = (t->width - 4) / FONT_ADVANCE;
    int w = font_width(text);
    if (w > t->width - 4)
        w = max_chars * FONT_ADVANCE - 1;
    font_draw(t, (t->width - w) / 2, y, text, max_chars, color);
}

void ui_reset(ui *u)
{
    u->cursor = 0;
    u->scroll = 0;
    u->count_last = 0;
}

void ui_begin(ui *u, const char *title)
{
    const font_target *t = &u->target;
    int n = u->count_last;

    u->count = 0;
    u->back_pressed = u->in.back;
    u->hint = NULL;
    u->visible_rows = (t->height - UI_TOP - UI_BOTTOM_MARGIN) / UI_ROW_HEIGHT;
    if (u->visible_rows < 1)
        u->visible_rows = 1;

    /* Keyboard/gamepad movement, wrapping at the ends for single steps. */
    if (n > 0) {
        if (u->in.up) {
            u->cursor -= u->in.up;
            if (u->cursor < 0)
                u->cursor = (u->in.up == 1 && u->cursor == -1) ? n - 1 : 0;
        }
        if (u->in.down) {
            u->cursor += u->in.down;
            if (u->cursor >= n)
                u->cursor = (u->in.down == 1 && u->cursor == n) ? 0 : n - 1;
        }
        u->cursor += (u->in.page_down - u->in.page_up) * u->visible_rows;
        u->cursor -= u->in.wheel;
        if (u->cursor >= n)
            u->cursor = n - 1;
        if (u->cursor < 0)
            u->cursor = 0;
    }

    /* Keep the cursor on screen. */
    if (u->cursor < u->scroll)
        u->scroll = u->cursor;
    if (u->cursor >= u->scroll + u->visible_rows)
        u->scroll = u->cursor - u->visible_rows + 1;
    if (n > 0 && u->scroll > n - u->visible_rows)
        u->scroll = n - u->visible_rows;
    if (u->scroll < 0)
        u->scroll = 0;

    if (u->solid)
        ui_fill_rect(t, 0, 0, t->width, t->height, UI_COLOR_WINDOW);
    else
        ui_dim(t);
    ui_fill_rect(t, 0, 0, t->width, UI_TOP - 5, UI_COLOR_PANEL);
    ui_fill_rect(t, 0, UI_TOP - 5, t->width, 1, UI_COLOR_HIGHLIGHT);
    draw_centered(t, 5, title, UI_COLOR_TITLE);
}

int ui_item(ui *u, const char *label, const char *value, int adjustable)
{
    const font_target *t = &u->target;
    int index = u->count++;
    int row = index - u->scroll;
    int y = UI_TOP + row * UI_ROW_HEIGHT;
    int visible = row >= 0 && row < u->visible_rows;
    int right = t->width - SCROLLBAR_W - 6;
    int inside = visible && u->in.pointer_x >= 0 && u->in.pointer_x < right + 4
              && u->in.pointer_y >= y - 1 && u->in.pointer_y < y + UI_ROW_HEIGHT - 1;
    int selected, result = UI_NONE;
    char shown[64];
    int value_x = right;

    if (inside && (u->in.pointer_moved || u->in.click))
        u->cursor = index;
    selected = index == u->cursor;

    if (value) {
        if (adjustable && selected)
            snprintf(shown, sizeof shown, "< %s >", value);
        else
            snprintf(shown, sizeof shown, "%s", value);
        value_x = right - font_width(shown);
    }

    if (selected) {
        if (u->in.accept)
            result = adjustable ? UI_INCREASE : UI_ACTIVATE;
        else if (adjustable && u->in.left)
            result = UI_DECREASE;
        else if (adjustable && u->in.right)
            result = UI_INCREASE;
    }
    if (inside && u->in.click) {
        if (adjustable && value)
            result = u->in.pointer_x < value_x + (right - value_x) / 2 ? UI_DECREASE : UI_INCREASE;
        else
            result = UI_ACTIVATE;
    }

    if (visible) {
        int max_label = (value_x - TEXT_X - FONT_ADVANCE) / FONT_ADVANCE;
        if (selected)
            ui_fill_rect(t, 4, y - 1, right - 4 + 4, UI_ROW_HEIGHT, UI_COLOR_HIGHLIGHT);
        font_draw(t, TEXT_X, y, label, max_label, UI_COLOR_TEXT);
        if (value)
            font_draw(t, value_x, y, shown, -1, selected ? UI_COLOR_TEXT : UI_COLOR_DIM);
    }
    return result;
}

int ui_button(ui *u, const char *label)
{
    return ui_item(u, label, NULL, 0) == UI_ACTIVATE;
}

int ui_toggle(ui *u, const char *label, int *value)
{
    if (ui_item(u, label, *value ? "On" : "Off", 1) != UI_NONE) {
        *value = !*value;
        return 1;
    }
    return 0;
}

int ui_range(ui *u, const char *label, int *value, int min, int max, int step,
             const char *unit)
{
    char text[32];
    int r, old = *value;
    snprintf(text, sizeof text, "%d%s", *value, unit ? unit : "");
    r = ui_item(u, label, text, 1);
    if (r == UI_DECREASE)
        *value -= step;
    else if (r == UI_INCREASE)
        *value += step;
    if (*value < min)
        *value = min;
    if (*value > max)
        *value = max;
    return *value != old;
}

int ui_choice(ui *u, const char *label, int *value, const char *const *names, int count)
{
    int r, old = *value;
    if (*value < 0 || *value >= count)
        *value = 0;
    r = ui_item(u, label, names[*value], 1);
    if (r == UI_DECREASE)
        *value = (*value + count - 1) % count;
    else if (r == UI_INCREASE)
        *value = (*value + 1) % count;
    return *value != old;
}

int ui_back(const ui *u)
{
    return u->back_pressed;
}

int ui_selected(const ui *u)
{
    return u->cursor;
}

void ui_hint(ui *u, const char *text)
{
    u->hint = text;
}

void ui_end(ui *u)
{
    const font_target *t = &u->target;

    if (u->count > u->visible_rows) {
        int track_y = UI_TOP - 1;
        int track_h = u->visible_rows * UI_ROW_HEIGHT;
        int thumb_h = track_h * u->visible_rows / u->count;
        int thumb_y = track_y + track_h * u->scroll / u->count;
        int x = t->width - SCROLLBAR_W - 2;
        if (thumb_h < 4)
            thumb_h = 4;
        ui_fill_rect(t, x, track_y, SCROLLBAR_W, track_h, UI_COLOR_PANEL);
        ui_fill_rect(t, x, thumb_y, SCROLLBAR_W, thumb_h, UI_COLOR_DIM);
    }

    ui_fill_rect(t, 0, t->height - UI_BOTTOM_MARGIN + 2, t->width, UI_BOTTOM_MARGIN - 2,
                 UI_COLOR_PANEL);
    if (u->hint)
        draw_centered(t, t->height - UI_BOTTOM_MARGIN + 5, u->hint, UI_COLOR_DIM);

    u->count_last = u->count;
    if (u->count > 0 && u->cursor >= u->count)
        u->cursor = u->count - 1;
}

static void message_box(const font_target *t, int bottom, const char *line1,
                        const char *line2)
{
    int w1 = font_width(line1), w2 = line2 ? font_width(line2) : 0;
    int w = (w1 > w2 ? w1 : w2) + 20;
    int h = line2 ? 34 : 22;
    int x, y;
    if (w > t->width - 8)
        w = t->width - 8;
    x = (t->width - w) / 2;
    y = bottom ? t->height - UI_BOTTOM_MARGIN - h - 4 : (t->height - h) / 2;
    ui_fill_rect(t, x - 1, y - 1, w + 2, h + 2, UI_COLOR_HIGHLIGHT);
    ui_fill_rect(t, x, y, w, h, UI_COLOR_PANEL);
    draw_centered(t, y + 7, line1, UI_COLOR_TEXT);
    if (line2)
        draw_centered(t, y + 19, line2, UI_COLOR_DIM);
}

void ui_message(const font_target *t, const char *line1, const char *line2)
{
    message_box(t, 0, line1, line2);
}

void ui_toast(const font_target *t, const char *line1, const char *line2)
{
    message_box(t, 1, line1, line2);
}
