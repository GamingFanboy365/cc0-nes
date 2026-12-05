/*
 * Zerocart - 2A03 CPU core (6502 without decimal mode)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Design notes
 * ------------
 * Every bus access is one cycle. Instructions are written as the exact
 * sequence of reads and writes the hardware performs, dummy accesses
 * included, so cycle counts fall out of the code instead of a table.
 *
 * Interrupts are sampled at the end of every cycle. An instruction checks the
 * sample taken at the end of its second-to-last cycle, which is how the real
 * chip behaves and what makes CLI/SEI/PLP take effect one instruction late.
 */
#include "cpu.h"

#include <string.h>

/* ------------------------------------------------------------------------ */
/* Opcode table                                                              */
/* ------------------------------------------------------------------------ */

typedef enum {
    /* Official instructions. */
    ADC, AND, ASL, BCC, BCS, BEQ, BIT, BMI, BNE, BPL, BRK, BVC, BVS, CLC,
    CLD, CLI, CLV, CMP, CPX, CPY, DEC, DEX, DEY, EOR, INC, INX, INY, JMP,
    JSR, LDA, LDX, LDY, LSR, NOP, ORA, PHA, PHP, PLA, PLP, ROL, ROR, RTI,
    RTS, SBC, SEC, SED, SEI, STA, STX, STY, TAX, TAY, TSX, TXA, TXS, TYA,
    /* Unofficial instructions. Everything from ALR on is unofficial. */
    ALR, ANC, ANE, ARR, DCP, ISC, JAM, LAS, LAX, LXA, RLA, RRA, SAX, SBX,
    SHA, SHX, SHY, SLO, SRE, TAS,
    OP_COUNT
} op_id;

static const char *const op_names[OP_COUNT] = {
    "ADC", "AND", "ASL", "BCC", "BCS", "BEQ", "BIT", "BMI", "BNE", "BPL",
    "BRK", "BVC", "BVS", "CLC", "CLD", "CLI", "CLV", "CMP", "CPX", "CPY",
    "DEC", "DEX", "DEY", "EOR", "INC", "INX", "INY", "JMP", "JSR", "LDA",
    "LDX", "LDY", "LSR", "NOP", "ORA", "PHA", "PHP", "PLA", "PLP", "ROL",
    "ROR", "RTI", "RTS", "SBC", "SEC", "SED", "SEI", "STA", "STX", "STY",
    "TAX", "TAY", "TSX", "TXA", "TXS", "TYA",
    "ALR", "ANC", "ANE", "ARR", "DCP", "ISC", "JAM", "LAS", "LAX", "LXA",
    "RLA", "RRA", "SAX", "SBX", "SHA", "SHX", "SHY", "SLO", "SRE", "TAS",
};

typedef enum {
    IMP, /* implied */
    ACC, /* accumulator */
    IMM, /* #$nn */
    ZP,  /* $nn */
    ZPX, /* $nn,X */
    ZPY, /* $nn,Y */
    ABS, /* $nnnn */
    ABX, /* $nnnn,X */
    ABY, /* $nnnn,Y */
    IZX, /* ($nn,X) */
    IZY, /* ($nn),Y */
    REL, /* branch offset */
    IND  /* ($nnnn), JMP only */
} addr_mode;

typedef struct {
    uint8_t op;
    uint8_t mode;
} op_info;

#define O(op, mode) { (uint8_t)(op), (uint8_t)(mode) }

