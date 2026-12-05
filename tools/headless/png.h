/*
 * Zerocart - minimal PNG writer (uncompressed, 8-bit RGB)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_PNG_H
#define ZEROCART_PNG_H

#include <stdint.h>

/* `pixels` is width*height entries of 0x00RRGGBB. Returns 0 on success. */
int png_write_rgb(const char *path, const uint32_t *pixels, unsigned width, unsigned height);

#endif /* ZEROCART_PNG_H */
