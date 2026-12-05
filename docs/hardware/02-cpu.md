# 2. The CPU

The NES's processor is a **6502** core inside Ricoh's 2A03 chip. The 6502 came
out in 1975 and was famous for being cheap and simple; it ran a good part of
the home-computer and game-console boom. The 2A03's version is a faithful
copy, with one deliberate change: the **decimal mode** (binary-coded decimal
arithmetic) was disconnected. The flag that turns it on still exists and can
be set, but additions and subtractions always work in plain binary.

Zerocart's CPU is `src/core/cpu.c`.

## Registers

The 6502 has very few registers, which is a big reason it was cheap:

| Register | Size | Use |
|---|---|---|
| A (accumulator) | 8 bits | Arithmetic and logic results |
| X, Y (index registers) | 8 bits each | Counters and offsets for addressing |
| S (stack pointer) | 8 bits | Points into the stack, which always lives at `$0100`–`$01FF` |
| PC (program counter) | 16 bits | Address of the next instruction |
| P (status) | 8 bits | Flags: Negative, oVerflow, Decimal, Interrupt-disable, Zero, Carry |

The status register has two more bit positions that aren't real storage. When
P is pushed on the stack, bit 5 always reads as 1, and bit 4 (the "B flag")
says *why* it was pushed: 1 for the `BRK` and `PHP` instructions, 0 for a
hardware interrupt. That's how an interrupt handler can tell a software `BRK`
from a real IRQ.

To make up for having so few registers, the 6502 treats the first 256 bytes of
memory (the **zero page**, `$0000`–`$00FF`) specially: instructions that use
zero-page addresses are shorter and faster, so programs use it like a big
register file.

## Instructions and timing

There are 56 instructions, encoded into 151 official opcodes with addressing
modes such as immediate (`LDA #5`), absolute (`LDA $1234`), indexed
(`LDA $1234,X`) and indirect (`LDA ($20),Y`). The remaining 105 byte values
were never documented, but the chip still does *something* with them: some
combine two official operations, some are unstable, and a dozen just lock the
CPU up ("JAM"). A few NES games use the stable unofficial ones, so an emulator
needs them too.

What makes the 6502 important for accurate emulation is that **every clock
cycle is exactly one memory access**, a read or a write, and the sequence is
fixed for each instruction. For example, `INC $1234` (add one to a memory
byte) takes six cycles:

1. read the opcode,
2. read the low address byte,
3. read the high address byte,
4. read the old value,
5. **write the old value back unchanged**,
6. write the new value.

Step 5 looks pointless, but it's how the real circuit works, and on the NES it
is visible: some hardware registers react to *every* write. The MMC1 mapper,
for instance, has to ignore that extra write or it would read garbage. Indexed
reads that cross a 256-byte page boundary take an extra cycle and do a
"dummy" read from a wrong address first, and that read can trigger side effects
too, for example clearing a PPU flag.

So an accurate emulator doesn't just compute an instruction's result and add
up its cycle count: it performs each bus access in order, one cycle at a time.
Zerocart's CPU does exactly that: each call to its read or write callback is one
cycle, and the rest of the console runs one cycle's worth of time before each
call.

## The memory map

The 6502 can address 64 KB. On the NES those addresses are wired like this:

| Range | What answers |
|---|---|
| `$0000`–`$07FF` | 2 KB internal RAM |
| `$0800`–`$1FFF` | The same 2 KB, repeated three more times (only 11 address lines are connected) |
| `$2000`–`$2007` | PPU registers |
| `$2008`–`$3FFF` | The same 8 PPU registers repeated every 8 bytes |
| `$4000`–`$4013`, `$4015` | Sound (APU) registers |
| `$4014` | Sprite DMA |
| `$4016`, `$4017` | Controller ports (`$4017` writes go to the APU's frame counter) |
| `$4018`–`$401F` | Test-mode registers, normally disabled |
| `$4020`–`$FFFF` | Cartridge. Usually `$6000`–`$7FFF` is RAM (often battery-backed for saves) and `$8000`–`$FFFF` is program ROM |

The repeating ranges ("mirrors") exist because the chips don't look at every
address line. It's cheaper not to.

Reading an address that nothing drives returns **open bus**: the last value
that was on the data bus, because nothing pulled the wires to a new value.
Some games accidentally depend on that, so Zerocart keeps track of it.

## Starting up and interrupts

The last six bytes of the address space hold three **vectors**, addresses the
CPU jumps to:

| Address | Vector |
|---|---|
| `$FFFA`–`$FFFB` | NMI |
| `$FFFC`–`$FFFD` | Reset (power-on and the reset button) |
| `$FFFE`–`$FFFF` | IRQ and `BRK` |

Since these sit in cartridge ROM, every game supplies its own.

- **Reset** runs at power-on and when the reset button is pressed. The CPU
  goes through the motions of an interrupt but with writes turned into reads,
  so the stack pointer drops by three without anything being written.
- **NMI** is triggered by a falling edge on its input. The PPU drives it at the
  start of vertical blanking if the game has enabled that in `$2000`. It can't
  be masked by the I flag.
- **IRQ** is level-triggered: while any source holds the line low and the I flag
  is clear, the CPU keeps taking the interrupt. Sources on the NES are the APU
  frame counter, the DMC sample channel and the cartridge. Handlers must
  acknowledge the source or they'll be interrupted again immediately.

Interrupt timing has some well-known subtleties, and games occasionally depend on them:

- The CPU decides whether to take an interrupt partway through each
  instruction, roughly before its final cycle, not at the very end. So an
  interrupt that arrives during the last cycle waits for one more instruction.
- A taken branch instruction checks at a different point, which can delay an
  interrupt by one instruction.
- If an NMI arrives while the CPU is starting a `BRK` or an IRQ, the NMI
  "hijacks" it: the CPU finishes the push sequence but jumps through the NMI
  vector.
- `CLI`, `SEI` and `PLP` change the I flag after the interrupt check, so their
  effect is one instruction late. `RTI` changes it immediately.

## DMA: when the CPU stops

Two things can pause the CPU to use its bus:

- **Sprite DMA.** Writing a page number to `$4014` copies 256 bytes from that
  CPU page into the PPU's sprite memory. The CPU halts for 513 or 514 cycles
  while the 2A03 does alternating reads and writes; the extra cycle depends
  on whether the DMA started on an even or odd cycle. It's far faster than
  copying with instructions, so every game uses it once per frame.
- **DMC DMA.** When the sample-playback sound channel needs its next byte, it
  takes the bus for a few cycles. That's normally invisible, but reading a
  controller or PPU register during the stolen cycle can read twice. Some
  games read their controllers twice and compare, for that reason.

---

*Public domain (CC0 1.0), part of the Zerocart project.*
