# spx90core v0.2 - SPX90 emulation core for MFX90 ROM mode

C++17, no dependencies. (c) botfly7019, GPLv3. Contains NO Yamaha code or data:
the firmware ROM (32768 bytes, "SPX90 V1.2_8706.BIN") must be supplied by the user.
Built into the MFX90 plugin (see ../CMakeLists.txt); this folder also builds on its own
with its tests and probes.

- `Hd6303`  HD6303 CPU (all opcodes, timer FRC/OCR/OCF, IRQ1, SCI interrupt).
  Verified in lockstep with the Python model for 1.5 M instructions from reset.
- `Ym3804`  DSP (64 steps, 16K-word delay memory, SHFT, Y_REG / FRC, DSP-computed addresses).
- `Ym3807`  MOD (16 channels: LFOs, pitch ramps / windows, output gains, envelopes).
- `Spx90`   the machine: ROM, RAM, serial link CPU -> DSP / MOD decoded exactly as the
  hardware protocol (DSP regs 4 addr / 5 bank / 6 data / 7 high byte; MOD reg = data),
  HD44780 LCD, key matrix (0x2002 / 0x2004, active low), MIDI in on the 6303 SCI (fixed
  queue, 320 us per byte), trigger comparator on the DSP secondary output -> IRQ1.

Panel state in RAM: 7-segment digits 0x401F (units) / 0x4020 (tens), LEDs 0x4021
(0x20 PARAMETER, 0x10 BALANCE, 0x08 UTILITY, 0x04 BYPASS, 0x02 FOOT TRIGGER), output
lines 0x4262 (bit 0x10 = analog bypass). Battery-backed RAM 0x4000-0x5FFF: `powerOn()`
keeps it, `copyBatteryRam()` saves it. Current program 0x5008, selected 0x5007.

Key matrix (normal mode, key code table 0xBAFC, dispatch table 0xBA38):
row0 (0x2002): bit0 RECALL, bit1 MEMORY down, bit2 MEMORY up, bit3 STORE, bit4 BALANCE,
bit5 -1, bit6 +1, bit7 PARAMETER; row1 (0x2004): bit0 MEMORY TRIGGER jack (foot switch),
bit1 BYPASS key, bit5 BYPASS jack, bit6 FOOT TRIGGER, bit7 UTILITY; bits 2/3 unused,
bit 4 only in EDIT TITLE / UTILITY tables. The firmware repeats held keys itself.
Power-on with BALANCE + FOOT TRIGGER held = MEMORY INITIALIZE.

## v0.2 (MFX90 v0.6) - hypotheses needed for clean program changes

Fitted on the firmware's behaviour, NOT verified on hardware (see the project notes):
1. MOD registers apply at the moment they are written; register 0x01 selects a channel,
   bit 0 of 0x02 is its key (GATE: keys on at the trigger, off when the CPU ends it).
2. Output gains (channels 0, 1, 14, 15, read by the DSP GAIN latches) ramp to D in the
   time of row C (raw value = ms, 0 = static); envelope channels (mode 0x42 / 0x48)
   rise with row C while keyed, fall with row 5 when released. [v0.8: replaced, see below]
3. A DSP image received over the serial link becomes active as a whole after 2 ms without
   DSP frames (double-buffered microcode).
4. The firmware's DRAM clear before a new program (plane 4 = 0x60 on steps 2..24, addresses
   k * 16384 / 12) writes zeros, and the outputs are muted while it runs (2 ms down,
   10 ms up with the new program).
5. AM channels: depth scale x2. LFO: sine. E clock 1 MHz (GATE hold timing agrees).

## Build and test

    cmake -B build && cmake --build build
    build/core_test rom.bin      # PEQ / DELAY unity, PITCH A / C / D, REV 1 RT60 2.29 s
    build/probe_progchange rom.bin 9 8    # program change 8 -> 9: output peak (no burst)
    build/probe_gate rom.bin 18           # GATE opening / closing on a burst
    build/probe_trglevel rom.bin          # TRG LEVEL -> detector coefficient (COEF 62)
    build/probe_frames rom.bin 9          # serial frames of a program change

Other probes: probe_keys (row-1 keys), probe_hold (auto-repeat, program variables),
probe_dspimage (image convergence during a reload), probe_partial (DSP writes),
probe_envregs (envelope channel registers of all programs), probe_pan, probe_modregs.

## v0.7 additions
- `Ym3804::coefficient(step)` / `address(step)`: active coefficient and address word of a
  step (diagnostics; the firmware's RAM image at 0x4AC0 is not updated by partial uploads).
- `probes_v07/`: probes of the v0.7 stage (panel value tables, PEQ coefficients, REVERB & GATE
  envelope), see the README inside. They read the user's ROM at run time.

## v0.8 (MFX90 v0.8) - envelope model and MOD corrections

Facts from the firmware (parameter -> register scans and key logs, probes_v08):
- rows C and E of the envelope channels hold an INDEX 0..51 of the panel time table
  (5 ms .. 32 s); row 5 = level reached by the attack; row 6 = offset, row D = signed depth
  (COMPRESSOR: 0x7F / 0x81, unity at rest);
- the CPU keys the channels on at a trigger and off after ATTACK + DECAY + HOLD (GATE),
  ATTACK + HOLD (COMPRESSOR), HOLD (REVERB & GATE, output channel ch1); TRIGGERED PAN keys off
  after about 78 ms; DELAY VIBRATO keys ch2 off at a trigger and on VIB DLY later.
Model (assumptions, selectable for comparisons with MFX90_ENV_V07=1 in the environment,
which restores the v0.7 model):
6. Segment time = displayed time of the index, linear segments. Row C of the output channels
   keeps the v0.6 meaning (ms; no parameter sets it), row E of a gated output = table.
7. Row F bit 0x10: level held while the key is on, released in the time of row E when it goes
   off; bit 0x20: static; otherwise one shot (attack then decay in row E). A gated channel
   never holds a level with its key off. Output value (row 6 + D * env) / 128; format bit 0x10
   adds the previous channel (GATE = ch8 + ch9). LFO channels with F 0x10 (vibrato) scale
   their depth by the envelope.
8. While the DSP is being reloaded (program change) a key-on does not start one-shot
   envelopes; a new mode / row F starts the channel from idle.
Other corrections: chained channels without their own speed (TREMOLO / SYMPHONIC ch5 / ch7 /
ch9 / ch11) follow the slow LFO of ch3 (they ran at 7.6 Hz); MOD values saturate in 8 bits
(delay offsets 0..255, gains 0..255/128).
Open: FREEZE playback level (about -20 dB with a level ramp) and PITCH CHANGE D (irregular
taps): parts of the pitch / freeze blocks not modelled.

- `probes_v08/`: probe_mod (MOD rows and active DSP coefficients), probe_env (envelope rows
  against a parameter), probe_keys / probe_keylog (key events), probe_steps (panel values,
  ranges and steps from the display), probe_freeze (FREEZE through the panel). Build each one
  against the library: `g++ -O2 -std=c++17 -I../src -I. probe_X.cpp ../build/libspx90core.a`.
