/*
 * Zerocart - 2C02 PPU (NTSC picture processing unit)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_PPU_H
#define ZEROCART_PPU_H

#include <stdint.h>

#include "cart.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PPU_WIDTH 256
#define PPU_HEIGHT 240

/*
 * Each framebuffer entry is a 9-bit color: bits 0-5 are the palette index
 * ($00-$3F) and bits 6-8 the red/green/blue emphasis bits from $2001.
 * Convert to RGB with palette.h.
 */
typedef struct ppu {
    /* Registers. */
    uint8_t ctrl;      /* $2000 */
    uint8_t mask;      /* $2001 */
    uint8_t status;    /* $2002, bits 5-7 */
    uint8_t oam_addr;  /* $2003 */
    uint16_t v, t;     /* current and temporary VRAM address */
    uint8_t fine_x;
    uint8_t w;         /* first/second write toggle */
    uint8_t read_buffer;
    uint8_t io_latch;  /* last value on the PPU's CPU-facing data bus */

    /* Memory inside the console. */
    uint8_t ciram[0x800];
    uint8_t palette[32];
    uint8_t oam[256];

    /* Timing. */
    int scanline;      /* 0-239 visible, 240 idle, 241-260 vblank, 261 pre-render */
    int dot;           /* 0-340 */
    int odd_frame;
    int ready;         /* register writes are ignored until the PPU warms up */
    int suppress_vblank;
    uint64_t frame;
    int frame_done;    /* set when a full picture is ready; cleared by caller */
    int nmi_out;       /* NMI line to the CPU */

    /* Background pipeline. */
    uint8_t nt_latch, at_latch, pt_lo_latch, pt_hi_latch;
    uint16_t bg_lo, bg_hi, at_lo, at_hi;

    /* Sprites for the current scanline. */
    int sprite_count;
    int sprite_zero_next, sprite_zero_line;
    uint8_t sprite_lo[8], sprite_hi[8], sprite_attr[8], sprite_x[8];
    uint8_t next_oam[32];
    int next_count;

    cart *cart;
    uint16_t framebuffer[PPU_WIDTH * PPU_HEIGHT];
} ppu;

void ppu_init(ppu *p, cart *c);
void ppu_power(ppu *p);
void ppu_reset(ppu *p);

/* Advances one dot (one third of an NTSC CPU cycle). */
void ppu_tick(ppu *p);

/* CPU access to $2000-$2007 (address already reduced to 0-7). */
uint8_t ppu_read_register(ppu *p, unsigned reg);
void ppu_write_register(ppu *p, unsigned reg, uint8_t value);

/* Used by OAM DMA ($4014). */
void ppu_write_oam(ppu *p, uint8_t value);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_PPU_H */
