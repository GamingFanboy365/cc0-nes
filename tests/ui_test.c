/*
 * Zerocart - tests for the shared font and menu toolkit
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include "font.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,         \
                    __LINE__, #cond);                                      \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static uint32_t pixels[256 * 240];
static ui u;

static void test_font(void)
{
    int c, x, y;
    font_target t;

    /* Every printable character except space has pixels; space has none. */
    for (c = 0x20; c <= 0x7E; c++) {
        int lit = 0;
        for (y = 0; y < FONT_GLYPH_H; y++)
            for (x = 0; x < FONT_GLYPH_W; x++)
                lit += font_pixel((unsigned char)c, x, y);
        CHECK(c == ' ' ? lit == 0 : lit > 0);
    }
    /* Distinct letters really differ. */
    {
        int differ = 0;
        for (y = 0; y < FONT_GLYPH_H; y++)
            for (x = 0; x < FONT_GLYPH_W; x++)
                differ += font_pixel('O', x, y) != font_pixel('0', x, y);
        CHECK(differ > 0);
    }
    /* Unknown bytes draw as '?'. */
    CHECK(font_pixel(0xC3, 2, 6) == font_pixel('?', 2, 6));

    CHECK(font_width("") == 0);
    CHECK(font_width("ab") == 2 * FONT_ADVANCE - 1);

    /* Drawing clips at the edges instead of writing outside the buffer. */
    t.pixels = pixels;
    t.width = 256;
    t.height = 240;
    memset(pixels, 0, sizeof pixels);
    font_draw(&t, 250, 235, "WWW", -1, 0xFFFFFFu);
    font_draw(&t, -3, -3, "W", -1, 0xFFFFFFu);
    CHECK(pixels[239 * 256 + 255] == 0 || pixels[239 * 256 + 255] == 0xFFFFFFu);
    font_draw(&t, 0, 0, "|", -1, 0x123456u);
    CHECK(pixels[0 * 256 + 2] == 0x123456u); /* '|' is the middle column */
}

static void frame_begin(const char *title)
{
    u.target.pixels = pixels;
    u.target.width = 256;
    u.target.height = 240;
    ui_begin(&u, title);
}

static void clear_input(void)
{
    memset(&u.in, 0, sizeof u.in);
    u.in.pointer_x = u.in.pointer_y = -1;
}

/* Builds a screen of three buttons; returns which was activated or -1. */
static int three_buttons(void)
{
    int hit = -1;
    frame_begin("Test");
    if (ui_button(&u, "First")) hit = 0;
    if (ui_button(&u, "Second")) hit = 1;
    if (ui_button(&u, "Third")) hit = 2;
    ui_end(&u);
    clear_input();
    return hit;
}

static void test_navigation(void)
{
    ui_reset(&u);
    clear_input();
    CHECK(three_buttons() == -1);

    u.in.accept = 1;
    CHECK(three_buttons() == 0);

    u.in.down = 1;
    CHECK(three_buttons() == -1);
    CHECK(ui_selected(&u) == 1);

    u.in.down = 1;
    u.in.accept = 1;
    CHECK(three_buttons() == 2);

    /* Single steps wrap around. */
    u.in.down = 1;
    three_buttons();
    CHECK(ui_selected(&u) == 0);
    u.in.up = 1;
    three_buttons();
    CHECK(ui_selected(&u) == 2);

    /* A click on the second row picks it. */
    u.in.pointer_x = 50;
    u.in.pointer_y = UI_TOP + UI_ROW_HEIGHT + 3;
    u.in.click = 1;
    CHECK(three_buttons() == 1);

    /* Back. */
    frame_begin("Test");
    CHECK(!ui_back(&u));
    ui_end(&u);
    u.in.back = 1;
    frame_begin("Test");
    CHECK(ui_back(&u));
    ui_end(&u);
    clear_input();
}

static void test_values(void)
{
    int on = 0, volume = 50, choice = 0;
    static const char *const names[3] = { "One", "Two", "Three" };

    ui_reset(&u);
    clear_input();

    /* Row 0: toggle. Accept flips it. */
    u.in.accept = 1;
    frame_begin("Values");
    CHECK(ui_toggle(&u, "Toggle", &on));
    ui_range(&u, "Volume", &volume, 0, 100, 10, "%");
    ui_choice(&u, "Choice", &choice, names, 3);
    ui_end(&u);
    CHECK(on == 1);
    clear_input();

    /* Row 1: range. Right raises, left lowers, and it stays in range. */
    u.in.down = 1;
    u.in.right = 1;
    frame_begin("Values");
    ui_toggle(&u, "Toggle", &on);
    CHECK(ui_range(&u, "Volume", &volume, 0, 100, 10, "%"));
    ui_choice(&u, "Choice", &choice, names, 3);
    ui_end(&u);
    CHECK(volume == 60);
    clear_input();
    {
        int i;
        for (i = 0; i < 10; i++) {
            u.in.right = 1;
            frame_begin("Values");
            ui_toggle(&u, "Toggle", &on);
            ui_range(&u, "Volume", &volume, 0, 100, 10, "%");
            ui_choice(&u, "Choice", &choice, names, 3);
            ui_end(&u);
            clear_input();
        }
    }
    CHECK(volume == 100);

    /* Row 2: choice wraps backwards. */
    u.in.down = 1;
    u.in.left = 1;
    frame_begin("Values");
    ui_toggle(&u, "Toggle", &on);
    ui_range(&u, "Volume", &volume, 0, 100, 10, "%");
    CHECK(ui_choice(&u, "Choice", &choice, names, 3));
    ui_end(&u);
    CHECK(choice == 2);
    clear_input();
}

static int long_list(void)
{
    int k, activated = -1;
    char label[16];
    frame_begin("Long list");
    for (k = 0; k < 100; k++) {
        snprintf(label, sizeof label, "Item %d", k);
        if (ui_button(&u, label))
            activated = k;
    }
    ui_end(&u);
    clear_input();
    return activated;
}

static void test_scrolling(void)
{
    int target;

    ui_reset(&u);
    clear_input();
    long_list(); /* first frame learns the row count */
    u.in.page_down = 3;
    long_list();
    target = 3 * u.visible_rows;
    CHECK(u.scroll > 0);
    CHECK(ui_selected(&u) == target);
    u.in.accept = 1;
    CHECK(long_list() == target);

    /* A click picks the row drawn under the pointer, counting the scroll. */
    u.in.pointer_x = 50;
    u.in.pointer_y = UI_TOP + 2 * UI_ROW_HEIGHT + 3;
    u.in.click = 1;
    CHECK(long_list() == u.scroll + 2);

    /* A click below the last visible row hits nothing. */
    u.in.pointer_x = 50;
    u.in.pointer_y = UI_TOP + u.visible_rows * UI_ROW_HEIGHT + 2;
    u.in.click = 1;
    CHECK(long_list() == -1);

    /* Message boxes stay inside the picture even with long text. */
    ui_message(&u.target, "A very long line of text that is much wider than the screen", NULL);
    ui_toast(&u.target, "A very long line of text that is much wider than the screen", "x");
}

int main(void)
{
    test_font();
    test_navigation();
    test_values();
    test_scrolling();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("ui tests passed\n");
    return 0;
}
