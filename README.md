# MFX90 v0.9 beta

Software recreation of a classic 1985 digital multi-effect rack unit, as a
VST3 / Standalone plugin. Vendor: botfly7019.

Version numbers: 0.x = alpha, 0.9 = first beta, 1.0 = final release.
v0.5 completes the functions of the unit; v0.6 adds the ROM mode (below);
v0.7 re-models the reverbs, early reflections, delays and parametric EQ of the
built-in engine on the ROM mode (A/B bench, below); v0.8 does the same for all
the other programs (modulation, pitch, gate, compressor, pan, vibrato) and
corrects the envelope model of the ROM mode; v0.9 (first beta) adds the A/B
listening switch between the two engines and the settings window.


Downloads: GitHub **Releases** (one zip per system; betas are marked as pre-release).
Testers: `docs/GUIDA_TESTER.md` (Italian). Maintainer: `docs/RILASCIO.md`.

## Two engines

- **Built-in engine** (default): the effects are written from scratch in
  this project. Works without anything else.
- **ROM mode** (optional, v0.6): if you own the firmware ROM of the original
  unit (a 32 KB dump of the EPROM, version V1.2 8706 tested), MFX90 runs that
  firmware on an emulation of the hardware: the CPU, the effect processor and
  the modulation chip. Programs, parameters, memories, UTILITY and MIDI are
  then exactly those of the firmware.
  - Gear on the panel > ROM MODE > "LOAD ROM FILE...". The ROM is checked
    (size, SHA-1; other versions are accepted with a warning), read from your
    file at every start and never copied: only its path is saved, in the user
    settings `~/.config/MFX90/settings.xml` (Windows: `%APPDATA%\MFX90`; up
    to v0.6 the Linux file was `~/MFX90/settings.xml`: its ROM path is taken
    over by v0.7, then that folder can be deleted).
    Without a valid ROM the built-in engine runs. ROM MODE OFF switches to the
    built-in engine and keeps the file (ON reads it again, v0.9); "FORGET ROM"
    forgets it. The "ROM" LED under the logo is lit while the ROM mode is heard.
  - The front panel presses the keys of the unit (held keys repeat as on the
    unit); LCD, digits and LEDs show what the firmware displays. The MEMORY
    TRIGGER and BYPASS jacks are the foot switches. BYPASS follows the analog
    bypass line of the unit; the host BYPASS parameter follows it too.
  - Memories 31-90 and the UTILITY settings live in the battery-backed RAM of
    the unit: saved in the project, and in `~/.config/MFX90/rom_ram.bin` for
    new instances. The first start runs MEMORY INITIALIZE (31-60 and 61-90 =
    factory programs). Gear > ROM MODE > "MEMORY INITIALIZE" does it again.
  - Host programs 1-90 recall memories; MIDI goes to the firmware (program
    change through its banks, notes, triggers). The host TRIGGER parameter is
    the MEMORY TRIGGER jack. Host automation of the program parameters,
    BALANCE and OUT LVL does not apply in ROM mode (the firmware owns them).
  - Always at 31.25 kHz with the VINTAGE converters; the latency is reported.
    CPU load: the emulation runs about 60 times faster than real time on a
    current PC (about 2 % of one core).
  - A/B listening (v0.9): gear > A/B LISTENING, or the host parameter
    "A/B ENGINE": A = ROM mode, B = built-in engine on the same program. B
    reads program, parameters, BALANCE and OUT LVL from the edit buffer of the
    firmware (panel edits included), its LFOs and pitch ramps are locked to the
    oscillators of the modulation chip, both run all the time and the switch
    crossfades in 20 ms. CONVERTERS (VINTAGE / HI-FI) apply to B; compare in
    VINTAGE. FREEZE is not mirrored (B is silent on FREEZE A/B). A listening
    sheet for testers: `docs/scheda_ascolto_AB.txt` (Italian).

## What works

