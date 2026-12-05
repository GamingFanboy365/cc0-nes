/*
 * Zerocart - our own small pixel font for on-screen menus
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_FONT_H
#define ZEROCART_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Each glyph is 5x8 pixels (the last row is for descenders). Text is laid
 * out on a 6-pixel advance so letters get one pixel of space. */
#define FONT_GLYPH_W 5
#define FONT_GLYPH_H 8
#define FONT_ADVANCE 6

/* A 32-bit 0x00RRGGBB image to draw into. */
typedef struct font_target {
    uint32_t *pixels;
    int width, height;
} font_target;

/* Is pixel (x, y) of character `c` set? Characters outside printable ASCII
 * are drawn as '?'. */
int font_pixel(unsigned char c, int x, int y);

/* Draws `text` with its top-left corner at (x, y), clipped to the target.
 * Stops after `max_chars` characters if that is >= 0. */
void font_draw(const font_target *t, int x, int y, const char *text,
               int max_chars, uint32_t color);

/* Width in pixels of `text` (without the trailing space). */
int font_width(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_FONT_H */
