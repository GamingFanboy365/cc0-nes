# How the NES works

These notes explain the hardware Zerocart emulates: what the console is, what
each chip does and how the pieces fit together. They're for anyone curious,
whether you want to understand the emulator's code, write your own, or just
know what's inside the grey box.

1. [What the NES is](01-what-is-the-nes.md): history, the parts list, how
   the chips share time, and how an emulator copies that.
2. [The CPU](02-cpu.md): the 6502 core, memory map, interrupts and DMA.
3. [The PPU](03-ppu.md): tiles, nametables, sprites, scrolling and the
   frame timing that games depend on.
4. [The APU](04-apu.md): the five sound channels, the frame counter and the
   mixer.
5. [Controllers and other input](05-input.md): how the standard pad, the
   Arkanoid paddle and friends talk to the console.
6. [Cartridges and mappers](06-cartridges-and-mappers.md): ROM file
   headers, why mappers exist, and how each one Zerocart supports works.

## About these notes

- **They are public domain.** Like the rest of Zerocart, these notes are
  dedicated to the public domain under CC0 1.0 (see `LICENSE`). Copy them,
  translate them, put them in a book; no permission or credit needed.
- **They're written from scratch.** The facts come from public hardware
  research: the NESdev Wiki and its community's measurements of real consoles,
  the Visual 6502 transistor simulations and the original MOS manuals (see
  [`docs/REFERENCES.md`](../REFERENCES.md)). Facts about how hardware behaves
  aren't copyrightable, but other people's wording is, so these notes don't
  copy anyone's text, tables or diagrams. If you add to them, please do the
  same.
- **They describe the NTSC (North American / Japanese) console** unless they
  say otherwise. European PAL consoles use the same design with different
  clock speeds; the differences are noted where they matter.
- **Trademarks.** "Nintendo", "NES", "Famicom" and the names of games are
  trademarks of their owners. They are used here only to say what hardware
  and software is being described. Zerocart is not made or endorsed by
  Nintendo. See [`TRADEMARKS.md`](../../TRADEMARKS.md).

Where it helps, each chapter points to the part of Zerocart's source that
implements what it describes.
