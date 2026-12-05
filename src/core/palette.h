/*
 * Zerocart - NTSC palette generator
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_PALETTE_H
#define ZEROCART_PALETTE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PALETTE_SIZE 512 /* 64 colors x 8 emphasis combinations */

/* The same knobs a TV has. palette_default_settings() gives the defaults. */
typedef struct palette_settings {
    double hue;        /* degrees; negative turns blues away from purple */
    double saturation; /* 1.0 = as decoded */
    double brightness; /* added to luma, 0.0 = none */
    double contrast;   /* luma multiplier, 1.0 = none */
} palette_settings;

palette_settings palette_default_settings(void);

/*
 * Fills `rgb` with 512 entries of 0x00RRGGBB, indexed by the 9-bit values
 * in the PPU framebuffer. The colors are computed from a model of the PPU's
 * composite video signal, not copied from any published palette.
 * `settings` may be NULL for the defaults.
 */
void palette_generate(uint32_t rgb[PALETTE_SIZE], const palette_settings *settings);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_PALETTE_H */
