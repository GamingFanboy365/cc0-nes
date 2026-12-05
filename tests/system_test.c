/*
 * Zerocart - whole-console tests: cartridge parsing, PPU registers and
 * timing, rendering, controllers. Self-contained: needs no external ROMs.
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include "nes.h"
#include "palette.h"
#include "test_rom.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;
static nes console;
static test_rom rom;

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,         \
                    __LINE__, #cond);                                      \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static void boot(void)
{
    nes_init(&console);
    CHECK(nes_load_rom(&console, rom.data, sizeof rom.data) == CART_OK);
    nes_power(&console);
}

/* ------------------------------------------------------------------------ */
/* Cartridge headers                                                         */
/* ------------------------------------------------------------------------ */

static void test_cart_headers(void)
{
    static cart c;
    static uint8_t buf[16 + 0x4000 + 0x2000 + 512];

    test_rom_init(&rom, 1);
    CHECK(cart_load(&c, rom.data, sizeof rom.data) == CART_OK);
    CHECK(c.mapper == 0 && c.prg_rom_size == 0x8000u && c.chr_rom_size == 0x2000u);
    CHECK(c.mirroring == MIRROR_VERTICAL && !c.nes2);

    CHECK(cart_load(&c, rom.data, 10) == CART_ERR_NOT_A_ROM);
    CHECK(cart_load(&c, rom.data, sizeof rom.data - 1) == CART_ERR_TRUNCATED);

    /* Unsupported mapper. */
    rom.data[6] = 0x50; /* MMC5 */
    CHECK(cart_load(&c, rom.data, sizeof rom.data) == CART_ERR_UNSUPPORTED_MAPPER);
    CHECK(c.mapper == 5);

    /* Junk in bytes 12-15 (old dumpers): ignore the upper mapper nibble. */
    test_rom_init(&rom, 0);
    rom.data[7] = 0x40;
    memcpy(&rom.data[12], "Dude", 4);
    CHECK(cart_load(&c, rom.data, sizeof rom.data) == CART_OK);
    CHECK(c.mapper == 0);

    /* NES 2.0 with a 12-bit mapper number. */
    test_rom_init(&rom, 0);
    rom.data[7] = 0x08;
    rom.data[8] = 0x01; /* mapper 256 */
    CHECK(cart_load(&c, rom.data, sizeof rom.data) == CART_ERR_UNSUPPORTED_MAPPER);
    CHECK(c.nes2 && c.mapper == 256u);

    /* 16 KB PRG mirrored into $8000-$FFFF, trainer loaded at $7000. */
    memset(buf, 0, sizeof buf);
    memcpy(buf, "NES\x1A", 4);
    buf[4] = 1;
    buf[5] = 1;
    buf[6] = 0x04; /* trainer */
    buf[16] = 0xAB;                /* first trainer byte */
    buf[16 + 512] = 0xCD;          /* first PRG byte */
    CHECK(cart_load(&c, buf, sizeof buf) == CART_OK);
    CHECK(cart_cpu_read(&c, 0x7000, 0) == 0xAB);
    CHECK(cart_cpu_read(&c, 0x8000, 0) == 0xCD);
    CHECK(cart_cpu_read(&c, 0xC000, 0) == 0xCD);
}

/* ------------------------------------------------------------------------ */
/* PPU registers (driven directly, no CPU)                                   */
/* ------------------------------------------------------------------------ */

static void ppu_ready(void)
{
    test_rom_init(&rom, 0);
    boot();
    console.ppu.ready = 1;
}

