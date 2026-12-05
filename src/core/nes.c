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
    n->cycles++;
    cpu_set_nmi(&n->cpu, n->ppu.nmi_out);
    cpu_set_irq(&n->cpu, CPU_IRQ_MAPPER, n->cart.irq);
}

/* ------------------------------------------------------------------------ */
/* CPU address space                                                         */
/* ------------------------------------------------------------------------ */

static uint8_t read_controller(nes *n, int port)
{
    uint8_t bit;
    if (n->strobe)
        n->shift[port] = n->buttons[port];
    bit = n->shift[port] & 1u;
    /* After 8 reads, an official controller returns 1s. */
    n->shift[port] = (uint8_t)((n->shift[port] >> 1) | 0x80u);
    /* Only the low bits are driven; the rest float at the last bus value. */
    return (uint8_t)((n->open_bus & 0xE0u) | bit);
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
        return (uint8_t)(n->open_bus & 0x20u); /* APU status: no APU yet */
    if (addr < 0x4020u)
        return n->open_bus;
    return cart_cpu_read(&n->cart, addr, n->open_bus);
}

/* OAM DMA: copies a 256-byte page into sprite memory, halting the CPU. */
static void oam_dma(nes *n, uint8_t page)
{
    unsigned i;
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
}

static uint8_t bus_read(void *ctx, uint16_t addr)
{
    nes *n = (nes *)ctx;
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
        if (n->strobe) {
            n->shift[0] = n->buttons[0];
            n->shift[1] = n->buttons[1];
        }
    } else if (addr < 0x4020u) {
        /* APU registers: not emulated yet. */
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
    cpu_init(&n->cpu, bus_read, bus_write, n);
    ppu_init(&n->ppu, &n->cart);
}

cart_result nes_load_rom(nes *n, const uint8_t *data, size_t size)
{
    cart_result r = cart_load(&n->cart, data, size);
    n->rom_loaded = (r == CART_OK);
    return r;
}

void nes_power(nes *n)
{
    /* RAM contents at power-on are undefined; zero is a common choice. */
    memset(n->ram, 0, sizeof n->ram);
    n->open_bus = 0;
    n->cycles = 0;
    n->strobe = 0;
    n->shift[0] = n->shift[1] = 0;
    ppu_power(&n->ppu);
    cpu_power(&n->cpu);
}

void nes_reset(nes *n)
{
    ppu_reset(&n->ppu);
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
