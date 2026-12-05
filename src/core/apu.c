/*
 * Zerocart - 2A03 APU (audio processing unit)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Design notes
 * ------------
 * apu_tick() runs once per CPU cycle. Every channel produces a 4-bit (or
 * 7-bit for DMC) level; the levels are combined with the console's
 * non-linear mixer, averaged down to the output sample rate, and passed
 * through the same high- and low-pass filtering the console's output stage
 * has (90 Hz, 440 Hz high-pass; 14 kHz low-pass).
 *
 * Averaging is a simple anti-aliasing filter. A band-limited synthesizer
 * would be cleaner and can replace it later without changing the API.
 */
#include "apu.h"

#include <string.h>

#define CPU_CLOCK_NTSC 1789772.7272727

/* ------------------------------------------------------------------------ */
/* Hardware tables (NTSC)                                                    */
/* ------------------------------------------------------------------------ */

/* Length counter load values, indexed by the 5-bit value written. */
static const uint8_t length_table[32] = {
    10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
    12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30,
};

/* Pulse waveforms for the four duty settings, by sequencer step. */
static const uint8_t duty_table[4][8] = {
    { 0, 1, 0, 0, 0, 0, 0, 0 }, /* 12.5% */
    { 0, 1, 1, 0, 0, 0, 0, 0 }, /* 25% */
    { 0, 1, 1, 1, 1, 0, 0, 0 }, /* 50% */
    { 1, 0, 0, 1, 1, 1, 1, 1 }, /* 25% inverted */
};

/* Triangle: 32 steps down and back up. */
static const uint8_t triangle_table[32] = {
    15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
};

/* Noise and DMC periods, in CPU cycles. */
static const uint16_t noise_periods[16] = {
    4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068,
};
static const uint16_t dmc_rates[16] = {
    428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54,
};

/* Frame counter step times in CPU cycles since the sequence started. */
#define FRAME_STEP1 7457u
#define FRAME_STEP2 14913u
#define FRAME_STEP3 22371u
#define FRAME_STEP4 29829u /* 4-step mode */
#define FRAME_STEP5 37281u /* 5-step mode */

/* Non-linear mixer, as lookup tables (filled at power-on). */
static double pulse_mix[31];
static double tnd_mix[203];
static int mix_ready;

static void build_mixer(void)
{
    int i;
    if (mix_ready)
        return;
    pulse_mix[0] = 0.0;
    for (i = 1; i < 31; i++)
        pulse_mix[i] = 95.52 / (8128.0 / i + 100.0);
    tnd_mix[0] = 0.0;
    for (i = 1; i < 203; i++)
        tnd_mix[i] = 163.67 / (24329.0 / i + 100.0);
    mix_ready = 1;
}

/* ------------------------------------------------------------------------ */
/* Shared units                                                              */
/* ------------------------------------------------------------------------ */

static void envelope_clock(apu_envelope *e)
{
    if (e->start) {
        e->start = 0;
        e->decay = 15;
        e->divider = e->period;
    } else if (e->divider == 0) {
        e->divider = e->period;
        if (e->decay)
            e->decay--;
        else if (e->loop)
            e->decay = 15;
    } else {
        e->divider--;
    }
}

static uint8_t envelope_volume(const apu_envelope *e)
{
    return e->constant ? e->period : e->decay;
}

/* ------------------------------------------------------------------------ */
/* Pulse                                                                     */
/* ------------------------------------------------------------------------ */

static uint16_t sweep_target(const apu_pulse *p)
{
    uint16_t change = (uint16_t)(p->period >> p->sweep_shift);
    if (p->sweep_negate) {
        /* Pulse 1 subtracts one extra (ones' complement). */
        int target = (int)p->period - change - (p->ones_complement ? 1 : 0);
        return (uint16_t)(target < 0 ? 0 : target);
    }
    return (uint16_t)(p->period + change);
}

static int pulse_muted(const apu_pulse *p)
{
    return p->period < 8u || sweep_target(p) > 0x7FFu;
}

