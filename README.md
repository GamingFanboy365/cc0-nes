# Zerocart

Zerocart is a from-scratch emulator for the NES, written in portable C99 and
dedicated to the **public domain** under [CC0 1.0](LICENSE). The project
identifier, **cc0-nes**, says it up front: a public-domain NES emulator. It aims to run on
as many devices as possible, with Linux as a first-class platform.

> **Not affiliated with Nintendo.** "NES" is used only to describe the
> hardware being emulated. CC0 covers this project's code, not anyone's
> trademarks. See [TRADEMARKS.md](TRADEMARKS.md).

## Status

| Component | State |
|---|---|
| CPU (2A03) | Done: all 256 opcodes, cycle-exact bus accesses, NMI/IRQ timing. Passes `nestest`. |
| PPU (2C02) | Done: dot-by-dot rendering, sprites, sprite 0 hit, scrolling, NMI timing, OAM DMA |
| Palette | Generated from the 2C02's measured video signal (including its hue skew per brightness row) decoded like a standard NTSC TV; adjustable hue/saturation |
| Controllers | Standard controller on both ports; Arkanoid paddle (NES and Famicom versions) |
| APU (sound) | Done: both pulse channels, triangle, noise, DMC samples (with CPU stalls), frame counter and IRQs, non-linear mixer, the console's output filters |
| Cartridges | iNES and NES 2.0 files; mappers 0 (NROM), 1 (MMC1), 2 (UxROM), 3 (CNROM), 4 (MMC3, with its scanline IRQ) and 7 (AxROM) |
| Front-ends | Desktop app (SDL2: Linux, Windows, macOS) with its own menu, file browser, remappable controls and saved settings; headless runner (PNG screenshots, scripted input) |

## Building

You need a C99 compiler and CMake 3.10 or newer. The desktop app also needs
[SDL2](https://libsdl.org) (zlib license); without it, everything else still
builds.

On Debian/Ubuntu:

```bash
sudo apt install build-essential cmake libsdl2-dev
```

On Fedora: `sudo dnf install gcc cmake SDL2-devel`. On macOS: `brew install
cmake sdl2`. On Windows, or anywhere SDL2 isn't installed, add
`-DZEROCART_FETCH_SDL2=ON` to the first command below, and CMake downloads and
builds SDL2 for you.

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

### Playing

```bash
./build/zerocart game.nes
```

| Keyboard | Does |
|---|---|
| Arrow keys | D-pad |
| X / Z | A / B |
| Enter / Right Shift | Start / Select |
| Alt, F10 or Esc | Menu bar (Alt+letter opens one menu) |
| Ctrl+O / Ctrl+Q | Open ROM / Quit |
| P | Pause |
| F5 | Reset |
| Tab (hold) | Fast-forward |
| F12 | Screenshot |
| F11 or Alt+Enter | Fullscreen |

In a window, Zerocart has a classic menu bar (File, Emulation, Video,
Sound, Input, Help) with dropdowns, drawn with our own pixel font so it
looks the same on every system. Settings that need more room, like the
file browser and key remapping, open in dialog windows. In fullscreen, and
from a gamepad (Guide, or Back+Start) or a right click, the same screens
fill the picture instead, so you can do everything from the couch.

Keys, gamepad buttons and hotkeys can all be changed (Input menu).
Gamepads work automatically, with buttons matching the physical layout.
The menus open ROMs through their own file browser and keep a list of
recent games. They also have pause, reset and power-cycle, window size,
fullscreen, colours (which PPU revision, hue, saturation), volume and mute.
You can also drop a ROM file onto the window. The game pauses by itself
while a menu is open or the window is minimized, and carries on when you
come back.

Screenshots are always 256x240 PNGs of the game picture alone, whatever the
window size, without menus. Settings and screenshots are kept in your user data folder
(`~/.local/share/cc0-nes/Zerocart/` on Linux,
`%APPDATA%\cc0-nes\Zerocart\` on Windows,
`~/Library/Application Support/cc0-nes/Zerocart/` on macOS) in a readable
`settings.ini`. `--scale N`, `--fullscreen` and `--mute` change that run
only; `--vsync` syncs to the monitor.

Games made for the Arkanoid "Vaus" paddle plug it in automatically when the
ROM's NES 2.0 header asks for it. The mouse turns the knob and the left button
fires; without a mouse, left/right turn it and A/B fire.

### Running a game without a window

`zerocart-headless` runs a ROM with scripted button presses and saves PNG
screenshots. It's for testing, not playing:

```bash
./build/zerocart-headless game.nes --frames 600 --press t@100 --press r@200-600 --png out.png
```

Buttons are `a b s(elect) t(start) u d l r`; `--press r@200-600` holds Right
from frame 200 to 600. `--wav out.wav` saves the sound. Run it without
arguments for all options.

### Running nestest

`nestest` is a widely used third-party CPU test ROM. It isn't CC0, so it is
**not** included here. Put `nestest.nes` and `nestest.log` in a folder and
point the build at it:

```bash
cmake -S . -B build -DZEROCART_NESTEST_DIR=/path/to/folder
```

Without it, the `nestest` test shows as skipped.

## Layout

```
src/core/        emulator core: pure C99, no dependencies, no platform code
frontends/sdl2/  desktop app
tools/headless/  command-line runner with PNG screenshots
tests/           unit tests (self-contained) and runners for external test ROMs
docs/hardware/   how the NES works, explained in our own words (CC0)
```

Curious how the console itself works? [docs/hardware/](docs/hardware/README.md)
walks through the CPU, PPU, sound, controllers and cartridge mappers.

Each front-end lives in its own folder and depends on the core, never the
other way round. Ports to more devices are added the same way.

## License

Everything in this repository is dedicated to the public domain under
[CC0 1.0 Universal](LICENSE). You may use it for any purpose without
asking or giving credit. Contributions are accepted only under the same terms.
See [CLAUDE.md](CLAUDE.md) for the rules that keep the dedication valid,
[docs/REFERENCES.md](docs/REFERENCES.md) for the hardware documentation each
part is based on, and [ROADMAP.md](ROADMAP.md) for what comes next.
