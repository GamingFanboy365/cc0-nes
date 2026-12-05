/*
 * Zerocart - mapper tests
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Builds synthetic cartridges in memory where every 8 KB PRG bank is filled
 * with its own bank number and every 1 KB CHR bank with its own number, so a
 * single read shows which bank a slot points at.
 */
#include "../src/core/cart.h"
#include "../src/core/nes.h"
#include "test_rom.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,         \
                    __LINE__, #cond);                                      \
            failures++;                                                    \
        }                                                                  \
    } while (0)

#define MAX_PRG (512u * 1024u)
#define MAX_CHR (256u * 1024u)

static uint8_t image[16 + MAX_PRG + MAX_CHR];
static size_t image_size;
static cart c;
static uint8_t ciram[0x800];

/* NES 2.0 header so the submapper (bus conflicts) can be set. */
static void make_cart(unsigned mapper, unsigned submapper,
                      unsigned prg_kb, unsigned chr_kb, int vertical)
{
    size_t prg = prg_kb * 1024u, chr = chr_kb * 1024u, i;

    memset(image, 0, 16);
    memcpy(image, "NES\x1A", 4);
    image[4] = (uint8_t)(prg_kb / 16u);
    image[5] = (uint8_t)(chr_kb / 8u);
    image[6] = (uint8_t)(((mapper & 0x0Fu) << 4) | (vertical ? 1u : 0u));
    image[7] = (uint8_t)((mapper & 0xF0u) | 0x08u);
    image[8] = (uint8_t)(submapper << 4);
    image[10] = 0x07;                     /* 8 KB PRG RAM */
    image[11] = chr ? 0x00 : 0x07;        /* 8 KB CHR RAM if no CHR ROM */
    for (i = 0; i < prg; i++)
        image[16 + i] = (uint8_t)(i / 0x2000u);
    for (i = 0; i < chr; i++)
        image[16 + prg + i] = (uint8_t)(i / 0x400u);
    image_size = 16 + prg + chr;
    CHECK(cart_load(&c, image, image_size) == CART_OK);
}

static uint8_t prg_at(uint16_t addr) { return cart_cpu_read(&c, addr, 0xEE); }
static uint8_t chr_at(uint16_t addr) { return cart_ppu_read(&c, ciram, addr); }

static void clock_cpu(unsigned n)
{
    while (n--)
        cart_cpu_clock(&c);
}

/* Is $2000 the same RAM as `other`? */
static int nametable_shared(uint16_t other)
{
    cart_ppu_write(&c, ciram, 0x2000, 0x11);
    cart_ppu_write(&c, ciram, other, 0x22);
    return cart_ppu_read(&c, ciram, 0x2000) == 0x22;
}

/* ------------------------------------------------------------------------ */

static void test_nrom(void)
{
    make_cart(0, 0, 16, 8, 1);
    CHECK(prg_at(0x8000) == 0 && prg_at(0xA000) == 1);
    CHECK(prg_at(0xC000) == 0 && prg_at(0xE000) == 1); /* 16 KB mirrored */
    CHECK(chr_at(0x0000) == 0 && chr_at(0x1C00) == 7);
    CHECK(nametable_shared(0x2800) && !nametable_shared(0x2400));
}

static void test_uxrom(void)
{
    make_cart(2, 0, 128, 0, 0);
    CHECK(prg_at(0x8000) == 0 && prg_at(0xC000) == 14 && prg_at(0xE000) == 15);
    cart_cpu_write(&c, 0x8000, 3);
    CHECK(prg_at(0x8000) == 6 && prg_at(0xA000) == 7);
    CHECK(prg_at(0xC000) == 14); /* last bank stays fixed */
    cart_cpu_write(&c, 0xFFFF, 9); /* wraps at 8 banks of 16 KB */
    CHECK(prg_at(0x8000) == 2);

    /* CHR RAM is writable. */
    cart_ppu_write(&c, ciram, 0x0123, 0x5A);
    CHECK(chr_at(0x0123) == 0x5A);

    /* Bus conflicts (submapper 2): the written value is ANDed with ROM. */
    make_cart(2, 2, 128, 0, 0);
    cart_cpu_write(&c, 0xC000, 0x07); /* ROM byte there is 14 = 0x0E */
    CHECK(prg_at(0x8000) == 12);      /* 0x07 & 0x0E = 6 -> 8 KB bank 12 */
}

static void test_cnrom(void)
{
    make_cart(3, 0, 32, 32, 0);
    CHECK(chr_at(0x0000) == 0);
    cart_cpu_write(&c, 0x8000, 2);
    CHECK(chr_at(0x0000) == 16 && chr_at(0x1FFF) == 23);
    CHECK(prg_at(0x8000) == 0 && prg_at(0xE000) == 3);
    CHECK(nametable_shared(0x2400) && !nametable_shared(0x2800));
}