static const op_info ops[256] = {
    /* 0x00 */
    O(BRK,IMP), O(ORA,IZX), O(JAM,IMP), O(SLO,IZX), O(NOP,ZP),  O(ORA,ZP),  O(ASL,ZP),  O(SLO,ZP),
    O(PHP,IMP), O(ORA,IMM), O(ASL,ACC), O(ANC,IMM), O(NOP,ABS), O(ORA,ABS), O(ASL,ABS), O(SLO,ABS),
    /* 0x10 */
    O(BPL,REL), O(ORA,IZY), O(JAM,IMP), O(SLO,IZY), O(NOP,ZPX), O(ORA,ZPX), O(ASL,ZPX), O(SLO,ZPX),
    O(CLC,IMP), O(ORA,ABY), O(NOP,IMP), O(SLO,ABY), O(NOP,ABX), O(ORA,ABX), O(ASL,ABX), O(SLO,ABX),
    /* 0x20 */
    O(JSR,ABS), O(AND,IZX), O(JAM,IMP), O(RLA,IZX), O(BIT,ZP),  O(AND,ZP),  O(ROL,ZP),  O(RLA,ZP),
    O(PLP,IMP), O(AND,IMM), O(ROL,ACC), O(ANC,IMM), O(BIT,ABS), O(AND,ABS), O(ROL,ABS), O(RLA,ABS),
    /* 0x30 */
    O(BMI,REL), O(AND,IZY), O(JAM,IMP), O(RLA,IZY), O(NOP,ZPX), O(AND,ZPX), O(ROL,ZPX), O(RLA,ZPX),
    O(SEC,IMP), O(AND,ABY), O(NOP,IMP), O(RLA,ABY), O(NOP,ABX), O(AND,ABX), O(ROL,ABX), O(RLA,ABX),
    /* 0x40 */
    O(RTI,IMP), O(EOR,IZX), O(JAM,IMP), O(SRE,IZX), O(NOP,ZP),  O(EOR,ZP),  O(LSR,ZP),  O(SRE,ZP),
    O(PHA,IMP), O(EOR,IMM), O(LSR,ACC), O(ALR,IMM), O(JMP,ABS), O(EOR,ABS), O(LSR,ABS), O(SRE,ABS),
    /* 0x50 */
    O(BVC,REL), O(EOR,IZY), O(JAM,IMP), O(SRE,IZY), O(NOP,ZPX), O(EOR,ZPX), O(LSR,ZPX), O(SRE,ZPX),
    O(CLI,IMP), O(EOR,ABY), O(NOP,IMP), O(SRE,ABY), O(NOP,ABX), O(EOR,ABX), O(LSR,ABX), O(SRE,ABX),
    /* 0x60 */
    O(RTS,IMP), O(ADC,IZX), O(JAM,IMP), O(RRA,IZX), O(NOP,ZP),  O(ADC,ZP),  O(ROR,ZP),  O(RRA,ZP),
    O(PLA,IMP), O(ADC,IMM), O(ROR,ACC), O(ARR,IMM), O(JMP,IND), O(ADC,ABS), O(ROR,ABS), O(RRA,ABS),
    /* 0x70 */
    O(BVS,REL), O(ADC,IZY), O(JAM,IMP), O(RRA,IZY), O(NOP,ZPX), O(ADC,ZPX), O(ROR,ZPX), O(RRA,ZPX),
    O(SEI,IMP), O(ADC,ABY), O(NOP,IMP), O(RRA,ABY), O(NOP,ABX), O(ADC,ABX), O(ROR,ABX), O(RRA,ABX),
    /* 0x80 */
    O(NOP,IMM), O(STA,IZX), O(NOP,IMM), O(SAX,IZX), O(STY,ZP),  O(STA,ZP),  O(STX,ZP),  O(SAX,ZP),
    O(DEY,IMP), O(NOP,IMM), O(TXA,IMP), O(ANE,IMM), O(STY,ABS), O(STA,ABS), O(STX,ABS), O(SAX,ABS),
    /* 0x90 */
    O(BCC,REL), O(STA,IZY), O(JAM,IMP), O(SHA,IZY), O(STY,ZPX), O(STA,ZPX), O(STX,ZPY), O(SAX,ZPY),
    O(TYA,IMP), O(STA,ABY), O(TXS,IMP), O(TAS,ABY), O(SHY,ABX), O(STA,ABX), O(SHX,ABY), O(SHA,ABY),
    /* 0xA0 */
    O(LDY,IMM), O(LDA,IZX), O(LDX,IMM), O(LAX,IZX), O(LDY,ZP),  O(LDA,ZP),  O(LDX,ZP),  O(LAX,ZP),
    O(TAY,IMP), O(LDA,IMM), O(TAX,IMP), O(LXA,IMM), O(LDY,ABS), O(LDA,ABS), O(LDX,ABS), O(LAX,ABS),
    /* 0xB0 */
    O(BCS,REL), O(LDA,IZY), O(JAM,IMP), O(LAX,IZY), O(LDY,ZPX), O(LDA,ZPX), O(LDX,ZPY), O(LAX,ZPY),
    O(CLV,IMP), O(LDA,ABY), O(TSX,IMP), O(LAS,ABY), O(LDY,ABX), O(LDA,ABX), O(LDX,ABY), O(LAX,ABY),
    /* 0xC0 */
    O(CPY,IMM), O(CMP,IZX), O(NOP,IMM), O(DCP,IZX), O(CPY,ZP),  O(CMP,ZP),  O(DEC,ZP),  O(DCP,ZP),
    O(INY,IMP), O(CMP,IMM), O(DEX,IMP), O(SBX,IMM), O(CPY,ABS), O(CMP,ABS), O(DEC,ABS), O(DCP,ABS),
    /* 0xD0 */
    O(BNE,REL), O(CMP,IZY), O(JAM,IMP), O(DCP,IZY), O(NOP,ZPX), O(CMP,ZPX), O(DEC,ZPX), O(DCP,ZPX),
    O(CLD,IMP), O(CMP,ABY), O(NOP,IMP), O(DCP,ABY), O(NOP,ABX), O(CMP,ABX), O(DEC,ABX), O(DCP,ABX),
    /* 0xE0 */
    O(CPX,IMM), O(SBC,IZX), O(NOP,IMM), O(ISC,IZX), O(CPX,ZP),  O(SBC,ZP),  O(INC,ZP),  O(ISC,ZP),
    O(INX,IMP), O(SBC,IMM), O(NOP,IMP), O(SBC,IMM), O(CPX,ABS), O(SBC,ABS), O(INC,ABS), O(ISC,ABS),
    /* 0xF0 */
    O(BEQ,REL), O(SBC,IZY), O(JAM,IMP), O(ISC,IZY), O(NOP,ZPX), O(SBC,ZPX), O(INC,ZPX), O(ISC,ZPX),
    O(SED,IMP), O(SBC,ABY), O(NOP,IMP), O(ISC,ABY), O(NOP,ABX), O(SBC,ABX), O(INC,ABX), O(ISC,ABX),
};

