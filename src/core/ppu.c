/*
 * Zerocart - 2C02 PPU (NTSC picture processing unit)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Design notes
 * ------------
 * The PPU runs one dot per ppu_tick(). A frame is 262 scanlines of 341 dots.
 * Background tiles go through the same fetch -> latch -> 16-bit shift
 * register pipeline as the hardware, so mid-scanline register changes
 * (scroll splits, palette tricks) land on the right pixel.
 *
 * Sprites are evaluated in one step at dot 257 instead of across dots
 * 65-256, but their pattern fetches happen at their real dots so that
 * mappers watching the PPU address bus (MMC3) see the right timing.
 */
#include "ppu.h"

#include <string.h>

#define CTRL_INCREMENT_32 0x04u
#define CTRL_SPRITE_TABLE 0x08u
#define CTRL_BG_TABLE     0x10u
#define CTRL_SPRITE_16    0x20u
#define CTRL_NMI          0x80u

#define MASK_GRAYSCALE    0x01u
#define MASK_BG_LEFT      0x02u
#define MASK_SPRITE_LEFT  0x04u
#define MASK_BG           0x08u
#define MASK_SPRITES      0x10u

#define STATUS_OVERFLOW   0x20u
#define STATUS_SPRITE0    0x40u
#define STATUS_VBLANK     0x80u

#define PRERENDER_LINE 261
#define VBLANK_LINE    241

/* ------------------------------------------------------------------------ */
/* Memory                                                                    */
/* ------------------------------------------------------------------------ */

static unsigned palette_index(uint16_t addr)
{
    unsigned i = addr & 0x1Fu;
    /* Sprite palette entry 0 of each palette is the background entry. */
    if ((i & 0x13u) == 0x10u)
        i &= ~0x10u;
    return i;
}

static uint8_t mem_read(ppu *p, uint16_t addr)
{
    return cart_ppu_read(p->cart, p->ciram, addr);
}

static void mem_write(ppu *p, uint16_t addr, uint8_t value)
{
    addr &= 0x3FFFu;
    if (addr >= 0x3F00u)
        p->palette[palette_index(addr)] = value & 0x3Fu;
    else
        cart_ppu_write(p->cart, p->ciram, addr, value);
}

/* ------------------------------------------------------------------------ */
/* Scroll register helpers (the "loopy" v/t address layout)                  */
/*   v/t bits: yyy NN YYYYY XXXXX = fine Y, nametable, coarse Y, coarse X    */
/* ------------------------------------------------------------------------ */

static int rendering_enabled(const ppu *p)
{
    return (p->mask & (MASK_BG | MASK_SPRITES)) != 0;
}

static void increment_coarse_x(ppu *p)
{
    if ((p->v & 0x001Fu) == 31u) {
        p->v &= (uint16_t)~0x001Fu;
        p->v ^= 0x0400u; /* next horizontal nametable */
    } else {
        p->v++;
    }
}

static void increment_y(ppu *p)
{
    if ((p->v & 0x7000u) != 0x7000u) {
        p->v += 0x1000u; /* fine Y */
    } else {
        unsigned y;
        p->v &= (uint16_t)~0x7000u;
        y = (p->v & 0x03E0u) >> 5;
        if (y == 29u) {
            y = 0;
            p->v ^= 0x0800u; /* next vertical nametable */
        } else if (y == 31u) {
            y = 0; /* rows 30-31 are attribute data; wraps without switching */
        } else {
            y++;
        }
        p->v = (uint16_t)((p->v & ~0x03E0u) | (y << 5));
    }
}

static void copy_horizontal(ppu *p)
{
    p->v = (uint16_t)((p->v & ~0x041Fu) | (p->t & 0x041Fu));
}

static void copy_vertical(ppu *p)
{
    p->v = (uint16_t)((p->v & ~0x7BE0u) | (p->t & 0x7BE0u));
}

/* ------------------------------------------------------------------------ */
/* Background                                                                */
/* ------------------------------------------------------------------------ */

