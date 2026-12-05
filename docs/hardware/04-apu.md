# 4. The APU

The **audio processing unit** is part of the CPU chip (the 2A03). It has five
sound channels, each a small fixed-function circuit rather than a programmable
synthesizer. Games make music by poking new values into their registers, usually
once per frame from the vertical-blank handler.

Zerocart's APU is `src/core/apu.c`.

## The five channels

| Channel | Registers | Sound |
|---|---|---|
| Pulse 1 | `$4000`–`$4003` | Square-ish wave with 4 duty cycles, volume envelope, pitch sweep |
| Pulse 2 | `$4004`–`$4007` | Same as pulse 1 |
| Triangle | `$4008`–`$400B` | 4-bit stepped triangle wave, no volume control |
| Noise | `$400C`–`$400F` | Pseudo-random noise, two "colours", volume envelope |
| DMC | `$4010`–`$4013` | Plays 1-bit delta-encoded samples from memory |

Two more registers control them all:

- `$4015` turns channels on and off. Reading it reports which are still
  playing and whether an interrupt is pending.
- `$4017` sets up the frame counter (described below).

### Building blocks

Most channels are assembled from the same few parts:

- **Timer.** A counter that counts down from a programmed **period** and
  steps the waveform each time it reaches zero. A longer period gives a lower
  note. The pulse and noise timers tick every second CPU cycle; the triangle's
  ticks every cycle, which with its 32-step waveform puts it an octave below a
  pulse channel with the same period. As formulas:
  - pulse frequency = CPU clock ÷ (16 × (period + 1));
  - triangle frequency = CPU clock ÷ (32 × (period + 1)).
- **Length counter.** Silences the channel after a set time. Writing a
  channel's last register loads it from a fixed table of 32 durations, and it
  counts down twice per frame unless the "halt" bit holds it. It's how a game
  plays a note of fixed length without having to come back and stop it.
- **Envelope.** Gives pulse and noise channels either a constant volume
  (0–15) or a volume that starts at 15 and fades, optionally looping, for
  simple attack-decay sounds.
- **Sweep** (pulse channels only). Slides the pitch up or down automatically
  by adding or subtracting a shifted copy of the period. It also mutes the
  channel when the period would go out of range. The two pulse channels
  differ in one tiny way: pulse 1 subtracts one extra when sweeping down
  (ones' complement), so their downward sweeps don't quite match.

### Pulse

A pulse wave is high for part of an 8-step cycle and low for the rest. The
**duty cycle** picks the high part: 1/8, 1/4, 1/2, or 3/4. The last one
sounds like 1/4 with the waveform flipped, so it's the same timbre to the
ear. Most NES lead melodies and harmonies are these two channels.

### Triangle

The triangle steps through 32 levels, down from 15 to 0 and back up. It has
no volume control at all: it's either playing at full level or silent, which
is why NES bass lines are always the same loudness. Besides the length counter
it has a **linear counter**, a second, finer-grained timer for note length.
Some games silence it by giving it an ultrasonic period instead; on hardware
the output then sits at a middle level, which shifts the balance of the other
channels slightly.

### Noise

The noise channel shifts a 15-bit register each time its timer fires,
feeding back the exclusive-or of two of its bits (a *linear-feedback shift
register*). The output is the register's low bit. Normally this gives
white-ish noise for drums and explosions. A mode bit moves one feedback tap
so the sequence repeats after only 93 or 31 steps, which produces a metallic,
pitched buzz. The period comes from a fixed table of 16 values.

### DMC (delta modulation channel)

The DMC plays samples. Each sample byte holds 8 one-bit instructions: 1 means
"go up 2 levels", 0 means "go down 2", on a 7-bit output level. Samples live
in the cartridge at `$C000`–`$FFFF`, and the DMC fetches bytes by itself,
stalling the CPU for a few cycles each time. It can loop, or raise an IRQ
when a sample ends. Games also write `$4011` directly to set the output level,
which is how a few play higher-quality PCM speech at a heavy CPU cost.

## The frame counter

A separate divider steps the slower parts of every channel at roughly four
times per frame:

- **Quarter-frame steps** (about 240 Hz) clock the envelopes and the
  triangle's linear counter.
- **Half-frame steps** (about 120 Hz) also clock the length counters and the
  sweeps.

The counter has two modes, picked by `$4017`:

- **Four-step mode** runs four quarter-frame steps and, unless inhibited,
  raises an IRQ at the end of each sequence, so about 60 times a second. A
  few games use it as a timer; most turn it off.
- **Five-step mode** inserts an empty step, so it runs slightly slower and
  never raises the IRQ.

In NTSC CPU cycles, the steps come at roughly 7,457, 14,913, 22,371 and
29,829 cycles, plus 37,281 in five-step mode. Writing `$4017` restarts the
sequence after a delay of three or four cycles.

## Mixing

The channels aren't simply added together. The 2A03 mixes them through
resistor networks, which makes the mix **non-linear**: two loud channels
together are less than twice as loud as one. The two pulse channels share one
output pin, and the triangle, noise and DMC share another. Each pin's output
follows a curve of the form *a ÷ (b ÷ input + c)*, published on the NESdev
Wiki from measurements, which Zerocart evaluates for every combination
ahead of time.

The pulse channels' shared pin is one reason they can't get too loud together,
and the shared triangle/noise/DMC pin is why a loud DMC sample makes the
triangle and noise quieter. That's audible in real games, and it shapes how
NES music sounds.

Finally, the console's own circuitry filters the result: two gentle high-pass
filters (around 90 Hz and 440 Hz) that remove the DC offset and some low end,
and a low-pass filter around 14 kHz. Emulating these is part of why an
emulator sounds like the real machine rather than like a harsh, buzzy version
of it.

## Turning cycles into samples

The APU changes its output at CPU speed, about 1.79 million times a second,
but sound cards want something like 48,000 samples a second. An emulator has
to convert one rate into the other without letting high-frequency content fold
down into audible noise (*aliasing*). Zerocart currently averages every CPU
cycle within each output sample, which works well; a band-limited method that
handles the very highest pitches better is on the roadmap.

---

*Public domain (CC0 1.0), part of the Zerocart project.*
