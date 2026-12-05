# References

Zerocart is written from **hardware documentation and test results**, never
from another emulator's source code (see `CLAUDE.md`). This file records, for
each part of the emulator, which public sources describe the hardware facts it
implements. It's here so anyone can check where the behaviour comes from.

Facts about how hardware behaves (timings, register layouts, the contents of
lookup tables) aren't copyrightable. We implement them in our own code and
describe them in our own words. Nothing here is copied text.

## General

- **NESdev Wiki** — <https://www.nesdev.org/wiki/> — the community reference,
  built largely from measurements of real consoles. Main source for all parts
  below.
- **Visual 6502 / Visual 2C02 / Visual 2A03** — <http://www.visual6502.org/> —
  transistor-level simulations of the real chips, the final word on exact
  timing questions.

## By component

| Component | Code | Hardware facts used | Sources |
|---|---|---|---|
| CPU | `src/core/cpu.c` | 6502 instruction set; cycle-by-cycle bus accesses including dummy reads/writes; interrupt polling on the second-to-last cycle; branch and NMI-hijack quirks; unofficial opcodes; no decimal mode on the 2A03 | MOS MCS6500 Hardware and Programming manuals; NESdev Wiki: *CPU*, *CPU interrupts*, *CPU unofficial opcodes*, *Status flags* |
| Cartridges | `src/core/cart.c` | iNES and NES 2.0 header layouts; nametable mirroring; NROM board | NESdev Wiki: *iNES*, *NES 2.0*, *Mirroring*, *NROM* |
| Mappers | `src/core/cart.c` | Register addresses and bank layouts of MMC1 (serial port, PRG/CHR modes, consecutive-write rule, SUROM), UxROM, CNROM, AxROM and MMC3 (bank select, PRG/CHR modes, A12-clocked scanline counter and its low-time filter); bus conflicts on discrete boards | NESdev Wiki: *MMC1*, *UxROM*, *CNROM*, *AxROM*, *MMC3*, *Bus conflict*, *NES 2.0 submappers* |
| PPU | `src/core/ppu.c` | Registers `$2000`–`$2007`; scroll register (v/t/x/w) behaviour; 341×262 dot frame; background fetch pipeline; sprite evaluation and its overflow bug; sprite 0 hit; vblank/NMI timing; odd-frame skipped dot; power-on warm-up | NESdev Wiki: *PPU registers*, *PPU scrolling*, *PPU rendering*, *PPU frame timing*, *PPU sprite evaluation*, *PPU power up state* |
| Palette | `src/core/palette.c` | The PPU's composite signal: measured output voltages per luma level, with and without emphasis; 12-phase square-wave hue generation and its alignment to the color burst; emphasis phases; the 2C02's differential phase per palette row (2C02G and 2C02E estimates); NTSC decoding: blanking-referenced luma, 100 IRE = 714 mV, burst-referenced chroma gain, YUV↔RGB equations | NESdev Wiki: *NTSC video*, *PPU palettes*; SMPTE 170M (the NTSC broadcast standard) |
| APU | `src/core/apu.c` | Channel registers; length counter table; envelope, sweep, linear counter; pulse duty patterns; noise LFSR and NTSC period table; DMC rate table and sample fetch; frame counter step timing; non-linear mixer formulas; output filter cut-offs | NESdev Wiki: *APU*, *APU Pulse*, *APU Triangle*, *APU Noise*, *APU DMC*, *APU Frame Counter*, *APU Length Counter*, *APU Envelope*, *APU Sweep*, *APU Mixer* |
| Console | `src/core/nes.c` | CPU memory map; controller shift registers; OAM DMA and DMC DMA CPU stalls | NESdev Wiki: *CPU memory map*, *Standard controller*, *DMA* |
| Arkanoid paddle | `src/core/nes.c` | Port bits for the NES and Famicom versions; inverted, MSB-first serial knob reading; knob range and direction; NES 2.0 default-device numbers | NESdev Wiki: *Arkanoid controller*, *NES 2.0* (default expansion device); confirmed by which `$4017` bits the game itself reads |

## Verification

These check our behaviour against real hardware without copying anything:

- **nestest** (by kevtris): CPU test ROM with a reference log. Run locally
  only; it is not included in the repository.
- Our own CC0 test cartridges in `tests/` check exact pixels, timing, pitches
  and register behaviour.
- Later (milestone 7): the community test-ROM suites for the PPU, APU and
  mappers, run locally the same way as nestest.

## Hardware notes

[`docs/hardware/`](hardware/README.md) explains how the console works, in our
own words, from the same sources. It is CC0 like everything else here.

When adding a new component, add a row here at the same time.