static void reload_shifters(ppu *p)
{
    p->bg_lo = (uint16_t)((p->bg_lo & 0xFF00u) | p->pt_lo_latch);
    p->bg_hi = (uint16_t)((p->bg_hi & 0xFF00u) | p->pt_hi_latch);
    p->at_lo = (uint16_t)((p->at_lo & 0xFF00u) | ((p->at_latch & 1u) ? 0xFFu : 0x00u));
    p->at_hi = (uint16_t)((p->at_hi & 0xFF00u) | ((p->at_latch & 2u) ? 0xFFu : 0x00u));
}

static void shift_background(ppu *p)
{
    p->bg_lo <<= 1;
    p->bg_hi <<= 1;
    p->at_lo <<= 1;
    p->at_hi <<= 1;
}

/* One step of the 8-dot tile fetch cycle. */
static void fetch_background(ppu *p)
{
    uint16_t base = (p->ctrl & CTRL_BG_TABLE) ? 0x1000u : 0x0000u;
    uint16_t fine_y = (p->v >> 12) & 7u;

    switch (p->dot & 7) {
    case 1:
        p->nt_latch = mem_read(p, (uint16_t)(0x2000u | (p->v & 0x0FFFu)));
        break;
    case 3: {
        uint16_t addr = (uint16_t)(0x23C0u | (p->v & 0x0C00u)
                                 | ((p->v >> 4) & 0x38u) | ((p->v >> 2) & 0x07u));
        unsigned shift = ((p->v >> 4) & 4u) | (p->v & 2u);
        p->at_latch = (uint8_t)((mem_read(p, addr) >> shift) & 3u);
        break;
    }
    case 5:
        p->pt_lo_latch = mem_read(p, (uint16_t)(base + p->nt_latch * 16u + fine_y));
        break;
    case 7:
        p->pt_hi_latch = mem_read(p, (uint16_t)(base + p->nt_latch * 16u + fine_y + 8u));
        break;
    case 0:
        increment_coarse_x(p);
        break;
    }
}

/* ------------------------------------------------------------------------ */
/* Sprites                                                                   */
/* ------------------------------------------------------------------------ */

static int sprite_height(const ppu *p)
{
    return (p->ctrl & CTRL_SPRITE_16) ? 16 : 8;
}

/* Finds the sprites for the next scanline, including the overflow bug. */
static void evaluate_sprites(ppu *p)
{
    int height = sprite_height(p);
    int n, count = 0;

    p->sprite_zero_next = 0;
    memset(p->next_oam, 0xFF, sizeof p->next_oam);

    for (n = 0; n < 64; n++) {
        int row = p->scanline - p->oam[n * 4];
        if (row < 0 || row >= height)
            continue;
        if (count < 8) {
            memcpy(&p->next_oam[count * 4], &p->oam[n * 4], 4);
            if (n == 0)
                p->sprite_zero_next = 1;
            count++;
        } else {
            break;
        }
    }

    /*
     * After 8 sprites the hardware keeps looking for a 9th, but a bug makes
     * it step through the wrong byte of each entry, so the overflow flag
     * misfires in both directions.
     */
    if (count == 8) {
        int m = 0;
        for (n++; n < 64; n++) {
            int row = p->scanline - p->oam[n * 4 + m];
            if (row >= 0 && row < height) {
                p->status |= STATUS_OVERFLOW;
                break;
            }
            m = (m + 1) & 3;
        }
    }
    p->next_count = count;
}

static uint8_t reverse_bits(uint8_t b)
{
    b = (uint8_t)((b & 0xF0u) >> 4 | (b & 0x0Fu) << 4);
    b = (uint8_t)((b & 0xCCu) >> 2 | (b & 0x33u) << 2);
    b = (uint8_t)((b & 0xAAu) >> 1 | (b & 0x55u) << 1);
    return b;
}

