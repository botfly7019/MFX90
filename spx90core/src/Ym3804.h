// YM3804 (DSP) model v4 - port of dspemu4.py (all SPX90 DSP blocks).
// Part of MFX90 (c) botfly7019, GPLv3. Field meanings: see spx90_firmware_notes.md.
#pragma once
#include "Ym3807.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace spx90 {

class Ym3804
{
public:
    Ym3804();
    // image: 0x240 bytes as in CPU RAM 0x4900 (5 planes x 64, 64 ADR words, 64 COEF words).
    void setImage (const uint8_t* image576);
    void clearMemory();
    // true while the firmware's DRAM clear program is loaded (program change in progress)
    bool isClearing() const { return clearing; }
    // One sample (31.25 kHz). The SPX90 has a mono input. Returns main L / R and the
    // secondary output (p3 0x08: feeds the trigger level detector).
    void process (double in, Ym3807& mod, double& outL, double& outR, double& outAux);
    // diagnostics: active coefficient (1.0 = 4096) and address word of a step
    double coefficient (int step) const { return coef[(std::size_t) (step & 63)]; }
    uint16_t address (int step) const { return adr[(std::size_t) (step & 63)]; }

private:
    std::array<std::array<uint8_t, 64>, 5> p {};
    std::array<uint16_t, 64> adr {};
    std::array<double, 64> coef {};
    std::array<double, 16> temp {};
    std::array<double, 8> R {};
    std::vector<double> mem;
    std::array<double, 64> pendVal {};
    std::array<bool, 64> pendHas {};
    double acc = 0, mdLast = 0, yreg = 0, frc = 0;
    int adrs = 0;
    uint16_t counter = 0;
    // firmware DRAM clear (see setImage): memory writes store 0 while it runs
    bool clearing = false;
};

} // namespace spx90
