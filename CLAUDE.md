# cc0-nes

An NES emulator written from scratch and dedicated to the public domain under
**CC0 1.0 Universal** (see `LICENSE`). Every decision about code, assets,
dependencies and tests has to keep that dedication valid.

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
- No Nintendo artwork, logos, fonts or sounds.

### Trademarks
- CC0 §4(a) doesn't cover trademarks. "Nintendo", "NES" and "Famicom" are
  Nintendo trademarks: use them only to describe what the emulator runs, never
  in a way that suggests Nintendo endorses or makes it.

### Contributions
- Anything contributed is released under CC0. Contributors must agree to that
  and must have the right to waive it (no employer-owned code, nothing copied).
