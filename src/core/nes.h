/*
 * Zerocart - the whole console: public API of the emulator core
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * Usage:
 *
 *     static nes console;              // large (~200 KB): not on the stack
 *     nes_init(&console);
 *     if (nes_load_rom(&console, rom_bytes, rom_size) != CART_OK) ...
 *     nes_power(&console);
 *     for (;;) {
 *         nes_set_buttons(&console, 0, buttons_from_input());
 *         nes_run_frame(&console);
 *         draw(console.ppu.framebuffer);  // 9-bit colors, see palette.h
 *         n = nes_read_samples(&console, samples, max);  // mono, 16-bit
 *         play(samples, n);
 *     }
 *
 * The core never touches files, windows, audio devices or the heap; the
 * front-end supplies the ROM bytes and presents the output.
 */
#ifndef ZEROCART_NES_H
#define ZEROCART_NES_H

#include <stddef.h>
#include <stdint.h>

#include "apu.h"
#include "cart.h"
#include "cpu.h"
#include "ppu.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Standard controller buttons, in the order the console reads them. */
#define NES_BUTTON_A      0x01u
#define NES_BUTTON_B      0x02u
#define NES_BUTTON_SELECT 0x04u
#define NES_BUTTON_START  0x08u
#define NES_BUTTON_UP     0x10u
#define NES_BUTTON_DOWN   0x20u
#define NES_BUTTON_LEFT   0x40u
#define NES_BUTTON_RIGHT  0x80u

/* What is plugged into each controller port. */
typedef enum nes_input {
    NES_INPUT_NONE,
    NES_INPUT_STANDARD,     /* standard controller (port 1 or 2) */
    NES_INPUT_VAUS,         /* Arkanoid "Vaus" paddle, NES version (port 2) */
    NES_INPUT_VAUS_FAMICOM  /* Famicom version (expansion port) */
} nes_input;

#define NES_PORT_1 0
#define NES_PORT_2 1
#define NES_PORT_EXPANSION 2

/* Paddle positions run from 0 (knob fully left) to NES_PADDLE_RANGE. */
#define NES_PADDLE_RANGE 160u

typedef struct nes {
    cpu cpu;
    ppu ppu;
    apu apu;
    cart cart;
    uint8_t ram[0x800];

    uint8_t open_bus;       /* last value seen on the CPU data bus */
    uint64_t cycles;        /* CPU cycles, including those stolen by DMA */

    /* Controllers. */
    uint8_t buttons[2];
    uint8_t shift[2];
    uint8_t strobe;
    nes_input input[3];     /* NES_PORT_1, NES_PORT_2, NES_PORT_EXPANSION */
    uint8_t paddle_value;   /* knob reading the game sees */
    uint8_t paddle_fire;
    uint8_t paddle_shift;   /* serial output, bits inverted */

    int in_dma; /* a DMA is running; don't start another inside it */

    int rom_loaded;
} nes;

void nes_init(nes *n);

/* The ROM bytes must stay alive while the console uses them. */
cart_result nes_load_rom(nes *n, const uint8_t *data, size_t size);

void nes_power(nes *n);
void nes_reset(nes *n);

/* Runs until the PPU has finished a picture (about 29781 CPU cycles). */
void nes_run_frame(nes *n);

/* `buttons` is a mask of NES_BUTTON_*. Port 0 is player 1. */
void nes_set_buttons(nes *n, int port, uint8_t buttons);

/* Chooses the device in a port. nes_load_rom picks the ROM's own default
 * (from the NES 2.0 header); front-ends can change it afterwards. */
void nes_set_input(nes *n, int port, nes_input device);
nes_input nes_get_input(const nes *n, int port);
/* Plugs in what the loaded game asks for (standard controllers otherwise). */
void nes_plug_default_inputs(nes *n);

/* Paddle knob position (0..NES_PADDLE_RANGE) and fire button. */
void nes_set_paddle(nes *n, unsigned position, int fire);

/*
 * Audio: mono signed 16-bit samples at the chosen rate (default 48000).
 * A frame produces about rate/60 samples; read them after each frame.
 * Front-ends may nudge the rate slightly to keep in sync with the device.
 */
void nes_set_sample_rate(nes *n, unsigned rate);
size_t nes_read_samples(nes *n, int16_t *out, size_t max);

#ifdef __cplusplus
}
#endif

#endif /* ZEROCART_NES_H */