#undef O

const char *cpu_mnemonic(uint8_t opcode)
{
    return op_names[ops[opcode].op];
}

unsigned cpu_instruction_length(uint8_t opcode)
{
    switch (ops[opcode].mode) {
    case IMP: case ACC:
        /* BRK skips a padding byte, but it is not an operand. */
        return 1;
    case ABS: case ABX: case ABY: case IND:
        return 3;
    default:
        return 2;
    }
}

int cpu_opcode_is_official(uint8_t opcode)
{
    if (ops[opcode].op >= ALR)
        return 0;
    if (ops[opcode].op == NOP)
        return opcode == 0xEA;
    return opcode != 0xEB; /* 0xEB is an unofficial copy of SBC #imm */
}

/* ------------------------------------------------------------------------ */
/* Bus access and interrupt sampling                                         */
/* ------------------------------------------------------------------------ */

static void sample_interrupts(cpu *c)
{
    c->irq_run_prev = c->irq_run;
    c->irq_run = c->irq_lines != 0 && !(c->p & CPU_FLAG_I);

    c->nmi_pending_prev = c->nmi_pending;
    if (c->nmi_line && !c->nmi_line_prev)
        c->nmi_pending = 1;
    c->nmi_line_prev = c->nmi_line;
}

static uint8_t rd(cpu *c, uint16_t addr)
{
    uint8_t v = c->read(c->ctx, addr);
    c->cycles++;
    sample_interrupts(c);
    return v;
}

