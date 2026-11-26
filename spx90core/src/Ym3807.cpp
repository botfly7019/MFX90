// YM3807 (MOD) functional model v2 - see Ym3807.h. Part of MFX90 (c) botfly7019, GPLv3.
#include "Ym3807.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace spx90 {

namespace { inline int s8 (uint8_t b) { return b & 0x80 ? b - 256 : b; } }

// Envelope time of a raw register value (rows C / E / 5), in seconds.
// ASSUMPTION (not derivable from the ROM): the raw value is a time in ms.
static double envTime (uint8_t raw) { return raw * 0.001; }

// ---------------------------------------------------------------------------------------------
// v0.8 envelope model. Facts from the firmware (parameter -> register scans, key log):
// - rows C and E of the envelope channels hold an INDEX 0..51 of the time table the panel shows
//   (ATTACK, DECAY, RELEASE, PANNING, VIB RISE, TRG MSK all display 5 ms .. 32 s by index);
// - row 5 = level reached by the attack (GATE: DECAY LVL on ch8, the rest on ch9; COMPRESSOR:
//   127 - HOLD LEVEL; TRIGGERED PAN: L/R BALANCE), row 6 = offset, row D = signed depth
//   (COMPRESSOR: offset 0x7F, depth 0x81 = -127, so the gain is unity at rest);
// - the CPU keys the channels ON at the trigger and OFF after ATTACK + DECAY + HOLD (GATE),
//   ATTACK + HOLD (COMPRESSOR), HOLD (REVERB & GATE: output channel ch1) from the last trigger;
//   DELAY VIBRATO keys OFF at the trigger and ON after VIB DLY.
// ASSUMPTIONS (not verifiable without the hardware):
// - the time of a segment is the displayed time of the index, linear segments; row C of the
//   output channels (0, 1, 14, 15), which no parameter sets, keeps the v0.6 meaning (ms);
// - row F bit 0x10: the level holds while the key is on and goes to 0 in the time of row E
//   when it goes off (GATE ch8, COMPRESSOR ch8, outputs of REV / ER / PEQ / R&G, vibrato depth);
//   row F bit 0x20: static (no key); otherwise (GATE ch9, TRIGGERED PAN): one shot, attack
//   then decay in the time of row E, the key going off does not stop it;
// - format bit 0x10 (GATE ch9, 0x90): the value of the previous channel is added (the gate is
//   ch8 + ch9: attack to 100 %, decay to DECAY LVL, hold, release).
static bool gEnvV08 = std::getenv ("MFX90_ENV_V07") == nullptr;
void Ym3807::setEnvelopeModelV08 (bool on) { gEnvV08 = on; }
bool Ym3807::envelopeModelV08() { return gEnvV08; }

static double tableTime (uint8_t idx)
{
    // panel values of the envelope times (5 ms .. 32 s, 52 steps), seconds
    static const int ms[52] = { 5, 6, 7, 8, 9, 10, 13, 16, 19, 22, 26, 32, 38, 44, 52, 65, 75, 87, 105,
        131, 150, 175, 210, 260, 300, 350, 420, 525, 600, 700, 840, 1000, 1200, 1400, 1700, 2100, 2400,
        2800, 3400, 4200, 4800, 5600, 6700, 8400, 9600, 11000, 13000, 17000, 19000, 22000, 27000, 32000 };
    return ms[idx < 52 ? idx : 51] * 0.001;
}

void Ym3807::keyEvent (int c, int k)
{
    const std::size_t i = (std::size_t) c;
    const uint8_t f = reg (0xF, c);
    if (f & 0x20) return;                                   // static channel
    if (! (reg (4, c) & 0x40) && ! (f & 0x10)) return;      // plain LFO / delay channel
    const bool envCh = (reg (4, c) & 0x40) != 0 && c != 0 && c != 1 && c != 14 && c != 15;
    const bool outCh0 = c == 0 || c == 1 || c == 14 || c == 15;
    if (k && suppressKeyOn && ! outCh0 && ! (f & 0x10)) return;   // one-shot only
    if (k)
    {
        envTarget[i] = envCh ? reg (5, c) / 127.0 : 1.0;
        envStage[i] = 1;
        // output gates: row C keeps the meaning of the v0.6 model (raw value in ms, 0 = at once):
        // nothing on the panel sets it (0x16 on every program, 0x00 on R&G / PITCH / FREEZE)
        const bool outCh = c == 0 || c == 1 || c == 14 || c == 15;
        const double secs = outCh ? envTime (reg (0xC, c)) : tableTime (reg (0xC, c));
        envRate[i] = secs > 0.0 ? std::abs (envTarget[i] - level[i]) / (secs * fs) : 2.0;
    }
    else if (f & 0x10)
    {
        envStage[i] = 3;
        envRate[i] = level[i] / (tableTime (reg (0xE, c)) * fs);
    }
}