static void pulse_sweep_clock(apu_pulse *p)
{
    if (p->sweep_divider == 0 && p->sweep_enabled && p->sweep_shift && !pulse_muted(p))
        p->period = sweep_target(p);
    if (p->sweep_divider == 0 || p->sweep_reload) {
        p->sweep_divider = p->sweep_period;
        p->sweep_reload = 0;
    } else {
        p->sweep_divider--;
    }
}

static void pulse_timer_clock(apu_pulse *p)
{
    if (p->timer == 0) {
        p->timer = p->period;
        p->step = (uint8_t)((p->step + 7u) & 7u); /* the sequencer counts down */
    } else {
        p->timer--;
    }
}

static uint8_t pulse_output(const apu_pulse *p)
{
    if (!p->length || pulse_muted(p) || !duty_table[p->duty][p->step])
        return 0;
    return envelope_volume(&p->env);
}

static void pulse_write(apu_pulse *p, unsigned reg, uint8_t v)
{
    switch (reg) {
    case 0:
        p->duty = v >> 6;
        p->env.loop = (v >> 5) & 1u; /* also halts the length counter */
        p->env.constant = (v >> 4) & 1u;
        p->env.period = v & 0x0Fu;
        break;
    case 1:
        p->sweep_enabled = v >> 7;
        p->sweep_period = (v >> 4) & 7u;
        p->sweep_negate = (v >> 3) & 1u;
        p->sweep_shift = v & 7u;
        p->sweep_reload = 1;
        break;
    case 2:
        p->period = (uint16_t)((p->period & 0x700u) | v);
        break;
    case 3:
        p->period = (uint16_t)((p->period & 0x0FFu) | ((v & 7u) << 8));
        if (p->enabled)
            p->length = length_table[v >> 3];
        p->step = 0;
        p->env.start = 1;
        break;
    }
}

/* ------------------------------------------------------------------------ */
/* Triangle                                                                  */
/* ------------------------------------------------------------------------ */

static void triangle_timer_clock(apu_triangle *t)
{
    if (t->timer == 0) {
        t->timer = t->period;
        /* Periods below 2 are ultrasonic; real hardware outputs a muddy
         * middle level, which leaving the step alone approximates without
         * the popping. */
        if (t->length && t->linear && t->period >= 2u)
            t->step = (uint8_t)((t->step + 1u) & 31u);
    } else {
        t->timer--;
    }
}

static void triangle_linear_clock(apu_triangle *t)
{
    if (t->linear_reload)
        t->linear = t->linear_reload_value;
    else if (t->linear)
        t->linear--;
    if (!t->control)
        t->linear_reload = 0;
}

/* ------------------------------------------------------------------------ */
/* Noise                                                                     */
/* ------------------------------------------------------------------------ */

static void noise_timer_clock(apu_noise *n)
{
    if (n->timer == 0) {
        unsigned other = n->mode ? 6u : 1u;
        unsigned feedback = (n->shift ^ (n->shift >> other)) & 1u;
        n->timer = (uint16_t)(n->period - 1u);
        n->shift = (uint16_t)((n->shift >> 1) | (feedback << 14));
    } else {
        n->timer--;
    }
}

static uint8_t noise_output(const apu_noise *n)
{
    if (!n->length || (n->shift & 1u))
        return 0;
    return envelope_volume(&n->env);
}

/* ------------------------------------------------------------------------ */
/* DMC                                                                       */
/* ------------------------------------------------------------------------ */

static void dmc_restart(apu_dmc *d)
{
    d->address = d->sample_address;
    d->bytes_remaining = d->sample_length;
}

static void dmc_request_if_needed(apu_dmc *d)
{
    d->dma_request = !d->buffer_full && d->bytes_remaining > 0;
}

