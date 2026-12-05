/*
 * Zerocart - CPU unit tests. Self-contained: needs no external ROMs.
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include "cpu.h"

#include <stdio.h>
#include <string.h>

static uint8_t mem[0x10000];
static int failures;
static uint8_t write_log[16];
static unsigned write_log_len;

static uint8_t bus_read(void *ctx, uint16_t addr)
{
    (void)ctx;
    return mem[addr];
}

static void bus_write(void *ctx, uint16_t addr, uint8_t value)
{
    (void)ctx;
    mem[addr] = value;
    if (write_log_len < sizeof write_log)
        write_log[write_log_len++] = value;
}

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,         \
                    __LINE__, #cond);                                      \
            failures++;                                                    \
        }                                                                  \
    } while (0)

/* Fresh CPU with code at $0200, reset vector pointing there. */
static void setup(cpu *c, const uint8_t *code, size_t len)
{
    memset(mem, 0, sizeof mem);
    memcpy(&mem[0x0200], code, len);
    mem[0xFFFC] = 0x00;
    mem[0xFFFD] = 0x02;
    cpu_init(c, bus_read, bus_write, NULL);
    cpu_power(c);
}

/*
 * Base cycle counts for every opcode: operands all zero, so no index ever
 * crosses a page. Branches are 0 here and tested separately; JAM is 0.
 */
static const uint8_t base_cycles[256] = {
    7,6,0,8,3,3,5,5,3,2,2,2,4,4,6,6, 0,5,0,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,0,8,3,3,5,5,4,2,2,2,4,4,6,6, 0,5,0,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,0,8,3,3,5,5,3,2,2,2,3,4,6,6, 0,5,0,8,4,4,6,6,2,4,2,7,4,4,7,7,
    6,6,0,8,3,3,5,5,4,2,2,2,5,4,6,6, 0,5,0,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 0,6,0,6,4,4,4,4,2,5,2,5,5,5,5,5,
    2,6,2,6,3,3,3,3,2,2,2,2,4,4,4,4, 0,5,0,5,4,4,4,4,2,4,2,4,4,4,4,4,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 0,5,0,8,4,4,6,6,2,4,2,7,4,4,7,7,
    2,6,2,8,3,3,5,5,2,2,2,2,4,4,6,6, 0,5,0,8,4,4,6,6,2,4,2,7,4,4,7,7,
};

static void test_base_cycles(void)
{
    unsigned op;
    for (op = 0; op < 256; op++) {
        cpu c;
        uint8_t code[3] = { 0, 0, 0 };
        unsigned got;
        if (base_cycles[op] == 0)
            continue;
        code[0] = (uint8_t)op;
        setup(&c, code, sizeof code);
        got = cpu_step(&c);
        if (got != base_cycles[op]) {
            fprintf(stderr, "opcode %02X (%s): %u cycles, expected %u\n",
                    op, cpu_mnemonic((uint8_t)op), got, base_cycles[op]);
            failures++;
        }
    }
}

static void test_page_cross(void)
{
    cpu c;
    /* LDA $00FF,X with X=1 crosses into page 1: 5 cycles. */
    static const uint8_t lda[] = { 0xBD, 0xFF, 0x00 };
    /* STA $00FF,X: always 5 cycles. */
    static const uint8_t sta[] = { 0x9D, 0xFF, 0x00 };
    /* LDA ($10),Y with pointer $00FF and Y=1: 6 cycles. */
    static const uint8_t ldy[] = { 0xB1, 0x10 };

    setup(&c, lda, sizeof lda);
    c.x = 1;
    mem[0x0100] = 0x42;
    CHECK(cpu_step(&c) == 5);
    CHECK(c.a == 0x42);

    setup(&c, sta, sizeof sta);
    c.x = 0;
    c.a = 0x99;
    CHECK(cpu_step(&c) == 5);
    CHECK(mem[0x00FF] == 0x99);

    setup(&c, ldy, sizeof ldy);
    mem[0x10] = 0xFF;
    mem[0x11] = 0x00;
    mem[0x0100] = 0x37;
    c.y = 1;
    CHECK(cpu_step(&c) == 6);
    CHECK(c.a == 0x37);
}

static void test_branches(void)
{
    cpu c;
    static const uint8_t not_taken[] = { 0xF0, 0x10 };  /* BEQ +16, Z=0 */
    static const uint8_t taken[] = { 0xD0, 0x10 };      /* BNE +16, Z=0 */
    static const uint8_t crossing[] = { 0xD0, 0x80 };   /* BNE -128 */

    setup(&c, not_taken, sizeof not_taken);
    c.p &= (uint8_t)~CPU_FLAG_Z;
    CHECK(cpu_step(&c) == 2);
    CHECK(c.pc == 0x0202);

    setup(&c, taken, sizeof taken);
    c.p &= (uint8_t)~CPU_FLAG_Z;
    CHECK(cpu_step(&c) == 3);
    CHECK(c.pc == 0x0212);

    setup(&c, crossing, sizeof crossing);
    c.p &= (uint8_t)~CPU_FLAG_Z;
    CHECK(cpu_step(&c) == 4);
    CHECK(c.pc == 0x0182);
}

