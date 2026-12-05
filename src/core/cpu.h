/*
 * Zerocart - 2A03 CPU core (6502 without decimal mode)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_CPU_H
#define ZEROCART_CPU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Status register bits. */
#define CPU_FLAG_C 0x01u /* carry */
#define CPU_FLAG_Z 0x02u /* zero */
#define CPU_FLAG_I 0x04u /* interrupt disable */
#define CPU_FLAG_D 0x08u /* decimal (stored, but has no effect on the 2A03) */
#define CPU_FLAG_B 0x10u /* only exists in the copy pushed to the stack */
#define CPU_FLAG_U 0x20u /* always reads as 1 */
#define CPU_FLAG_V 0x40u /* overflow */
#define CPU_FLAG_N 0x80u /* negative */

/* IRQ sources. The IRQ line is the OR of all asserted sources. */
#define CPU_IRQ_APU_FRAME 0x01u
#define CPU_IRQ_APU_DMC   0x02u
#define CPU_IRQ_MAPPER    0x04u
#define CPU_IRQ_EXTERNAL  0x08u

/*
 * Bus callbacks. Every call is exactly one CPU cycle, including the dummy
 * reads and writes the real chip makes, so the rest of the system can be
 * advanced by one CPU cycle inside each callback.
 */
typedef uint8_t (*cpu_read_fn)(void *ctx, uint16_t addr);
typedef void (*cpu_write_fn)(void *ctx, uint16_t addr, uint8_t value);

typedef struct cpu {
    /* Registers. */
    uint16_t pc;
    uint8_t a, x, y, s, p;

    /* Total CPU cycles executed since power-on. */
    uint64_t cycles;

    /* Non-zero once a JAM/KIL opcode has locked up the CPU. */
    int jammed;

    /* Interrupt inputs (set through cpu_set_nmi / cpu_set_irq). */
    uint8_t nmi_line;
    uint8_t irq_lines;

    /* Interrupt polling state, updated every cycle. */
    uint8_t nmi_line_prev;
    uint8_t nmi_pending;
    uint8_t nmi_pending_prev;
    uint8_t irq_run;
    uint8_t irq_run_prev;

    /* Bus. */
    cpu_read_fn read;
    cpu_write_fn write;
    void *ctx;
} cpu;

/* Connects the bus. Does not run any cycles. */
void cpu_init(cpu *c, cpu_read_fn read, cpu_write_fn write, void *ctx);

/* Power-on: clears registers, then runs the 7-cycle reset sequence. */
void cpu_power(cpu *c);

/* Reset button: runs the 7-cycle reset sequence; A, X, Y are kept. */
void cpu_reset(cpu *c);

/*
 * Runs one instruction, or one interrupt sequence if an interrupt was
 * pending at the end of the previous instruction. Returns the number of
 * cycles used.
 */
unsigned cpu_step(cpu *c);

/* NMI is edge-triggered: a 0 -> 1 transition of `level` requests an NMI. */
void cpu_set_nmi(cpu *c, int level);

/* IRQ is level-triggered: assert or release one of the CPU_IRQ_* sources. */
void cpu_set_irq(cpu *c, uint8_t source, int asserted);

/* Debugging helpers. */
const char *cpu_mnemonic(uint8_t opcode);   /* e.g. "LDA" */
unsigned cpu_instruction_length(uint8_t opcode); /* 1, 2 or 3 bytes */
int cpu_opcode_is_official(uint8_t opcode);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_CPU_H */
