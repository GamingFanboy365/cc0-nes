/*
 * Zerocart - helpers for building tiny test cartridges in memory.
 * All test ROMs made with this are original CC0 code, not third-party ROMs.
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_TEST_ROM_H
#define ZEROCART_TEST_ROM_H

#include <stdint.h>
#include <string.h>

/* 16-byte header + 32 KB PRG + 8 KB CHR, mapper 0. */
#define TEST_ROM_SIZE (16 + 0x8000 + 0x2000)

typedef struct test_rom {
    uint8_t data[TEST_ROM_SIZE];
    unsigned pc; /* assembly position, as a CPU address */
} test_rom;

static void test_rom_init(test_rom *r, int vertical_mirroring)
{
    memset(r->data, 0, sizeof r->data);
    memcpy(r->data, "NES\x1A", 4);
    r->data[4] = 2; /* 2 x 16 KB PRG */
    r->data[5] = 1; /* 1 x 8 KB CHR */
    r->data[6] = vertical_mirroring ? 1 : 0;
    r->pc = 0x8000;
    /* All vectors point at $8000. */
    r->data[16 + 0x7FFA] = 0x00; r->data[16 + 0x7FFB] = 0x80;
    r->data[16 + 0x7FFC] = 0x00; r->data[16 + 0x7FFD] = 0x80;
    r->data[16 + 0x7FFE] = 0x00; r->data[16 + 0x7FFF] = 0x80;
}

/* Appends raw bytes at the current position. */
static void emit(test_rom *r, const uint8_t *bytes, unsigned n)
{
    memcpy(&r->data[16 + (r->pc - 0x8000u)], bytes, n);
    r->pc += n;
}

#define EMIT(r, ...)                                            \
    do {                                                        \
        const uint8_t bytes_[] = { __VA_ARGS__ };               \
        emit((r), bytes_, (unsigned)sizeof bytes_);             \
    } while (0)

/* Common instructions. */
#define LDA_IMM(r, v)   EMIT(r, 0xA9, (uint8_t)(v))
#define STA_ABS(r, a)   EMIT(r, 0x8D, (uint8_t)(a), (uint8_t)((a) >> 8))
#define WAIT_VBLANK(r)  EMIT(r, 0x2C, 0x02, 0x20, 0x10, 0xFB) /* BIT $2002; BPL -5 */

/* Writes `v` to PPU address `addr` via $2006/$2007. */
static void ppu_poke(test_rom *r, unsigned addr, uint8_t v)
{
    LDA_IMM(r, addr >> 8);
    STA_ABS(r, 0x2006);
    LDA_IMM(r, addr & 0xFF);
    STA_ABS(r, 0x2006);
    LDA_IMM(r, v);
    STA_ABS(r, 0x2007);
}

/* Sets one 8x8 CHR tile (table 0 or 1) to a single color 0-3. */
static void test_rom_solid_tile(test_rom *r, unsigned table, unsigned tile, unsigned color)
{
    uint8_t *t = &r->data[16 + 0x8000 + table * 0x1000u + tile * 16u];
    memset(t, (color & 1u) ? 0xFF : 0x00, 8);
    memset(t + 8, (color & 2u) ? 0xFF : 0x00, 8);
}

#endif /* ZEROCART_TEST_ROM_H */
