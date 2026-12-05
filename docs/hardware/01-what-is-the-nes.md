# 1. What the NES is

## A short history

The Nintendo Entertainment System began life in Japan as the **Family
Computer**, usually shortened to **Famicom**. It launched there in July 1983.
After the North American video game market collapsed in 1983, Nintendo
redesigned the case to look more like a VCR than a toy, renamed it, and
released it in New York in October 1985, then across North America in 1986.
Europe and Australia got it between 1986 and 1987.

Inside, the Famicom and the NES are nearly the same machine. The differences
that matter to an emulator are:

| | Famicom | NES |
|---|---|---|
| Cartridge connector | 60 pins, and passes audio through, so a cartridge can add its own sound chip | 72 pins, with no audio path from the cartridge, so cartridge sound chips go unheard without a modification |
| Controllers | Hard-wired; controller 2 has a microphone instead of Start/Select | Two removable ports |
| Extra devices | 15-pin expansion port on the front | Different pins on the controller ports, plus an unused bottom connector |
| Lockout chip | None | The "10NES" chip refuses cartridges that lack a matching chip |
| Add-ons | Famicom Disk System (floppy-disk drive with its own RAM and sound) | None in that form |

Hundreds of hardware clones were made too, legal and otherwise. Many of them
later shrank the whole console into a single chip. Zerocart's roadmap mentions
some of those (the "VT" series).

## What's inside

The console is small. Almost everything interesting is in two custom chips
made by Ricoh:

- **The CPU, the Ricoh 2A03** (2A07 in PAL consoles). It contains a MOS
  Technology 6502 processor core, the same design used in the Apple II,
  Commodore 64 and Atari 2600 family, with its decimal-arithmetic mode cut
  out. The same chip also holds the **APU** (the sound generator), a **DMA
  unit** for copying sprite data, and the controller I/O lines.
- **The PPU, the Ricoh 2C02** (2C07 in PAL consoles), the *picture
  processing unit*. It draws the picture: a scrolling background made of 8×8
  tiles plus up to 64 movable sprites, at 256×240 pixels.

Around them sit:

- **2 KB of work RAM** for the CPU.
- **2 KB of video RAM** for the PPU, used for background maps ("nametables").
- Inside the PPU: **256 bytes of sprite memory** (OAM, object attribute
  memory) and **32 bytes of palette memory**.
- **The cartridge**, which brings the program (PRG ROM), the graphics (CHR ROM
  or CHR RAM), sometimes save RAM with a battery, and often a "mapper" chip
  that lets the console reach more ROM than it was built to address (see
  chapter 6).

That's it: no operating system, no BIOS, no frame buffer. The console starts
running the cartridge's code at power-on, and the picture is generated on the
fly, one pixel at a time, as the TV's electron beam sweeps across the screen.

## One crystal drives everything

A single quartz crystal sets the pace for the whole machine. On NTSC consoles
it runs at about 21.477 MHz (six times the NTSC colour subcarrier). Each chip
divides it down:

| | NTSC | PAL |
|---|---|---|
| Master clock | 21.477 MHz | 26.602 MHz |
| CPU clock (master ÷ 12 / ÷ 16) | about 1.79 MHz | about 1.66 MHz |
| PPU dot clock (master ÷ 4 / ÷ 5) | about 5.37 MHz | about 5.32 MHz |
| PPU dots per CPU cycle | exactly 3 | 3.2 |
| Frames per second | about 60.1 | about 50.0 |

Because the CPU and PPU are fed from the same crystal, they stay in a fixed
relationship forever: on NTSC, every CPU cycle is exactly three PPU dots.
Games rely on that, for example by changing the scroll position at a precise
moment mid-screen to keep a status bar still while the playfield moves.

## How the parts talk

The CPU is the only thing that runs a program. It sees the rest of the system
as addresses on its 16-bit address bus:

- reading or writing an address in the PPU's range talks to PPU registers;
- the APU and controllers have their own addresses;
- the cartridge answers for the upper half of the address space.

The PPU has its own separate bus to its own memory: pattern data on the
cartridge, the nametable RAM and its palette. The CPU can't touch the PPU's
memory directly. It goes through the PPU's registers, and only safely while
the PPU isn't drawing (during *vertical blanking*, the gap between frames
while the TV beam returns to the top).

Signals go the other way through two interrupt lines into the CPU:

- **NMI** (non-maskable interrupt): the PPU uses it to say "a frame just
  finished; you're in vertical blanking now". Nearly every game runs its main
  loop off this signal.
- **IRQ** (interrupt request): the sound chip's frame counter, the sample
  player and many mapper chips can raise it, for example to split the screen
  at a given scanline.

## How an emulator copies this

An emulator has to produce the same results as the hardware, cycle for cycle,
because games are full of code that only works because of exact timing. The
common approach, and the one Zerocart uses, is to make the CPU the
conductor:

1. The CPU core performs one memory access per CPU cycle, just like the real
   6502, including the "useless" extra reads and writes the real chip does in
   the middle of some instructions (they matter, because reading some
   registers has side effects).
2. Before each access, the rest of the system catches up by one CPU cycle:
   the PPU draws three dots, the APU advances one step, and the cartridge
   gets a clock tick.
3. After that, the interrupt lines are updated so the CPU sees them at the
   right moment.

The result is a picture and a sound stream that match the real console, and a
program that can't tell the difference. In Zerocart this loop lives in
`src/core/nes.c`; the chips are in `cpu.c`, `ppu.c`, `apu.c` and `cart.c`.

The rest of these notes go chip by chip.

---

*Public domain (CC0 1.0), part of the Zerocart project.*
