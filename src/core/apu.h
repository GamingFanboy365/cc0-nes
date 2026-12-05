/*
 * Zerocart - 2A03 APU (audio processing unit)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_APU_H
#define ZEROCART_APU_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APU_DEFAULT_SAMPLE_RATE 48000u
#define APU_BUFFER_SIZE 8192u /* samples; about 170 ms at 48 kHz */

typedef struct apu_envelope {
    uint8_t start, loop, constant, period, divider, decay;
} apu_envelope;

typedef struct apu_pulse {
    uint8_t enabled;
    uint8_t duty, step;
    uint16_t period, timer;
    uint8_t length;
    apu_envelope env;
    uint8_t sweep_enabled, sweep_period, sweep_negate, sweep_shift;
    uint8_t sweep_divider, sweep_reload;
    uint8_t ones_complement; /* pulse 1 negates differently from pulse 2 */
} apu_pulse;

typedef struct apu_triangle {
    uint8_t enabled;
    uint8_t control, linear_reload_value, linear, linear_reload;
    uint16_t period, timer;
    uint8_t step;
    uint8_t length;
} apu_triangle;

typedef struct apu_noise {
    uint8_t enabled;
    uint8_t mode;
    uint16_t period, timer;
    uint16_t shift;
    uint8_t length;
    apu_envelope env;
} apu_noise;

typedef struct apu_dmc {
    uint8_t enabled;
    uint8_t irq_enabled, loop;
    uint16_t rate, timer;
    uint8_t level;
    uint16_t sample_address, sample_length;
    uint16_t address, bytes_remaining;
    uint8_t buffer, buffer_full;
    uint8_t shift, bits_remaining, silence;
    uint8_t dma_request; /* set when the console must fetch a byte */
} apu_dmc;

typedef struct apu {
    apu_pulse pulse[2];
    apu_triangle triangle;
    apu_noise noise;
    apu_dmc dmc;

    /* Frame counter. */
    uint8_t five_step, irq_inhibit;
    uint32_t frame_cycle;
    int frame_reset_delay;   /* cycles until a $4017 write takes effect */
    uint8_t pending_mode;
    uint8_t frame_irq, dmc_irq;
    uint64_t cycles;

    /* Output: averaging resampler, then the console's analog filters. */
    unsigned sample_rate;
    double cycles_per_sample;
    double sample_clock, sample_sum;
    unsigned sample_count;
    double hp90_prev_in, hp90_prev_out, hp440_prev_in, hp440_prev_out, lp_prev;
    double hp90_a, hp440_a, lp_b;
    uint8_t filters_primed;

    int16_t buffer[APU_BUFFER_SIZE];
    size_t head, count;
} apu;

void apu_power(apu *a);
void apu_reset(apu *a);
void apu_set_sample_rate(apu *a, unsigned rate);

/* One CPU cycle. */
void apu_tick(apu *a);

void apu_write(apu *a, uint16_t addr, uint8_t value);
uint8_t apu_read_status(apu *a, uint8_t open_bus); /* $4015 */

/* Gives the DMC the byte it asked for with dmc.dma_request. */
void apu_dmc_fill(apu *a, uint8_t value);

/* Copies up to `max` samples out of the output buffer. */
size_t apu_read_samples(apu *a, int16_t *out, size_t max);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_APU_H */
