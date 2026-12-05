/*
 * Zerocart - headless runner: plays a ROM with scripted input, no window.
 *
 *   zerocart-headless ROM [options]
 *     --frames N            frames to run (default 60)
 *     --press BTNS@F[-G]    hold buttons from frame F to G (default F..F+5);
 *                           BTNS uses a b s(elect) t(start) u d l r,
 *                           e.g. --press t@120 --press r@200-400
 *     --paddle POS[f]@F[-G] Arkanoid paddle at POS (0-160) from frame F to G,
 *                           with fire held if "f" follows; e.g. --paddle 0@1-99
 *     --png FILE            write the last frame as a PNG
 *     --png-every N PREFIX  also write PREFIX-<frame>.png every N frames
 *     --hash                print a hash of the last frame (for tests)
 *     --wav FILE            write all audio as a 48 kHz mono WAV file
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
    int paddle;           /* a --paddle entry rather than --press */
    unsigned position;
    int fire;
} press;

static nes console;
static uint32_t rgb_palette[PALETTE_SIZE];
static uint32_t rgb_frame[PPU_WIDTH * PPU_HEIGHT];

static int parse_frames(const char *at, press *p);

/* POS[f]@F[-G] */
static int parse_paddle(const char *arg, press *p)
{
    char *end;
    const char *at = strchr(arg, '@');
    if (!at)
        return 0;
    p->buttons = 0;
    p->paddle = 1;
    p->position = (unsigned)strtoul(arg, &end, 10);
    p->fire = (*end == 'f');
    if (p->fire)
        end++;
    if (end != at || end == arg)
        return 0;
    return parse_frames(at, p);
}

static int parse_press(const char *arg, press *p)
{
    const char *at = strchr(arg, '@');
    const char *c;
    if (!at)
        return 0;
    p->buttons = 0;
    p->paddle = 0;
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
    return parse_frames(at, p);
}

/* "@F[-G]" */
static int parse_frames(const char *at, press *p)
{
    char *end;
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
/* Minimal WAV writer: 16-bit mono PCM. The header is patched at the end. */
static void put_le(unsigned char *p, unsigned long v, int bytes)
{
    int i;
    for (i = 0; i < bytes; i++)
        p[i] = (unsigned char)(v >> (8 * i));
}

static void wav_header(FILE *f, unsigned long samples, unsigned rate)
{
    unsigned char h[44];
    unsigned long data_bytes = samples * 2u;
    memcpy(h, "RIFF", 4);
    put_le(h + 4, 36u + data_bytes, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    put_le(h + 16, 16, 4);       /* fmt chunk size */
    put_le(h + 20, 1, 2);        /* PCM */
    put_le(h + 22, 1, 2);        /* mono */
    put_le(h + 24, rate, 4);
    put_le(h + 28, rate * 2u, 4);
    put_le(h + 32, 2, 2);        /* block align */
    put_le(h + 34, 16, 2);       /* bits per sample */
    memcpy(h + 36, "data", 4);
    put_le(h + 40, data_bytes, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, sizeof h, f);
}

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
            "usage: %s ROM [--frames N] [--press BTNS@F[-G]]...\n"
            "       [--paddle POS[f]@F[-G]]... [--png FILE]\n"
            "       [--png-every N PREFIX] [--hash] [--wav FILE]\n", prog);
}

int main(int argc, char **argv)
{
    press presses[MAX_PRESSES];
    int npresses = 0, want_hash = 0, i;
    long frames = 60, png_every = 0, frame;
    const char *png_path = NULL, *png_prefix = NULL, *rom_path = NULL, *wav_path = NULL;
    FILE *wav = NULL;
    unsigned long wav_samples = 0;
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
        } else if (strcmp(argv[i], "--paddle") == 0 && i + 1 < argc) {
            if (npresses == MAX_PRESSES || !parse_paddle(argv[++i], &presses[npresses])) {
                fprintf(stderr, "bad --paddle: %s\n", argv[i]);
                return 2;
            }
            npresses++;
        } else if (strcmp(argv[i], "--png") == 0 && i + 1 < argc) {
            png_path = argv[++i];
        } else if (strcmp(argv[i], "--png-every") == 0 && i + 2 < argc) {
            png_every = strtol(argv[++i], NULL, 10);
            png_prefix = argv[++i];
        } else if (strcmp(argv[i], "--wav") == 0 && i + 1 < argc) {
            wav_path = argv[++i];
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

    if (wav_path) {
        wav = fopen(wav_path, "wb");
        if (!wav) {
            fprintf(stderr, "cannot write %s\n", wav_path);
            free(rom);
            return 1;
        }
        wav_header(wav, 0, APU_DEFAULT_SAMPLE_RATE);
    }

    for (frame = 0; frame < frames; frame++) {
        uint8_t buttons = 0;
        int k;
        for (k = 0; k < npresses; k++) {
            if (frame < presses[k].first || frame > presses[k].last)
                continue;
            if (presses[k].paddle)
                nes_set_paddle(&console, presses[k].position, presses[k].fire);
            else
                buttons |= presses[k].buttons;
        }
        nes_set_buttons(&console, 0, buttons);
        nes_run_frame(&console);

        {
            int16_t samples[2048];
            size_t got;
            while ((got = nes_read_samples(&console, samples, 2048)) > 0) {
                if (wav) {
                    unsigned char bytes[4096];
                    size_t s;
                    for (s = 0; s < got; s++)
                        put_le(bytes + 2 * s, (unsigned long)(uint16_t)samples[s], 2);
                    fwrite(bytes, 2, got, wav);
                    wav_samples += got;
                }
            }
        }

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

    if (wav) {
        wav_header(wav, wav_samples, APU_DEFAULT_SAMPLE_RATE);
        fclose(wav);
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
