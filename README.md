# cc0-nes

A from-scratch emulator for the NES, written in portable C99 and dedicated to
the **public domain** under [CC0 1.0](LICENSE).

> **Not affiliated with Nintendo.** "NES" is used only to describe the
> hardware being emulated. CC0 covers this project's code, not anyone's
> trademarks. See [TRADEMARKS.md](TRADEMARKS.md).

## Status

| Component | State |
|---|---|
| CPU (2A03) | Done: all 256 opcodes, cycle-exact bus accesses, NMI/IRQ timing. Passes `nestest`. |
| PPU (2C02) | Done: dot-by-dot rendering, sprites, sprite 0 hit, scrolling, NMI timing, OAM DMA |
| Palette | Generated from our own NTSC signal model, with hue/saturation settings |
| Controllers | Standard controller on both ports |
| APU (sound) | Not started |
| Cartridges | iNES and NES 2.0 files; mapper 0 (NROM) |
| Front-ends | Headless runner (PNG screenshots, scripted input). Desktop app not started |

## Building

You need a C99 compiler and CMake 3.10 or newer. No other dependencies.

```bash
cmake -S . -B build
```

```bash
cmake --build build
```

```bash
ctest --test-dir build --output-on-failure
```

The core uses only standard C, so you can also build it without CMake:

```bash
cc -std=c99 -Isrc/core src/core/*.c tests/cpu_test.c -o cpu_test
```

### Running a game without a window

`cc0nes-headless` runs a ROM with scripted button presses and saves PNG
screenshots. It's for testing, not playing:

```bash
./build/cc0nes-headless game.nes --frames 600 --press t@100 --press r@200-600 --png out.png
```

Buttons are `a b s(elect) t(start) u d l r`; `--press r@200-600` holds Right
from frame 200 to 600. Run it without arguments for all options.

### Running nestest

`nestest` is a widely used third-party CPU test ROM. It isn't CC0, so it is
**not** included here. Put `nestest.nes` and `nestest.log` in a folder and
point the build at it:

```bash
cmake -S . -B build -DCC0NES_NESTEST_DIR=/path/to/folder
```

Without it, the `nestest` test shows as skipped.

## Layout

```
src/core/        emulator core: pure C99, no dependencies, no platform code
tools/headless/  command-line runner with PNG screenshots
tests/           unit tests (self-contained) and runners for external test ROMs
```

Front-ends for specific platforms (desktop, web, consoles) will live
separately and depend on the core, never the other way round.

## License

Everything in this repository is dedicated to the public domain under
[CC0 1.0 Universal](LICENSE). You may use it for any purpose without
asking or giving credit. Contributions are accepted only under the same terms.
See [CLAUDE.md](CLAUDE.md) for the rules that keep the dedication valid,
and [ROADMAP.md](ROADMAP.md) for what comes next.