static void wr(cpu *c, uint16_t addr, uint8_t v)
{
    c->write(c->ctx, addr, v);
    c->cycles++;
    sample_interrupts(c);
}

static uint8_t fetch(cpu *c)
{
    return rd(c, c->pc++);
}

static void push(cpu *c, uint8_t v)
{
    wr(c, (uint16_t)(0x0100u | c->s), v);
    c->s--;
}

static uint8_t pull(cpu *c)
{
    c->s++;
    return rd(c, (uint16_t)(0x0100u | c->s));
}

/* ------------------------------------------------------------------------ */
/* Addressing                                                                */
/* ------------------------------------------------------------------------ */

static uint16_t word(uint8_t lo, uint8_t hi)
{
    return (uint16_t)(lo | (hi << 8));
}

/*
 * Indexed addressing adds the index to the low byte first. If that carries
 * into the high byte, the CPU has already read from the wrong page and needs
 * an extra cycle to fix the address. Writes and read-modify-writes always
 * take that extra cycle; reads only take it when the page actually changes.
 */
static uint16_t index_base(cpu *c, uint16_t base, uint8_t index, int always_fix)
{
    uint16_t addr = (uint16_t)(base + index);
    if (always_fix || ((base ^ addr) & 0xFF00u))
        rd(c, (uint16_t)((base & 0xFF00u) | (addr & 0x00FFu)));
    return addr;
}

static uint16_t zp_ptr(cpu *c, uint8_t ptr)
{
    uint8_t lo = rd(c, ptr);
    uint8_t hi = rd(c, (uint8_t)(ptr + 1u)); /* wraps within zero page */
    return word(lo, hi);
}

/* Base address before indexing, for the modes that index (used by SH*). */
static uint16_t base_address(cpu *c, addr_mode mode)
{
    switch (mode) {
    case ABX: case ABY: {
        uint8_t lo = fetch(c);
        return word(lo, fetch(c));
    }
    case IZY:
        return zp_ptr(c, fetch(c));
    default:
        return 0;
    }
}

/* Effective address for every mode that has one (not IMP/ACC/IMM/REL). */
static uint16_t effective_address(cpu *c, addr_mode mode, int always_fix)
{
    switch (mode) {
    case ZP:
        return fetch(c);
    case ZPX: case ZPY: {
        uint8_t a = fetch(c);
        rd(c, a); /* the CPU reads the unindexed address while adding */
        return (uint8_t)(a + (mode == ZPX ? c->x : c->y));
    }
    case ABS: {
        uint8_t lo = fetch(c);
        return word(lo, fetch(c));
    }
    case ABX: case ABY: {
        uint16_t base = base_address(c, mode);
        return index_base(c, base, mode == ABX ? c->x : c->y, always_fix);
    }
    case IZX: {
        uint8_t p = fetch(c);
        rd(c, p);
        return zp_ptr(c, (uint8_t)(p + c->x));
    }
    case IZY: {
        uint16_t base = base_address(c, mode);
        return index_base(c, base, c->y, always_fix);
    }
    default:
        return 0;
    }
}

/* ------------------------------------------------------------------------ */
/* ALU                                                                       */
/* ------------------------------------------------------------------------ */

static void set_flag(cpu *c, uint8_t flag, int on)
{
    if (on)
        c->p |= flag;
    else
        c->p &= (uint8_t)~flag;
}

static uint8_t zn(cpu *c, uint8_t v)
{
    set_flag(c, CPU_FLAG_Z, v == 0);
    set_flag(c, CPU_FLAG_N, v & 0x80u);
    return v;
}

static void adc(cpu *c, uint8_t v)
{
    unsigned sum = (unsigned)c->a + v + (c->p & CPU_FLAG_C);
    set_flag(c, CPU_FLAG_C, sum > 0xFFu);
    set_flag(c, CPU_FLAG_V, (~(c->a ^ v) & (c->a ^ sum)) & 0x80u);
    c->a = zn(c, (uint8_t)sum);
}

