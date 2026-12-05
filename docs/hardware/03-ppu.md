# 3. The PPU

The **picture processing unit** (Ricoh 2C02) builds the picture in real time.
There is no frame buffer: as the TV's beam moves across each line, the PPU
works out the colour of the pixel under the beam, sends it out as an analog
video signal, and moves on. Everything the PPU draws is built from small 8×8
**tiles**, laid out either as a grid (the background) or as freely placed
**sprites**.

Zerocart's PPU is `src/core/ppu.c`; the colour palette is `src/core/palette.c`.

## The PPU's own memory

The PPU has a 14-bit address space (16 KB), separate from the CPU's:

| Range | Contents | Where it physically is |
|---|---|---|
| `$0000`–`$0FFF` | Pattern table 0 (256 tiles) | Cartridge (CHR ROM or CHR RAM) |
| `$1000`–`$1FFF` | Pattern table 1 (256 tiles) | Cartridge |
| `$2000`–`$2FFF` | Four nametables of 1 KB | 2 KB of console RAM, plus whatever the cartridge adds |
| `$3000`–`$3EFF` | Repeat of the nametables | |
| `$3F00`–`$3F1F` | Palette RAM | Inside the PPU |
| `$3F20`–`$3FFF` | Repeats of the palette | |

Notice that the graphics themselves (the pattern tables) live on the
cartridge. Some games ship them in ROM; others have RAM there and the program
draws the tiles at run time.

### Tiles

A tile is 8×8 pixels with 2 bits per pixel, stored in 16 bytes: 8 bytes give
bit 0 of each pixel (one byte per row, leftmost pixel in the top bit) and the
next 8 bytes give bit 1. So a tile picks from four colours, and colour 0
means "transparent".

### Nametables and attributes

A **nametable** is the background map: 32×30 bytes, each naming a tile, which
covers the 256×240 screen. After the 960 tile bytes come 64 **attribute**
bytes that pick which of four background palettes each area uses. One
attribute byte covers a 32×32 pixel block and holds four 2-bit choices, one
per 16×16 quarter. That coarse grid is why NES backgrounds are built from
16×16 "metatiles" that change colour only at those boundaries.

The PPU's address space has room for four nametables arranged in a 2×2 grid
(a 512×480 virtual world to scroll around), but the console only has RAM for
two. The cartridge decides how the four map onto the two by wiring one address
line, which is called **mirroring**:

- **Vertical mirroring**: left and right are different, top and bottom are
  copies. It's used for games that scroll sideways.
- **Horizontal mirroring**: the reverse, for games that scroll up and down.
- **Single-screen**: all four are the same table. Mappers that can switch it
  pick which half of RAM.
- **Four-screen**: the cartridge brings 2 KB of extra RAM so all four are
  real.

The names confuse nearly everyone: "vertical mirroring" means the copies sit
above and below each other, which is the layout that suits *horizontal*
scrolling.

### Palettes

Palette RAM is 32 entries of 6 bits: four background palettes and four sprite
palettes, three colours each, plus one shared **backdrop** colour that shows
wherever everything is transparent. Each entry is an index into the PPU's
fixed set of 64 colours (a few duplicates and blacks, so about 54 distinct).

The PPU doesn't produce RGB. It produces a composite video signal directly,
by switching between voltage levels in a square wave whose phase sets the hue.
That's why there is no single "correct" NES palette: the colours you see
depend on the TV's decoder. What *is* fixed is the signal, and it has been
measured:

- each luma row has a low and a high voltage, and a hue is a square wave
  between them, high for half of each colour cycle;
- hue 8 has the same phase as the colour burst, and each hue step is 30
  degrees;
- the emphasis bits lower the voltage by roughly a fifth during their half
  of the cycle;
- brighter signals leave the chip slightly later, which turns the hue of each
  brighter row by a few degrees ("differential phase": about 5 degrees per
  row on the common 2C02G revision, half that on the older 2C02E).

A standard TV measures brightness from the blanking level and sets its colour
gain so the burst has a standard strength. The NES's burst is stronger than
the standard asks for, so a correctly adjusted TV shows NES colours a little
calmer than a naive decode would. Zerocart rebuilds the measured signal and
decodes it exactly that way (`src/core/palette.c`); hue and saturation knobs
are there for matching a particular TV.

## The registers

The CPU controls the PPU through eight registers at `$2000`–`$2007`:

