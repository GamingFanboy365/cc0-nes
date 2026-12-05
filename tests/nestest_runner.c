/*
 * Zerocart - runs the third-party "nestest" CPU test ROM and compares every
 * instruction against its reference log.
 *
 * The ROM and log are NOT part of this repository (they are not CC0). Pass
 * their paths on the command line:
 *
 *     nestest_runner path/to/nestest.nes path/to/nestest.log
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include "cpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Exit code CTest treats as "skipped" (see SKIP_RETURN_CODE in CMakeLists). */
#define EXIT_SKIP 77

typedef struct {
    uint8_t ram[0x800];
    uint8_t prg[0x8000];
    size_t prg_size;
} board;

static uint8_t bus_read(void *ctx, uint16_t addr)
{
    board *b = (board *)ctx;
    if (addr < 0x2000)
        return b->ram[addr & 0x7FFu];
    if (addr >= 0x8000)
        return b->prg[(addr - 0x8000u) % b->prg_size];
    return 0xFF; /* no PPU/APU in this test; nestest only writes to them */
}

static void bus_write(void *ctx, uint16_t addr, uint8_t value)
{
    board *b = (board *)ctx;
    if (addr < 0x2000)
        b->ram[addr & 0x7FFu] = value;
}

static int load_nrom(board *b, const char *path)
{
    unsigned char header[16];
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fread(header, 1, 16, f) != 16 || memcmp(header, "NES\x1A", 4) != 0
        || header[4] < 1 || header[4] > 2) {
        fclose(f);
        return 0;
    }
    if (header[6] & 0x04)
        fseek(f, 512, SEEK_CUR); /* trainer */
    b->prg_size = (size_t)header[4] * 0x4000u;
    if (fread(b->prg, 1, b->prg_size, f) != b->prg_size) {
        fclose(f);
        return 0;
    }
    fclose(f);
    return 1;
}

/*
 * Pulls "KEY:value" out of the register part of a log line (after the
 * disassembly, which starts at column 48). CYC is decimal, the rest hex.
 */
static int log_field(const char *line, const char *key, unsigned *out)
{
    const char *p;
    if (strlen(line) < 48)
        return 0;
    p = strstr(line + 48, key);
    if (!p)
        return 0;
    return sscanf(p + strlen(key), strcmp(key, "CYC:") == 0 ? "%u" : "%x", out) == 1;
}

int main(int argc, char **argv)
{
    static board b;
    cpu c;
    FILE *log;
    char line[256];
    unsigned long n = 0;

    if (argc < 3) {
        fprintf(stderr, "usage: %s nestest.nes nestest.log\n"
                        "(skipping: test ROM not provided)\n", argv[0]);
        return EXIT_SKIP;
    }
    if (!load_nrom(&b, argv[1])) {
        fprintf(stderr, "skipping: cannot load %s\n", argv[1]);
        return EXIT_SKIP;
    }
    log = fopen(argv[2], "r");
    if (!log) {
        fprintf(stderr, "skipping: cannot open %s\n", argv[2]);
        return EXIT_SKIP;
    }

    cpu_init(&c, bus_read, bus_write, &b);
    cpu_power(&c);
    c.pc = 0xC000; /* nestest's automated mode, which needs no PPU */

    while (fgets(line, sizeof line, log)) {
        unsigned pc, a, x, y, p, sp, cyc;
        n++;
        if (sscanf(line, "%4x", &pc) != 1 || !log_field(line, "A:", &a)
            || !log_field(line, "X:", &x) || !log_field(line, "Y:", &y)
            || !log_field(line, "P:", &p) || !log_field(line, "SP:", &sp)
            || !log_field(line, "CYC:", &cyc)) {
            fprintf(stderr, "line %lu: cannot parse log\n", n);
            return 1;
        }
        if (c.pc != pc || c.a != a || c.x != x || c.y != y || c.p != p
            || c.s != sp || c.cycles != cyc) {
            fprintf(stderr,
                    "mismatch at log line %lu:\n"
                    "  expected: %s"
                    "  got:      %04X  A:%02X X:%02X Y:%02X P:%02X SP:%02X CYC:%llu\n",
                    n, line, c.pc, c.a, c.x, c.y, c.p, c.s,
                    (unsigned long long)c.cycles);
            return 1;
        }
        cpu_step(&c);
    }
    fclose(log);

    /* nestest leaves error codes in $02 (official) and $03 (unofficial). */
    if (b.ram[2] || b.ram[3]) {
        fprintf(stderr, "nestest reported errors: $02=%02X $03=%02X\n",
                b.ram[2], b.ram[3]);
        return 1;
    }
    printf("nestest: %lu instructions match the reference log\n", n);
    return 0;
}
