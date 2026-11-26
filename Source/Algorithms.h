#pragma once
#include "Programs.h"
#include "DSP.h"
#include <memory>

namespace mfx
{
// what an algorithm receives for one block
struct Ctx
{
    const float* p = nullptr;     // all algorithm parameter values, indexed by PID
    int variant = 0;              // ProgramDef::variant
    bool trigger = false;         // FOOT TRIGGER key / jack / host TRIGGER (rising edge)
    int noteOn = -1;              // last MIDI note-on of the block (-1 = none)
    bool noteOff = false;         // a MIDI note-off arrived in the block
    int actions = 0;              // FREEZE page actions (bit 0 record, 1 overdub, 2 play)
    float level = 1.0f;           // scale of the signal against the host (VINTAGE headroom):
                                  // trigger thresholds are host dBFS
};

enum ActionBits { actRecord = 1, actOverdub = 2, actPlay = 4 };

class Algorithm
{
public:
    virtual ~Algorithm() = default;
    virtual void allocate (double maxRate) = 0;           // may allocate
    virtual void setRate (double sr) { fs = sr; }          // no allocation
    virtual void reset() = 0;                             // no allocation
    // mono in -> stereo out, n samples at the current rate (wet signal only)
    virtual void process (const float* in, float* outL, float* outR, int n, const Ctx& c) = 0;
    // fixed delay of the wet signal in ms (lookahead of triggered programs)
    virtual int lookaheadMs() const { return 0; }
    // v0.9, A/B listening: put the LFOs in step with the oscillators of the ROM mode.
    // chPhase = phase (0..1) of the oscillator of each of the 16 MOD channels.
    virtual void syncLfo (const double* /*chPhase*/) {}

protected:
    double fs = 31250.0;
};

std::unique_ptr<Algorithm> createAlgorithm (Algo a);

// MIDI note of a BASE KEY choice index (0 = OFF -> -1). Yamaha numbering: C3 = 60.
int baseKeyNote (int keyIndex);
}
