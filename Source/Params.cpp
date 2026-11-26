#include "Params.h"

namespace mfx
{
static const ParamDef defs[] = {
#define MFX_DEF(id, lcd, mn, mx, st, df, fmt, lst, dch) { #id, lcd, mn, mx, st, df, Fmt::fmt, List::lst, dch },
    MFX_PARAMS(MFX_DEF)
#undef MFX_DEF
};

static_assert (sizeof (defs) / sizeof (defs[0]) == NUM_ALGO_PARAMS, "parameter table size");

const ParamDef& paramDef (int pid)
{
    jassert (pid >= 0 && pid < NUM_ALGO_PARAMS);
    return defs[pid];
}

// ------------------------------------------------------------------ lists
// All value tables in one place, so they can be corrected later.
static juce::StringArray makeKeys()
{
    juce::StringArray s { "OFF" };
    const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int oct = 1; oct <= 6; ++oct)
        for (int n = 0; n < 12; ++n)
        {
            if (oct == 6 && n > 0) break;
            s.add (juce::String (names[n]) + juce::String (oct));
        }
    return s;
}

// v0.7: the unit uses ONE frequency scale in 1/6-octave steps for every filter parameter
// (checked on the panel of the firmware in ROM mode): index 0 = THRU (high-pass off),
// 1 = 32 Hz ... 52 = 11 kHz, 53 = THRU (low-pass off). Each list is a slice of it.
static const juce::StringArray& freqScale()
{
    static const juce::StringArray s { "THRU",
        "32Hz", "35Hz", "40Hz", "45Hz", "50Hz", "56Hz", "63Hz", "70Hz", "80Hz", "90Hz",
        "100Hz", "110Hz", "125Hz", "140Hz", "160Hz", "180Hz", "200Hz", "220Hz", "250Hz", "280Hz",
        "315Hz", "355Hz", "400Hz", "450Hz", "500Hz", "560Hz", "630Hz", "700Hz", "800Hz", "900Hz",
        "1.0kHz", "1.1kHz", "1.2kHz", "1.4kHz", "1.6kHz", "1.8kHz", "2.0kHz", "2.2kHz", "2.5kHz", "2.8kHz",
        "3.2kHz", "3.6kHz", "4.0kHz", "4.5kHz", "5.0kHz", "5.6kHz", "6.3kHz", "7.0kHz", "8.0kHz", "9.0kHz",
        "10.0kHz", "11.0kHz", "THRU" };
    return s;
}

static juce::StringArray scaleSlice (int first, int last)
{
    juce::StringArray r;
    for (int i = first; i <= last; ++i) r.add (freqScale()[i]);
    return r;
}

int scaleIndex (List l, int index)
{
    switch (l)
    {
        case List::Hpf:    return index;
        case List::Lpf:
        case List::PeqLpf: return 31 + index;
        case List::EqMid:  return 21 + index;
        case List::EqHi:   return 29 + index;
        default:           return -1;
    }
}

bool isFrequencyList (List l)
{
    return l == List::Hpf || l == List::Lpf || l == List::PeqLpf || l == List::EqMid || l == List::EqHi;
}