| Address | Name | Purpose |
|---|---|---|
| `$2000` | Control | Which nametable to start from, address increment (1 or 32), sprite and background pattern tables, sprite size (8×8 or 8×16), NMI on/off |
| `$2001` | Mask | Show background, show sprites, show them in the leftmost 8 pixels, greyscale, colour emphasis |
| `$2002` | Status | Vertical-blank flag, sprite 0 hit, sprite overflow. Reading it clears the vblank flag and the address latch |
| `$2003` | OAM address | Where `$2004` reads and writes in sprite memory |
| `$2004` | OAM data | Sprite memory access (usually replaced by DMA via `$4014`) |
| `$2005` | Scroll | Two writes: X scroll, then Y scroll |
| `$2006` | Address | Two writes: high byte, then low byte of a PPU address |
| `$2007` | Data | Read or write PPU memory at that address, then step it by 1 or 32 |

Two details trip up every emulator writer once:

- `$2005` and `$2006` share one "which write is this" toggle, and reading
  `$2002` resets it.
- Reads from `$2007` are **buffered**: you get the value from the *previous*
  read, so the first read after setting an address is junk. Palette reads are
  the exception and come back at once.

## A frame, dot by dot

The PPU outputs 262 scanlines per frame on NTSC, each 341 dots long:

| Scanlines | What happens |
|---|---|
| 0–239 | Visible picture: one pixel per dot for dots 1–256 |
| 240 | Idle ("post-render") |
| 241–260 | **Vertical blanking.** At line 241, dot 1, the vblank flag goes up and the NMI fires if enabled. The CPU can now safely touch PPU memory |
| 261 | "Pre-render" line: flags clear, and the PPU fetches the first tiles of the next frame |

When rendering is on, every other frame skips the last dot of the pre-render
line. This shifts the colour pattern of the video signal so dot crawl is less
visible. It also means frames alternate between 89,342 and 89,341 dots.

On each visible line, the PPU fetches in a steady rhythm. Every 8 dots it
reads four bytes for an upcoming tile: the nametable byte, the attribute byte,
and the two bytes of that tile's row from the pattern table. Each fetch takes
two dots. The fetched data goes into shift registers that slide one pixel
along per dot, so the tile being fetched now is drawn 16 pixels later. After
the visible part, dots 257–320 fetch the sprites for the next line, and dots
321–336 fetch the first two background tiles of the next line.

Because this pipeline runs on its own, a game can change registers while the
picture is being drawn and see the effect from that point on the screen.
That's how status bars, parallax layers and wavy water effects work. It's
also why the PPU's timing has to be emulated so precisely.

## Scrolling

Scrolling is handled by a small set of internal registers, often called by
their community nickname **"loopy" registers** after the person who first
documented them:

- **v**: the current address the PPU will fetch from. It packs coarse X (0–31),
  coarse Y (0–29), which nametable, and fine Y (0–7, the row within a tile).
- **t**: a temporary copy that `$2000`, `$2005` and `$2006` writes go into.
- **x**: fine X scroll (0–7), the pixel offset within a tile.
- **w**: the first/second write toggle.

During rendering, the PPU increments v's coarse X every tile and its Y at the
end of each line, wrapping into the neighbouring nametable as needed. At dot
257 it copies the horizontal parts of t back into v, and during the pre-render
line it copies the vertical parts. So a scroll write mid-frame normally only
changes the horizontal position on the following lines. Games that split the
screen vertically use a documented sequence of `$2006`/`$2005` writes to load
v directly.

## Sprites

Sprite memory (OAM) holds 64 sprites of 4 bytes each: Y position, tile number,
attributes (palette, behind-background priority, horizontal and vertical
flip), and X position. Sprites are 8×8, or 8×16 when the control register
says so. In that mode the tile number's low bit picks the pattern table.

On each line the PPU searches OAM for sprites that cover the *next* line and
copies up to **eight** of them into a small secondary memory. That's the
famous per-line limit, and the reason NES games flicker: they shuffle the
sprite order every frame so different sprites drop out each time.

If a ninth sprite is on the line, the PPU is supposed to set the **sprite
overflow** flag, but a hardware bug makes the search step through the wrong
bytes after the eighth sprite. The flag can then miss real overflows or report
false ones. Emulators reproduce the bug, since a few games read the flag.

**Sprite 0 hit** is a flag set when an opaque pixel of the first sprite in OAM
overlaps an opaque background pixel. Games place sprite 0 on a known spot,
for example the bottom edge of a status bar, wait for the flag, and then
change the scroll. It's the poor man's raster interrupt, and many games use
it.

Sprite priority is decided in two steps:

1. Among sprites, the lower OAM index wins.
2. The winning sprite's priority bit then decides whether it's drawn in front
   of or behind the background. Hiding a sprite "behind" an invisible
   higher-priority sprite is a well-known trick for masking.

## Power-on

For roughly the first frame after power-on (about 29,658 CPU cycles), the PPU
ignores writes to several of its registers while it warms up. Games wait for
two vertical blanks before setting it up, which is why so many start with two
`BIT $2002` loops.

---

*Public domain (CC0 1.0), part of the Zerocart project.*
