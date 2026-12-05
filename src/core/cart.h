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
    unsigned input_device;     /* NES 2.0 "default expansion device", or 0 */
    int four_screen;           /* set by the board; mappers can't change it */
    cart_mirroring mirroring;  /* current mirroring; some mappers switch it */

    /*
     * Current bank layout as byte offsets, already reduced to the ROM size.
     * Every mapper is expressed through these two tables, so a CPU or PPU
     * access costs the same whatever the board.
     */
    size_t prg_map[4];         /* 8 KB slots at $8000, $A000, $C000, $E000 */
    size_t chr_map[8];         /* 1 KB slots at $0000-$1FFF */
    int prg_ram_enabled;

    /* CPU cycles since power-on, for mappers that watch timing. */
    uint64_t cpu_cycles;

    /* Mapper registers (meaning depends on the mapper). */
    uint8_t regs[8];
    uint8_t bank_select;
    uint8_t shift, shift_count;   /* MMC1 serial port */
    uint64_t last_write_cycle;    /* MMC1 ignores writes on back-to-back cycles */
    uint8_t irq_latch, irq_counter, irq_reload, irq_enabled; /* MMC3 */
    uint8_t a12;                  /* last PPU A12 level seen */
    uint64_t a12_low_since;       /* CPU cycle when A12 last went low */

    /* IRQ output for mappers that have one. */
    int irq;
} cart;

/* Parses an iNES or NES 2.0 image. `data` must outlive the cart. */
cart_result cart_load(cart *c, const uint8_t *data, size_t size);
const char *cart_result_string(cart_result r);

/* Puts the mapper in its power-on state (cart_load does this too). */
void cart_power(cart *c);

/* One CPU cycle passes (the M2 clock on the cartridge connector). */
void cart_cpu_clock(cart *c);

/* CPU side, $4020-$FFFF. `open_bus` is returned for unmapped addresses. */
uint8_t cart_cpu_read(cart *c, uint16_t addr, uint8_t open_bus);
void cart_cpu_write(cart *c, uint16_t addr, uint8_t value);

/* PPU side, $0000-$3EFF. `ciram` is the console's 2 KB nametable RAM. */
uint8_t cart_ppu_read(cart *c, uint8_t *ciram, uint16_t addr);
void cart_ppu_write(cart *c, uint8_t *ciram, uint16_t addr, uint8_t value);

/* The PPU put `addr` on its address bus without a read or write (for
 * example after a $2006 write). Mappers that watch the bus see it. */
void cart_ppu_address(cart *c, uint16_t addr);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_CART_H */