// lists of MFX90 up to v0.6 (1/3 octave), only to read old states
static const juce::StringArray& legacyList (List l)
{
    static const juce::StringArray none;
    static const juce::StringArray hpf { "THRU", "32Hz", "40Hz", "50Hz", "63Hz", "80Hz", "100Hz",
        "125Hz", "160Hz", "200Hz", "250Hz", "315Hz", "400Hz", "500Hz", "630Hz", "800Hz", "1.0kHz" };
    static const juce::StringArray lpf { "1.0kHz", "1.2kHz", "1.4kHz", "1.6kHz", "1.8kHz", "2.0kHz",
        "2.2kHz", "2.5kHz", "2.8kHz", "3.2kHz", "3.6kHz", "4.0kHz", "4.5kHz", "5.0kHz", "5.6kHz",
        "6.3kHz", "7.0kHz", "8.0kHz", "9.0kHz", "10.0kHz", "11.0kHz", "THRU" };
    static const juce::StringArray peqLpf { "1.0kHz", "1.2kHz", "1.4kHz", "1.6kHz", "1.8kHz", "2.0kHz",
        "2.2kHz", "2.5kHz", "2.8kHz", "3.2kHz", "3.6kHz", "4.0kHz", "4.5kHz", "5.0kHz", "5.6kHz",
        "6.3kHz", "7.0kHz", "8.0kHz", "9.0kHz", "10.0kHz", "THRU" };
    static const juce::StringArray eqMid { "315Hz", "400Hz", "500Hz", "630Hz", "800Hz", "1.0kHz",
        "1.2kHz", "1.6kHz", "2.0kHz", "2.5kHz", "3.2kHz", "4.0kHz" };
    static const juce::StringArray eqHi { "800Hz", "1.0kHz", "1.2kHz", "1.6kHz", "2.0kHz", "2.5kHz",
        "3.2kHz", "4.0kHz", "5.0kHz", "6.3kHz", "8.0kHz" };
    switch (l)
    {
        case List::Hpf:    return hpf;
        case List::Lpf:    return lpf;
        case List::PeqLpf: return peqLpf;
        case List::EqMid:  return eqMid;
        case List::EqHi:   return eqHi;
        default:           return none;
    }
}

int migrateListIndex (List l, int oldIndex)
{
    if (! isFrequencyList (l)) return oldIndex;
    const auto& old = legacyList (l);
    const int i = choiceIndex (l, old[juce::jlimit (0, old.size() - 1, oldIndex)]);
    return i >= 0 ? i : 0;
}

const juce::StringArray& choiceList (List l)
{
    static const juce::StringArray none;
    static const juce::StringArray hpf = scaleSlice (0, 31);     // THRU, 32 Hz .. 1.0 kHz
    static const juce::StringArray lpf = scaleSlice (31, 53);    // 1.0 kHz .. 11 kHz, THRU
    static const juce::StringArray peqLpf = scaleSlice (31, 53);
    static const juce::StringArray erType { "HALL", "RANDOM", "REVERSE", "PLATE" };
    static const juce::StringArray offOn { "OFF", "ON" };
    static const juce::StringArray keys = makeKeys();
    static const juce::StringArray dir { "L->R", "R->L", "L<->R" };
    static const juce::StringArray recMode { "MANUAL", "AUTO" };
    static const juce::StringArray eqMid = scaleSlice (21, 43);  // 315 Hz .. 4.0 kHz
    static const juce::StringArray eqHi = scaleSlice (29, 49);   // 800 Hz .. 8.0 kHz

    switch (l)
    {
        case List::Hpf:     return hpf;
        case List::Lpf:     return lpf;
        case List::PeqLpf:  return peqLpf;
        case List::ErType:  return erType;
        case List::OffOn:   return offOn;
        case List::Key:     return keys;
        case List::Dir:     return dir;
        case List::RecMode: return recMode;
        case List::EqMid:   return eqMid;
        case List::EqHi:    return eqHi;
        case List::None:    break;
    }
    return none;
}

int choiceIndex (List l, const juce::String& text)
{
    return choiceList (l).indexOf (text);
}

float listFrequency (List l, int index)
{
    const auto& s = choiceList (l);
    if (index < 0 || index >= s.size()) return 0.0f;
    const auto t = s[index];
    if (t == "THRU") return 0.0f;
    if (t.endsWith ("kHz")) return t.dropLastCharacters (3).getFloatValue() * 1000.0f;
    if (t.endsWith ("Hz"))  return t.dropLastCharacters (2).getFloatValue();
    return 0.0f;
}

// ------------------------------------------------------------------ text
static juce::String signedInt (int v)
{
    return v > 0 ? "+" + juce::String (v) : juce::String (v);
}