static void test_axrom(void)
{
    make_cart(7, 0, 256, 0, 0);
    CHECK(prg_at(0x8000) == 0 && prg_at(0xE000) == 3);
    cart_cpu_write(&c, 0x8000, 0x02);
    CHECK(prg_at(0x8000) == 8 && prg_at(0xE000) == 11);
    CHECK(c.mirroring == MIRROR_SINGLE_LOW);
    CHECK(nametable_shared(0x2400) && nametable_shared(0x2C00));
    cart_cpu_write(&c, 0x8000, 0x13);
    CHECK(prg_at(0x8000) == 12 && c.mirroring == MIRROR_SINGLE_HIGH);
    /* The high single screen is the other half of CIRAM. */
    cart_ppu_write(&c, ciram, 0x2000, 0x77);
    CHECK(ciram[0x400] == 0x77);
}

/* Five one-bit writes, a few cycles apart like real code. */
static void mmc1_load(uint16_t addr, unsigned value)
{
    int i;
    for (i = 0; i < 5; i++) {
        clock_cpu(4);
        cart_cpu_write(&c, addr, (uint8_t)((value >> i) & 1u));
    }
}

static void test_mmc1(void)
{
    make_cart(1, 0, 256, 128, 0);

    /* Power-on: last bank fixed at $C000. */
    CHECK(prg_at(0xC000) == 30 && prg_at(0xE000) == 31);

    mmc1_load(0xE000, 5);
    CHECK(prg_at(0x8000) == 10 && prg_at(0xA000) == 11 && prg_at(0xC000) == 30);

    /* Mode 2: first bank fixed at $8000, switchable at $C000; 4 KB CHR. */
    mmc1_load(0x8000, 0x10 | 0x08 | 0x02);
    CHECK(prg_at(0x8000) == 0 && prg_at(0xC000) == 10);
    CHECK(c.mirroring == MIRROR_VERTICAL);
    mmc1_load(0xA000, 3);
    mmc1_load(0xC000, 6);
    CHECK(chr_at(0x0000) == 12 && chr_at(0x1000) == 24);

    /* 32 KB mode ignores the low PRG bit; 8 KB CHR ignores the low CHR bit. */
    mmc1_load(0x8000, 0x00 | 0x03);
    mmc1_load(0xE000, 5);
    CHECK(prg_at(0x8000) == 8 && prg_at(0xE000) == 11);
    CHECK(chr_at(0x0000) == 8 && chr_at(0x1C00) == 15);
    CHECK(c.mirroring == MIRROR_HORIZONTAL);

    /* Bit 7 resets the shift register and goes back to PRG mode 3. */
    clock_cpu(4);
    cart_cpu_write(&c, 0x8000, 1);
    clock_cpu(4);
    cart_cpu_write(&c, 0x8000, 0x80);
    CHECK(prg_at(0xC000) == 30);
    mmc1_load(0xE000, 2);
    CHECK(prg_at(0x8000) == 4);

    /* A write on the cycle right after another is ignored (RMW double write). */
    clock_cpu(4);
    cart_cpu_write(&c, 0x8000, 0x80);
    clock_cpu(1);
    cart_cpu_write(&c, 0xE000, 1);
    mmc1_load(0xE000, 3);
    CHECK(prg_at(0x8000) == 6);

    /* PRG RAM disable bit. */
    cart_cpu_write(&c, 0x6000, 0x42);
    CHECK(prg_at(0x6000) == 0x42);
    mmc1_load(0xE000, 0x10);
    CHECK(prg_at(0x6000) == 0xEE);
}

static void test_mmc1_512k(void)
{
    /* SUROM: CHR register bit 4 picks the 256 KB half of PRG. */
    make_cart(1, 0, 512, 0, 0);
    CHECK(prg_at(0xC000) == 30);
    mmc1_load(0xA000, 0x10);
    CHECK(prg_at(0xC000) == 62 && prg_at(0x8000) == 32);
}

static void test_mmc3_banks(void)
{
    unsigned r;
    make_cart(4, 0, 256, 256, 0);
    CHECK(prg_at(0xC000) == 30 && prg_at(0xE000) == 31);

    for (r = 0; r < 8; r++) {
        cart_cpu_write(&c, 0x8000, (uint8_t)r);
        cart_cpu_write(&c, 0x8001, (uint8_t)(r * 10u + 4u));
    }
    /* R0/R1: 2 KB at $0000/$0800; R2-R5: 1 KB at $1000-$1C00. */
    CHECK(chr_at(0x0000) == 4 && chr_at(0x0400) == 5);
    CHECK(chr_at(0x0800) == 14 && chr_at(0x0C00) == 15);
    CHECK(chr_at(0x1000) == 24 && chr_at(0x1400) == 34);
    CHECK(chr_at(0x1800) == 44 && chr_at(0x1C00) == 54);
    /* R6 at $8000, R7 at $A000, second-last at $C000. */
    CHECK(prg_at(0x8000) == (64 % 32) && prg_at(0xA000) == (74 % 32));
    CHECK(prg_at(0xC000) == 30 && prg_at(0xE000) == 31);

    /* PRG mode 1 swaps $8000 and $C000; CHR inversion swaps the halves. */
    cart_cpu_write(&c, 0x8000, 0xC0);
    CHECK(prg_at(0x8000) == 30 && prg_at(0xC000) == (64 % 32));
    CHECK(chr_at(0x1000) == 4 && chr_at(0x0000) == 24);

    cart_cpu_write(&c, 0xA000, 1);
    CHECK(c.mirroring == MIRROR_HORIZONTAL);
    cart_cpu_write(&c, 0xA000, 0);
    CHECK(c.mirroring == MIRROR_VERTICAL);
}