static uint16_t sprite_pattern_address(const ppu *p, int slot)
{
    const uint8_t *s = &p->next_oam[slot * 4];
    int height = sprite_height(p);
    int row;
    uint8_t tile = s[1];
    uint16_t table;

    if (slot >= p->next_count) {
        /* Empty slots still fetch tile $FF. */
        tile = 0xFF;
        row = 0;
    } else {
        row = p->scanline - s[0];
        if (s[2] & 0x80u)
            row = height - 1 - row; /* vertical flip */
    }

    if (height == 16) {
        table = (tile & 1u) ? 0x1000u : 0x0000u;
        tile &= 0xFEu;
        if (row >= 8) {
            tile++;
            row -= 8;
        }
    } else {
        table = (p->ctrl & CTRL_SPRITE_TABLE) ? 0x1000u : 0x0000u;
    }
    return (uint16_t)(table + tile * 16u + (unsigned)row);
}

/* Dots 257-320: each sprite slot takes 8 dots; patterns load at +4 and +6. */
static void fetch_sprites(ppu *p)
{
    int slot = (p->dot - 257) / 8;
    int phase = (p->dot - 257) % 8;

    if (phase == 4) {
        uint8_t lo = mem_read(p, sprite_pattern_address(p, slot));
        p->sprite_lo[slot] = lo;
    } else if (phase == 6) {
        uint8_t hi = mem_read(p, (uint16_t)(sprite_pattern_address(p, slot) + 8u));
        if (slot < p->next_count) {
            const uint8_t *s = &p->next_oam[slot * 4];
            uint8_t lo = p->sprite_lo[slot];
            if (s[2] & 0x40u) { /* horizontal flip */
                lo = reverse_bits(lo);
                hi = reverse_bits(hi);
            }
            p->sprite_lo[slot] = lo;
            p->sprite_hi[slot] = hi;
            p->sprite_attr[slot] = s[2];
            p->sprite_x[slot] = s[3];
        } else {
            p->sprite_lo[slot] = 0;
            p->sprite_hi[slot] = 0;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Pixel output                                                              */
/* ------------------------------------------------------------------------ */

static void render_pixel(ppu *p)
{
    int x = p->dot - 1;
    unsigned bg = 0, bg_palette = 0;
    unsigned sp = 0, sp_palette = 0;
    int sp_behind = 0, sp_zero = 0;
    unsigned color;

    if ((p->mask & MASK_BG) && (x >= 8 || (p->mask & MASK_BG_LEFT))) {
        unsigned bit = 15u - p->fine_x;
        bg = ((p->bg_lo >> bit) & 1u) | (((p->bg_hi >> bit) & 1u) << 1);
        bg_palette = ((p->at_lo >> bit) & 1u) | (((p->at_hi >> bit) & 1u) << 1);
    }

    if ((p->mask & MASK_SPRITES) && (x >= 8 || (p->mask & MASK_SPRITE_LEFT))) {
        int i;
        for (i = 0; i < p->sprite_count; i++) {
            int offset = x - p->sprite_x[i];
            unsigned bit, px;
            if (offset < 0 || offset > 7)
                continue;
            bit = 7u - (unsigned)offset;
            px = ((p->sprite_lo[i] >> bit) & 1u) | (((p->sprite_hi[i] >> bit) & 1u) << 1);
            if (px == 0)
                continue;
            sp = px;
            sp_palette = p->sprite_attr[i] & 3u;
            sp_behind = (p->sprite_attr[i] & 0x20u) != 0;
            sp_zero = (i == 0 && p->sprite_zero_line);
            break;
        }
    }

    if (sp_zero && bg && x != 255)
        p->status |= STATUS_SPRITE0;

    if (sp && (!bg || !sp_behind))
        color = p->palette[0x10u + sp_palette * 4u + sp];
    else if (bg)
        color = p->palette[bg_palette * 4u + bg];
    else
        color = p->palette[0];

    if (p->mask & MASK_GRAYSCALE)
        color &= 0x30u;
    p->framebuffer[p->scanline * PPU_WIDTH + x] =
        (uint16_t)(color | ((unsigned)(p->mask & 0xE0u) << 1));
}

/* With rendering off, the screen shows the backdrop color, or the palette
 * entry v points at if v is inside palette RAM. */
static void render_blank_pixel(ppu *p)
{
    int x = p->dot - 1;
    unsigned color = ((p->v & 0x3F00u) == 0x3F00u)
                   ? p->palette[palette_index(p->v)] : p->palette[0];
    if (p->mask & MASK_GRAYSCALE)
        color &= 0x30u;
    p->framebuffer[p->scanline * PPU_WIDTH + x] =
        (uint16_t)(color | ((unsigned)(p->mask & 0xE0u) << 1));
}

/* ------------------------------------------------------------------------ */
/* Main loop                                                                 */
/* ------------------------------------------------------------------------ */

static void update_nmi(ppu *p)
{
    p->nmi_out = (p->status & STATUS_VBLANK) && (p->ctrl & CTRL_NMI);
}

static void render_line_dot(ppu *p)
{
    int dot = p->dot;
    int visible = p->scanline < 240;

    if ((dot >= 2 && dot <= 257) || (dot >= 322 && dot <= 337))
        shift_background(p);

    if (visible && dot >= 1 && dot <= 256)
        render_pixel(p);

    if ((dot >= 9 && dot <= 257 && (dot & 7) == 1) || dot == 329 || dot == 337)
        reload_shifters(p);

    if ((dot >= 1 && dot <= 256) || (dot >= 321 && dot <= 336))
        fetch_background(p);
    else if (dot == 337 || dot == 339)
        mem_read(p, (uint16_t)(0x2000u | (p->v & 0x0FFFu))); /* unused fetches */

    if (dot == 256)
        increment_y(p);
    if (dot == 257) {
        copy_horizontal(p);
        if (visible)
            evaluate_sprites(p);
        else
            p->next_count = 0; /* no sprites on the first line */
    }
    if (dot >= 257 && dot <= 320) {
        p->oam_addr = 0;
        fetch_sprites(p);
    }
    if (dot == 321) {
        /* The fetched sprites become the ones drawn on the next line. */
        p->sprite_count = p->next_count;
        p->sprite_zero_line = p->sprite_zero_next && visible;
    }
    if (p->scanline == PRERENDER_LINE && dot >= 280 && dot <= 304)
        copy_vertical(p);
}

void ppu_tick(ppu *p)
{
    int line = p->scanline;

    if (line < 240 || line == PRERENDER_LINE) {
        if (rendering_enabled(p))
            render_line_dot(p);
        else if (line < 240 && p->dot >= 1 && p->dot <= 256)
            render_blank_pixel(p);
    }

    if (line == VBLANK_LINE && p->dot == 1) {
        if (!p->suppress_vblank)
            p->status |= STATUS_VBLANK;
        p->suppress_vblank = 0;
        p->frame_done = 1;
    } else if (line == PRERENDER_LINE && p->dot == 1) {
        p->status &= (uint8_t)~(STATUS_VBLANK | STATUS_SPRITE0 | STATUS_OVERFLOW);
        p->ready = 1;
    }
    update_nmi(p);

    /* Advance. Odd frames skip the last dot of the pre-render line. */
    p->dot++;
    if (line == PRERENDER_LINE && p->dot == 340 && p->odd_frame && rendering_enabled(p))
        p->dot = 341;
    if (p->dot > 340) {
        p->dot = 0;
        if (++p->scanline > PRERENDER_LINE) {
            p->scanline = 0;
            p->frame++;
            p->odd_frame ^= 1;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* CPU interface                                                             */
/* ------------------------------------------------------------------------ */

static void increment_v_after_access(ppu *p)
{
    int rendering_line = p->scanline < 240 || p->scanline == PRERENDER_LINE;
    if (rendering_enabled(p) && rendering_line) {
        /* During rendering, $2007 access bumps both scroll counters. */
        increment_coarse_x(p);
        increment_y(p);
    } else {
        p->v = (uint16_t)((p->v + ((p->ctrl & CTRL_INCREMENT_32) ? 32u : 1u)) & 0x7FFFu);
    }
}

uint8_t ppu_read_register(ppu *p, unsigned reg)
{
    uint8_t value = p->io_latch;

    switch (reg & 7u) {
    case 2:
        /* Reading one dot before vblank starts hides the flag and its NMI. */
        if (p->scanline == VBLANK_LINE && p->dot == 1)
            p->suppress_vblank = 1;
        value = (uint8_t)((p->status & 0xE0u) | (p->io_latch & 0x1Fu));
        p->status &= (uint8_t)~STATUS_VBLANK;
        p->w = 0;
        update_nmi(p);
        break;
    case 4:
        value = p->oam[p->oam_addr];
        if ((p->oam_addr & 3u) == 2u)
            value &= 0xE3u; /* unused attribute bits don't exist */
        break;
    case 7: {
        uint16_t addr = p->v & 0x3FFFu;
        if (addr >= 0x3F00u) {
            /* Palette reads are immediate; the buffer gets the nametable
             * byte "underneath" the palette. */
            value = (uint8_t)((p->palette[palette_index(addr)] & 0x3Fu) | (p->io_latch & 0xC0u));
            p->read_buffer = mem_read(p, (uint16_t)(addr - 0x1000u));
        } else {
            value = p->read_buffer;
            p->read_buffer = mem_read(p, addr);
        }
        increment_v_after_access(p);
        break;
    }
    default:
        break; /* write-only registers return the latch */
    }
    p->io_latch = value;
    return value;
}

void ppu_write_register(ppu *p, unsigned reg, uint8_t value)
{
    p->io_latch = value;
    reg &= 7u;

    /* After power-on the PPU ignores these until its first frame ends. */
    if (!p->ready && (reg == 0 || reg == 1 || reg == 5 || reg == 6))
        return;

    switch (reg) {
    case 0:
        p->ctrl = value;
        p->t = (uint16_t)((p->t & ~0x0C00u) | ((value & 3u) << 10));
        update_nmi(p); /* enabling NMI during vblank fires one right away */
        break;
    case 1:
        p->mask = value;
        break;
    case 3:
        p->oam_addr = value;
        break;
    case 4:
        ppu_write_oam(p, value);
        break;
    case 5:
        if (!p->w) {
            p->t = (uint16_t)((p->t & ~0x001Fu) | (value >> 3));
            p->fine_x = value & 7u;
        } else {
            p->t = (uint16_t)((p->t & ~0x73E0u) | ((value & 0x07u) << 12)
                            | ((value & 0xF8u) << 2));
        }
        p->w ^= 1u;
        break;
    case 6:
        if (!p->w) {
            p->t = (uint16_t)((p->t & 0x00FFu) | ((value & 0x3Fu) << 8));
        } else {
            p->t = (uint16_t)((p->t & 0xFF00u) | value);
            p->v = p->t;
            /* Outside rendering the address bus shows v; mappers see it. */
            cart_ppu_address(p->cart, p->v);
        }
        p->w ^= 1u;
        break;
    case 7:
        mem_write(p, p->v, value);
        increment_v_after_access(p);
        break;
    default:
        break; /* $2002 is read-only */
    }
}

void ppu_write_oam(ppu *p, uint8_t value)
{
    int rendering_line = p->scanline < 240 || p->scanline == PRERENDER_LINE;
    if (rendering_enabled(p) && rendering_line) {
        /* Writes during rendering are dropped but still bump the address. */
        p->oam_addr = (uint8_t)(p->oam_addr + 4u);
        return;
    }
    p->oam[p->oam_addr++] = value;
}

/* ------------------------------------------------------------------------ */
/* Setup                                                                     */
/* ------------------------------------------------------------------------ */

void ppu_init(ppu *p, cart *c)
{
    memset(p, 0, sizeof *p);
    p->cart = c;
}

void ppu_power(ppu *p)
{
    cart *c = p->cart;
    memset(p, 0, sizeof *p);
    p->cart = c;
}

void ppu_reset(ppu *p)
{
    p->ctrl = 0;
    p->mask = 0;
    p->w = 0;
    p->fine_x = 0;
    p->read_buffer = 0;
    p->scanline = 0;
    p->dot = 0;
    p->odd_frame = 0;
    p->ready = 0;
    update_nmi(p);
}
