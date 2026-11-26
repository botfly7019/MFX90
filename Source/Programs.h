#pragma once
#include "Params.h"

namespace mfx
{
enum class Algo
{
    Rev, Er, Delay, Echo, Flange, Chorus, Phasing, Tremolo, Symphonic, Gate, Comp, RevGate,
    PitchA, PitchB, PitchC, FreezeA, FreezeB, AutoPan, TrigPan, Vibrato, Peq, Count
};

struct Page
{
    int pid;                 // parameter, or ACT_RECORD / ACT_OVERDUB / ACT_PLAY
    const char* lcd;         // name on LCD line 2
};

struct ProgramDef
{
    juce::String name;
    Algo algo;
    int variant;             // variations inside one algorithm (ER tables)
    std::vector<Page> pages; // order of the PARAMETER key
    std::vector<std::pair<int, float>> values;  // factory values (choice = index)
    float balance = 100.0f, output = 100.0f;
    float makeupDb = 0.0f;   // wet level compensation (measured, v0.3)
};

constexpr int numRom = 30;
constexpr int numMemories = 90;

const ProgramDef& programDef (int number);   // 1..30

// one memory of the unit (ROM 1-30 or user 31-90)
struct Memory
{
    int base = 1;                                // ROM program it is built on (algorithm)
    juce::String title;                          // up to 16 characters
    std::vector<std::pair<int, float>> values;   // values of the parameters of that program
    float balance = 100.0f, output = 100.0f;

    juce::ValueTree toTree (int number) const;
    static Memory fromTree (const juce::ValueTree& t);
};

Memory romMemory (int number);                   // factory memory 1..30
}
