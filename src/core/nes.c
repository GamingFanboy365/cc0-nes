/*
 * Zerocart - the whole console: bus, timing and controllers
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Timing: the CPU drives everything. Each CPU bus access is one CPU cycle,
 * and before the access happens the PPU runs 3 dots (NTSC ratio).
 */
#include "nes.h"

#include <string.h>

/* One CPU cycle of time for everything that isn't the CPU. */
static void tick(nes *n)
{
    ppu_tick(&n->ppu);
    ppu_tick(&n->ppu);
    ppu_tick(&n->ppu);
    apu_tick(&n->apu);
    cart_cpu_clock(&n->cart);
    n->cycles++;
    cpu_set_nmi(&n->cpu, n->ppu.nmi_out);
    cpu_set_irq(&n->cpu, CPU_IRQ_APU_FRAME, n->apu.frame_irq);
    cpu_set_irq(&n->cpu, CPU_IRQ_APU_DMC, n->apu.dmc_irq);
    cpu_set_irq(&n->cpu, CPU_IRQ_MAPPER, n->cart.irq);
}

/* ------------------------------------------------------------------------ */
/* CPU address space                                                         */
/* ------------------------------------------------------------------------ */

static void latch_inputs(nes *n)
{
    n->shift[0] = n->buttons[0];
    n->shift[1] = n->buttons[1];
    /* The paddle sends its reading inverted, most significant bit first. */
    n->paddle_shift = (uint8_t)~n->paddle_value;
}

/* Reads $4016 (port 0) or $4017 (port 1). */
static uint8_t read_controller(nes *n, int port)
{
    uint8_t value = 0, paddle_bit;

    if (n->strobe)
        latch_inputs(n);

    if (n->input[port] == NES_INPUT_STANDARD) {
        value = n->shift[port] & 1u;
        /* After 8 reads, an official controller returns 1s. */
        n->shift[port] = (uint8_t)((n->shift[port] >> 1) | 0x80u);
    }

    paddle_bit = (uint8_t)(n->paddle_shift >> 7);
    if (port == NES_PORT_2 && n->input[NES_PORT_2] == NES_INPUT_VAUS) {
        /* NES paddle: fire on D3, knob data on D4. */
        value |= (uint8_t)((n->paddle_fire ? 0x08u : 0u) | (paddle_bit << 4));
        n->paddle_shift = (uint8_t)(n->paddle_shift << 1);
    } else if (n->input[NES_PORT_EXPANSION] == NES_INPUT_VAUS_FAMICOM) {
        /* Famicom paddle: fire on $4016 D1, knob data on $4017 D1. */
        if (port == NES_PORT_1) {
            value |= n->paddle_fire ? 0x02u : 0u;
        } else {
            value |= (uint8_t)(paddle_bit << 1);
            n->paddle_shift = (uint8_t)(n->paddle_shift << 1);
        }
    }

    /* Only the low bits are driven; the rest float at the last bus value. */
    return (uint8_t)((n->open_bus & 0xE0u) | value);
}

static uint8_t bus_peek(nes *n, uint16_t addr)
{
    if (addr < 0x2000u)
        return n->ram[addr & 0x7FFu];
    if (addr < 0x4000u)
        return ppu_read_register(&n->ppu, addr & 7u);
    if (addr == 0x4016u)
        return read_controller(n, 0);
    if (addr == 0x4017u)
        return read_controller(n, 1);
    if (addr == 0x4015u)
        return apu_read_status(&n->apu, n->open_bus);
    if (addr < 0x4020u)
        return n->open_bus;
    return cart_cpu_read(&n->cart, addr, n->open_bus);
}

/* OAM DMA: copies a 256-byte page into sprite memory, halting the CPU. */
static void oam_dma(nes *n, uint8_t page)
{
    unsigned i;
    n->in_dma = 1;
    tick(n);              /* halt cycle */
    if (n->cycles & 1u)
        tick(n);          /* align to a read cycle */
    for (i = 0; i < 256u; i++) {
        uint8_t v;
        tick(n);
        v = bus_peek(n, (uint16_t)(((unsigned)page << 8) | i));
        n->open_bus = v;
        tick(n);
        ppu_write_oam(&n->ppu, v);
    }
    n->in_dma = 0;
}

/*
 * DMC sample fetch: the CPU is halted for about 4 cycles while the APU reads
 * one byte. The halt can only start on a CPU read cycle, so it's handled
 * here, before the CPU's own read.
 */
static void dmc_dma(nes *n)
{
    uint8_t v;
    n->in_dma = 1;
    tick(n); /* halt */
    tick(n); /* dummy */
    if (n->cycles & 1u)
        tick(n); /* align */
    tick(n);
    v = bus_peek(n, n->apu.dmc.address);
    n->open_bus = v;
    apu_dmc_fill(&n->apu, v);
    n->in_dma = 0;
}

static uint8_t bus_read(void *ctx, uint16_t addr)
{
    nes *n = (nes *)ctx;
    if (n->apu.dmc.dma_request && !n->in_dma)
        dmc_dma(n);
    tick(n);
    n->open_bus = bus_peek(n, addr);
    return n->open_bus;
}

