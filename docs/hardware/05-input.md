# 5. Controllers and other input

The NES reads its controllers through a very thin interface: one output line
shared by both ports, and a few input lines per port read from `$4016` (port
1) and `$4017` (port 2). Everything else, including how many buttons there
are and what the bits mean, is up to the device. That's why the same two ports
could take joypads, a light gun, a paddle, a dance mat and a keyboard.

Zerocart's input handling is in `src/core/nes.c`.

## The protocol

1. **Strobe.** The game writes 1 to bit 0 of `$4016`, then 0. While the line
   is high, the devices continuously capture their state; when it drops, that
   state is frozen.
2. **Read.** Each read of `$4016` or `$4017` returns one bit from that port's
   device on the low data lines and shifts the next bit into place.

Only a few data lines are connected (bits 0–4 at most, depending on the
model and port), and the rest of the byte is whatever was last on the data bus
(open bus, see chapter 2). That's why games mask the value with `AND #1` or
similar.

## The standard controller

Inside the standard pad is a single 8-bit shift register chip. After a
strobe, eight reads return the buttons in this fixed order, 1 meaning
pressed:

1. A
2. B
3. Select
4. Start
5. Up
6. Down
7. Left
8. Right

After the eighth read, an official controller returns 1 forever, because the
shift register's serial input is tied high. Third-party pads may return 0.

On a real pad, the D-pad's rocker makes it impossible to press left and right
(or up and down) together. Some games crash or glitch if they see both, so
Zerocart refuses to report opposite directions at once even if your
keyboard allows it.

If the strobe stays high, every read returns the current state of A, so a
game can't accidentally read a stale value.

## The Arkanoid controller ("Vaus")

Taito's *Arkanoid* shipped with a paddle controller: a knob and one button.
The knob is a potentiometer feeding a small analog-to-digital converter.

- The strobe's rising edge starts a conversion, which takes a few
  milliseconds; when the strobe falls, the result is latched in a shift
  register.
- The result is read out **most significant bit first**, and each bit comes
  out **inverted**, so the game flips it back.
- **NES version:** plugs into port 2. The knob's bits arrive on bit 4 of
  `$4017` and the button on bit 3.
- **Famicom version:** plugs into the expansion port. The button is on bit 1
  of `$4016` and the knob's bits on bit 1 of `$4017`.
- Turning the knob right increases the value. Its useful range is about 160
  steps; where that range sits depends on a trimmer inside the controller. As
  shipped, *Arkanoid* expects values from `$62` upward, wrapping past `$FF`.

You can see the NES layout in *Arkanoid*'s own reading routine. It strobes
once, reads `$4017` eight times, collects bit 3 as the fire button and bit 4
as the knob, and treats an all-zero reading as "no paddle connected".

Since a game can't ask what's plugged in, the NES 2.0 ROM header has a
**default expansion device** field (byte 15) that says which device the game
was made for. Zerocart reads it and plugs in the paddle automatically. In the
desktop app the mouse turns the knob.

## Other devices

Briefly, for the curious (Zerocart doesn't emulate these yet):

- **Zapper** (light gun): a light sensor and a trigger, on bits 3 and 4. The
  game flashes white boxes where targets are and checks whether the gun sees
  light during that frame. Its timing depends on the PPU drawing the screen
  at the right moment, and it doesn't work on modern flat-panel TVs.
- **Four Score / Satellite**: four-player adapters. They extend the
  shift-register sequence: reads 9–16 return the second pad on that port,
  followed by a signature pattern so games can detect the adapter.
- **Power Pad** (floor mat), **Family BASIC keyboard**, **R.O.B.** (the
  robot, which is actually *controlled by the screen* flashing at it), and
  many Famicom expansion-port devices.

---

*Public domain (CC0 1.0), part of the Zerocart project.*