/* One scanline's worth of A12 activity: low for a while, then high. */
static void a12_scanline(void)
{
    (void)chr_at(0x0000);
    clock_cpu(80);
    (void)chr_at(0x1000);
    clock_cpu(20);
}

static void test_mmc3_irq(void)
{
    int i;
    make_cart(4, 0, 128, 128, 0);

    cart_cpu_write(&c, 0xC000, 3); /* latch */
    cart_cpu_write(&c, 0xC001, 0); /* reload */
    cart_cpu_write(&c, 0xE001, 0); /* enable */

    a12_scanline();                /* reload: counter = 3 */
    CHECK(!c.irq && c.irq_counter == 3);
    a12_scanline();
    a12_scanline();
    CHECK(!c.irq && c.irq_counter == 1);

    /* A short dip in A12 (sprite fetch gaps) must not clock the counter. */
    (void)chr_at(0x0000);
    clock_cpu(1);
    (void)chr_at(0x1000);
    CHECK(c.irq_counter == 1);

    a12_scanline();
    CHECK(c.irq && c.irq_counter == 0);

    /* $E000 acknowledges and disables. */
    cart_cpu_write(&c, 0xE000, 0);
    CHECK(!c.irq);
    for (i = 0; i < 4; i++)
        a12_scanline();
    CHECK(!c.irq);

    /* A latch of 0 with IRQs on fires on every clock. */
    cart_cpu_write(&c, 0xC000, 0);
    cart_cpu_write(&c, 0xC001, 0);
    cart_cpu_write(&c, 0xE001, 0);
    a12_scanline();
    CHECK(c.irq);
}

/*
 * Whole-console check: with the background at $0000 and sprites at $1000,
 * a latch of N raises the IRQ during scanline N-1, right as the sprite
 * pattern fetches start (around dot 260).
 */
static nes console;
static test_rom rom;

static void test_mmc3_irq_scanline(void)
{
    unsigned loop;
    long limit;

    test_rom_init(&rom, 0);
    rom.data[6] = 0x40; /* mapper 4 */
    EMIT(&rom, 0x78);   /* SEI: we watch the IRQ line, not the handler */
    WAIT_VBLANK(&rom);
    WAIT_VBLANK(&rom);
    LDA_IMM(&rom, 0x08); STA_ABS(&rom, 0x2000); /* sprites from $1000 */
    LDA_IMM(&rom, 100);  STA_ABS(&rom, 0xC000); /* latch */
    STA_ABS(&rom, 0xC001);                      /* reload */
    STA_ABS(&rom, 0xE001);                      /* enable */
    WAIT_VBLANK(&rom);
    LDA_IMM(&rom, 0x18); STA_ABS(&rom, 0x2001); /* show bg + sprites */
    loop = rom.pc;
    EMIT(&rom, 0x4C, (uint8_t)loop, (uint8_t)(loop >> 8));

    nes_init(&console);
    CHECK(nes_load_rom(&console, rom.data, sizeof rom.data) == CART_OK);
    nes_power(&console);

    /* Run until rendering is on, then until the IRQ line rises. */
    for (limit = 0; !(console.ppu.mask & 0x18u) && limit < 200000; limit++)
        cpu_step(&console.cpu);
    for (limit = 0; !console.cart.irq && limit < 200000; limit++)
        cpu_step(&console.cpu);

    CHECK(console.cart.irq);
    CHECK(console.ppu.scanline == 99);
    CHECK(console.ppu.dot >= 257 && console.ppu.dot <= 275);
    if (console.ppu.scanline != 99)
        fprintf(stderr, "  IRQ at scanline %d dot %d\n",
                console.ppu.scanline, console.ppu.dot);
}

int main(void)
{
    (void)ppu_poke; /* shared helpers this file doesn't need */
    (void)test_rom_solid_tile;

    test_nrom();
    test_uxrom();
    test_cnrom();
    test_axrom();
    test_mmc1();
    test_mmc1_512k();
    test_mmc3_banks();
    test_mmc3_irq();
    test_mmc3_irq_scanline();

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("mapper tests passed\n");
    return 0;
}