static void sbc(cpu *c, uint8_t v)
{
    adc(c, (uint8_t)~v); /* no decimal mode on the 2A03 */
}

static void compare(cpu *c, uint8_t reg, uint8_t v)
{
    set_flag(c, CPU_FLAG_C, reg >= v);
    zn(c, (uint8_t)(reg - v));
}

static uint8_t asl(cpu *c, uint8_t v)
{
    set_flag(c, CPU_FLAG_C, v & 0x80u);
    return zn(c, (uint8_t)(v << 1));
}

static uint8_t lsr(cpu *c, uint8_t v)
{
    set_flag(c, CPU_FLAG_C, v & 0x01u);
    return zn(c, (uint8_t)(v >> 1));
}

static uint8_t rol(cpu *c, uint8_t v)
{
    uint8_t carry_in = c->p & CPU_FLAG_C;
    set_flag(c, CPU_FLAG_C, v & 0x80u);
    return zn(c, (uint8_t)((v << 1) | carry_in));
}

static uint8_t ror(cpu *c, uint8_t v)
{
    uint8_t carry_in = (uint8_t)((c->p & CPU_FLAG_C) << 7);
    set_flag(c, CPU_FLAG_C, v & 0x01u);
    return zn(c, (uint8_t)((v >> 1) | carry_in));
}

/*
 * ANE and LXA are unstable on real hardware: the result depends on the chip
 * and temperature. These "magic constant" values are a common approximation;
 * no known licensed game relies on them.
 */
#define ANE_MAGIC 0xEEu
#define LXA_MAGIC 0xFFu

/* Instructions that read one operand byte. */
static void exec_read(cpu *c, op_id op, uint8_t v)
{
    switch (op) {
    case ADC: adc(c, v); break;
    case SBC: sbc(c, v); break;
    case AND: c->a = zn(c, c->a & v); break;
    case ORA: c->a = zn(c, c->a | v); break;
    case EOR: c->a = zn(c, c->a ^ v); break;
    case CMP: compare(c, c->a, v); break;
    case CPX: compare(c, c->x, v); break;
    case CPY: compare(c, c->y, v); break;
    case LDA: c->a = zn(c, v); break;
    case LDX: c->x = zn(c, v); break;
    case LDY: c->y = zn(c, v); break;
    case BIT:
        set_flag(c, CPU_FLAG_Z, (c->a & v) == 0);
        set_flag(c, CPU_FLAG_V, v & 0x40u);
        set_flag(c, CPU_FLAG_N, v & 0x80u);
        break;
    case NOP: break;
    case LAX: c->a = c->x = zn(c, v); break;
    case LAS: c->a = c->x = c->s = zn(c, c->s & v); break;
    case ANC:
        c->a = zn(c, c->a & v);
        set_flag(c, CPU_FLAG_C, c->a & 0x80u);
        break;
    case ALR: c->a = lsr(c, c->a & v); break;
    case ARR: {
        uint8_t t = c->a & v;
        c->a = zn(c, (uint8_t)((t >> 1) | ((c->p & CPU_FLAG_C) << 7)));
        set_flag(c, CPU_FLAG_C, c->a & 0x40u);
        set_flag(c, CPU_FLAG_V, ((c->a >> 6) ^ (c->a >> 5)) & 1u);
        break;
    }
    case SBX: {
        uint8_t ax = c->a & c->x;
        set_flag(c, CPU_FLAG_C, ax >= v);
        c->x = zn(c, (uint8_t)(ax - v));
        break;
    }
    case ANE: c->a = zn(c, (uint8_t)((c->a | ANE_MAGIC) & c->x & v)); break;
    case LXA: c->a = c->x = zn(c, (uint8_t)((c->a | LXA_MAGIC) & v)); break;
    default: break;
    }
}