void Ym3807::reset()
{
    r.fill (0); osc.fill (2); out.fill (0.0); level.fill (0.0); key.fill (0); gate.fill (0);
    envRate.fill (0.0); envTarget.fill (0.0); envStage.fill (0); rampFrom.fill (-1.0);
    t = 0;
}

void Ym3807::setRegisters (const uint8_t* regs256)
{
    for (std::size_t i = 0; i < 256; ++i) r[i] = regs256[i];
    updateOscillators();
    for (int c = 0; c < 16; ++c) { level[(std::size_t) c] = reg (0xD, c) / 128.0; gate[(std::size_t) c] = 1; }
    if (gEnvV08)
        for (int c = 0; c < 16; ++c)
        {
            // static use: gated channels as if keyed on and sustaining
            const std::size_t i = (std::size_t) c;
            const bool envCh = (reg (4, c) & 0x40) != 0 && c != 0 && c != 1 && c != 14 && c != 15;
            level[i] = envCh ? reg (5, c) / 127.0 : 1.0;
            envStage[i] = 2; rampFrom[i] = -1.0;
        }
}

void Ym3807::writeRegister (uint8_t a, uint8_t v)
{
    const uint8_t old = r[a];
    r[a] = v;
    // v0.8: a new mode (row 4) or envelope flags (row F) start the channel's envelope from idle
    if (((a >> 4) == 4 || (a >> 4) == 0xF) && a >= 0x10 && old != v)
    {
        const std::size_t i = (std::size_t) (a & 15);
        if (i != 0 && i != 1 && i != 14 && i != 15) { level[i] = 0.0; envStage[i] = 0; }
    }
    if (a == 0x02)
    {
        // key of the channel selected by register 0x01 (GATE: keys on at the trigger, off
        // when the CPU ends it). Only the true envelope channels follow it, see tick().
        const int ch = r[0x01] & 15;
        const int was = key[(std::size_t) ch];
        key[(std::size_t) ch] = v & 1;
        gate[(std::size_t) ch] = v & 1;
        trigger (ch);
        if (gEnvV08 && was != (v & 1)) keyEvent (ch, v & 1);
    }
    const int row = a >> 4;
    if (row == 1 || row == 2 || row == 4) updateOscillators();
}

void Ym3807::settleEnvelopes()
{
    for (int c = 0; c < 16; ++c)
    {
        const std::size_t i = (std::size_t) c;
        const uint8_t f = reg (0xF, c);
        const bool envCh = (reg (4, c) & 0x40) != 0 && c != 0 && c != 1 && c != 14 && c != 15;
        if ((f & 0x10) && key[i]) { level[i] = envCh ? reg (5, c) / 127.0 : 1.0; envStage[i] = 2; }
        else { level[i] = 0.0; envStage[i] = 0; }
    }
}

double Ym3807::gainRamp (int c, double target)
{
    // static output gain: moves to D in the time of row C (raw value in ms, as the v0.6 model)
    const std::size_t i = (std::size_t) c;
    double g = out[i];
    const uint8_t rc = reg (0xC, c);
    const double step = rc > 0 ? 1.0 / (envTime (rc) * fs) : 2.0;
    if (rampFrom[i] < 0.0) { g = target; rampFrom[i] = 0.0; }
    else g = g < target ? std::min (target, g + step) : std::max (target, g - step);
    return g;
}