static void dmc_timer_clock(apu *a)
{
    apu_dmc *d = &a->dmc;
    if (d->timer > 0) {
        d->timer--;
        return;
    }
    d->timer = (uint16_t)(d->rate - 1u);

    if (!d->silence) {
        if (d->shift & 1u) {
            if (d->level <= 125u)
                d->level += 2;
        } else if (d->level >= 2u) {
            d->level -= 2;
        }
    }
    d->shift >>= 1;

    if (d->bits_remaining > 0)
        d->bits_remaining--;
    if (d->bits_remaining == 0) {
        d->bits_remaining = 8;
        if (d->buffer_full) {
            d->silence = 0;
            d->shift = d->buffer;
            d->buffer_full = 0;
            dmc_request_if_needed(d);
        } else {
            d->silence = 1;
        }
    }
}

void apu_dmc_fill(apu *a, uint8_t value)
{
    apu_dmc *d = &a->dmc;
    d->dma_request = 0;
    if (d->bytes_remaining == 0)
        return;
    d->buffer = value;
    d->buffer_full = 1;
    d->address = (uint16_t)(d->address == 0xFFFFu ? 0x8000u : d->address + 1u);
    if (--d->bytes_remaining == 0) {
        if (d->loop)
            dmc_restart(d);
        else if (d->irq_enabled)
            a->dmc_irq = 1;
    }
}

/* ------------------------------------------------------------------------ */
/* Frame counter                                                             */
/* ------------------------------------------------------------------------ */

static void quarter_frame(apu *a)
{
    envelope_clock(&a->pulse[0].env);
    envelope_clock(&a->pulse[1].env);
    envelope_clock(&a->noise.env);
    triangle_linear_clock(&a->triangle);
}

static void half_frame(apu *a)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (a->pulse[i].length && !a->pulse[i].env.loop)
            a->pulse[i].length--;
        pulse_sweep_clock(&a->pulse[i]);
    }
    if (a->triangle.length && !a->triangle.control)
        a->triangle.length--;
    if (a->noise.length && !a->noise.env.loop)
        a->noise.length--;
}