/* Read-modify-write instructions. Returns the value written back. */
static uint8_t exec_rmw(cpu *c, op_id op, uint8_t v)
{
    switch (op) {
    case ASL: return asl(c, v);
    case LSR: return lsr(c, v);
    case ROL: return rol(c, v);
    case ROR: return ror(c, v);
    case INC: return zn(c, (uint8_t)(v + 1u));
    case DEC: return zn(c, (uint8_t)(v - 1u));
    case SLO: v = asl(c, v); c->a = zn(c, c->a | v); return v;
    case RLA: v = rol(c, v); c->a = zn(c, c->a & v); return v;
    case SRE: v = lsr(c, v); c->a = zn(c, c->a ^ v); return v;
    case RRA: v = ror(c, v); adc(c, v); return v;
    case DCP: v = (uint8_t)(v - 1u); compare(c, c->a, v); return v;
    case ISC: v = (uint8_t)(v + 1u); sbc(c, v); return v;
    default: return v;
    }
}

/* Two-cycle instructions with no operand. */
static void exec_implied(cpu *c, op_id op)
{
    switch (op) {
    case CLC: c->p &= (uint8_t)~CPU_FLAG_C; break;
    case CLD: c->p &= (uint8_t)~CPU_FLAG_D; break;
    case CLI: c->p &= (uint8_t)~CPU_FLAG_I; break;
    case CLV: c->p &= (uint8_t)~CPU_FLAG_V; break;
    case SEC: c->p |= CPU_FLAG_C; break;
    case SED: c->p |= CPU_FLAG_D; break;
    case SEI: c->p |= CPU_FLAG_I; break;
    case DEX: c->x = zn(c, (uint8_t)(c->x - 1u)); break;
    case DEY: c->y = zn(c, (uint8_t)(c->y - 1u)); break;
    case INX: c->x = zn(c, (uint8_t)(c->x + 1u)); break;
    case INY: c->y = zn(c, (uint8_t)(c->y + 1u)); break;
    case TAX: c->x = zn(c, c->a); break;
    case TAY: c->y = zn(c, c->a); break;
    case TSX: c->x = zn(c, c->s); break;
    case TXA: c->a = zn(c, c->x); break;
    case TYA: c->a = zn(c, c->y); break;
    case TXS: c->s = c->x; break; /* no flags */
    default: break;
    }
}

static int branch_taken(const cpu *c, op_id op)
{
    switch (op) {
    case BPL: return !(c->p & CPU_FLAG_N);
    case BMI: return (c->p & CPU_FLAG_N) != 0;
    case BVC: return !(c->p & CPU_FLAG_V);
    case BVS: return (c->p & CPU_FLAG_V) != 0;
    case BCC: return !(c->p & CPU_FLAG_C);
    case BCS: return (c->p & CPU_FLAG_C) != 0;
    case BNE: return !(c->p & CPU_FLAG_Z);
    case BEQ: return (c->p & CPU_FLAG_Z) != 0;
    default: return 0;
    }
}

/* ------------------------------------------------------------------------ */
/* Instructions with their own cycle patterns                                */
/* ------------------------------------------------------------------------ */

static void branch(cpu *c, op_id op)
{
    int8_t offset = (int8_t)fetch(c);
    uint8_t nmi_before, irq_before;
    uint16_t target;

    if (!branch_taken(c, op))
        return;

    /*
     * A taken branch that stays on the same page does not sample interrupts
     * on its extra cycle, so it uses the sample from its first cycle.
     */
    nmi_before = c->nmi_pending_prev;
    irq_before = c->irq_run_prev;

    rd(c, c->pc);
    target = (uint16_t)(c->pc + offset);
    if ((target ^ c->pc) & 0xFF00u) {
        rd(c, (uint16_t)((c->pc & 0xFF00u) | (target & 0x00FFu)));
    } else {
        c->nmi_pending_prev = nmi_before;
        c->irq_run_prev = irq_before;
    }
    c->pc = target;
}

