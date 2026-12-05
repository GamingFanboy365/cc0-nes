/*
 * Zerocart - cartridges: ROM file parsing and mappers
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_CART_H
#define ZEROCART_CART_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cart_result {
    CART_OK = 0,
    CART_ERR_NOT_A_ROM,         /* no "NES<EOF>" header */
    CART_ERR_TRUNCATED,         /* file shorter than its header says */
    CART_ERR_UNSUPPORTED_MAPPER,
    CART_ERR_TOO_LARGE          /* RAM sizes beyond what we reserve */
} cart_result;

typedef enum cart_mirroring {
    MIRROR_HORIZONTAL,  /* $2000=$2400, $2800=$2C00 (vertical scrolling) */
    MIRROR_VERTICAL,    /* $2000=$2800, $2400=$2C00 (horizontal scrolling) */
    MIRROR_SINGLE_LOW,
    MIRROR_SINGLE_HIGH,
    MIRROR_FOUR_SCREEN
} cart_mirroring;

#define CART_PRG_RAM_MAX 0x8000u
#define CART_CHR_RAM_MAX 0x8000u

typedef struct cart {
    /* ROM data points into the caller's buffer, which must stay alive. */
    const uint8_t *prg_rom;
    size_t prg_rom_size;
    const uint8_t *chr_rom;   /* NULL when the board uses CHR RAM */
    size_t chr_rom_size;

    uint8_t prg_ram[CART_PRG_RAM_MAX];
    size_t prg_ram_size;
    uint8_t chr_ram[CART_CHR_RAM_MAX];
    size_t chr_ram_size;
    uint8_t extra_vram[0x800]; /* second half of four-screen nametables */

    unsigned mapper;
    unsigned submapper;
    int battery;
    int nes2;
    cart_mirroring mirroring;

    /* IRQ output for mappers that have one. */
    int irq;
} cart;

/* Parses an iNES or NES 2.0 image. `data` must outlive the cart. */
cart_result cart_load(cart *c, const uint8_t *data, size_t size);
const char *cart_result_string(cart_result r);

/* CPU side, $4020-$FFFF. `open_bus` is returned for unmapped addresses. */
uint8_t cart_cpu_read(cart *c, uint16_t addr, uint8_t open_bus);
void cart_cpu_write(cart *c, uint16_t addr, uint8_t value);

/* PPU side, $0000-$3EFF. `ciram` is the console's 2 KB nametable RAM. */
uint8_t cart_ppu_read(cart *c, uint8_t *ciram, uint16_t addr);
void cart_ppu_write(cart *c, uint8_t *ciram, uint16_t addr, uint8_t value);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_CART_H */