static void bus_write(void *ctx, uint16_t addr, uint8_t value)
{
    nes *n = (nes *)ctx;
    tick(n);
    n->open_bus = value;

    if (addr < 0x2000u) {
        n->ram[addr & 0x7FFu] = value;
    } else if (addr < 0x4000u) {
        ppu_write_register(&n->ppu, addr & 7u, value);
    } else if (addr == 0x4014u) {
        oam_dma(n, value);
    } else if (addr == 0x4016u) {
        n->strobe = value & 1u;
        if (n->strobe)
            latch_inputs(n);
    } else if (addr < 0x4020u) {
        apu_write(&n->apu, addr, value);
    } else {
        cart_cpu_write(&n->cart, addr, value);
    }
}

/* ------------------------------------------------------------------------ */
/* Public interface                                                          */
/* ------------------------------------------------------------------------ */

void nes_init(nes *n)
{
    memset(n, 0, sizeof *n);
    n->input[NES_PORT_1] = NES_INPUT_STANDARD;
    n->input[NES_PORT_2] = NES_INPUT_STANDARD;
    cpu_init(&n->cpu, bus_read, bus_write, n);
    ppu_init(&n->ppu, &n->cart);
    apu_power(&n->apu);
}

cart_result nes_load_rom(nes *n, const uint8_t *data, size_t size)
{
    cart_result r = cart_load(&n->cart, data, size);
    n->rom_loaded = (r == CART_OK);
    nes_plug_default_inputs(n);
    nes_set_paddle(n, NES_PADDLE_RANGE / 2u, 0);
    return r;
}

void nes_plug_default_inputs(nes *n)
{
    /* What the game expects (NES 2.0 "default expansion device"). */
    n->input[NES_PORT_1] = NES_INPUT_STANDARD;
    n->input[NES_PORT_2] = NES_INPUT_STANDARD;
    n->input[NES_PORT_EXPANSION] = NES_INPUT_NONE;
    if (n->cart.input_device == 0x0Fu)
        n->input[NES_PORT_2] = NES_INPUT_VAUS;
    else if (n->cart.input_device == 0x10u)
        n->input[NES_PORT_EXPANSION] = NES_INPUT_VAUS_FAMICOM;
}

void nes_power(nes *n)
{
    /* RAM contents at power-on are undefined; zero is a common choice. */
    memset(n->ram, 0, sizeof n->ram);
    n->open_bus = 0;
    n->cycles = 0;
    n->strobe = 0;
    n->shift[0] = n->shift[1] = 0;
    n->in_dma = 0;
    if (n->rom_loaded)
        cart_power(&n->cart);
    ppu_power(&n->ppu);
    apu_power(&n->apu);
    cpu_power(&n->cpu);
}

void nes_reset(nes *n)
{
    ppu_reset(&n->ppu);
    apu_reset(&n->apu);
    cpu_reset(&n->cpu);
}

void nes_run_frame(nes *n)
{
    if (!n->rom_loaded)
        return;
    n->ppu.frame_done = 0;
    while (!n->ppu.frame_done)
        cpu_step(&n->cpu);
}

void nes_set_sample_rate(nes *n, unsigned rate)
{
    apu_set_sample_rate(&n->apu, rate);
}

size_t nes_read_samples(nes *n, int16_t *out, size_t max)
{
    return apu_read_samples(&n->apu, out, max);
}

void nes_set_input(nes *n, int port, nes_input device)
{
    if (port < 0 || port > NES_PORT_EXPANSION)
        return;
    n->input[port] = device;
}

nes_input nes_get_input(const nes *n, int port)
{
    if (port < 0 || port > NES_PORT_EXPANSION)
        return NES_INPUT_NONE;
    return n->input[port];
}

void nes_set_paddle(nes *n, unsigned position, int fire)
{
    if (position > NES_PADDLE_RANGE)
        position = NES_PADDLE_RANGE;
    /* The knob covers about $A0 steps. With the centring trimmer set the way
     * Arkanoid expects, fully left reads $62 and the top end wraps past $FF. */
    n->paddle_value = (uint8_t)((0x62u + position) & 0xFFu);
    n->paddle_fire = fire ? 1u : 0u;
}

void nes_set_buttons(nes *n, int port, uint8_t buttons)
{
    if (port < 0 || port > 1)
        return;
    /* A real controller can't press opposite directions at once, and some
     * games misbehave if it happens. */
    if ((buttons & (NES_BUTTON_LEFT | NES_BUTTON_RIGHT)) == (NES_BUTTON_LEFT | NES_BUTTON_RIGHT))
        buttons &= (uint8_t)~(NES_BUTTON_LEFT | NES_BUTTON_RIGHT);
    if ((buttons & (NES_BUTTON_UP | NES_BUTTON_DOWN)) == (NES_BUTTON_UP | NES_BUTTON_DOWN))
        buttons &= (uint8_t)~(NES_BUTTON_UP | NES_BUTTON_DOWN);
    n->buttons[port] = buttons;
}