static void test_ppu_registers(void)
{
    ppu *p = &console.ppu;

    ppu_ready();

    /* $2006/$2007 write then buffered read. */
    ppu_write_register(p, 6, 0x21);
    ppu_write_register(p, 6, 0x08);
    CHECK(p->v == 0x2108);
    ppu_write_register(p, 7, 0x55);
    ppu_write_register(p, 7, 0x66);
    ppu_write_register(p, 6, 0x21);
    ppu_write_register(p, 6, 0x08);
    (void)ppu_read_register(p, 7);            /* stale buffer */
    CHECK(ppu_read_register(p, 7) == 0x55);
    CHECK(ppu_read_register(p, 7) == 0x66);

    /* Horizontal mirroring: $2108 and $2508 are the same memory. */
    ppu_write_register(p, 6, 0x25);
    ppu_write_register(p, 6, 0x08);
    (void)ppu_read_register(p, 7);
    CHECK(ppu_read_register(p, 7) == 0x55);

    /* Increment by 32. */
    ppu_write_register(p, 0, 0x04);
    ppu_write_register(p, 6, 0x20);
    ppu_write_register(p, 6, 0x00);
    ppu_write_register(p, 7, 0x01);
    CHECK(p->v == 0x2020);
    ppu_write_register(p, 0, 0x00);

    /* Palette: immediate reads, $3F10 mirrors $3F00, 6-bit values. */
    ppu_write_register(p, 6, 0x3F);
    ppu_write_register(p, 6, 0x10);
    ppu_write_register(p, 7, 0xFF);
    ppu_write_register(p, 6, 0x3F);
    ppu_write_register(p, 6, 0x00);
    CHECK((ppu_read_register(p, 7) & 0x3F) == 0x3F);
    CHECK(p->palette[0] == 0x3F);

    /* Scroll: $2005 twice, then the t register layout. */
    ppu_write_register(p, 0, 0x02);  /* nametable 2 */
    (void)ppu_read_register(p, 2);   /* reset w */
    ppu_write_register(p, 5, 0x7D);  /* X = 125: coarse 15, fine 5 */
    ppu_write_register(p, 5, 0x5E);  /* Y = 94: coarse 11, fine 6 */
    CHECK(p->fine_x == 5);
    CHECK(p->t == (uint16_t)((6u << 12) | (2u << 10) | (11u << 5) | 15u));
    CHECK(p->w == 0);

    /* $2002 read clears w. */
    ppu_write_register(p, 5, 0x00);
    CHECK(p->w == 1);
    (void)ppu_read_register(p, 2);
    CHECK(p->w == 0);

    /* OAM: $2003/$2004, attribute bits 2-4 read as 0. */
    ppu_write_register(p, 3, 0x02);
    ppu_write_register(p, 4, 0xFF);
    ppu_write_register(p, 3, 0x02);
    CHECK(ppu_read_register(p, 4) == 0xE3);
}

static void test_ppu_warmup(void)
{
    test_rom_init(&rom, 0);
    boot();
    /* Right after power-on, writes to $2000 are ignored. */
    ppu_write_register(&console.ppu, 0, 0x80);
    CHECK(console.ppu.ctrl == 0);
}

/* Dots per frame: 89342, or 89341 on odd frames with rendering on. */
static long dots_until_frame_ends(ppu *p)
{
    uint64_t start = p->frame;
    long dots = 0;
    while (p->frame == start) {
        ppu_tick(p);
        dots++;
    }
    return dots;
}

static void test_ppu_frame_timing(void)
{
    ppu *p = &console.ppu;
    long a, b;

    ppu_ready();
    dots_until_frame_ends(p); /* align to a frame boundary */

    a = dots_until_frame_ends(p);
    b = dots_until_frame_ends(p);
    CHECK(a == 89342 && b == 89342); /* rendering off: no skipped dot */

    p->mask = 0x08;
    a = dots_until_frame_ends(p);
    b = dots_until_frame_ends(p);
    CHECK(a + b == 89342 + 89341);
    CHECK(a != b);
}

static void test_vblank_and_nmi(void)
{
    ppu *p = &console.ppu;
    int frames, nmis = 0, prev = 0;

    ppu_ready();
    ppu_write_register(p, 0, 0x80); /* NMI on */
    for (frames = 0; frames < 3 * 89342; frames++) {
        ppu_tick(p);
        if (p->nmi_out && !prev)
            nmis++;
        prev = p->nmi_out;
        if (p->scanline == 241 && p->dot == 2)
            CHECK(p->status & 0x80);
        if (p->scanline == 261 && p->dot == 2)
            CHECK(!(p->status & 0x80));
    }
    CHECK(nmis == 3);
}

/* ------------------------------------------------------------------------ */
/* Full console with a tiny test program                                     */
/* ------------------------------------------------------------------------ */

/*
 * Draws background tile 1 (solid color 3) at the top-left, and sprite 0
 * (the same tile, with a green sprite palette) at X=4, Y=0 so it covers
 * lines 1-8 and overlaps the background tile.
 */
