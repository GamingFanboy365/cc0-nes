/*
 * Zerocart - cartridges: ROM file parsing and mappers
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include "cart.h"

#include <string.h>

const char *cart_result_string(cart_result r)
{
    switch (r) {
    case CART_OK: return "ok";
    case CART_ERR_NOT_A_ROM: return "not an iNES/NES 2.0 ROM image";
    case CART_ERR_TRUNCATED: return "ROM image is shorter than its header says";
    case CART_ERR_UNSUPPORTED_MAPPER: return "mapper not supported yet";
    case CART_ERR_TOO_LARGE: return "cartridge RAM larger than supported";
    }
    return "unknown error";
}

static int mapper_supported(unsigned mapper)
{
    switch (mapper) {
    case 0: /* NROM */
    case 1: /* MMC1 (SxROM) */
    case 2: /* UxROM */
    case 3: /* CNROM */
    case 4: /* MMC3 (TxROM) */
    case 7: /* AxROM */
        return 1;
    default:
        return 0;
    }
}

/* ------------------------------------------------------------------------ */
/* Bank tables                                                               */
/* ------------------------------------------------------------------------ */

/* Bank numbers wrap at the ROM size, like the unconnected high address lines
 * on a real board. Negative numbers count from the end (-1 = last bank). */
static void map_prg8(cart *c, unsigned slot, long bank)
{
    size_t banks = c->prg_rom_size / 0x2000u;
    if (banks == 0)
        banks = 1;
    if (bank < 0)
        bank += (long)banks * (1L + (-bank - 1) / (long)banks);
    c->prg_map[slot] = ((size_t)bank % banks) * 0x2000u;
}

static void map_prg16(cart *c, unsigned slot, long bank)
{
    /* With an 8 KB ROM (rare), both halves see the same data. */
    if (c->prg_rom_size < 0x4000u) {
        map_prg8(c, slot, 0);
        map_prg8(c, slot + 1u, 0);
        return;
    }
    map_prg8(c, slot, bank * 2);
    map_prg8(c, slot + 1u, bank * 2 + 1);
}

static void map_prg32(cart *c, long bank)
{
    map_prg16(c, 0, bank * 2);
    map_prg16(c, 2, bank * 2 + 1);
}

static size_t chr_size(const cart *c)
{
    return c->chr_rom ? c->chr_rom_size : c->chr_ram_size;
}

static void map_chr1(cart *c, unsigned slot, unsigned bank)
{
    size_t banks = chr_size(c) / 0x400u;
    if (banks == 0)
        banks = 1;
    c->chr_map[slot] = ((size_t)bank % banks) * 0x400u;
}

static void map_chr(cart *c, unsigned slot, unsigned kb, unsigned bank)
{
    unsigned i;
    for (i = 0; i < kb; i++)
        map_chr1(c, slot + i, bank * kb + i);
}

/* ------------------------------------------------------------------------ */
/* MMC1: a 5-bit serial port that loads four internal registers              */
/* regs[0] control, regs[1] CHR bank 0, regs[2] CHR bank 1, regs[3] PRG bank */
/* ------------------------------------------------------------------------ */

static void mmc1_update(cart *c)
{
    uint8_t control = c->regs[0];
    long prg = c->regs[3] & 0x0Fu;
    long outer = 0;

    switch (control & 3u) {
    case 0: c->mirroring = MIRROR_SINGLE_LOW; break;
    case 1: c->mirroring = MIRROR_SINGLE_HIGH; break;
    case 2: c->mirroring = MIRROR_VERTICAL; break;
    default: c->mirroring = MIRROR_HORIZONTAL; break;
    }

    /* 512 KB boards (SUROM) take PRG address line 18 from a CHR register. */
    if (c->prg_rom_size > 0x40000u)
        outer = (c->regs[1] & 0x10u) ? 16 : 0;

    switch ((control >> 2) & 3u) {
    case 0:
    case 1: /* one 32 KB bank; the low bit is ignored */
        map_prg16(c, 0, outer + (prg & ~1L));
        map_prg16(c, 2, outer + (prg | 1L));
        break;
    case 2: /* first bank fixed at $8000, switchable at $C000 */
        map_prg16(c, 0, outer);
        map_prg16(c, 2, outer + prg);
        break;
    default: /* switchable at $8000, last bank fixed at $C000 */
        map_prg16(c, 0, outer + prg);
        map_prg16(c, 2, outer + 15);
        break;
    }

    if (control & 0x10u) { /* two 4 KB CHR banks */
        map_chr(c, 0, 4, c->regs[1]);
        map_chr(c, 4, 4, c->regs[2]);
    } else {               /* one 8 KB bank; the low bit is ignored */
        map_chr(c, 0, 8, c->regs[1] >> 1);
    }

    c->prg_ram_enabled = !(c->regs[3] & 0x10u);
}

