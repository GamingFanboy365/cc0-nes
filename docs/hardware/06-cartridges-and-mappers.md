# 6. Cartridges and mappers

An NES cartridge is more than a ROM chip. It's a circuit board that sits on
**both** buses at once: the CPU's (for the program) and the PPU's (for the
graphics). It can also add RAM, a battery to keep that RAM alive, sound chips
(on the Famicom), and logic that rearranges memory on the fly. That last part
is called a **mapper**, and it's the reason the same console could run both
*Donkey Kong* (24 KB) and games ten times bigger.

Zerocart's cartridge code is `src/core/cart.c`.

## The problem mappers solve

The console gives the cartridge:

- **32 KB of CPU address space** for program ROM (`$8000`–`$FFFF`), plus 8 KB
  at `$6000`–`$7FFF` usually used for RAM;
- **8 KB of PPU address space** for tile graphics (`$0000`–`$1FFF`).

Early games fit in that. Later games didn't, so cartridge makers used
**bank switching**: the ROM is divided into banks, and a register on the
cartridge decides which bank appears in each window of the address space. The
program writes to that register to swap banks, the way you'd turn pages in a
book that only shows a few pages at a time.

Since ROM can't be written to, most mappers put their registers *at ROM
addresses*: a write to `$8000`–`$FFFF` doesn't change the ROM (it can't), but
the mapper chip sees it and latches the value.

## Discrete mappers and bus conflicts

The simplest boards build their mapper from a couple of off-the-shelf
logic chips: a latch to hold the bank number and a gate or two. These are
cheap but have a quirk called a **bus conflict**. When the CPU writes to a ROM
address, the ROM chip doesn't know it's a write and also drives its data
onto the bus. Two chips fighting over the same wires produce, in practice,
the bitwise AND of both values. Games on such boards write their bank number
to a ROM location that already holds that same number, so both agree.

Emulators normally don't model this unless the ROM header says the board has
conflicts (NES 2.0 submapper 2 for the discrete boards below). Zerocart
follows that.

## ROM files: iNES and NES 2.0

A cartridge dump is stored as a ROM file with a 16-byte header in front. The
**iNES** format, from the 1990s, records:

| Byte | Meaning |
|---|---|
| 0–3 | The signature `N`, `E`, `S`, `$1A` |
| 4 | Program ROM size in 16 KB units |
| 5 | Graphics (CHR) ROM size in 8 KB units; 0 means the board has CHR RAM |
| 6 | Mirroring, battery, 512-byte trainer present, four-screen VRAM, and the low 4 bits of the mapper number |
| 7 | The high 4 bits of the mapper number (and, on newer files, the NES 2.0 marker) |
| 8–15 | Mostly unused in plain iNES |

Mapper numbers are a community catalogue: 0 is the plain board, 1 is
Nintendo's MMC1, 4 is MMC3, and so on, well past 500 today.

iNES left out a lot (RAM sizes, which revision of a board, the TV system), so
**NES 2.0** extends it while staying compatible. It's marked by bits 2–3 of
byte 7 being `10`. It adds:

- a 12-bit mapper number and a 4-bit **submapper** for board variants;
- larger ROM sizes;
- separate sizes for volatile and battery-backed RAM;
- the TV system;
- the default input device (see chapter 5).

Old dumping tools sometimes left text in bytes 7–15 of iNES headers. A common
heuristic, which Zerocart uses: if bytes 12–15 aren't zero in a non-NES-2.0
file, ignore byte 7's mapper bits.

## The mappers Zerocart supports

For each mapper below, "slot" means a window of the address space and "bank"
means a slice of the ROM. Bank numbers that go past the end of the ROM wrap
around, just as unconnected address lines would on a real board.

### 0: NROM (no mapper)

- 16 or 32 KB program ROM at `$8000`, with a 16 KB ROM showing up twice.
- 8 KB graphics ROM.
- Mirroring is fixed by a solder pad.

This covers the earliest games, such as *Donkey Kong*, *Excitebike* and
*Super Mario Bros.*

### 1: MMC1 (Nintendo SxROM boards)

The MMC1 is a custom chip with an unusual **serial** interface: you load a
register one bit at a time.

- **Loading a register.** Each write to `$8000`–`$FFFF` puts bit 0 of the
  value into a 5-bit shift register. On the fifth write, the 5-bit result is
  copied to the internal register picked by that write's address:
  - `$8000`–`$9FFF`: control;
  - `$A000`–`$BFFF`: graphics bank 0;
  - `$C000`–`$DFFF`: graphics bank 1;
  - `$E000`–`$FFFF`: program bank.
- **Reset.** Writing any value with bit 7 set resets the shift register and
  sets the control register's program mode bits.