/* The unstable SHA/SHX/SHY/TAS stores: value AND (high byte of base + 1). */
static void store_high_and(cpu *c, addr_mode mode, uint8_t index, uint8_t value)
{
    uint16_t base = base_address(c, mode);
    uint16_t addr = (uint16_t)(base + index);
    uint8_t v = (uint8_t)(value & ((base >> 8) + 1u));

    rd(c, (uint16_t)((base & 0xFF00u) | (addr & 0x00FFu)));
    /* When the page changes, the corrupted value also becomes the high byte. */
    if ((base ^ addr) & 0xFF00u)
        addr = (uint16_t)((addr & 0x00FFu) | ((unsigned)v << 8));
    wr(c, addr, v);
}

/* Shared by BRK, NMI and IRQ. */
static void interrupt_sequence(cpu *c, int is_brk)
{
    uint16_t vector;
    uint8_t lo;

    if (is_brk) {
        fetch(c); /* padding byte */
    } else {
        rd(c, c->pc);
        rd(c, c->pc);
    }
    push(c, (uint8_t)(c->pc >> 8));
    push(c, (uint8_t)c->pc);

    /* An NMI arriving this late still takes over a BRK or IRQ sequence. */
    if (c->nmi_pending) {
        c->nmi_pending = 0;
        vector = 0xFFFA;
    } else {
        vector = 0xFFFE;
    }

    push(c, (uint8_t)(c->p | CPU_FLAG_U | (is_brk ? CPU_FLAG_B : 0u)));
    c->p |= CPU_FLAG_I;
    lo = rd(c, vector);
    c->pc = word(lo, rd(c, (uint16_t)(vector + 1u)));
}

static void execute(cpu *c, uint8_t opcode)
{
    op_id op = (op_id)ops[opcode].op;
    addr_mode mode = (addr_mode)ops[opcode].mode;

    switch (op) {
    /* Stores. */
    case STA: wr(c, effective_address(c, mode, 1), c->a); return;
    case STX: wr(c, effective_address(c, mode, 1), c->x); return;
    case STY: wr(c, effective_address(c, mode, 1), c->y); return;
    case SAX: wr(c, effective_address(c, mode, 1), c->a & c->x); return;

    case SHA: store_high_and(c, mode, c->y, c->a & c->x); return;
    case SHX: store_high_and(c, mode, c->y, c->x); return;
    case SHY: store_high_and(c, mode, c->x, c->y); return;
    case TAS:
        c->s = c->a & c->x;
        store_high_and(c, mode, c->y, c->s);
        return;

    /* Read-modify-write. */
    case ASL: case LSR: case ROL: case ROR: case INC: case DEC:
    case SLO: case RLA: case SRE: case RRA: case DCP: case ISC:
        if (mode == ACC) {
            rd(c, c->pc);
            c->a = exec_rmw(c, op, c->a);
        } else {
            uint16_t addr = effective_address(c, mode, 1);
            uint8_t v = rd(c, addr);
            wr(c, addr, v); /* the CPU writes the old value back first */
            wr(c, addr, exec_rmw(c, op, v));
        }
        return;

    /* Branches. */
    case BPL: case BMI: case BVC: case BVS:
    case BCC: case BCS: case BNE: case BEQ:
        branch(c, op);
        return;

    /* Jumps and subroutines. */
    case JMP:
        if (mode == ABS) {
            uint8_t lo = fetch(c);
            c->pc = word(lo, fetch(c));
        } else {
            uint8_t plo = fetch(c);
            uint8_t phi = fetch(c);
            uint8_t lo = rd(c, word(plo, phi));
            /* The pointer's high byte is fetched without carrying the page. */
            c->pc = word(lo, rd(c, word((uint8_t)(plo + 1u), phi)));
        }
        return;
    case JSR: {
        uint8_t lo = fetch(c);
        rd(c, (uint16_t)(0x0100u | c->s));
        push(c, (uint8_t)(c->pc >> 8));
        push(c, (uint8_t)c->pc);
        c->pc = word(lo, fetch(c));
        return;
    }
    case RTS: {
        uint8_t lo;
        rd(c, c->pc);
        rd(c, (uint16_t)(0x0100u | c->s));
        lo = pull(c);
        c->pc = word(lo, pull(c));
        rd(c, c->pc++);
        return;
    }
    case RTI: {
        uint8_t lo;
        rd(c, c->pc);
        rd(c, (uint16_t)(0x0100u | c->s));
        c->p = (uint8_t)((pull(c) & ~CPU_FLAG_B) | CPU_FLAG_U);
        lo = pull(c);
        c->pc = word(lo, pull(c));
        return;
    }
    case BRK:
        interrupt_sequence(c, 1);
        return;

    /* Stack. */
    case PHA:
        rd(c, c->pc);
        push(c, c->a);
        return;
    case PHP:
        rd(c, c->pc);
        push(c, (uint8_t)(c->p | CPU_FLAG_B | CPU_FLAG_U));
        return;
    case PLA:
        rd(c, c->pc);
        rd(c, (uint16_t)(0x0100u | c->s));
        c->a = zn(c, pull(c));
        return;
    case PLP:
        rd(c, c->pc);
        rd(c, (uint16_t)(0x0100u | c->s));
        c->p = (uint8_t)((pull(c) & ~CPU_FLAG_B) | CPU_FLAG_U);
        return;

    case JAM:
        /* The real chip stops fetching until reset. */
        c->jammed = 1;
        return;

    default:
        break;
    }

    /* Everything left is a plain read or a 2-cycle implied instruction. */
    switch (mode) {
    case IMP:
        rd(c, c->pc);
        exec_implied(c, op);
        return;
    case IMM:
        exec_read(c, op, fetch(c));
        return;
    default:
        exec_read(c, op, rd(c, effective_address(c, mode, 0)));
        return;
    }
}