static void mmc1_write(cart *c, uint16_t addr, uint8_t value)
{
    /* The chip only sees one write per pair of consecutive cycles, so the
     * double write of a read-modify-write instruction counts once. */
    int back_to_back = c->cpu_cycles == c->last_write_cycle + 1u;
    c->last_write_cycle = c->cpu_cycles;
    if (back_to_back)
        return;

    if (value & 0x80u) {
        c->shift = 0;
        c->shift_count = 0;
        c->regs[0] |= 0x0Cu;
        mmc1_update(c);
        return;
    }
    c->shift = (uint8_t)((c->shift >> 1) | ((value & 1u) << 4));
    if (++c->shift_count == 5u) {
        c->regs[(addr >> 13) & 3u] = c->shift;
        c->shift = 0;
        c->shift_count = 0;
        mmc1_update(c);
    }
}

/* ------------------------------------------------------------------------ */
/* MMC3: eight bank registers plus a scanline counter clocked by PPU A12     */
/* ------------------------------------------------------------------------ */

static void mmc3_update(cart *c)
{
    unsigned inv = (c->bank_select & 0x80u) ? 4u : 0u; /* CHR A12 inversion */

    if (c->bank_select & 0x40u) {
        map_prg8(c, 0, -2);
        map_prg8(c, 2, c->regs[6] & 0x3Fu);
    } else {
        map_prg8(c, 0, c->regs[6] & 0x3Fu);
        map_prg8(c, 2, -2);
    }
    map_prg8(c, 1, c->regs[7] & 0x3Fu);
    map_prg8(c, 3, -1);

    /* R0/R1 are 2 KB banks addressed in 1 KB units, so bit 0 is ignored. */
    map_chr1(c, 0u ^ inv, c->regs[0] & 0xFEu);
    map_chr1(c, 1u ^ inv, c->regs[0] | 0x01u);
    map_chr1(c, 2u ^ inv, c->regs[1] & 0xFEu);
    map_chr1(c, 3u ^ inv, c->regs[1] | 0x01u);
    map_chr1(c, 4u ^ inv, c->regs[2]);
    map_chr1(c, 5u ^ inv, c->regs[3]);
    map_chr1(c, 6u ^ inv, c->regs[4]);
    map_chr1(c, 7u ^ inv, c->regs[5]);
}

static void mmc3_write(cart *c, uint16_t addr, uint8_t value)
{
    int odd = addr & 1u;

    switch (addr & 0xE000u) {
    case 0x8000u:
        if (odd)
            c->regs[c->bank_select & 7u] = value;
        else
            c->bank_select = value;
        mmc3_update(c);
        break;
    case 0xA000u:
        /* The odd register is PRG RAM protection. We leave RAM enabled: the
         * MMC6 shares this mapper number and uses that register differently. */
        if (!odd && !c->four_screen)
            c->mirroring = (value & 1u) ? MIRROR_HORIZONTAL : MIRROR_VERTICAL;
        break;
    case 0xC000u:
        if (odd) {
            c->irq_counter = 0;
            c->irq_reload = 1;
        } else {
            c->irq_latch = value;
        }
        break;
    default: /* $E000 */
        c->irq_enabled = (uint8_t)odd;
        if (!odd)
            c->irq = 0;
        break;
    }
}

static void mmc3_clock_counter(cart *c)
{
    if (c->irq_counter == 0 || c->irq_reload) {
        c->irq_counter = c->irq_latch;
        c->irq_reload = 0;
    } else {
        c->irq_counter--;
    }
    if (c->irq_counter == 0 && c->irq_enabled)
        c->irq = 1;
}

/*
 * The counter clocks on a rising edge of PPU A12, but only if A12 had been
 * low for a few CPU cycles first. That filter ignores the short dips during
 * sprite fetches so the counter clocks once per scanline.
 */
#define MMC3_A12_LOW_CYCLES 3u

static void mmc3_watch_a12(cart *c, uint16_t addr)
{
    uint8_t a12 = (uint8_t)((addr >> 12) & 1u);
    if (a12 && !c->a12) {
        if (c->cpu_cycles - c->a12_low_since >= MMC3_A12_LOW_CYCLES)
            mmc3_clock_counter(c);
    } else if (!a12 && c->a12) {
        c->a12_low_since = c->cpu_cycles;
    }
    c->a12 = a12;
}

/* ------------------------------------------------------------------------ */
/* Power-on state                                                            */
/* ------------------------------------------------------------------------ */