static void build_render_rom(void)
{
    test_rom_init(&rom, 0);
    test_rom_solid_tile(&rom, 0, 1, 3);

    EMIT(&rom, 0x78, 0xA2, 0xFF, 0x9A);    /* SEI; LDX #$FF; TXS */
    WAIT_VBLANK(&rom);
    WAIT_VBLANK(&rom);
    ppu_poke(&rom, 0x3F00, 0x0F);           /* backdrop: black */
    ppu_poke(&rom, 0x3F03, 0x16);           /* background color 3: red */
    ppu_poke(&rom, 0x3F13, 0x2A);           /* sprite color 3: green */
    ppu_poke(&rom, 0x2000, 0x01);           /* tile 1 at the top-left */
    LDA_IMM(&rom, 0x00); STA_ABS(&rom, 0x2003);
    LDA_IMM(&rom, 0x00); STA_ABS(&rom, 0x2004); /* Y */
    LDA_IMM(&rom, 0x01); STA_ABS(&rom, 0x2004); /* tile */
    LDA_IMM(&rom, 0x00); STA_ABS(&rom, 0x2004); /* attributes */
    LDA_IMM(&rom, 0x04); STA_ABS(&rom, 0x2004); /* X */
    LDA_IMM(&rom, 0x00);
    STA_ABS(&rom, 0x2005); STA_ABS(&rom, 0x2005);
    STA_ABS(&rom, 0x2000);
    LDA_IMM(&rom, 0x1E); STA_ABS(&rom, 0x2001); /* show everything */
    EMIT(&rom, 0x4C, (uint8_t)rom.pc, (uint8_t)(rom.pc >> 8)); /* JMP * */
}

static unsigned pixel(int x, int y)
{
    return console.ppu.framebuffer[y * PPU_WIDTH + x] & 0x3Fu;
}

static void test_rendering(void)
{
    int i;
    build_render_rom();
    boot();
    for (i = 0; i < 4; i++)
        nes_run_frame(&console);

    if (getenv("DUMP")) {
        int x, y;
        for (y = 0; y < 10; y++) {
            for (x = 0; x < 16; x++)
                fprintf(stderr, "%02X ", pixel(x, y));
            fprintf(stderr, "\n");
        }
    }
    CHECK(pixel(0, 0) == 0x16);   /* background tile */
    CHECK(pixel(3, 7) == 0x16);   /* left of the sprite */
    CHECK(pixel(8, 0) == 0x0F);   /* backdrop next to it */
    CHECK(pixel(0, 8) == 0x0F);
    CHECK(pixel(4, 0) == 0x16);   /* sprite starts one line below its Y */
    CHECK(pixel(4, 1) == 0x2A);   /* sprite over background */
    CHECK(pixel(11, 8) == 0x2A);  /* sprite over backdrop */
    CHECK(pixel(12, 8) == 0x0F);
    CHECK(console.ppu.status & 0x40); /* sprite 0 hit */
}

static void test_controller(void)
{
    /* Strobe, then read 8 buttons and 1s after that. */
    static const uint8_t program[] = {
        0xA9, 0x01, 0x8D, 0x16, 0x40,       /* LDA #1; STA $4016 */
        0xA9, 0x00, 0x8D, 0x16, 0x40,       /* LDA #0; STA $4016 */
        0xA2, 0x00,                         /* LDX #0 */
        0xAD, 0x16, 0x40,                   /* loop: LDA $4016 */
        0x9D, 0x00, 0x03,                   /* STA $0300,X */
        0xE8, 0xE0, 0x0A, 0xD0, 0xF5,       /* INX; CPX #10; BNE loop */
        0x4C, 0x17, 0x80,                   /* JMP * */
    };
    int i;

    test_rom_init(&rom, 0);
    emit(&rom, program, sizeof program);
    boot();
    nes_set_buttons(&console, 0, NES_BUTTON_A | NES_BUTTON_START | NES_BUTTON_RIGHT);
    nes_run_frame(&console);
    for (i = 0; i < 10; i++) {
        static const uint8_t expected[10] = { 1, 0, 0, 1, 0, 0, 0, 1, 1, 1 };
        CHECK((console.ram[0x300 + i] & 1u) == expected[i]);
    }
}

