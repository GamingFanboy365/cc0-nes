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
 *   - hue 0 is always high, hue 13 always low, hues 14-15 are blank level,
 *   - each emphasis bit lowers the signal during one half of the cycle.
 *
 * We rebuild that wave from voltages measured on real 2C02 consoles, then
 * decode it the way an NTSC television does:
 *   - brightness (Y) is the wave's average, measured from the blanking level
 *     in standard units where 100 IRE (714 mV) is full white;
 *   - color (U/V) is the strength and phase of the wave's fundamental,
 *     compared with the color burst. A TV's automatic color control scales
 *     chroma so the burst reads at the standard 40 IRE; the NES's burst is
 *     stronger than that, so its colors come out a little calmer than a
 *     naive decode suggests;
 *   - real 2C02 chips delay brighter signals slightly ("differential
 *     phase"), which turns the hue of each brighter row a few degrees.
 * The standard YUV equations then give RGB. The TV-style knobs in
 * palette_settings default to neutral, so the default palette is the console
 * as a standard TV shows it, with no hand-tuning.
 *
 * Only standard arithmetic is used (no <math.h>), so the core needs no libm.
 */
#include "palette.h"

/* 2C02 output voltages (volts, into a 75-ohm TV input) for luma 0-3, as
 * published from measurements on the NESdev Wiki ("NTSC video"). The second
 * pair of tables is the same levels while an emphasis bit is lowering them. */
static const double level_low[4]        = { 0.228, 0.312, 0.552, 0.880 };
static const double level_high[4]       = { 0.616, 0.840, 1.100, 1.100 };
static const double level_low_dimmed[4]  = { 0.192, 0.256, 0.448, 0.712 };
static const double level_high_dimmed[4] = { 0.500, 0.676, 0.896, 0.896 };
#define LEVEL_BLANK 0.312       /* also the "black" of colors $xE/$xF */
#define BURST_LOW 0.148
#define BURST_HIGH 0.524
#define VOLTS_100_IRE 0.714     /* standard NTSC: white is 100 IRE = 714 mV */
#define BURST_STANDARD_IRE 20.0 /* standard burst amplitude (40 IRE peak to peak) */

/*
 * Demodulation angle for each of the 12 phase steps: 15 - 30*p degrees.
 * The offset is chosen so the color burst (the phase of hue 8) decodes at
 * 180 degrees (-U), as a TV expects; hue n then decodes at (n - 2) * 30
 * degrees. Written out so <math.h> isn't needed.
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
    int high, dimmed;

    if (hue >= 0x0Eu)
        return LEVEL_BLANK; /* not affected by emphasis */
    if (hue == 0)
        high = 1;
    else if (hue == 0x0Du)
        high = 0;
    else
        high = in_phase(hue, step);

    /* Emphasis bits (red, green, blue) are active in the phases of hues
     * 12, 4 and 8, half a cycle each. */
    dimmed = ((emphasis & 1u) && in_phase(0x0Cu, step))
          || ((emphasis & 2u) && in_phase(0x04u, step))
          || ((emphasis & 4u) && in_phase(0x08u, step));

    if (dimmed)
        return high ? level_high_dimmed[luma] : level_low_dimmed[luma];
    return high ? level_high[luma] : level_low[luma];
}

/* Strength of the wave's fundamental (one subcarrier cycle) along U and V. */
static void demodulate(const double wave[12], double *y, double *u, double *v)
{
    unsigned step;
    *y = *u = *v = 0.0;
    for (step = 0; step < 12u; step++) {
        *y += wave[step];
        *u += wave[step] * phase_cos[step];
        *v += wave[step] * phase_sin[step];
    }
    /* Average for luma; 2/N for the amplitude of the fundamental. */
    *y /= 12.0;
    *u *= 2.0 / 12.0;
    *v *= 2.0 / 12.0;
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

static double square_root(double x)
{
    double r = x > 1.0 ? x : 1.0;
    int i;
    if (x <= 0.0)
        return 0.0;
    for (i = 0; i < 40; i++)
        r = 0.5 * (r + x / r);
    return r;
}

palette_settings palette_default_settings(void)
{
    palette_settings s;
    s.hue = 0.0;
    s.saturation = 1.0;
    s.brightness = 0.0;
    s.contrast = 1.0;
    s.phase_skew = PALETTE_SKEW_2C02G;
    return s;
}

void palette_generate(uint32_t rgb[PALETTE_SIZE], const palette_settings *settings)
{
    const double deg = 3.14159265358979323846 / 180.0;
    palette_settings s = settings ? *settings : palette_default_settings();
    double burst[12], by, bu, bv, chroma_gain;
    unsigned entry, step;

    /* The TV's automatic color control: scale chroma so the burst's
     * fundamental reads at the standard amplitude. */
    for (step = 0; step < 12u; step++)
        burst[step] = in_phase(8u, step) ? BURST_HIGH : BURST_LOW;
    demodulate(burst, &by, &bu, &bv);
    chroma_gain = (BURST_STANDARD_IRE / 100.0 * VOLTS_100_IRE) / square_root(bu * bu + bv * bv);

    for (entry = 0; entry < PALETTE_SIZE; entry++) {
        unsigned color = entry & 0x3Fu;
        unsigned emphasis = entry >> 6;
        unsigned luma = (color >> 4) & 3u;
        double wave[12], y, u, v, r, g, b, angle;

        for (step = 0; step < 12u; step++)
            wave[step] = signal_at(color, emphasis, step);
        demodulate(wave, &y, &u, &v);

        /* Standard units: blank = 0, 100 IRE = 1. */
        y = (y - LEVEL_BLANK) / VOLTS_100_IRE;
        u = u * chroma_gain / VOLTS_100_IRE * s.saturation;
        v = v * chroma_gain / VOLTS_100_IRE * s.saturation;

        /* Hue: the TV's knob plus the chip's differential phase, which
         * grows with each brighter row of the palette. */
        angle = (s.hue + s.phase_skew * (double)luma) * deg;
        {
            double c = series_cos(angle), sn = series_sin(angle);
            double ru = u * c - v * sn;
            double rv = u * sn + v * c;
            u = ru;
            v = rv;
        }

        y = y * s.contrast + s.brightness;

        /* Standard YUV to RGB. */
        r = y + 1.139883 * v;
        g = y - 0.394642 * u - 0.580622 * v;
        b = y + 2.032062 * u;

        rgb[entry] = (to_byte(r) << 16) | (to_byte(g) << 8) | to_byte(b);
    }
}