juce::String formatValue (int pid, float v)
{
    const auto& d = paramDef (pid);
    const int iv = juce::roundToInt (v);
    switch (d.fmt)
    {
        case Fmt::Sec:    return juce::String (v, 1) + "s";
        case Fmt::Ms1:    return juce::String (v, 1) + "ms";
        case Fmt::MsInt:  return juce::String (iv) + "ms";
        case Fmt::SMsInt: return signedInt (iv) + "ms";
        case Fmt::Hz:     return juce::String (v, 1) + "Hz";
        case Fmt::Pct:    return juce::String (iv) + "%";
        case Fmt::SPct:   return signedInt (iv) + "%";
        case Fmt::R1:
        case Fmt::F1:     return juce::String (v, 1);
        case Fmt::Int:    return juce::String (iv);
        case Fmt::SInt:   return signedInt (iv);
        case Fmt::Db:     return signedInt (iv) + "dB";
        case Fmt::Choice: return choiceList (d.list)[juce::jlimit (0, choiceList (d.list).size() - 1, iv)];
    }
    return {};
}

// v0.7: value steps of the panel as the unit shows them (checked on the firmware display)
static std::vector<float> makeRevTimes()
{
    std::vector<float> t;
    for (int i = 3; i <= 50; ++i) t.push_back ((float) i * 0.1f);            // 0.3 .. 5.0 s by 0.1
    for (int i = 11; i <= 20; ++i) t.push_back ((float) i * 0.5f);           // 5.5 .. 10 s by 0.5
    for (int i = 11; i <= 20; ++i) t.push_back ((float) i);                  // 11 .. 20 s by 1
    for (int i = 25; i <= 95; i += 5) t.push_back ((float) i);               // 25 .. 95 s by 5
    t.push_back (99.0f);
    return t;
}

const std::vector<float>& valueTable (int pid)
{
    static const std::vector<float> none;
    static const std::vector<float> revTimes = makeRevTimes();
    // envelope times (v0.8, checked on the display of the firmware: TRG MSK, ATTACK, DECAY,
    // RELEASE, PANNING, VIB RISE): 52 values, 5 ms .. 32 s
    static const std::vector<float> envTimes { 5, 6, 7, 8, 9, 10, 13, 16, 19, 22, 26, 32, 38, 44, 52, 65,
        75, 87, 105, 131, 150, 175, 210, 260, 300, 350, 420, 525, 600, 700, 840, 1000, 1200, 1400,
        1700, 2100, 2400, 2800, 3400, 4200, 4800, 5600, 6700, 8400, 9600, 11000, 13000, 17000, 19000,
        22000, 27000, 32000 };
    switch (pid)
    {
        case rev_time: case rg_time: return revTimes;
        case rg_rel:
        case gt_tmsk: case gt_atk: case gt_dcy: case gt_rel:
        case cp_tmsk: case cp_atk: case cp_rel:
        case tp_tmsk: case tp_atk: case tp_pan: case tp_rel:
        case vb_rise:                return envTimes;
        default:                     return none;
    }
}

int tableIndex (int pid, float v)
{
    const auto& t = valueTable (pid);
    int best = -1;
    float err = 1.0e30f;
    for (int i = 0; i < (int) t.size(); ++i)
        if (std::abs (t[(size_t) i] - v) < err) { err = std::abs (t[(size_t) i] - v); best = i; }
    return best;
}

int romWordOf (int pid, float v)
{
    const auto& d = paramDef (pid);
    if (d.fmt == Fmt::Choice)
    {
        const int i = juce::roundToInt (v);
        const int s = scaleIndex (d.list, i);
        return s >= 0 ? s : i;
    }
    if (! valueTable (pid).empty())
        return tableIndex (pid, v) + (pid == rev_time || pid == rg_time ? 3 : 0);
    switch (d.fmt)
    {
        case Fmt::Sec: case Fmt::Ms1: case Fmt::R1: case Fmt::F1: case Fmt::Hz: return juce::roundToInt (v * 10.0f);
        default: return juce::roundToInt (v);
    }
}