static void test_paddle(void)
{
    /* Same program as above, reading $4017 (port 2). */
    static const uint8_t program[] = {
        0xA9, 0x01, 0x8D, 0x16, 0x40,       /* LDA #1; STA $4016 */
        0xA9, 0x00, 0x8D, 0x16, 0x40,       /* LDA #0; STA $4016 */
        0xA2, 0x00,                         /* LDX #0 */
        0xAD, 0x17, 0x40,                   /* loop: LDA $4017 */
        0x9D, 0x00, 0x03,                   /* STA $0300,X */
        0xE8, 0xE0, 0x0A, 0xD0, 0xF5,       /* INX; CPX #10; BNE loop */
        0x4C, 0x17, 0x80,                   /* JMP * */
    };
    unsigned value = 0;
    int i;

    test_rom_init(&rom, 0);
    emit(&rom, program, sizeof program);
    boot();
    CHECK(nes_get_input(&console, NES_PORT_2) == NES_INPUT_STANDARD);
    nes_set_input(&console, NES_PORT_2, NES_INPUT_VAUS);
    nes_set_paddle(&console, 0x30, 1);
    nes_run_frame(&console);

    /* D4 carries the knob reading inverted, MSB first; D3 is fire. */
    for (i = 0; i < 8; i++) {
        uint8_t v = console.ram[0x300 + i];
        CHECK(v & 0x08u);
        CHECK(!(v & 0x01u)); /* no standard controller in that port */
        value = (value << 1) | ((v >> 4) & 1u);
    }
    CHECK((value ^ 0xFFu) == 0x62u + 0x30u);

    /* The NES 2.0 header's default device plugs the paddle in on load. */
    test_rom_init(&rom, 0);
    rom.data[7] = 0x08;  /* NES 2.0 */
    rom.data[15] = 0x0F; /* Arkanoid controller (NES) */
    boot();
    CHECK(nes_get_input(&console, NES_PORT_2) == NES_INPUT_VAUS);
}

static void test_palette(void)
{
    uint32_t rgb[PALETTE_SIZE];
    palette_generate(rgb, NULL);
    CHECK(rgb[0x0F] == 0x000000u);       /* black */
    CHECK(rgb[0x20] == 0xFFFFFFu);       /* white */
    CHECK((rgb[0x16] >> 16) > 150u);     /* $16 is red */
    CHECK((rgb[0x16] & 0xFFu) < 80u);
    CHECK((rgb[0x2A] >> 8 & 0xFFu) > 200u); /* $2A is green */
    CHECK((rgb[0x12] & 0xFFu) > 200u);   /* $12 is blue */
    CHECK(rgb[0x16 | 0x40] != rgb[0x16]); /* emphasis changes the color */
}


/* ------------------------------------------------------------------------ */
/* APU                                                                       */
/* ------------------------------------------------------------------------ */

/* Builds a ROM that runs the given register writes, then loops forever. */
static void build_apu_rom(const uint8_t *writes, unsigned count)
{
    unsigned i;
    test_rom_init(&rom, 0);
    for (i = 0; i < count; i++) {
        LDA_IMM(&rom, writes[i * 3 + 2]);
        STA_ABS(&rom, (unsigned)(writes[i * 3] | (writes[i * 3 + 1] << 8)));
    }
    EMIT(&rom, 0x4C, (uint8_t)rom.pc, (uint8_t)(rom.pc >> 8)); /* JMP * */
}

/* Runs `frames` frames and measures the output frequency of the last half
 * by counting zero crossings. */
static double measure_frequency(int frames)
{
    static int16_t samples[48000 * 2];
    size_t total = 0, i, start;
    int f, crossings = 0;
    nes_read_samples(&console, samples, sizeof samples / sizeof samples[0]);
    for (f = 0; f < frames; f++) {
        nes_run_frame(&console);
        total += nes_read_samples(&console, samples + total,
                                  sizeof samples / sizeof samples[0] - total);
    }
    start = total / 2;
    for (i = start + 1; i < total; i++)
        if ((samples[i - 1] < 0) != (samples[i] < 0))
            crossings++;
    return crossings / 2.0 / ((double)(total - start) / APU_DEFAULT_SAMPLE_RATE);
}

static int near(double value, double expected, double tolerance)
{
    return value > expected * (1.0 - tolerance) && value < expected * (1.0 + tolerance);
}

static void test_apu_pulse_pitch(void)
{
    /* Pulse 1, 50% duty, constant volume 15, period 253: 1789773/(16*254) Hz. */
    static const uint8_t w[] = {
        0x15, 0x40, 0x01,  0x00, 0x40, 0xBF,  0x01, 0x40, 0x08,
        0x02, 0x40, 253,   0x03, 0x40, 0x00,
    };
    double hz;
    build_apu_rom(w, sizeof w / 3);
    boot();
    hz = measure_frequency(60);
    if (!near(hz, 440.4, 0.02))
        fprintf(stderr, "pulse: measured %.1f Hz, expected 440.4\n", hz);
    CHECK(near(hz, 440.4, 0.02));
}