- One program at a time, like the hardware: 30 factory programs (ROM 1-30)
  with the original parameters, ranges, defaults and LCD formats.
- 90 memories: 1-30 read-only (STORE shows "#1~#30 READ ONLY"), 31-90 user.
  User memories and UTILITY settings are saved in the project and in a
  shared bank file: `~/.config/MFX90/userbank.xml` (Linux),
  `%APPDATA%\MFX90\userbank.xml` (Windows).
- Front panel: PARAMETER, value up/down (hold = auto-repeat), BALANCE /
  OUT LVL, STORE, RECALL, memory up/down, UTILITY, FOOT TRIGGER, BYPASS,
  POWER, INPUT knob (drag, wheel, double-click = 8). Mouse wheel / vertical
  drag on the LCD also change the value.
- Memory up/down: the number changes and blinks, LCD line 1 shows the name
  of the selected memory, line 2 a bar of 16 '=' emptying in 5 s. Nothing is
  loaded until RECALL (or STORE saves the current settings there). When the
  bar is empty the display goes back to the program in use.
- UTILITY (v0.5, owner's manual): each press of UTILITY goes to the next
  page, after the last one back to normal. The UTILITY LED is lit; STORE,
  RECALL and memory selection are blocked.
  1. EDIT TITLE (memories 31-90): PARAMETER = cursor left, BALANCE = cursor
     right, value up/down = character. On 1-30: "#1~#30 READ ONLY".
  2. MIDI CONTROL "BANK:A  ch= 1": value keys = bank A-D, memory keys =
     channel OFF / 1-16 / OMNI. Default: bank A OMNI, B-D OFF.
  3. MIDI PGM CHANGE "PGM 12 = MEM 4" (bank chosen on page 2): value keys =
     program 1-128, memory keys = memory 1-90. Default PGM n = MEM n.
  4. F.SW MEMORY RCL "RANGE  1 TO 30": value keys = first, memory keys =
     last memory. First > last = backwards.
- FOOT TRIGGER key (v0.5): on/off with its LED. On: the MEMORY TRIGGER jack
  (click on it, or the host parameter TRIGGER) triggers GATE, COMPRESSOR,
  REVERB & GATE, FREEZE, TRIGGERED PAN, DELAY VIBRATO. Off: the jack recalls
  the next memory of the F.SW range (wraps around).
- LEDs as on the unit: PARAMETER (parameter pages), BALANCE (BALANCE /
  OUT LVL pages), UTILITY, FOOT TRIGGER, BYPASS.
- Level meter: 7 LEDs, 4 green, 1 orange, 2 red, at -30, -20, -15, -10,
  -6, -3, 0 dB (scale of the unit).
- INPUT: 8 = unity, 10 = about +10 dB (owner's manual).
- Lookahead (v0.5): GATE (18), COMPRESSOR (19) and TRIGGERED PAN (28) run
  100 ms late, so a negative TRG DLY opens the envelope before the attack
  that fired it, like the hardware. The host is told the extra latency
  while one of these programs is in use. FREEZE A/B use a pre-roll buffer
  for the same purpose.
- POWER: a new instance opens switched off (projects keep their saved
  state). Off = dry signal. On: display test and about 1 s of dry signal,
  then the effect fades in.
- Levels: since v0.8 every program has the level of the unit (measured in
  ROM mode; up to v0.7 the modulation, pitch and trigger programs were
  compensated to sound as loud as the input). The VINTAGE 16-bit converters
  have 12 dB of headroom.
  The dry signal keeps the stereo image; a signal on one channel only is
  not halved on its way into the (mono) effect.
- Window: fixed size 1211x400. On Linux the host window is also made
  non-resizable when it holds only the editor (Carla 2.5 ignores the VST3
  flag). Switched off, key labels, arrows, lines and jack rings turn grey.
- VINTAGE mode (default): wet path at 31.25 kHz, 12 kHz band limit, 16 bit.
  HI-FI: same algorithms at the host rate. Latency reported to the host.
- MIDI: program change through the bank tables (channel filter per bank);
  note on/off on accepted channels for PITCH A/D, FREEZE and the programs
  with MIDI TRG = ON.
- All parameters are host-automatable; the 90 memories are host programs.
- Settings: the gear at the bottom right of the display window opens them
  inside the plugin window (v0.9; the rack slots no longer do): CONVERTERS
  VINTAGE / HI-FI, ROM MODE, A/B LISTENING, export / import of the user
  memories 31-90 and UTILITY settings as JSON, About.
- VINTAGE (v0.9): the dry part of BALANCE goes through the converters too, as
  on the unit, where it is mixed inside the effect processor (12 kHz band).

## Built-in engine v0.7: measured against the ROM mode

The programs below were re-modelled with an A/B bench (`tests/AbBench.cpp`):
the built-in engine and the ROM mode run the same programs at 31.25 kHz on
impulses, noise, stepped sine sweeps and bursts, and their levels, responses,
decay times, reflections and delay taps are compared. No firmware data is
used: the built-in engine has its own structures, with laws fitted to the
measurements.

- DELAY L,R: one delay memory read at two taps; both feedbacks return to the
  same input (Lch F.B also gives echoes on the right). Both F.B high makes the
  loop unstable and the memory saturates, as on the unit. STEREO ECHO: two
  separate loops. HIGH filters each tap (output and feedback).
- PARAMETRIC EQ: HPF / LPF of first order (6 dB/octave, -3 dB at the set
  frequency); MID / HI peaking filters keep the displayed Q on boost and cut.
- REV 1-4, REVERB & GATE: two early reflections at fixed times after DELAY,
  then a diffuse tail; decay time against REV TIME and HIGH as on the unit
  (low band = REV TIME up to 5 s, longer times compressed), HPF / LPF on the
  tail only.
- EARLY REF. 1: 13 reflections per side, spacing by TYPE and ROOM SIZE,
  LIVENESS as on the unit. EARLY REF. 2, GATE REVERB, REVERSE GATE: the same
  with a dense diffusion (same energy). The reflection patterns are generated
  by MFX90 (they are not the unit's tables), so the fine comb colour differs.
- Panel values as on the unit: filter frequencies in 1/6-octave steps (32,
  35, 40, 45 Hz ...), REV TIME steps (0.1 s to 5 s, 0.5 s to 10 s, 1 s to
  20 s, 5 s to 95 s, 99 s), RELEASE of REVERB & GATE in the 52 steps of the
  unit, delays by 0.1 ms. Projects, memories and JSON banks of v0.6 are
  converted (same frequencies).

## Built-in engine v0.8: the other programs

Same bench, new measurements: an impulse train tracks every voice of the
modulated programs (delay, depth, rate and phase of the LFO, gain and AM), a
sine shows the envelope and the sidebands of the modulation, noise the
averaged response; the pitch programs are compared on the tones and spurious
of a sine, the level and the arrival of a burst; the triggered programs on the
gain envelope of each output after a burst.

- Modulation (FLANGE A/B, CHORUS A/B, PHASING, TREMOLO, SYMPHONIC, AUTO PAN,
  DELAY VIBRATO): one engine like the unit's: two delay memories, up to six
  voices read with linear interpolation, a fast LFO and a slow one (a tenth
  of the rate, TREMOLO / SYMPHONIC), AM per voice and a fixed output mix.
  Rates, depths, voice delays and phases follow the conversion laws of the
  firmware (the LFO runs about 5 % below the displayed rate, as on the unit).
  FLANGE feeds back its output through a fixed two-tap smoothing.
- PITCH CHANGE A/B/C: the shifter of the unit (41 ms ramps, triangle
  crossfades, speed rounded as the firmware); B mixes both voices at -3 dB on
  both outputs, C one voice per side. PITCH D: see the limits below.
- GATE, COMPRESSOR, TRIGGERED PAN, REVERB & GATE, DELAY VIBRATO: trigger on
  the input sample against TRG LEVEL (99 / 100 never fire) with TRG MSK,
  linear envelopes with the panel times, keys timed as the firmware does
  (GATE: ATTACK + DECAY + HOLD after the trigger, a trigger in the hold
  restarts it; COMPRESSOR: ATTACK + HOLD, unity gain at rest; REVERB & GATE:
  closed until a trigger, HOLD then RELEASE; TRIGGERED PAN: start side in
  ATTACK then out in PANNING, end side in ATTACK + PANNING then RELEASE,
  L/R BALANCE scales L or R; DELAY VIBRATO: a trigger stops the vibrato,
  VIB DLY later it comes back in VIB RISE).
- Panel values checked on the display of the firmware: TRG MSK, ATTACK,
  DECAY, RELEASE, PANNING and VIB RISE in the 52 steps of the unit (5 ms ..
  32 s); HOLD and VIB DLY by 1 ms up to 30 s; TRG DLY, FREEZE START / END by
  1 ms; PITCH B 1 DLY up to 391.0 ms. Host automation of these parameters
  walks through the steps of the unit (as REV TIME since v0.7).

ROM mode (v0.8): the envelope model was corrected. The firmware writes the
INDEX of the panel time (not milliseconds) and the CPU keys the envelopes as
described above; the ROM mode now follows it (the COMPRESSOR is no longer
silent until the first trigger, the gate of REVERB & GATE closes). The
TREMOLO / SYMPHONIC slow LFO and the 8-bit range of the modulation values were
corrected too. Details and the remaining assumptions: firmware notes and
`spx90core/README.md`.

Bench: `AB=1 MFX90_TEST_ROM=/path/to/rom.bin MFX90Test` prints the full report
(600 comparisons, all within tolerance in v0.8); `AB=<text>` runs the cases
whose name contains the text. The normal test run with a ROM includes a
reduced set (150 comparisons).
Limits: the response of the early reflections is compared in octave bands;
PITCH CHANGE D in ROM mode is an incomplete model (irregular taps, strong
window sidebands), so the built-in engine uses the shifter of PITCH A at the
level of the ROM mode and the bench compares only level and main tone;
FREEZE A/B are not compared (in ROM mode the playback comes out about 20 dB
low with a level ramp, an open point of the emulation): the built-in FREEZE
is the functional sampler of v0.5.

## v0.9: whole-plugin comparison

`PLUGIN_AB=<program | all> [PLUGIN_AB_HIFI=1] [PLUGIN_AB_VERBOSE=1]
MFX90_TEST_ROM=/path/to/rom.bin MFX90Test`: two plugin instances with the ROM at
48 kHz on the same program, one listening to A, one to B; white noise at
-20 dBFS for 8 s; output / input in 1/3-octave bands per channel, time-domain
difference B - A and lag (`tests/plugin_ab_v0.9.txt`). In VINTAGE: DELAY,
ECHO, CHORUS, PHASING, TREMOLO, SYMPHONIC, AUTO PAN, PEQ, PITCH A -36..-57 dB
of difference (the same waveform), GATE -25 dB, COMPRESSOR -17, DELAY VIBRATO
-17, TRIGGERED PAN -7; reverbs and early reflections within about 1 dB per
band on average (different structure, the waveform differs); PITCH D differs
(known). Found and fixed with it: PITCH CHANGE C L FINE is +8 (was +10), the
dry part of BALANCE in VINTAGE, the base delay of the pitch shifters (DLY + 1).
GATE / COMPRESSOR / TRIGGERED PAN: the wet signal comes as late as on the
unit (4.1 ms + |TRG DLY| when negative), against the dry signal and the host
timeline, with or without the ROM; the fixed lookahead of the built-in engine
stays in the reported latency.

## v0.9: CPU use

The editor repainted the whole window 30 times per second, rescaling the 2x / 4x
background each time (about 4 ms per frame at 1x, 15 ms at 2x in software
rendering: up to 45 % of one core with a HiDPI scale, more in a VM without a
GPU). Now the static layer is rendered once at the physical pixel scale and
the timer repaints only the regions that changed (meter, LEDs, digits, LCD,
knob): full frame 0.3 ms at 1x, 1.2 ms at 2x, nothing when nothing changes
(`EDITOR_BENCH=1 MFX90Test`). Audio cost (`CPU_BENCH=1 [MFX90_TEST_ROM=...]
MFX90Test`, % of one core at 48 kHz): built-in engine 0.1-1 %, ROM mode about
3 % (firmware emulation plus engine B for the A/B switch).

## Next stages

- 0.9 beta (this version): A/B listening with the sheet, tests in Carla and
  on Windows (GitHub workflow); then the preset refinement: LCD parameter
  names with dots ("MOD. FRQ"), LCD text format of the built-in engine as on
  the unit, sound of each algorithm by ear; maybe PITCH D and FREEZE in ROM
  mode.

## Assumptions (to verify by ear / manual)

- TRIGGER LEVEL (v0.6, measured on the firmware): about 0.66 dB per step, a
  higher level needs a louder signal; 1 = -60 dBFS, about 82 = 0 dBFS (both
  engines): `dsp::triggerThreshold()` in Source/DSP.h. v0.5 had it reversed.
- ROM mode: the parts of the hardware that the firmware cannot reveal are
  modelled by reasonable choices, listed in spx90core/README.md (envelope
  times, LFO wave, AM depth scale, behaviour during a program change).
- Early reflection patterns (own generator, measured statistics of the
  unit): `EarlyRef::makePattern()` in Algorithms.cpp.
- Envelopes (v0.8, both engines): linear segments with the displayed times;
  "held" (gate, compressor, R&G) or "one shot" (TRIGGERED PAN, the decay part
  of the gate) as deduced from the firmware; not verifiable without the unit.
- LFO wave sine, AM depth scale and 8-bit saturation of the modulation
  values: assumptions of the ROM mode followed by the built-in engine.
- FREEZE A/B: functional sampler (record, overdub, play, START / END, pitch).
- Footswitch / MIDI triggers on lookahead programs: positive TRG DLY only
  (they cannot see the future).
- Value tables of the panel: `choiceList()` and `valueTable()` in
  Source/Params.cpp (v0.7: checked on the display of the firmware).

## Build (Linux)

Needs CMake 3.25+, GCC 11+ and the JUCE Linux packages:

    sudo dnf install cmake gcc-c++ alsa-lib-devel libX11-devel libXrandr-devel \
        libXinerama-devel libXcursor-devel libXext-devel freetype-devel fontconfig-devel

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j

Result: `build/MFX90_artefacts/Release/VST3/MFX90.vst3` and
`build/MFX90_artefacts/Release/Standalone/MFX90`.
CLAP: add `-DMFX90_ENABLE_CLAP=ON`. Offline tests: `-DMFX90_BUILD_TESTS=ON`,
then run `build/MFX90Test_artefacts/Release/MFX90Test`; with
`MFX90_TEST_ROM=/path/to/rom.bin` it also checks the ROM mode. The tests never
read or write the user files in ~/.config/MFX90. The emulation core builds and
tests on its own too: see `spx90core/README.md`.

## Build (Windows)

JUCE 8 no longer supports MinGW, so the Windows build needs Visual Studio
2022 (Community is free) or the GitHub workflow below:

    cmake -B build -G "Visual Studio 17 2022"
    cmake --build build --config Release

GitHub: `.github/workflows/build.yml` builds Linux and Windows on every push
(free for public repositories). The binaries are in the run page, section
"Artifacts".

## Install

Linux:

    mkdir -p ~/.vst3 && cp -r MFX90.vst3 ~/.vst3/

Windows: copy `MFX90.vst3` to `C:\Program Files\Common Files\VST3\`.
