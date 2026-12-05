/*
 * Zerocart - NTSC palette generator
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * How it works
 * ------------
 * The PPU doesn't store RGB colors. For each pixel it outputs a square wave
 * that switches between two voltages, twelve phase steps per color
 * subcarrier cycle:
 *   - the luma bits (color bits 4-5) pick the two voltages,
 *   - the hue (bits 0-3) picks which 6 of the 12 steps are high,
 *   - hue 0 is always high, hue 13 always low, hues 14-15 are black,
 *   - each emphasis bit dims the signal during one third of the cycle.
 * We generate that wave, then decode it like a TV: the average is the
 * brightness (Y), and the wave's phase and strength relative to the color
 * burst give the color (U/V). YUV then converts to RGB.
 *
 * A pure decode makes blues lean purple, because real TVs didn't decode
 * exactly to the broadcast standard. The default hue setting rotates
 * colors a little to match how the console typically looked on them.
 *
 * Only standard arithmetic is used (no <math.h>), so the core needs no libm.
 */
#include "palette.h"

/* Signal voltages for luma 0-3, relative to sync level (2C02 measurements). */
static const double level_low[4] = { 0.228, 0.312, 0.552, 0.880 };
static const double level_high[4] = { 0.616, 0.840, 1.100, 1.100 };
#define LEVEL_BLACK 0.312
#define LEVEL_WHITE 1.100
#define EMPHASIS_ATTENUATION 0.746

/*
 * Demodulation angle for each of the 12 phase steps: 15 - 30*p degrees.
 * The offset is chosen so the color burst (the phase of hue 8) decodes at
 * 180 degrees, as a TV expects. Written out so <math.h> isn't needed.
 */
static const double phase_cos[12] = {
     0.9659258263,  0.9659258263,  0.7071067812,  0.2588190451,
    -0.2588190451, -0.7071067812, -0.9659258263, -0.9659258263,
    -0.7071067812, -0.2588190451,  0.2588190451,  0.7071067812,
};
static const double phase_sin[12] = {
     0.2588190451, -0.2588190451, -0.7071067812, -0.9659258263,
    -0.9659258263, -0.7071067812, -0.2588190451,  0.2588190451,
     0.7071067812,  0.9659258263,  0.9659258263,  0.7071067812,
};

/* True during the 6 phase steps where a wave of this hue is high. */
static int in_phase(unsigned hue, unsigned step)
{
    return (hue + step) % 12u < 6u;
}

static double signal_at(unsigned color, unsigned emphasis, unsigned step)
{
    unsigned hue = color & 0x0Fu;
    unsigned luma = (color >> 4) & 3u;
    double v;

    if (hue >= 0x0Eu)
        return LEVEL_BLACK; /* not affected by emphasis */
    if (hue == 0)
        v = level_high[luma];
    else if (hue == 0x0Du)
        v = level_low[luma];
    else
        v = in_phase(hue, step) ? level_high[luma] : level_low[luma];

    /* Emphasis bits: red, green, blue line up with hues 12, 4 and 8. */
    if (((emphasis & 1u) && in_phase(0x0Cu, step))
        || ((emphasis & 2u) && in_phase(0x04u, step))
        || ((emphasis & 4u) && in_phase(0x08u, step)))
        v *= EMPHASIS_ATTENUATION;
    return v;
}

static uint32_t to_byte(double x)
{
    if (x <= 0.0)
        return 0;
    if (x >= 1.0)
        return 255;
    return (uint32_t)(x * 255.0 + 0.5);
}

/* sin/cos without <math.h>: Taylor series, after reducing to [-pi, pi]. */
static double reduce_angle(double x)
{
    const double pi = 3.14159265358979323846;
    while (x > pi)
        x -= 2.0 * pi;
    while (x < -pi)
        x += 2.0 * pi;
    return x;
}

static double series_sin(double x)
{
    double term, sum;
    int n;
    x = reduce_angle(x);
    term = x;
    sum = x;
    for (n = 1; n < 12; n++) {
        term *= -x * x / ((2.0 * n) * (2.0 * n + 1.0));
        sum += term;
    }
    return sum;
}

static double series_cos(double x)
{
    return series_sin(x + 1.57079632679489661923);
}

palette_settings palette_default_settings(void)
{
    palette_settings s;
    s.hue = -20.0;
    s.saturation = 1.0;
    s.brightness = 0.0;
    s.contrast = 1.0;
    return s;
}

void palette_generate(uint32_t rgb[PALETTE_SIZE], const palette_settings *settings)
{
    palette_settings s = settings ? *settings : palette_default_settings();
    double hue_rad = s.hue * (3.14159265358979323846 / 180.0);
    double hue_cos = series_cos(hue_rad) * s.saturation;
    double hue_sin = series_sin(hue_rad) * s.saturation;
    unsigned entry;

    for (entry = 0; entry < PALETTE_SIZE; entry++) {
        unsigned color = entry & 0x3Fu;
        unsigned emphasis = entry >> 6;
        double y = 0.0, u = 0.0, v = 0.0, r, g, b;
        unsigned step;

        for (step = 0; step < 12u; step++) {
            double level = signal_at(color, emphasis, step);
            y += level;
            u += level * phase_cos[step];
            v += level * phase_sin[step];
        }

        /* Average for luma; 2/N for the amplitude of the fundamental. */
        y /= 12.0;
        u *= 2.0 / 12.0;
        v *= 2.0 / 12.0;

        /* Scale so black is 0 and white is 1. */
        y = (y - LEVEL_BLACK) / (LEVEL_WHITE - LEVEL_BLACK);
        u /= LEVEL_WHITE - LEVEL_BLACK;
        v /= LEVEL_WHITE - LEVEL_BLACK;

        /* TV controls. */
        y = y * s.contrast + s.brightness;
        {
            double ru = u * hue_cos - v * hue_sin;
            double rv = u * hue_sin + v * hue_cos;
            u = ru;
            v = rv;
        }

        /* Standard YUV to RGB. */
        r = y + 1.13983 * v;
        g = y - 0.39465 * u - 0.58060 * v;
        b = y + 2.03211 * u;

        rgb[entry] = (to_byte(r) << 16) | (to_byte(g) << 8) | to_byte(b);
    }
}
