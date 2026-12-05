# Zerocart

Zerocart (repository `cc0-nes`) is an NES emulator written from scratch and dedicated to the public domain under
**CC0 1.0 Universal** (see `LICENSE`). Every decision about code, assets,
dependencies and tests has to keep that dedication valid.

## Stack and layout

- Goal: run on as many devices as possible; Linux is a first-class target and
  is tested in CI. Keep platform-specific code out of the core. Small
  devices (Game Boy Advance, Nintendo DS) are planned for later, so keep
  core memory use bounded and don't add new floating-point work to hot paths.
- Names: product "Zerocart"; project identifier and repository `cc0-nes`
  (kept on purpose to put the public-domain dedication first, don't rename
  it); programs `zerocart` / `zerocart-headless`, CMake
  options and include guards `ZEROCART_*`. Don't put Nintendo trademarks in
  product names.
- **C99**, chosen so the core builds on any platform with a C compiler. Keep
  `src/core/` to standard C99 only: no OS headers, no compiler extensions, no
  globals, no dynamic allocation in hot paths. It must also compile as C++.
- Build with CMake (`cmake -S . -B build && cmake --build build && ctest
  --test-dir build`). A plain `cc -std=c99 src/core/*.c ...` must keep working.
- `src/core/`: the emulator core (`nes.h` is the public API). `frontends/sdl2/`:
  desktop app (SDL2 is optional; `-DZEROCART_FETCH_SDL2=ON` downloads it at
  configure time, never into the repo). `tools/headless/`:
  command-line runner that writes PNG screenshots. `tests/`: self-contained
  unit tests plus runners for external test ROMs, which skip with exit code 77
  when no ROM is given. Build small test cartridges in C with
  `tests/test_rom.h` instead of using third-party ROMs.
- Platform front-ends go in their own directories and depend on the core,
  never the other way round.
- The CPU talks to the rest of the system through read/write callbacks, and
  each callback is exactly one CPU cycle. Other components should follow that
  model so the emulator stays cycle-accurate.
- Every source file starts with the CC0 notice used in `src/core/cpu.c`.

## License rules (read before adding anything)

CC0 only works if we own everything we waive. So everything committed here must
be either **original work written for this repo** or **already public domain / CC0**.

### Code
- Write all emulator code from hardware documentation and our own testing. Do
  **not** copy, port, translate or closely paraphrase code from other emulators
  (FCEUX, Mesen, Nestopia, puNES, etc. are GPL). Translating one into another
  language is still a derivative work.
- Permissive licenses (MIT, BSD, zlib, Apache) are **not** safe to copy either:
  they require keeping their copyright notice, which a CC0 file can't carry.
- Reading other emulators to understand behavior is a grey area. Prefer
  documentation (NESdev wiki, chip datasheets, test-ROM results) and describe
  behavior in our own words and code.
- Facts aren't copyrightable: opcode timings, register layouts, mapper bank
  layouts and cycle counts can be implemented from docs. Don't paste large
  blocks of prose or tables from docs into the repo; write our own.
- Record the hardware documentation each component is based on in
  `docs/REFERENCES.md`, adding a row whenever a component is added.

### Dependencies
- The emulator core should have **no third-party dependencies**.
- Front-ends (windowing, audio, input) may use external libraries, but only as
  declared dependencies fetched by the package manager — never vendored into the
  repo. Prefer permissive licenses (MIT/BSD/zlib/Apache/CC0); avoid GPL/LGPL so
  downstream users can actually use the result freely. Note each dependency's
  license where it's added.

### Assets and data
- **No ROMs** in the repo: no commercial games, no homebrew under other licenses,
  no dumps of any kind.
- Third-party test ROMs (blargg, kevtris, etc.) have their own terms. Don't
  commit them; have tests download or point to them from a local path and skip
  if absent. Test ROMs we write ourselves can live here under CC0.
- Color palette: generate it ourselves (e.g. compute it from the NTSC signal
  model) rather than copying a published palette file.
- No Nintendo artwork, logos, fonts or sounds. That includes screenshots,
  framebuffer dumps or hashes taken from commercial games: test against our
  own test ROMs instead.
- Game files the owner uploads are for local testing only. Read them from where
  they were uploaded, never copy them into the repo.

### Trademarks
- CC0 §4(a) doesn't cover trademarks. "Nintendo", "NES" and "Famicom" are
  Nintendo trademarks: use them only to describe what the emulator runs, never
  in a way that suggests Nintendo endorses or makes it. Full rules are in
  `TRADEMARKS.md`, so keep it in sync with any change to naming, branding or UI
  text.

### Contributions
- Anything contributed is released under CC0. Contributors must agree to that
  and must have the right to waive it (no employer-owned code, nothing copied).

## Git workflow
- The owner has authorized pushing directly to `main`; no pull request is
  needed. Before pushing, fetch `main` and merge any new commits (never
  force-push or rewrite its history), and push only when the build and tests
  pass.