static void frame_counter_clock(apu *a)
{
    if (a->frame_reset_delay > 0 && --a->frame_reset_delay == 0) {
        a->five_step = a->pending_mode;
        a->frame_cycle = 0;
        if (a->five_step) {
            quarter_frame(a);
            half_frame(a);
        }
        return;
    }

    a->frame_cycle++;
    switch (a->frame_cycle) {
    case FRAME_STEP1:
    case FRAME_STEP3:
        quarter_frame(a);
        break;
    case FRAME_STEP2:
        quarter_frame(a);
        half_frame(a);
        break;
    case FRAME_STEP4 - 1u:
        if (!a->five_step && !a->irq_inhibit)
            a->frame_irq = 1;
        break;
    case FRAME_STEP4:
        if (!a->five_step) {
            quarter_frame(a);
            half_frame(a);
            if (!a->irq_inhibit)
                a->frame_irq = 1;
        }
        break;
    case FRAME_STEP4 + 1u:
        if (!a->five_step) {
            if (!a->irq_inhibit)
                a->frame_irq = 1;
            a->frame_cycle = 0;
        }
        break;
    case FRAME_STEP5:
        quarter_frame(a);
        half_frame(a);
        break;
    case FRAME_STEP5 + 1u:
        a->frame_cycle = 0;
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------------ */
/* Output                                                                    */
/* ------------------------------------------------------------------------ */

static double mix(const apu *a)
{
    unsigned p = pulse_output(&a->pulse[0]) + pulse_output(&a->pulse[1]);
    unsigned t = triangle_table[a->triangle.step];
    unsigned n = noise_output(&a->noise);
    unsigned d = a->dmc.level;
    return pulse_mix[p] + tnd_mix[3u * t + 2u * n + d];
}

static void push_sample(apu *a, double x)
{
    double y;
    int s;

    /* The channels idle at a DC level (the triangle rests at 15). Start the
     * filters settled at that level instead of clicking at power-on. */
    if (!a->filters_primed) {
        a->hp90_prev_in = x;
        a->filters_primed = 1;
    }

    /* Two first-order high-pass filters and one low-pass, like the console. */
    y = a->hp90_a * (a->hp90_prev_out + x - a->hp90_prev_in);
    a->hp90_prev_in = x;
    a->hp90_prev_out = y;
    x = y;
    y = a->hp440_a * (a->hp440_prev_out + x - a->hp440_prev_in);
    a->hp440_prev_in = x;
    a->hp440_prev_out = y;
    x = y;
    a->lp_prev += a->lp_b * (x - a->lp_prev);
    x = a->lp_prev;

    s = (int)(x * 32767.0 * 1.6);
    if (s > 32767)
        s = 32767;
    if (s < -32768)
        s = -32768;

    if (a->count == APU_BUFFER_SIZE) {
        /* Nobody is reading: drop the oldest sample. */
        a->head = (a->head + 1u) % APU_BUFFER_SIZE;
        a->count--;
    }
    a->buffer[(a->head + a->count) % APU_BUFFER_SIZE] = (int16_t)s;
    a->count++;
}

size_t apu_read_samples(apu *a, int16_t *out, size_t max)
{
    size_t n = 0;
    while (n < max && a->count) {
        out[n++] = a->buffer[a->head];
        a->head = (a->head + 1u) % APU_BUFFER_SIZE;
        a->count--;
    }
    return n;
}

/* One-pole filter coefficients from a cutoff frequency (no <math.h>). */
static double rc_of(double cutoff)
{
    return 1.0 / (2.0 * 3.14159265358979323846 * cutoff);
}

void apu_set_sample_rate(apu *a, unsigned rate)
{
    double dt;
    if (rate < 8000u)
        rate = 8000u;
    a->sample_rate = rate;
    a->cycles_per_sample = CPU_CLOCK_NTSC / rate;
    dt = 1.0 / rate;
    a->hp90_a = rc_of(90.0) / (rc_of(90.0) + dt);
    a->hp440_a = rc_of(440.0) / (rc_of(440.0) + dt);
    a->lp_b = dt / (rc_of(14000.0) + dt);
}

/* ------------------------------------------------------------------------ */
/* Main loop and registers                                                   */
/* ------------------------------------------------------------------------ */

void apu_tick(apu *a)
{
    a->cycles++;

    /* Triangle, noise and DMC timers count CPU cycles; pulse timers count
     * every other CPU cycle. */
    triangle_timer_clock(&a->triangle);
    noise_timer_clock(&a->noise);
    dmc_timer_clock(a);
    if (a->cycles & 1u) {
        pulse_timer_clock(&a->pulse[0]);
        pulse_timer_clock(&a->pulse[1]);
    }
    frame_counter_clock(a);

    a->sample_sum += mix(a);
    a->sample_count++;
    a->sample_clock += 1.0;
    if (a->sample_clock >= a->cycles_per_sample) {
        a->sample_clock -= a->cycles_per_sample;
        push_sample(a, a->sample_sum / a->sample_count);
        a->sample_sum = 0.0;
        a->sample_count = 0;
    }
}

void apu_write(apu *a, uint16_t addr, uint8_t v)
{
    switch (addr) {
    case 0x4000: case 0x4001: case 0x4002: case 0x4003:
        pulse_write(&a->pulse[0], addr & 3u, v);
        break;
    case 0x4004: case 0x4005: case 0x4006: case 0x4007:
        pulse_write(&a->pulse[1], addr & 3u, v);
        break;

    case 0x4008:
        a->triangle.control = v >> 7; /* also halts the length counter */
        a->triangle.linear_reload_value = v & 0x7Fu;
        break;
    case 0x400A:
        a->triangle.period = (uint16_t)((a->triangle.period & 0x700u) | v);
        break;
    case 0x400B:
        a->triangle.period = (uint16_t)((a->triangle.period & 0x0FFu) | ((v & 7u) << 8));
        if (a->triangle.enabled)
            a->triangle.length = length_table[v >> 3];
        a->triangle.linear_reload = 1;
        break;

    case 0x400C:
        a->noise.env.loop = (v >> 5) & 1u;
        a->noise.env.constant = (v >> 4) & 1u;
        a->noise.env.period = v & 0x0Fu;
        break;
    case 0x400E:
        a->noise.mode = v >> 7;
        a->noise.period = noise_periods[v & 0x0Fu];
        break;
    case 0x400F:
        if (a->noise.enabled)
            a->noise.length = length_table[v >> 3];
        a->noise.env.start = 1;
        break;

    case 0x4010:
        a->dmc.irq_enabled = v >> 7;
        a->dmc.loop = (v >> 6) & 1u;
        a->dmc.rate = dmc_rates[v & 0x0Fu];
        if (!a->dmc.irq_enabled)
            a->dmc_irq = 0;
        break;
    case 0x4011:
        a->dmc.level = v & 0x7Fu;
        break;
    case 0x4012:
        a->dmc.sample_address = (uint16_t)(0xC000u + v * 64u);
        break;
    case 0x4013:
        a->dmc.sample_length = (uint16_t)(v * 16u + 1u);
        break;

    case 0x4015:
        a->pulse[0].enabled = v & 1u;
        a->pulse[1].enabled = (v >> 1) & 1u;
        a->triangle.enabled = (v >> 2) & 1u;
        a->noise.enabled = (v >> 3) & 1u;
        a->dmc.enabled = (v >> 4) & 1u;
        if (!a->pulse[0].enabled) a->pulse[0].length = 0;
        if (!a->pulse[1].enabled) a->pulse[1].length = 0;
        if (!a->triangle.enabled) a->triangle.length = 0;
        if (!a->noise.enabled) a->noise.length = 0;
        if (!a->dmc.enabled) {
            a->dmc.bytes_remaining = 0;
        } else if (a->dmc.bytes_remaining == 0) {
            dmc_restart(&a->dmc);
        }
        dmc_request_if_needed(&a->dmc);
        a->dmc_irq = 0;
        break;

    case 0x4017:
        a->pending_mode = v >> 7;
        a->irq_inhibit = (v >> 6) & 1u;
        if (a->irq_inhibit)
            a->frame_irq = 0;
        /* Takes effect 3 or 4 CPU cycles later depending on alignment. */
        a->frame_reset_delay = (a->cycles & 1u) ? 4 : 3;
        break;

    default:
        break;
    }
}

uint8_t apu_read_status(apu *a, uint8_t open_bus)
{
    uint8_t v = (uint8_t)(open_bus & 0x20u);
    if (a->pulse[0].length) v |= 0x01u;
    if (a->pulse[1].length) v |= 0x02u;
    if (a->triangle.length) v |= 0x04u;
    if (a->noise.length) v |= 0x08u;
    if (a->dmc.bytes_remaining) v |= 0x10u;
    if (a->frame_irq) v |= 0x40u;
    if (a->dmc_irq) v |= 0x80u;
    a->frame_irq = 0; /* reading clears the frame interrupt */
    return v;
}

/* ------------------------------------------------------------------------ */
/* Setup                                                                     */
/* ------------------------------------------------------------------------ */

void apu_power(apu *a)
{
    unsigned rate = a->sample_rate ? a->sample_rate : APU_DEFAULT_SAMPLE_RATE;
    build_mixer();
    memset(a, 0, sizeof *a);
    a->pulse[0].ones_complement = 1;
    a->noise.shift = 1;
    a->noise.period = noise_periods[0];
    a->dmc.rate = dmc_rates[0];
    a->dmc.bits_remaining = 8;
    a->dmc.silence = 1;
    apu_set_sample_rate(a, rate);
}

void apu_reset(apu *a)
{
    /* Reset silences all channels and restarts the frame counter. */
    apu_write(a, 0x4015, 0);
    a->frame_irq = 0;
    a->dmc_irq = 0;
    a->frame_cycle = 0;
    a->frame_reset_delay = 0;
    a->five_step = a->pending_mode;
}