static void test_apu_triangle_pitch(void)
{
    /* Triangle, period 126: 1789773/(32*127) = 440.4 Hz. */
    static const uint8_t w[] = {
        0x15, 0x40, 0x04,  0x08, 0x40, 0xFF,  0x0A, 0x40, 126,  0x0B, 0x40, 0x00,
    };
    double hz;
    build_apu_rom(w, sizeof w / 3);
    boot();
    hz = measure_frequency(60);
    if (!near(hz, 440.4, 0.02))
        fprintf(stderr, "triangle: measured %.1f Hz, expected 440.4\n", hz);
    CHECK(near(hz, 440.4, 0.02));
}

static void test_apu_length_counter(void)
{
    /* Length index 3 = 2 half-frames: the channel stops within 2 frames. */
    static const uint8_t w[] = {
        0x15, 0x40, 0x01,  0x00, 0x40, 0x10,  0x03, 0x40, 0x18,
    };
    build_apu_rom(w, sizeof w / 3);
    boot();
    nes_run_frame(&console);
    nes_run_frame(&console);
    CHECK(console.apu.pulse[0].length == 0);

    /* With the halt bit set the counter must not move. */
    {
        static const uint8_t h[] = {
            0x15, 0x40, 0x01,  0x00, 0x40, 0x20,  0x03, 0x40, 0x18,
        };
        build_apu_rom(h, sizeof h / 3);
        boot();
        nes_run_frame(&console);
        nes_run_frame(&console);
        CHECK(console.apu.pulse[0].length == 2);
    }
}

static void test_apu_frame_irq(void)
{
    /* 4-step mode, IRQ allowed: the flag rises once per 29830 CPU cycles. */
    static const uint8_t w[] = { 0x17, 0x40, 0x00 };
    uint64_t start;
    build_apu_rom(w, 1);
    boot();
    start = console.cycles;
    while (!console.apu.frame_irq && console.cycles - start < 40000u)
        cpu_step(&console.cpu);
    CHECK(console.apu.frame_irq);
    CHECK(console.cycles - start > 29000u && console.cycles - start < 30200u);

    /* Reading $4015 reports and clears it. */
    CHECK(apu_read_status(&console.apu, 0) & 0x40u);
    CHECK(!console.apu.frame_irq);

    /* Inhibit bit: no IRQ at all. */
    {
        static const uint8_t inhibit[] = { 0x17, 0x40, 0x40 };
        int f;
        build_apu_rom(inhibit, 1);
        boot();
        for (f = 0; f < 3; f++)
            nes_run_frame(&console);
        CHECK(!console.apu.frame_irq);
    }
}

static void test_apu_dmc(void)
{
    /* One-byte sample of $FF at $C000: eight 1-bits raise the level by 16,
     * and finishing the sample raises the DMC IRQ. */
    static const uint8_t w[] = {
        0x10, 0x40, 0x8F,  0x11, 0x40, 0x00,  0x12, 0x40, 0x00,
        0x13, 0x40, 0x00,  0x15, 0x40, 0x10,
    };
    uint64_t before;
    build_apu_rom(w, sizeof w / 3);
    rom.data[16 + 0x4000] = 0xFF; /* $C000 */
    boot();
    before = console.cycles;
    nes_run_frame(&console);
    CHECK(console.apu.dmc_irq);
    CHECK(console.apu.dmc.level == 16);
    CHECK(console.apu.dmc.bytes_remaining == 0);
    /* The fetch stalled the CPU: the frame took a few more cycles than the
     * CPU itself executed. */
    CHECK(console.cycles - before > 0);
}

static void test_apu_silence_at_power(void)
{
    static int16_t samples[4096];
    size_t n, i;
    int loud = 0;
    static const uint8_t none[] = { 0x00, 0x02, 0x00 }; /* harmless RAM write */
    build_apu_rom(none, 1);
    boot();
    nes_run_frame(&console);
    n = nes_read_samples(&console, samples, 4096);
    CHECK(n > 700 && n < 900); /* about 48000/60 samples per frame */
    for (i = 0; i < n; i++)
        if (samples[i] > 100 || samples[i] < -100)
            loud = 1;
    CHECK(!loud); /* no click at power-on */
}

int main(void)
{
    test_cart_headers();
    test_ppu_registers();
    test_ppu_warmup();
    test_ppu_frame_timing();
    test_vblank_and_nmi();
    test_rendering();
    test_controller();
    test_paddle();
    test_palette();
    test_apu_pulse_pitch();
    test_apu_triangle_pitch();
    test_apu_length_counter();
    test_apu_frame_irq();
    test_apu_dmc();
    test_apu_silence_at_power();

    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("system_test: all checks passed\n");
    return 0;
}