void cart_power(cart *c)
{
    memset(c->regs, 0, sizeof c->regs);
    c->bank_select = 0;
    c->shift = c->shift_count = 0;
    c->last_write_cycle = 0;
    c->cpu_cycles = 2; /* so the first MMC1 write is never "back to back" */
    c->irq = 0;
    c->irq_latch = c->irq_counter = c->irq_reload = c->irq_enabled = 0;
    c->a12 = 0;
    c->a12_low_since = 0;
    c->prg_ram_enabled = 1;
    if (!c->four_screen && (c->mapper == 1 || c->mapper == 7))
        c->mirroring = MIRROR_SINGLE_LOW;

    map_prg32(c, 0);
    map_chr(c, 0, 8, 0);

    switch (c->mapper) {
    case 1:
        c->regs[0] = 0x0Cu; /* last PRG bank fixed at $C000 */
        mmc1_update(c);
        break;
    case 2:
        map_prg16(c, 2, -1);
        break;
    case 4:
        mmc3_update(c);
        break;
    default:
        break;
    }
}

void cart_cpu_clock(cart *c)
{
    c->cpu_cycles++;
}

/* NES 2.0 RAM sizes are stored as a shift count: 0 means none, else 64 << n. */
static size_t nes2_ram_size(unsigned shift)
{
    return shift ? (size_t)64u << shift : 0u;
}

/* NES 2.0 ROM sizes: a 12-bit count of units, or an exponent form. */
static size_t nes2_rom_size(unsigned lsb, unsigned msb, size_t unit)
{
    if (msb == 0x0Fu) {
        unsigned exponent = lsb >> 2;
        unsigned multiplier = (lsb & 3u) * 2u + 1u;
        if (exponent > 30u)
            return (size_t)-1;
        return ((size_t)1u << exponent) * multiplier;
    }
    return (size_t)((msb << 8) | lsb) * unit;
}

cart_result cart_load(cart *c, const uint8_t *data, size_t size)
{
    const uint8_t *h = data;
    size_t offset = 16;
    size_t prg_size, chr_size;

    memset(c, 0, sizeof *c);

    if (size < 16 || memcmp(h, "NES\x1A", 4) != 0)
        return CART_ERR_NOT_A_ROM;

    c->nes2 = (h[7] & 0x0Cu) == 0x08u;

    if (c->nes2) {
        c->mapper = (unsigned)(h[6] >> 4) | (unsigned)(h[7] & 0xF0u)
                  | ((unsigned)(h[8] & 0x0Fu) << 8);
        c->submapper = h[8] >> 4;
        prg_size = nes2_rom_size(h[4], h[9] & 0x0Fu, 0x4000u);
        chr_size = nes2_rom_size(h[5], h[9] >> 4, 0x2000u);
        c->prg_ram_size = nes2_ram_size(h[10] & 0x0Fu) + nes2_ram_size(h[10] >> 4);
        c->chr_ram_size = nes2_ram_size(h[11] & 0x0Fu) + nes2_ram_size(h[11] >> 4);
        c->input_device = h[15] & 0x3Fu;
    } else {
        /* Old dumping tools left text in bytes 12-15; then the upper mapper
         * nibble in byte 7 can't be trusted either. */
        int junk = h[12] || h[13] || h[14] || h[15];
        c->mapper = (unsigned)(h[6] >> 4) | (junk ? 0u : (unsigned)(h[7] & 0xF0u));
        prg_size = (size_t)h[4] * 0x4000u;
        chr_size = (size_t)h[5] * 0x2000u;
        c->prg_ram_size = 0x2000u; /* iNES 1.0 can't say; most boards have 8 KB */
        c->chr_ram_size = chr_size ? 0u : 0x2000u;
    }

    c->battery = (h[6] & 0x02u) != 0;
    c->four_screen = (h[6] & 0x08u) != 0;
    if (c->four_screen)
        c->mirroring = MIRROR_FOUR_SCREEN;
    else
        c->mirroring = (h[6] & 0x01u) ? MIRROR_VERTICAL : MIRROR_HORIZONTAL;

    if (c->prg_ram_size > CART_PRG_RAM_MAX || c->chr_ram_size > CART_CHR_RAM_MAX)
        return CART_ERR_TOO_LARGE;
    if (prg_size == 0 || prg_size == (size_t)-1 || chr_size == (size_t)-1)
        return CART_ERR_TRUNCATED;

    if (h[6] & 0x04u) {
        /* 512-byte trainer, loaded at $7000. */
        if (size < offset + 512u)
            return CART_ERR_TRUNCATED;
        if (c->prg_ram_size < 0x2000u)
            c->prg_ram_size = 0x2000u;
        memcpy(&c->prg_ram[0x1000], data + offset, 512);
        offset += 512u;
    }

    if (size - offset < prg_size || size - offset - prg_size < chr_size)
        return CART_ERR_TRUNCATED;
    c->prg_rom = data + offset;
    c->prg_rom_size = prg_size;
    offset += prg_size;
    c->chr_rom = chr_size ? data + offset : NULL;
    c->chr_rom_size = chr_size;
    if (!chr_size && !c->chr_ram_size)
        c->chr_ram_size = 0x2000u;

    if (!mapper_supported(c->mapper))
        return CART_ERR_UNSUPPORTED_MAPPER;
    cart_power(c);
    return CART_OK;
}

