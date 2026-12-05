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
        return 1;
    default:
        return 0;
    }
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
    if (h[6] & 0x08u)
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
    return CART_OK;
}

/* ------------------------------------------------------------------------ */
/* CPU side                                                                  */
/* ------------------------------------------------------------------------ */

uint8_t cart_cpu_read(cart *c, uint16_t addr, uint8_t open_bus)
{
    if (addr >= 0x8000u)
        return c->prg_rom[(addr - 0x8000u) % c->prg_rom_size];
    if (addr >= 0x6000u && c->prg_ram_size)
        return c->prg_ram[(addr - 0x6000u) % c->prg_ram_size];
    return open_bus;
}

void cart_cpu_write(cart *c, uint16_t addr, uint8_t value)
{
    if (addr >= 0x6000u && addr < 0x8000u && c->prg_ram_size)
        c->prg_ram[(addr - 0x6000u) % c->prg_ram_size] = value;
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

uint8_t cart_ppu_read(cart *c, uint8_t *ciram, uint16_t addr)
{
    addr &= 0x3FFFu;
    if (addr < 0x2000u) {
        if (c->chr_rom)
            return c->chr_rom[addr % c->chr_rom_size];
        return c->chr_ram[addr % c->chr_ram_size];
    }
    return *nametable(c, ciram, addr);
}

void cart_ppu_write(cart *c, uint8_t *ciram, uint16_t addr, uint8_t value)
{
    addr &= 0x3FFFu;
    if (addr < 0x2000u) {
        if (!c->chr_rom)
            c->chr_ram[addr % c->chr_ram_size] = value;
        return;
    }
    *nametable(c, ciram, addr) = value;
}