float valueOfRomWord (int pid, int w)
{
    const auto& d = paramDef (pid);
    if (d.fmt == Fmt::Choice)
    {
        const int n = choiceList (d.list).size();
        if (isFrequencyList (d.list))
            for (int i = 0; i < n; ++i)
                if (scaleIndex (d.list, i) == w) return (float) i;
        return (float) juce::jlimit (0, juce::jmax (0, n - 1), w);
    }
    const auto& t = valueTable (pid);
    if (! t.empty())
    {
        const int i = w - (pid == rev_time || pid == rg_time ? 3 : 0);
        return t[(size_t) juce::jlimit (0, (int) t.size() - 1, i)];
    }
    float v;
    switch (d.fmt)
    {
        case Fmt::Sec: case Fmt::Ms1: case Fmt::R1: case Fmt::F1: case Fmt::Hz: v = (float) w * 0.1f; break;
        default: v = (float) w; break;
    }
    return juce::jlimit (d.min, d.max, v);
}

static float stepSize (const ParamDef& d, float v)
{
    const float a = std::abs (v);
    switch (d.fmt)
    {
        case Fmt::Sec:    return a < 10.0f ? 0.1f : 1.0f;
        case Fmt::Ms1:    return 0.1f;    // v0.7: the unit steps every delay by 0.1 ms
        case Fmt::MsInt:                  // v0.8: HOLD, VIB DLY, START / END and every TRG DLY step
        case Fmt::SMsInt: return 1.0f;    // by 1 ms on the unit (the other times follow the table)
        default:          return d.step > 0.0f ? d.step : 1.0f;
    }
}

float stepValue (int pid, float v, int dir)
{
    const auto& d = paramDef (pid);
    if (d.fmt == Fmt::Choice)
        return (float) juce::jlimit (0, choiceList (d.list).size() - 1, juce::roundToInt (v) + dir);
    const auto& t = valueTable (pid);
    if (! t.empty())
        return t[(size_t) juce::jlimit (0, (int) t.size() - 1, tableIndex (pid, v) + dir)];

    // step size taken on the side we are moving to
    const float st = stepSize (d, dir > 0 ? v + 1.0e-4f : v - 1.0e-4f);
    float nv = v + (float) dir * st;
    nv = std::round (nv / st) * st;                     // snap to the grid
    return juce::jlimit (d.min, d.max, nv);
}

// ------------------------------------------------------------------ layout
static juce::String groupName (const juce::String& id)
{
    const auto p = id.upToFirstOccurrenceOf ("_", false, false);
    static const std::map<juce::String, juce::String> g {
        { "rev", "REV" }, { "er", "EARLY REF" }, { "dl", "DELAY" }, { "ec", "ECHO" },
        { "fl", "FLANGE" }, { "ch", "CHORUS" }, { "ph", "PHASING" }, { "tr", "TREMOLO" },
        { "sy", "SYMPHONIC" }, { "gt", "GATE" }, { "cp", "COMPRESSOR" }, { "rg", "REV&GATE" },
        { "pa", "PITCH A/D" }, { "pb", "PITCH B" }, { "pc", "PITCH C" }, { "fa", "FREEZE A" },
        { "fb", "FREEZE B" }, { "pn", "AUTO PAN" }, { "tp", "TRG PAN" }, { "vb", "VIBRATO" },
        { "eq", "PEQ" } };
    auto it = g.find (p);
    return it != g.end() ? it->second : p.toUpperCase();
}

