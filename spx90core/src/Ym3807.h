// YM3807 (MOD) functional model v2 - port of ym3807v2.py.
// Part of MFX90 (c) botfly7019, GPLv3. Register meanings: see spx90_firmware_notes.md.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace spx90 {

class Ym3807
{
public:
    enum class Wave { Sine, Triangle };

    // regs: full 256-byte register file (CPU shadow at RAM 0x4D80). Static use (tests):
    // the envelope levels are set to their targets at once.
    void setRegisters (const uint8_t* regs256);
    // One register write from the CPU (serial frame), applied at once. Register 0x01 selects
    // a channel, bit 0 of register 0x02 is that channel's key: every CHANGE of it triggers.
    void writeRegister (uint8_t reg, uint8_t value);
    void reset();
    void setWave (Wave w) { wave = w; }
    void setStatic (bool s) { frozen = s; }
    // Advance one sample and compute the 16 channel outputs.
    void tick();
    double value (int ch) const { return out[(std::size_t) ch]; }
    uint8_t reg (int row, int ch) const { return r[(std::size_t) ((row << 4) | ch)]; }
    bool isFixed (int ch) const { return reg (4, ch) & 0x40; }
    uint8_t format (int ch) const { return reg (7, ch); }
    void resetPhase() { t = 0; }
    void setSuppressKeyOn (bool s) { suppressKeyOn = s; }
    // all envelopes to their key state at once (tests: clean start after a recall)
    void settleEnvelopes();
    int keyOf (int ch) const { return key[(std::size_t) (ch & 15)]; }
    double envLevel (int ch) const { return level[(std::size_t) (ch & 15)]; }
    // phase (0..1) of the oscillator that drives channel ch, without the channel's own
    // offset (row 3): what an engine that mirrors the LFOs needs to stay in step
    double oscillatorPhase (int ch) const;

private:
    std::array<uint8_t, 256> r {};
    std::array<int, 16> osc {};
    std::array<double, 16> out {};
    uint64_t t = 0;
    Wave wave = Wave::Sine;
    bool frozen = false;
    double phase (int ch) const;
    void updateOscillators();
    void trigger (int ch);

public:
    // v0.8 envelope model (see Ym3807.cpp); false = model of v0.6 / v0.7
    static void setEnvelopeModelV08 (bool on);
    static bool envelopeModelV08();
private:
    // envelope / ramp generators (mode bit 0x40)
    std::array<double, 16> level {};
    std::array<double, 16> envRate {}, envTarget {};
    std::array<uint8_t, 16> envStage {};      // 0 idle, 1 attack, 2 sustain, 3 decay / release
    void keyEvent (int ch, int k);
    std::array<double, 16> rampFrom {};
    bool suppressKeyOn = false;
    double gainRamp (int c, double target);
    std::array<uint8_t, 16> key {};
    std::array<uint8_t, 16> gate {};       // key XOR polarity (row F bit 0x20), set at the key write
    bool gateOf (int ch) const;
    double fs = 31250.0;
};

} // namespace spx90