bool Ym3807::gateOf (int ch) const
{
    // mode bit 0x01 on an envelope channel: chained to the previous channel (ch1 follows
    // ch0, chF follows chE)
    while (ch > 0 && (reg (4, ch) & 0x41) == 0x41) --ch;
    return gate[(std::size_t) ch] != 0;
}

void Ym3807::trigger (int ch)
{
    (void) ch;   // attack / release follow the gate in tick()
}

void Ym3807::updateOscillators()
{
    for (int c = 0; c < 16; ++c)
    {
        const uint8_t mode = reg (4, c);
        const unsigned own = (unsigned) ((reg (2, c) << 8) | reg (1, c));
        int m;
        if (mode & 0x08)
        {
            m = c;
            while (m > 0 && (reg (4, m - 1) & 0x08) && ! (reg (4, m - 1) & 0x40)) --m;
        }
        else if (mode & 0x01)
        {
            // chained channel (tremolo / symphonic slow LFO). v0.8: the firmware writes the
            // slow speed only on ch3 and leaves the other chained channels at the default of
            // EA20 (row 1 = 0xFF, row 2 = 0); those follow the nearest preceding chained
            // channel that has a speed of its own, with their own phase (CPU intent: slow
            // voices ch3 / ch5 / ch7 at the phases of ch2 / ch4 / ch6). Before v0.8 they ran
            // their own oscillator at speed 0x00FF (7.6 Hz).
            const bool set = own != 0xFFFF && ! (c != 2 && reg (1, c) == 0xFF && reg (2, c) == 0x00);
            m = 2;
            if (set) m = c;
            else
                for (int k = c - 1; k > 2; --k)
                {
                    const unsigned s = (unsigned) ((reg (2, k) << 8) | reg (1, k));
                    if ((reg (4, k) & 0x41) == 0x01 && s != 0xFFFF && ! (reg (1, k) == 0xFF && reg (2, k) == 0x00)) { m = k; break; }
                }
        }
        else m = 2;
        osc[(std::size_t) c] = m;
    }
}

double Ym3807::phase (int c) const
{
    const int m = osc[(std::size_t) c];
    unsigned sp = (unsigned) ((reg (2, m) << 8) | reg (1, m));
    if (sp == 0xFFFF) sp = 0;
    double ph = (double) t * (double) sp / 1048576.0 + reg (3, c) / 64.0;
    return ph - std::floor (ph);
}

double Ym3807::oscillatorPhase (int c) const
{
    const int m = osc[(std::size_t) (c & 15)];
    unsigned sp = (unsigned) ((reg (2, m) << 8) | reg (1, m));
    if (sp == 0xFFFF) sp = 0;
    const double ph = (double) t * (double) sp / 1048576.0;
    return ph - std::floor (ph);
}