- **The control register** sets mirroring (single-screen low or high,
  vertical, horizontal), a program banking mode, and a graphics mode:
  - program mode 0/1: one 32 KB bank;
  - program mode 2: first bank fixed at `$8000`, 16 KB switchable at `$C000`;
  - program mode 3: 16 KB switchable at `$8000`, last bank fixed at `$C000`;
  - graphics mode: one 8 KB bank or two 4 KB banks.
- **Back-to-back writes.** The chip ignores a write that comes on the cycle
  right after another. In practice that's the second write of a
  read-modify-write instruction (see chapter 2), and some games use `INC` on
  ROM as a cheap reset.
- **Large boards.** The 512 KB boards (SUROM) reuse a graphics-bank bit as an
  extra program address line.
- **RAM enable.** Bit 4 of the program register turns the RAM at `$6000` off.

The MMC1 is used by *The Legend of Zelda*, *Metroid*, *Mega Man 2* and many
more.

### 2: UxROM

- A latch selects a 16 KB program bank at `$8000`.
- The last 16 KB is fixed at `$C000`, so the reset code and interrupt handlers
  are always there.
- Graphics come from 8 KB of CHR RAM, which the game fills itself.

Used by *Mega Man*, *Castlevania*, *Contra* and *Life Force*, among others.

### 3: CNROM

- Program ROM is fixed (16 or 32 KB).
- A latch selects which 8 KB bank of graphics ROM the PPU sees.

So a CNROM game can swap its whole tile set at once but can't grow its
program. *Arkanoid* is one example.

### 4: MMC3 (Nintendo TxROM boards)

The MMC3 is Nintendo's most widely used advanced mapper. It has eight bank
registers and a **scanline counter** that can fire an IRQ.

**Banking.** The registers are written in pairs. An even address in
`$8000`–`$9FFE` selects which register to change (bits 0–2) and sets two
mode bits; the next odd address writes the bank number.

- Registers R0 and R1 pick 2 KB graphics banks.
- R2–R5 pick 1 KB graphics banks.
- R6 and R7 pick 8 KB program banks.
- One mode bit swaps which halves of the PPU's pattern space get the 2 KB and
  the 1 KB banks.
- The other swaps whether R6 lands at `$8000` or `$C000`. The
  second-to-last bank fills the other slot, and the last bank is always at
  `$E000`.

`$A000` sets the mirroring, and `$A001` controls RAM write-protection. (Zerocart
leaves the RAM always on there, because the similar MMC6 chip shares this
mapper number and uses that register differently.)

**The scanline counter** is the clever part. The MMC3 watches **address
line A12** of the PPU's bus, the line that tells pattern table 0 (`$0xxx`)
from pattern table 1 (`$1xxx`). When a game puts background tiles in table 0
and sprites in table 1, A12 is low while the PPU fetches background tiles and
goes high once per line when it starts fetching sprites, around dot 260.

Each time A12 rises after having been low for a while, the MMC3 clocks a
counter:

1. If the counter is 0, or a reload was requested, it's loaded from the
   **latch** (`$C000`). Otherwise it counts down.
2. If it's now 0 and interrupts are enabled (`$E001`), the chip raises an
   IRQ.
3. Writing `$E000` disables the IRQ and clears a pending one; `$C001`
   requests a reload.

The "low for a while" part is a filter. During sprite fetches A12 also dips
briefly between bytes, and the chip ignores dips shorter than a few CPU
cycles, so it counts once per line rather than eight times. Zerocart measures
the low time in CPU cycles, the same way the chip does.

That's how *Super Mario Bros. 3* keeps its status bar fixed at the bottom while
the level scrolls. With a latch of N, the interrupt arrives at the end of
scanline N−1, ready for the game to change the scroll for the lines below.

Other MMC3 games include *Super Mario Bros. 2*, *Mega Man 3–6* and *Kirby's
Adventure*.

### 7: AxROM

- A latch selects one 32 KB program bank, so the reset vector moves with
  it. Games keep a copy of their startup code in every bank.
- The same latch picks **single-screen** mirroring from either half of the
  nametable RAM.
- Graphics are CHR RAM.

The single-screen trick lets a game draw the next screen into the hidden half
and flip to it. It was a favourite of Rare: *Battletoads*, *R.C. Pro-Am* and
*Marble Madness* use it.

## What's next

A large majority of the licensed NES library uses one of the six boards
above. The rest are spread over hundreds of other mappers, from small
discrete boards (Color Dreams, GxROM, Camerica) to big custom chips with their
own sound hardware (Konami's VRC6, Namco 163, Sunsoft 5B, Nintendo's MMC5).
Zerocart's roadmap lists the order we plan to add them, and how each new
one fits into the same two bank tables the current ones use.

---

*Public domain (CC0 1.0), part of the Zerocart project.*
