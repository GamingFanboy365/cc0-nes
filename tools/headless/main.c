/*
 * Zerocart - headless runner: plays a ROM with scripted input, no window.
 *
 *   zerocart-headless ROM [options]
 *     --frames N            frames to run (default 60)
 *     --press BTNS@F[-G]    hold buttons from frame F to G (default F..F+5);
 *                           BTNS uses a b s(elect) t(start) u d l r,
 *                           e.g. --press t@120 --press r@200-400
 *     --png FILE            write the last frame as a PNG
 *     --png-every N PREFIX  also write PREFIX-<frame>.png every N frames
 *     --hash                print a hash of the last frame (for tests)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#include "nes.h"
#include "palette.h"
#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PRESSES 64

typedef struct {
    uint8_t buttons;
    long first, last;
} press;

static nes console;
static uint32_t rgb_palette[PALETTE_SIZE];
static uint32_t rgb_frame[PPU_WIDTH * PPU_HEIGHT];

static int parse_press(const char *arg, press *p)
{
    const char *at = strchr(arg, '@');
    const char *c;
    char *end;
    if (!at)
        return 0;
    p->buttons = 0;
    for (c = arg; c < at; c++) {
        switch (*c) {
        case 'a': p->buttons |= NES_BUTTON_A; break;
        case 'b': p->buttons |= NES_BUTTON_B; break;
        case 's': p->buttons |= NES_BUTTON_SELECT; break;
        case 't': p->buttons |= NES_BUTTON_START; break;
        case 'u': p->buttons |= NES_BUTTON_UP; break;
        case 'd': p->buttons |= NES_BUTTON_DOWN; break;
        case 'l': p->buttons |= NES_BUTTON_LEFT; break;
        case 'r': p->buttons |= NES_BUTTON_RIGHT; break;
        default: return 0;
        }
    }
    p->first = strtol(at + 1, &end, 10);
    p->last = (*end == '-') ? strtol(end + 1, &end, 10) : p->first + 5;
    return *end == '\0';
}

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    unsigned char *data = NULL;
    long len;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0) {
        data = (unsigned char *)malloc((size_t)len);
        if (data && fread(data, 1, (size_t)len, f) != (size_t)len) {
            free(data);
            data = NULL;
        }
        *size = (size_t)len;
    }
    fclose(f);
    return data;
}

static int save_png(const char *path)
{
    unsigned i;
    for (i = 0; i < PPU_WIDTH * PPU_HEIGHT; i++)
        rgb_frame[i] = rgb_palette[console.ppu.framebuffer[i] & 0x1FFu];
    if (png_write_rgb(path, rgb_frame, PPU_WIDTH, PPU_HEIGHT) != 0) {
        fprintf(stderr, "cannot write %s\n", path);
        return 0;
    }
    return 1;
}

/* FNV-1a over the 9-bit framebuffer values. */
static unsigned long long frame_hash(void)
{
    unsigned long long h = 1469598103934665603ull;
    unsigned i;
    for (i = 0; i < PPU_WIDTH * PPU_HEIGHT; i++) {
        h ^= console.ppu.framebuffer[i] & 0xFFu;
        h *= 1099511628211ull;
        h ^= console.ppu.framebuffer[i] >> 8;
        h *= 1099511628211ull;
    }
    return h;
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s ROM [--frames N] [--press BTNS@F[-G]]... [--png FILE]\n"
            "       [--png-every N PREFIX] [--hash]\n", prog);
}

int main(int argc, char **argv)
{
    press presses[MAX_PRESSES];
    int npresses = 0, want_hash = 0, i;
    long frames = 60, png_every = 0, frame;
    const char *png_path = NULL, *png_prefix = NULL, *rom_path = NULL;
    unsigned char *rom;
    size_t rom_size = 0;
    cart_result r;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--press") == 0 && i + 1 < argc) {
            if (npresses == MAX_PRESSES || !parse_press(argv[++i], &presses[npresses])) {
                fprintf(stderr, "bad --press: %s\n", argv[i]);
                return 2;
            }
            npresses++;
        } else if (strcmp(argv[i], "--png") == 0 && i + 1 < argc) {
            png_path = argv[++i];
        } else if (strcmp(argv[i], "--png-every") == 0 && i + 2 < argc) {
            png_every = strtol(argv[++i], NULL, 10);
            png_prefix = argv[++i];
        } else if (strcmp(argv[i], "--hash") == 0) {
            want_hash = 1;
        } else if (argv[i][0] != '-' && !rom_path) {
            rom_path = argv[i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    if (!rom_path) {
        usage(argv[0]);
        return 2;
    }

    rom = read_file(rom_path, &rom_size);
    if (!rom) {
        fprintf(stderr, "cannot read %s\n", rom_path);
        return 1;
    }

    palette_generate(rgb_palette, NULL);
    nes_init(&console);
    r = nes_load_rom(&console, rom, rom_size);
    if (r != CART_OK) {
        fprintf(stderr, "%s: %s (mapper %u)\n", rom_path, cart_result_string(r),
                console.cart.mapper);
        free(rom);
        return 1;
    }
    nes_power(&console);

    for (frame = 0; frame < frames; frame++) {
        uint8_t buttons = 0;
        int k;
        for (k = 0; k < npresses; k++)
            if (frame >= presses[k].first && frame <= presses[k].last)
                buttons |= presses[k].buttons;
        nes_set_buttons(&console, 0, buttons);
        nes_run_frame(&console);

        if (png_every > 0 && (frame + 1) % png_every == 0) {
            char name[1024];
            snprintf(name, sizeof name, "%s-%05ld.png", png_prefix, frame + 1);
            if (!save_png(name))
                break;
        }
        if (console.cpu.jammed) {
            fprintf(stderr, "CPU jammed at frame %ld, PC=$%04X\n", frame, console.cpu.pc);
            break;
        }
    }

    if (png_path && !save_png(png_path)) {
        free(rom);
        return 1;
    }
    if (want_hash)
        printf("%016llx\n", frame_hash());
    printf("ran %ld frames, %llu CPU cycles\n", frame,
           (unsigned long long)console.cycles);
    free(rom);
    return console.cpu.jammed ? 1 : 0;
}