void Ym3807::tick()
{
    constexpr double twoPi = 6.283185307179586;
    for (int c = 0; c < 16; ++c)
    {
        const uint8_t mode = reg (4, c), fmt = reg (7, c);
        const int off = s8 (reg (6, c)), dep = reg (0xD, c);
        double v;
        // v0.8: key-driven level of the channel (envelope, gated output, vibrato depth)
        double env = 1.0;
        if (gEnvV08)
        {
            const std::size_t i = (std::size_t) c;
            double& e = level[i];
            const uint8_t f = reg (0xF, c);
            // a gated channel (row F 0x10) never holds a level with its key off, whatever the
            // order of the key and row writes of a program change
            if ((f & 0x10) && ! (f & 0x20) && ! key[i] && (envStage[i] == 1 || envStage[i] == 2))
            {
                envStage[i] = 3;
                envRate[i] = level[i] / (tableTime (reg (0xE, c)) * fs);
            }
            if (envStage[i] == 1)
            {
                e = e < envTarget[i] ? std::min (envTarget[i], e + envRate[i]) : std::max (envTarget[i], e - envRate[i]);
                if (std::abs (e - envTarget[i]) < 1.0e-12 || envRate[i] <= 0.0)
                {
                    e = envTarget[i];
                    if (f & 0x10) envStage[i] = 2;
                    else { envStage[i] = 3; envRate[i] = e / (tableTime (reg (0xE, c)) * fs); }
                }
            }
            else if (envStage[i] == 3)
            {
                e = std::max (0.0, e - envRate[i]);
                if (e <= 0.0) envStage[i] = 0;
            }
            env = (f & 0x20) || (! (mode & 0x40) && ! (f & 0x10)) ? 1.0 : e;
        }
        if (gEnvV08 && (mode & 0x40))
        {
            const bool outCh = c == 0 || c == 1 || c == 14 || c == 15;
            if (outCh)
            {
                // output / bypass gains: D / 128, faded in the time of row C when D changes
                // (static channels) or gated by the key (row F bit 0x10)
                double& g = out[(std::size_t) c];
                const double target = dep / 128.0;
                if (! (reg (0xF, c) & 0x10)) g = gainRamp (c, target);
                else g = gainRamp (c, target * env);    // D changes still fade (program change mute)
                continue;
            }
            v = (off + s8 (reg (0xD, c)) * env) / 128.0;
            if ((fmt & 0x10) && c > 0) v += out[(std::size_t) c - 1];
            out[(std::size_t) c] = std::clamp (v, 0.0, 255.0 / 128.0);
            continue;
        }
        if (mode & 0x40)
        {
            double& lv = level[(std::size_t) c];
            const double target = dep / 128.0;
            const uint8_t rc = reg (0xC, c);
            const bool outputGain = c == 0 || c == 1 || c == 14 || c == 15;
            if (outputGain && rc == 0) lv = target;
            else if (outputGain || gateOf (c))
            {
                // output / bypass gains (read by the DSP GAIN latches) ramp to D in the time
                // of row C (full scale, 0 = static); envelope channels do the same while their
                // gate is open (row C = ATTACK, 0 = instant)
                const double step = rc > 0 ? 1.0 / (envTime (rc) * fs) : 2.0;
                lv = lv < target ? std::min (target, lv + step) : std::max (target, lv - step);
            }
            else
            {
                // envelope released: towards 0 in the time of row 5
                const double T = envTime (reg (0x5, c));
                lv = T > 0.0 ? std::max (0.0, lv - 1.0 / (T * fs)) : 0.0;
            }
            v = lv;
        }
        else if ((fmt & 0xC0) == 0xC0)
        {
            const double ph = frozen ? 0.0 : phase (c);
            v = (mode & 0x20) ? 1.0 - std::fabs (2.0 * ph - 1.0) : ph;
        }
        else
        {
            double w = 0.0;
            if (! frozen)
            {
                const double x = phase (c);
                w = wave == Wave::Sine ? std::sin (twoPi * x) : (x < 0.5 ? 4.0 * x - 1.0 : 3.0 - 4.0 * x);
            }
            if (gEnvV08) w *= env;     // DELAY VIBRATO: depth gated by the key (row F 0x10)
            if (fmt & 0x80)
            {
                // AM (gain) channel. ASSUMPTION: depth scale x2, so that the largest depth the
                // firmware writes (0x3F) modulates fully around the offset 0x7F (row 5 = 0x80
                // on all AM channels may be this factor); with x1 a PAN at DEPTH 100 % would
                // move by 9 dB only
                v = (off + 2.0 * dep * w) / 128.0;
                if (v < 0.0) v = 0.0;
                if ((mode & 0x01) && c > 0) v += out[(std::size_t) c - 1] - s8 (reg (6, c - 1)) / 128.0;
                // v0.8 ASSUMPTION: the MOD outputs are 8-bit unsigned and saturate
                v = std::clamp (v, 0.0, 255.0 / 128.0);
            }
            else
            {
                v = 128.0 + off + dep * w;
                if ((mode & 0x01) && c > 0) v += out[(std::size_t) c - 1] - 128.0;
                // v0.8 ASSUMPTION: 8-bit unsigned delay offset (plus fraction), saturating. A
                // chained sum (SYMPHONIC: fast + slow LFO) can leave 0..255; before v0.8 a negative
                // value read the far end of the DSP memory
                v = std::clamp (v, 0.0, 255.0 + 255.0 / 256.0);
            }
        }
        out[(std::size_t) c] = v;
    }
    ++t;
}

} // namespace spx90