/* ------------------------------------------------------------------------ */
/* Public interface                                                          */
/* ------------------------------------------------------------------------ */

void cpu_init(cpu *c, cpu_read_fn read, cpu_write_fn write, void *ctx)
{
    memset(c, 0, sizeof *c);
    c->read = read;
    c->write = write;
    c->ctx = ctx;
    c->p = CPU_FLAG_U | CPU_FLAG_I;
}

void cpu_power(cpu *c)
{
    c->a = c->x = c->y = 0;
    c->s = 0x00;
    c->p = CPU_FLAG_U | CPU_FLAG_I;
    c->cycles = 0;
    c->nmi_line = c->nmi_line_prev = 0;
    c->irq_lines = 0;
    cpu_reset(c);
}

void cpu_reset(cpu *c)
{
    uint8_t lo;

    c->jammed = 0;
    c->nmi_pending = c->nmi_pending_prev = 0;
    c->irq_run = c->irq_run_prev = 0;

    /* Reset runs the interrupt sequence with the stack writes turned into reads. */
    rd(c, c->pc);
    rd(c, c->pc);
    rd(c, (uint16_t)(0x0100u | c->s)); c->s--;
    rd(c, (uint16_t)(0x0100u | c->s)); c->s--;
    rd(c, (uint16_t)(0x0100u | c->s)); c->s--;
    c->p |= CPU_FLAG_I;
    lo = rd(c, 0xFFFC);
    c->pc = word(lo, rd(c, 0xFFFD));
}

unsigned cpu_step(cpu *c)
{
    uint64_t start = c->cycles;

    if (c->jammed) {
        rd(c, 0xFFFF); /* the bus keeps running while the CPU is stuck */
        return (unsigned)(c->cycles - start);
    }

    if (c->nmi_pending_prev || c->irq_run_prev) {
        interrupt_sequence(c, 0);
    } else {
        execute(c, fetch(c));
    }
    return (unsigned)(c->cycles - start);
}

void cpu_set_nmi(cpu *c, int level)
{
    c->nmi_line = level ? 1u : 0u;
}

void cpu_set_irq(cpu *c, uint8_t source, int asserted)
{
    if (asserted)
        c->irq_lines |= source;
    else
        c->irq_lines &= (uint8_t)~source;
}
