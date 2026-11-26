// SPX90 machine: HD6303 running the original firmware (user-supplied ROM) driving the
// YM3804 DSP and YM3807 MOD models through the same serial protocol as the hardware.
// Part of MFX90 (c) botfly7019, GPLv3. No Yamaha code or data is contained here.
#pragma once
#include "Hd6303.h"
#include "Ym3804.h"
#include "Ym3807.h"
#include <array>
#include <string>
#include <vector>

namespace spx90 {

class Spx90 : public Bus
{
public:
    static constexpr double kSampleRate = 31250.0;

    Spx90();
    // ROM image: 32768 bytes (EPROM 27256 dump). Returns false if the size is wrong.
    bool loadRom (const std::vector<uint8_t>& rom);
    bool hasRom() const { return romLoaded; }
    void reset();

    // Battery-backed RAM 0x4000-0x5FFF (memories 31-90, utility settings).
    static constexpr int kBatteryBase = 0x4000, kBatterySize = 0x2000;
    // Power-on: everything is cleared except the battery-backed RAM, which is loaded from
    // 'battery' (kBatterySize bytes) or left empty if null (the firmware then reports
    // LOW BATTERY; hold the MEMORY INITIALIZE keys during boot to restore the memories).
    void powerOn (const uint8_t* battery);
    void copyBatteryRam (uint8_t* dst) const;

    // One sample at 31.25 kHz (mono in, stereo out). Runs the CPU for one sample period.
    void process (double in, double& outL, double& outR);
    // Runs only the CPU (no audio) for a number of samples' worth of time.
    void runCpu (int samples);

    // Front panel. Key matrix: two 8-bit rows as read at 0x2002 / 0x2004 (active low).
    void setKeyRow (int row, uint8_t activeLowBits) { keyRow[(std::size_t) (row & 1)] = activeLowBits; }
    std::string lcdLine (int line) const;
    // 16 characters of a display line, raw HD44780 codes (no allocation)
    void lcdRaw (int line, uint8_t* dst16) const;
    // MIDI IN (fixed queue, no allocation; bytes beyond the queue size are dropped)
    void midiIn (uint8_t byte);
    // Panel outputs as the firmware leaves them in RAM: 7-segment units / tens, LEDs,
    // output lines (bit 0x10 = analog bypass).
    uint8_t segUnits() const { return mem[0x401F]; }
    uint8_t segTens() const { return mem[0x4020]; }
    uint8_t leds() const { return mem[0x4021]; }
    uint8_t outputLines() const { return mem[0x4262]; }

    // CPU clock (E) in Hz; the firmware tick is 0x1000 E cycles.
    void setCpuClock (double hz) { eClock = hz; }
    // Trigger comparator threshold on the DSP secondary output (|aux| >= threshold).
    void setTriggerThreshold (double t) { trigThreshold = t; }

    // Test helpers: call a firmware routine at the main-loop top, direct RAM access.
    bool callRoutine (uint16_t addr, long maxInstructions = 3000000);
    bool runUntilPc (uint16_t pc, long maxInstructions);
    uint8_t* ram() { return mem.data(); }
    Hd6303& cpu() { return core; }
    Ym3804& dsp() { return dspChip; }
    Ym3807& mod() { return modChip; }
    long framesReceived() const { return frameCount; }
    // diagnostics: called for every serial frame [C0 C1 C2 C3] (null = off)
    using FrameObserver = void (*) (void* user, const uint8_t* frame4);
    void setFrameObserver (FrameObserver fn, void* user) { frameObserver = fn; frameUser = user; }

    // Bus
    uint8_t read (uint16_t addr) override;
    void write (uint16_t addr, uint8_t v) override;

private:
    std::vector<uint8_t> mem;
    Hd6303 core;
    Ym3804 dspChip;
    Ym3807 modChip;
    bool romLoaded = false;

    double eClock = 1000000.0, cycleDebt = 0.0;
    double trigThreshold = 1.0 / 4096.0;
    bool trigLatch = false;
    std::array<uint8_t, 2> keyRow { { 0xFF, 0xFF } };

    // serial link to DSP / MOD
    std::array<uint8_t, 4> frame {};
    int frameLen = 0;
    long frameCount = 0;
    FrameObserver frameObserver = nullptr;
    void* frameUser = nullptr;
    std::array<uint8_t, 0x240> dspImage {};
    std::array<uint8_t, 256> modRegs {};
    int dspBank = 0, dspAddr = 0;
    uint8_t dspHi = 0;
    bool imageDirty = false, modDirty = false;
    // ASSUMPTION (double-buffered microcode): a DSP image received over the serial link
    // becomes active as a whole once no DSP frame has arrived for kCommitQuiet samples
    // (the firmware uploads a new program while the output gains are already up).
    static constexpr int kCommitQuiet = 64;   // 2 ms
    int dspQuiet = 0;
    // ASSUMPTION (reload mute): while the firmware's DRAM clear program runs (program
    // change), the outputs are muted (2 ms down) and come back (10 ms) with the new program
    double reloadGain = 1.0;
    void onFrame();

    // HD44780
    std::array<uint8_t, 128> ddram {};
    int lcdAddr = 0;
    void lcdInstruction (uint8_t v);

    // SCI (MIDI in)
    static constexpr int kMidiQueue = 1024;
    std::array<uint8_t, kMidiQueue> midiQueue {};
    int midiHead = 0, midiCount = 0;
    uint8_t trcsr = 0x20, rdr = 0;
    int midiCountdown = 0;
    uint8_t port1 = 0xFF;

    void applyUpdates();
    void cpuCycles (int n);
};

} // namespace spx90
