# Roadmap

The plan from a working CPU to a portable, accurate emulator. Each milestone
ends with something that can be tested on its own. Tick items off as they land
on `main`.

## Guiding decisions

- **The core is a library.** `src/core/` takes ROM data as a byte buffer and
  returns pixels, audio samples and save data as buffers. It never opens
  files, windows or audio devices, which is what lets one core run on any
  platform.
- **Cycle-driven.** The CPU drives the clock: every CPU bus access advances the
  PPU 3 dots (NTSC) and the APU 1 cycle. No catch-up scheduling until profiling
  shows it's needed.
- **The video output is palette indices, not RGB.** The core outputs 9-bit
  values (6-bit color plus 3 emphasis bits). Front-ends turn them into RGB with
  a palette we compute ourselves from the NTSC signal model.
- **Tests come before features.** Every component gets self-contained unit
  tests. Third-party test ROMs run through runners that skip when the ROM is
  missing (see `CLAUDE.md`).

## Milestone 1: system skeleton and cartridges ✅

Goal: the CPU runs real game code from a cartridge.

- [x] `nes` system struct that owns the CPU, PPU, APU, cartridge and 2 KB RAM;
      bus with mirroring and open-bus behavior
- [x] Public API: `load_rom(buffer)`, `reset()`, `run_frame()`,
      `set_buttons()`, framebuffer/audio accessors
- [x] iNES and NES 2.0 header parsing, with clear errors for unsupported
      files
- [x] Mapper interface (CPU/PPU reads and writes, IRQ line). Scanline hooks
      come with MMC3.
- [x] Mapper 0 (NROM)
- [x] Controllers (`$4016`/`$4017` shift registers)

## Milestone 2: PPU (first pixels) ✅

Goal: correct still images, checked with test-ROM screenshots. Mapper 0 games
now boot and play (no sound). Still to verify against the standard PPU test
suites in milestone 7.

- [x] Registers `$2000`–`$2007`, `v/t/x/w` scroll registers, read buffer
- [x] Nametable mirroring via the mapper; palette RAM quirks
- [x] Dot-by-dot renderer: 341 dots × 262 scanlines, background fetch pipeline
- [x] Sprite evaluation, 8×16 sprites, sprite 0 hit, sprite overflow (with its
      hardware bug)
- [x] VBlank/NMI timing, including the `$2002` read race
- [x] OAM DMA (`$4014`) with correct CPU stall (513/514 cycles)
- [x] Odd-frame skipped dot

## Milestone 3: headless front-end ✅

Goal: run any ROM without a GUI, for tests and CI.

- [x] `tools/headless`: run N frames, press scripted buttons, write PNG/PPM
      screenshots and a framebuffer hash
- [x] Palette generator (our own NTSC model, CC0); emphasis bits
- [x] Pixel tests with our own test ROMs, built in C (`tests/test_rom.h`)

## Milestone 4: desktop front-end (first playable)

Goal: NROM games playable with keyboard/gamepad, video and (silent) timing.

- [ ] Front-end using a portable library (SDL, zlib license), fetched at build
      time, never vendored
- [ ] Window scaling, pause, reset, frame pacing to 60.0988 Hz
- [ ] Keyboard and gamepad mapping

## Milestone 5: APU (sound)

- [ ] Two pulse channels, triangle, noise
- [ ] Frame counter (4/5-step) and frame IRQ
- [ ] DMC, with its DMA stealing CPU cycles
- [ ] Non-linear mixer, band-limited resampling to the host rate
- [ ] Audio output in the desktop front-end, synced to video

## Milestone 6: mappers (game coverage)

In order of how many games each one unlocks:

- [ ] 1 MMC1
- [ ] 2 UxROM
- [ ] 3 CNROM
- [ ] 4 MMC3, with its scanline IRQ (PPU A12 edge detection)
- [ ] 7 AxROM
- [ ] 9/10 MMC2/MMC4, 11 Color Dreams, 66 GxROM, 71 Camerica
- [ ] Battery-backed PRG RAM: the core exposes it as a buffer, the front-end
      saves it
- [ ] Later: VRC2/4/6, FME-7/5B, MMC5, Namco 163, expansion audio

## Milestone 7: accuracy pass

- [ ] Runners for the standard CPU/PPU/APU/mapper test-ROM suites, reading
      the `$6000` result protocol where the suites support it
- [ ] Interrupt edge cases (NMI/IRQ hijacking, DMC DMA conflicts with `$4016`
      reads)
- [ ] A compatibility list kept in the repo (results only, no ROMs)

## Milestone 8: features

- [ ] Save states (versioned, endian-safe serialization of the whole system)
- [ ] PAL and Dendy timing
- [ ] Fast-forward, rewind
- [ ] Optional: Famicom Disk System (BIOS supplied by the user, never
      included)

## Milestone 9: more platforms

- [ ] Web build (WebAssembly via Emscripten)
- [ ] Mobile and handheld/console homebrew ports, as wanted
- [ ] Optional: libretro core (in a separate front-end directory, following its
      license terms)

## Open decisions

- **Release name**: whether shipped apps use a name without "NES"
  (see `TRADEMARKS.md`).
- **Front-end library**: SDL2 (more existing ports, including console
  homebrew) or SDL3 (newer API). Both are zlib-licensed.
- **Own test ROMs**: write them in a 6502 assembler (e.g. ca65, zlib) as a
  build-time tool, or build them from C in the test harness.