/* ------------------------------------------------------------------------ */
/* CPU side                                                                  */
/* ------------------------------------------------------------------------ */

static uint8_t prg_read(const cart *c, uint16_t addr)
{
    return c->prg_rom[c->prg_map[(addr >> 13) & 3u] + (addr & 0x1FFFu)];
}

uint8_t cart_cpu_read(cart *c, uint16_t addr, uint8_t open_bus)
{
    if (addr >= 0x8000u)
        return prg_read(c, addr);
    if (addr >= 0x6000u && c->prg_ram_size && c->prg_ram_enabled)
        return c->prg_ram[(addr - 0x6000u) % c->prg_ram_size];
    return open_bus;
}

void cart_cpu_write(cart *c, uint16_t addr, uint8_t value)
{
    if (addr < 0x8000u) {
        if (addr >= 0x6000u && c->prg_ram_size && c->prg_ram_enabled)
            c->prg_ram[(addr - 0x6000u) % c->prg_ram_size] = value;
        return;
    }

    /* Discrete-logic boards marked as having bus conflicts (NES 2.0
     * submapper 2) see the ROM drive the bus at the same time: the result
     * is the AND of both values. */
    if (c->submapper == 2u && (c->mapper == 2 || c->mapper == 3 || c->mapper == 7))
        value &= prg_read(c, addr);

    switch (c->mapper) {
    case 1:
        mmc1_write(c, addr, value);
        break;
    case 2: /* UxROM: 16 KB bank at $8000, last bank fixed at $C000 */
        map_prg16(c, 0, value);
        break;
    case 3: /* CNROM: 8 KB CHR bank */
        map_chr(c, 0, 8, value);
        break;
    case 4:
        mmc3_write(c, addr, value);
        break;
    case 7: /* AxROM: 32 KB bank, single-screen nametable select */
        map_prg32(c, value & 0x0Fu);
        if (!c->four_screen)
            c->mirroring = (value & 0x10u) ? MIRROR_SINGLE_HIGH : MIRROR_SINGLE_LOW;
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------------ */
/* PPU side                                                                  */
/* ------------------------------------------------------------------------ */

/* Maps a nametable address ($2000-$2FFF and mirrors) to a 1 KB page. */
static uint8_t *nametable(cart *c, uint8_t *ciram, uint16_t addr)
{
    unsigned table = (addr >> 10) & 3u;
    unsigned offset = addr & 0x3FFu;

    switch (c->mirroring) {
    case MIRROR_HORIZONTAL: table >>= 1; break;
    case MIRROR_VERTICAL: table &= 1u; break;
    case MIRROR_SINGLE_LOW: table = 0; break;
    case MIRROR_SINGLE_HIGH: table = 1; break;
    case MIRROR_FOUR_SCREEN:
        if (table >= 2u)
            return &c->extra_vram[(table - 2u) * 0x400u + offset];
        break;
    }
    return &ciram[table * 0x400u + offset];
}

void cart_ppu_address(cart *c, uint16_t addr)
{
    if (c->mapper == 4)
        mmc3_watch_a12(c, addr);
}

uint8_t cart_ppu_read(cart *c, uint8_t *ciram, uint16_t addr)
{
    addr &= 0x3FFFu;
    cart_ppu_address(c, addr);
    if (addr < 0x2000u) {
        size_t offset = c->chr_map[addr >> 10] + (addr & 0x3FFu);
        if (c->chr_rom)
            return c->chr_rom[offset];
        return c->chr_ram[offset];
    }
    return *nametable(c, ciram, addr);
}

void cart_ppu_write(cart *c, uint8_t *ciram, uint16_t addr, uint8_t value)
{
    addr &= 0x3FFFu;
    cart_ppu_address(c, addr);
    if (addr < 0x2000u) {
        if (!c->chr_rom)
            c->chr_ram[c->chr_map[addr >> 10] + (addr & 0x3FFu)] = value;
        return;
    }
    *nametable(c, ciram, addr) = value;
}