static void test_adc_sbc(void)
{
    cpu c;
    static const uint8_t adc[] = { 0x69, 0x50 }; /* ADC #$50 */
    static const uint8_t sbc[] = { 0xE9, 0x01 }; /* SBC #$01 */
    static const uint8_t sed_adc[] = { 0xF8, 0x69, 0x01 }; /* SED; ADC #1 */

    setup(&c, adc, sizeof adc);
    c.a = 0x50;
    cpu_step(&c);
    CHECK(c.a == 0xA0);
    CHECK(c.p & CPU_FLAG_V);
    CHECK(c.p & CPU_FLAG_N);
    CHECK(!(c.p & CPU_FLAG_C));

    setup(&c, sbc, sizeof sbc);
    c.a = 0x00;
    c.p |= CPU_FLAG_C;
    cpu_step(&c);
    CHECK(c.a == 0xFF);
    CHECK(!(c.p & CPU_FLAG_C)); /* borrow */

    /* The 2A03 has no decimal mode: $09 + $01 = $0A, not $10. */
    setup(&c, sed_adc, sizeof sed_adc);
    c.a = 0x09;
    cpu_step(&c);
    cpu_step(&c);
    CHECK(c.a == 0x0A);
}

static void test_jmp_indirect_bug(void)
{
    cpu c;
    static const uint8_t code[] = { 0x6C, 0xFF, 0x03 }; /* JMP ($03FF) */
    setup(&c, code, sizeof code);
    mem[0x03FF] = 0x34;
    mem[0x0300] = 0x12; /* high byte comes from $0300, not $0400 */
    mem[0x0400] = 0x99;
    cpu_step(&c);
    CHECK(c.pc == 0x1234);
}

static void test_jsr_rts(void)
{
    cpu c;
    static const uint8_t code[] = { 0x20, 0x00, 0x03 }; /* JSR $0300 */
    setup(&c, code, sizeof code);
    mem[0x0300] = 0x60; /* RTS */
    CHECK(cpu_step(&c) == 6);
    CHECK(c.pc == 0x0300);
    CHECK(mem[0x01FD] == 0x02 && mem[0x01FC] == 0x02); /* return addr - 1 */
    CHECK(cpu_step(&c) == 6);
    CHECK(c.pc == 0x0203);
}

static void test_rmw_dummy_write(void)
{
    /* Read-modify-write writes the unmodified value, then the result. */
    cpu c;
    static const uint8_t code[] = { 0xE6, 0x40 }; /* INC $40 */
    setup(&c, code, sizeof code);
    mem[0x40] = 0x7F;
    write_log_len = 0;
    CHECK(cpu_step(&c) == 5);
    CHECK(write_log_len == 2);
    CHECK(write_log[0] == 0x7F && write_log[1] == 0x80);
    CHECK(c.p & CPU_FLAG_N);
}

static void test_irq_after_cli(void)
{
    cpu c;
    /* CLI; NOP; NOP -- the IRQ is taken after the instruction following CLI. */
    static const uint8_t code[] = { 0x58, 0xEA, 0xEA };
    setup(&c, code, sizeof code);
    mem[0xFFFE] = 0x00;
    mem[0xFFFF] = 0x80;
    cpu_set_irq(&c, CPU_IRQ_EXTERNAL, 1);

    cpu_step(&c); /* CLI */
    CHECK(c.pc == 0x0201);
    cpu_step(&c); /* NOP still runs */
    CHECK(c.pc == 0x0202);
    CHECK(cpu_step(&c) == 7); /* IRQ sequence */
    CHECK(c.pc == 0x8000);
    CHECK(c.p & CPU_FLAG_I);
    CHECK((mem[0x01FB] & CPU_FLAG_B) == 0); /* hardware IRQ pushes B=0 */
}

static void test_nmi_edge(void)
{
    cpu c;
    static const uint8_t code[] = { 0xEA, 0xEA, 0xEA, 0xEA };
    setup(&c, code, sizeof code);
    mem[0xFFFA] = 0x00;
    mem[0xFFFB] = 0x90;
    mem[0x9000] = 0xEA;
    mem[0x9001] = 0xEA;

    cpu_set_nmi(&c, 1);
    cpu_step(&c); /* NOP: NMI seen during it */
    CHECK(cpu_step(&c) == 7);
    CHECK(c.pc == 0x9000);

    /* Holding the line high must not trigger a second NMI. */
    cpu_step(&c);
    cpu_step(&c);
    CHECK(c.pc == 0x9002);
}

static void test_brk_rti(void)
{
    cpu c;
    static const uint8_t code[] = { 0x00, 0xFF, 0xEA }; /* BRK, padding, NOP */
    setup(&c, code, sizeof code);
    mem[0xFFFE] = 0x00;
    mem[0xFFFF] = 0x80;
    mem[0x8000] = 0x40; /* RTI */
    c.p &= (uint8_t)~CPU_FLAG_I;

    CHECK(cpu_step(&c) == 7);
    CHECK(c.pc == 0x8000);
    CHECK(mem[0x01FB] & CPU_FLAG_B); /* BRK pushes B=1 */
    CHECK(cpu_step(&c) == 6);
    CHECK(c.pc == 0x0202); /* BRK skips its padding byte */
    CHECK(!(c.p & CPU_FLAG_I));
}

static void test_power_state(void)
{
    cpu c;
    static const uint8_t code[] = { 0xEA };
    setup(&c, code, sizeof code);
    CHECK(c.pc == 0x0200);
    CHECK(c.s == 0xFD);
    CHECK(c.p == 0x24);
    CHECK(c.cycles == 7);
}

int main(void)
{
    test_power_state();
    test_base_cycles();
    test_page_cross();
    test_branches();
    test_adc_sbc();
    test_jmp_indirect_bug();
    test_jsr_rts();
    test_rmw_dummy_write();
    test_irq_after_cli();
    test_nmi_edge();
    test_brk_rti();

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("cpu_test: all checks passed\n");
    return 0;
}