static juce::NormalisableRange<float> rangeFor (int pid, const ParamDef& d)
{
    if (! valueTable (pid).empty())
    {
        // table of the unit: the host range walks through the entries evenly and the values
        // land on the steps of the unit
        auto from01 = [pid] (float, float, float p)
        {
            const auto& t = valueTable (pid);
            const float x = juce::jlimit (0.0f, 1.0f, p) * (float) (t.size() - 1);
            const int i = juce::jmin ((int) t.size() - 2, (int) x);
            return t[(size_t) i] + (x - (float) i) * (t[(size_t) i + 1] - t[(size_t) i]);
        };
        auto to01 = [pid] (float, float, float v)
        {
            const auto& t = valueTable (pid);
            if (v <= t.front()) return 0.0f;
            for (size_t i = 0; i + 1 < t.size(); ++i)
                if (v <= t[i + 1])
                    return ((float) i + (v - t[i]) / (t[i + 1] - t[i])) / (float) (t.size() - 1);
            return 1.0f;
        };
        auto snap = [pid] (float, float, float v) { return valueTable (pid)[(size_t) tableIndex (pid, v)]; };
        return juce::NormalisableRange<float> (d.min, d.max, from01, to01, snap);
    }
    juce::NormalisableRange<float> r (d.min, d.max, d.step);
    if (d.max - d.min >= 1000.0f)      r.setSkewForCentre (d.min + (d.max - d.min) * 0.01f);
    else if (d.fmt == Fmt::Sec)        r.setSkewForCentre (5.0f);
    else if (d.max >= 200.0f)          r.setSkewForCentre (d.max * 0.15f);
    else if (d.fmt == Fmt::Hz)         r.setSkewForCentre (2.0f);
    return r;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { gid::power, 1 }, "POWER", false));   // opens switched off
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { gid::input, 1 }, "INPUT",
        NormalisableRange<float> (0.0f, 10.0f, 0.1f), 8.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return String (v, 1); })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { gid::balance, 1 }, "BALANCE",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return String (roundToInt (v)) + "%"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { gid::output, 1 }, "OUTPUT",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return String (roundToInt (v)) + "%"; })));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { gid::bypass, 1 }, "BYPASS", false));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { gid::program, 1 }, "PROGRAM", 1, 90, 1));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { gid::trigger, 1 }, "TRIGGER", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { gid::vintage, 1 }, "VINTAGE", true,
        AudioParameterBoolAttributes().withStringFromValueFunction (
            [] (bool v, int) { return String (v ? "VINTAGE" : "HI-FI"); })));

    for (int pid = 0; pid < NUM_ALGO_PARAMS; ++pid)
    {
        const auto& d = paramDef (pid);
        const String name = groupName (d.id) + ": " + d.lcd;
        if (d.fmt == Fmt::Choice)
        {
            const auto& list = choiceList (d.list);
            const int def = jmax (0, list.indexOf (d.defChoice));
            layout.add (std::make_unique<AudioParameterChoice> (ParameterID { d.id, 1 }, name, list, def));
        }
        else
        {
            layout.add (std::make_unique<AudioParameterFloat> (ParameterID { d.id, 1 }, name, rangeFor (pid, d), d.def,
                AudioParameterFloatAttributes().withStringFromValueFunction (
                    [pid] (float v, int) { return formatValue (pid, v); })));
        }
    }
    // v0.9 (last, so the indices of the older parameters do not move): with a ROM loaded,
    // A = ROM mode, B = built-in engine on the same program (A/B listening)
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { gid::abEngine, 1 }, "A/B ENGINE",
        StringArray { "A: ROM", "B: BUILT-IN" }, 0));
    return layout;
}

float inputGain (float knob)
{
    if (knob <= 0.0f) return 0.0f;
    // owner's manual: INPUT 10 is about +10 dB
    const float db = knob >= 8.0f ? (knob - 8.0f) * 5.0f : 40.0f * std::log10 (knob / 8.0f);
    return juce::Decibels::decibelsToGain (db, -100.0f);
}
}
