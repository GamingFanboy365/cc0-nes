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
| PPU | Not started |
| APU | Not started |
| Cartridges / mappers | Not started |
| Front-end | Not started |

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
src/core/     emulator core: pure C99, no dependencies, no platform code
tests/        unit tests (self-contained) and runners for external test ROMs
```

Front-ends for specific platforms (desktop, web, consoles) will live
separately and depend on the core, never the other way round.

## License

Everything in this repository is dedicated to the public domain under
[CC0 1.0 Universal](LICENSE). You may use it for any purpose without
asking or giving credit. Contributions are accepted only under the same terms.
See [CLAUDE.md](CLAUDE.md) for the rules that keep the dedication valid,
and [ROADMAP.md](ROADMAP.md) for what comes next.
