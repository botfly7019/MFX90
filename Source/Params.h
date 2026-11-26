#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// All parameters of the unit. Every algorithm parameter is its own host
// parameter with a stable ID. Values are stored in real units (ms, s, Hz,
// %, ...). Choice parameters store the index of the entry.

namespace mfx
{
enum class Fmt { Sec, Ms1, MsInt, SMsInt, Hz, Pct, SPct, R1, F1, Int, SInt, Db, Choice };
enum class List { None, Hpf, Lpf, ErType, OffOn, Key, Dir, RecMode, EqMid, EqHi, PeqLpf };

// X(id, lcd name, min, max, step, default, format, choice list, default choice text)
#define MFX_PARAMS(X) \
    /* REV */ \
    X(rev_time,  "REV TIME",   0.3f, 99.0f, 0.1f, 2.6f,  Sec,    None, "") \
    X(rev_high,  "HIGH",       0.1f, 1.0f,  0.1f, 0.6f,  R1,     None, "") \
    X(rev_delay, "DELAY",      0.1f, 50.0f, 0.1f, 30.0f, Ms1,    None, "") \
    X(rev_hpf,   "HPF",        0, 0, 0, 0,               Choice, Hpf,  "THRU") \
    X(rev_lpf,   "LPF",        0, 0, 0, 0,               Choice, Lpf,  "8.0kHz") \
    /* EARLY REFLECTIONS */ \
    X(er_type,   "TYPE",       0, 0, 0, 0,               Choice, ErType, "HALL") \
    X(er_size,   "ROOM SIZE",  0.1f, 20.0f, 0.1f, 2.0f,  F1,     None, "") \
    X(er_live,   "LIVENESS",   0.0f, 10.0f, 1.0f, 5.0f,  Int,    None, "") \
    X(er_delay,  "DELAY",        0.1f, 400.0f, 0.1f, 10.0f, Ms1,   None, "") \
    X(er_lpf,    "LPF",        0, 0, 0, 0,               Choice, Lpf,  "THRU") \
    /* DELAY L,R */ \
    X(dl_ltime,  "Lch DLY",    0.1f, 500.0f, 0.1f, 100.0f, Ms1,  None, "") \
    X(dl_lfb,    "Lch F.B",    -99.0f, 99.0f, 1.0f, 0.0f, SPct,  None, "") \
    X(dl_rtime,  "Rch DLY",    0.1f, 500.0f, 0.1f, 200.0f, Ms1,  None, "") \
    X(dl_rfb,    "Rch F.B",    -99.0f, 99.0f, 1.0f, 0.0f, SPct,  None, "") \
    X(dl_high,   "HIGH",       0.1f, 1.0f, 0.1f, 1.0f,   R1,     None, "") \
    /* STEREO ECHO */ \
    X(ec_ltime,  "Lch DLY",    0.1f, 250.0f, 0.1f, 170.0f, Ms1,  None, "") \
    X(ec_lfb,    "Lch F.B",    -99.0f, 99.0f, 1.0f, 60.0f, SPct, None, "") \
    X(ec_rtime,  "Rch DLY",    0.1f, 250.0f, 0.1f, 178.0f, Ms1,  None, "") \
    X(ec_rfb,    "Rch F.B",    -99.0f, 99.0f, 1.0f, 58.0f, SPct, None, "") \
    X(ec_high,   "HIGH",       0.1f, 1.0f, 0.1f, 0.9f,   R1,     None, "") \
    /* STEREO FLANGE */ \
    X(fl_freq,   "MOD FRQ",    0.1f, 20.0f, 0.1f, 2.5f,  Hz,     None, "") \
    X(fl_depth,  "MOD DEPTH",  0.0f, 100.0f, 1.0f, 50.0f, Pct,   None, "") \
    X(fl_delay,  "MOD DLY",    0.1f, 100.0f, 0.1f, 1.2f, Ms1,    None, "") \
    X(fl_fb,     "F.B GAIN",   0.0f, 99.0f, 1.0f, 35.0f, Pct,    None, "") \
    /* CHORUS */ \
    X(ch_freq,   "MOD FRQ",    0.1f, 20.0f, 0.1f, 0.2f,  Hz,     None, "") \
    X(ch_dm,     "DM DEPTH",   0.0f, 100.0f, 1.0f, 50.0f, Pct,   None, "") \
    X(ch_am,     "AM DEPTH",   0.0f, 100.0f, 1.0f, 40.0f, Pct,   None, "") \
    /* STEREO PHASING */ \
    X(ph_freq,   "MOD FRQ",    0.1f, 20.0f, 0.1f, 1.1f,  Hz,     None, "") \
    X(ph_depth,  "MOD DEPTH",  0.0f, 100.0f, 1.0f, 100.0f, Pct,  None, "") \
    X(ph_delay,  "MOD DLY",    0.1f, 8.0f, 0.1f, 3.0f,   Ms1,    None, "") \
    /* TREMOLO */ \
    X(tr_freq,   "MOD FRQ",    0.1f, 20.0f, 0.1f, 6.0f,  Hz,     None, "") \
    X(tr_depth,  "MOD DEPTH",  0.0f, 100.0f, 1.0f, 50.0f, Pct,   None, "") \
    /* SYMPHONIC */ \
    X(sy_freq,   "MOD FRQ",    0.1f, 20.0f, 0.1f, 0.7f,  Hz,     None, "") \
    X(sy_depth,  "MOD DEPTH",  0.0f, 100.0f, 1.0f, 50.0f, Pct,   None, "") \
    /* ADR-NOISE GATE */ \
    X(gt_tlev,   "TRG LEVEL",  1.0f, 100.0f, 1.0f, 65.0f, Int,   None, "") \
    X(gt_tdly,   "TRG DLY",    -100.0f, 100.0f, 1.0f, -7.0f, SMsInt, None, "") \
    X(gt_tmsk,   "TRG MSK",    5.0f, 32000.0f, 1.0f, 5.0f, MsInt, None, "") \
    X(gt_atk,    "ATTACK",     5.0f, 32000.0f, 1.0f, 5.0f, MsInt, None, "") \
    X(gt_dcy,    "DECAY",      5.0f, 32000.0f, 1.0f, 5.0f, MsInt, None, "") \
    X(gt_dlvl,   "DECAY LVL",  0.0f, 100.0f, 1.0f, 100.0f, Pct,  None, "") \
    X(gt_hold,   "HOLD",       1.0f, 30000.0f, 1.0f, 90.0f, MsInt, None, "") \
    X(gt_rel,    "RELEASE",    5.0f, 32000.0f, 1.0f, 5.0f, MsInt, None, "") \
    X(gt_midi,   "MIDI TRG",   0, 0, 0, 0,               Choice, OffOn, "OFF") \
    /* COMPRESSOR */ \
    X(cp_tlev,   "TRG LEVEL",  1.0f, 100.0f, 1.0f, 89.0f, Int,   None, "") \
    X(cp_tdly,   "TRG DLY",    -100.0f, 100.0f, 1.0f, -25.0f, SMsInt, None, "") \
    X(cp_tmsk,   "TRG MSK",    5.0f, 32000.0f, 1.0f, 420.0f, MsInt, None, "") \
    X(cp_atk,    "ATTACK",     5.0f, 32000.0f, 1.0f, 22.0f, MsInt, None, "") \
    X(cp_hold,   "HOLD",       1.0f, 30000.0f, 1.0f, 28.0f, MsInt, None, "") \
    X(cp_hlvl,   "HOLD LEVEL", 0.0f, 100.0f, 1.0f, 1.0f,  Pct,    None, "") \
    X(cp_rel,    "RELEASE",    5.0f, 32000.0f, 1.0f, 525.0f, MsInt, None, "") \
    X(cp_midi,   "MIDI TRG",   0, 0, 0, 0,               Choice, OffOn, "OFF") \
    /* REVERB & GATE */ \
    X(rg_time,   "REV TIME",   0.3f, 99.0f, 0.1f, 2.0f,  Sec,    None, "") \
    X(rg_high,   "HIGH",       0.1f, 1.0f, 0.1f, 0.6f,   R1,     None, "") \
    X(rg_delay,  "DELAY",      0.1f, 50.0f, 0.1f, 10.0f, Ms1,    None, "") \
    X(rg_hpf,    "HPF",        0, 0, 0, 0,               Choice, Hpf,  "THRU") \
    X(rg_lpf,    "LPF",        0, 0, 0, 0,               Choice, Lpf,  "THRU") \
    X(rg_tlev,   "TRG LEVEL",  1.0f, 100.0f, 1.0f, 65.0f, Int,   None, "") \
    X(rg_hold,   "HOLD",       1.0f, 30000.0f, 1.0f, 150.0f, MsInt, None, "") \
    X(rg_rel,    "RELEASE",    5.0f, 32000.0f, 1.0f, 5.0f, MsInt, None, "") \
    X(rg_midi,   "MIDI TRG",   0, 0, 0, 0,               Choice, OffOn, "OFF") \
    /* PITCH CHANGE A / D */ \
    X(pa_pitch,  "PITCH",      -12.0f, 12.0f, 1.0f, 0.0f, SInt,  None, "") \
    X(pa_fine,   "FINE",       -100.0f, 100.0f, 1.0f, 0.0f, SInt, None, "") \
    X(pa_delay,  "DELAY",      0.1f, 400.0f, 0.1f, 0.1f, Ms1,    None, "") \
    X(pa_fb,     "F.B GAIN",   0.0f, 99.0f, 1.0f, 0.0f,  Pct,    None, "") \
    X(pa_key,    "BASE KEY",   0, 0, 0, 0,               Choice, Key,  "C3") \
    /* PITCH CHANGE B */ \
    X(pb_1pitch, "1 PITCH",    -12.0f, 12.0f, 1.0f, 0.0f, SInt,  None, "") \
    X(pb_1fine,  "1 FINE",     -100.0f, 100.0f, 1.0f, 8.0f, SInt, None, "") \
    X(pb_1delay, "1 DLY",      0.1f, 391.0f, 0.1f, 0.1f, Ms1,    None, "") \
    X(pb_2pitch, "2 PITCH",    -12.0f, 12.0f, 1.0f, 0.0f, SInt,  None, "") \
    X(pb_2fine,  "2 FINE",     -100.0f, 100.0f, 1.0f, -8.0f, SInt, None, "") \
    X(pb_2delay, "2 DLY",      0.1f, 400.0f, 0.1f, 20.0f, Ms1,   None, "") \
    /* PITCH CHANGE C */ \
    X(pc_lpitch, "L PITCH",    -12.0f, 12.0f, 1.0f, 0.0f, SInt,  None, "") \
    X(pc_lfine,  "L FINE",     -100.0f, 100.0f, 1.0f, 8.0f, SInt, None, "") \
    X(pc_ldelay, "L DLY",      0.1f, 200.0f, 0.1f, 0.1f, Ms1,    None, "") \
    X(pc_rpitch, "R PITCH",    -12.0f, 12.0f, 1.0f, 0.0f, SInt,  None, "") \
    X(pc_rfine,  "R FINE",     -100.0f, 100.0f, 1.0f, -8.0f, SInt, None, "") \
    X(pc_rdelay, "R DLY",      0.1f, 200.0f, 0.1f, 0.1f, Ms1,    None, "") \
    /* FREEZE A */ \
    X(fa_mode,   "REC MODE",   0, 0, 0, 0,               Choice, RecMode, "AUTO") \
    X(fa_tdly,   "TRG DLY",    -500.0f, 500.0f, 1.0f, -5.0f, SMsInt, None, "") \
    X(fa_start,  "START",      0.0f, 500.0f, 1.0f, 0.0f, MsInt,  None, "") \
    X(fa_end,    "END",        0.0f, 500.0f, 1.0f, 500.0f, MsInt, None, "") \
    X(fa_itrg,   "INPUT TRG",  0, 0, 0, 0,               Choice, OffOn, "OFF") \
    /* FREEZE B */ \
    X(fb_mode,   "REC MODE",   0, 0, 0, 0,               Choice, RecMode, "MANUAL") \
    X(fb_tdly,   "TRG DLY",    -500.0f, 500.0f, 1.0f, -50.0f, SMsInt, None, "") \
    X(fb_pitch,  "PITCH",      -12.0f, 12.0f, 1.0f, 0.0f, SInt,  None, "") \
    X(fb_fine,   "FINE",       -100.0f, 100.0f, 1.0f, 0.0f, SInt, None, "") \
    X(fb_key,    "BASE KEY",   0, 0, 0, 0,               Choice, Key,  "C3") \
    /* AUTO PAN */ \
    X(pn_speed,  "PAN SPEED",  0.1f, 20.0f, 0.1f, 0.7f,  Hz,     None, "") \
    X(pn_dir,    "DIRECTION",  0, 0, 0, 0,               Choice, Dir,  "L->R") \
    X(pn_depth,  "DEPTH",      0.0f, 100.0f, 1.0f, 75.0f, Pct,   None, "") \
    /* TRIGGERED PAN */ \
    X(tp_tlev,   "TRG LEVEL",  1.0f, 100.0f, 1.0f, 65.0f, Int,   None, "") \
    X(tp_tdly,   "TRG DLY",    -100.0f, 100.0f, 1.0f, -10.0f, SMsInt, None, "") \
    X(tp_tmsk,   "TRG MSK",    5.0f, 32000.0f, 1.0f, 1000.0f, MsInt, None, "") \
    X(tp_atk,    "ATTACK",     5.0f, 32000.0f, 1.0f, 22.0f, MsInt, None, "") \
    X(tp_pan,    "PANNING",    5.0f, 32000.0f, 1.0f, 525.0f, MsInt, None, "") \
    X(tp_rel,    "RELEASE",    5.0f, 32000.0f, 1.0f, 840.0f, MsInt, None, "") \
    X(tp_dir,    "DIRECTION",  0, 0, 0, 0,               Choice, Dir,  "L->R") \
    X(tp_bal,    "L/R BALANCE", 0.0f, 100.0f, 1.0f, 30.0f, Pct,  None, "") \
    X(tp_midi,   "MIDI TRG",   0, 0, 0, 0,               Choice, OffOn, "OFF") \
    /* DELAY VIBRATO */ \
    X(vb_tlev,   "TRG LEVEL",  1.0f, 100.0f, 1.0f, 100.0f, Int,  None, "") \
    X(vb_dly,    "VIB DLY",    1.0f, 30000.0f, 1.0f, 400.0f, MsInt, None, "") \
    X(vb_rise,   "VIB RISE",   5.0f, 32000.0f, 1.0f, 1400.0f, MsInt, None, "") \
    X(vb_freq,   "VIB FRQ",    0.1f, 20.0f, 0.1f, 7.0f,  Hz,     None, "") \
    X(vb_depth,  "VIB DEPTH",  0.0f, 100.0f, 1.0f, 40.0f, Pct,   None, "") \
    X(vb_midi,   "MIDI TRG",   0, 0, 0, 0,               Choice, OffOn, "ON") \
    /* PARAMETRIC EQ */ \
    X(eq_hpf,    "HPF",        0, 0, 0, 0,               Choice, Hpf,  "THRU") \
    X(eq_mfrq,   "MID FRQ",    0, 0, 0, 0,               Choice, EqMid, "500Hz") \
    X(eq_mgain,  "MID GAIN",   -15.0f, 15.0f, 1.0f, 0.0f, Db,    None, "") \
    X(eq_mq,     "MID Q",      0.5f, 5.0f, 0.1f, 1.0f,   F1,     None, "") \
    X(eq_hfrq,   "HI FRQ",     0, 0, 0, 0,               Choice, EqHi, "2.0kHz") \
    X(eq_hgain,  "HI GAIN",    -15.0f, 15.0f, 1.0f, 0.0f, Db,    None, "") \
    X(eq_hq,     "HI Q",       0.5f, 5.0f, 0.1f, 1.0f,   F1,     None, "") \
    X(eq_lpf,    "LPF",        0, 0, 0, 0,               Choice, PeqLpf, "THRU") \
    X(eq_delay,  "DELAY",        0.1f, 400.0f, 0.1f, 0.1f, Ms1,    None, "")

enum PID
{
#define MFX_ENUM(id, ...) id,
    MFX_PARAMS(MFX_ENUM)
#undef MFX_ENUM
    NUM_ALGO_PARAMS,
    // pseudo parameters: actions on the FREEZE pages (no host parameter)
    ACT_RECORD = 1000, ACT_OVERDUB, ACT_PLAY
};

struct ParamDef
{
    const char* id;
    const char* lcd;
    float min, max, step, def;
    Fmt fmt;
    List list;
    const char* defChoice;
};

const ParamDef& paramDef (int pid);
const juce::StringArray& choiceList (List l);
int choiceIndex (List l, const juce::String& text);   // -1 if not found

// frequency in Hz of an entry of a frequency list; 0 = THRU
float listFrequency (List l, int index);

// v0.7 frequency lists = slices of the 1/6-octave scale of the unit (0 = THRU, 1 = 32 Hz ..
// 52 = 11 kHz, 53 = THRU). scaleIndex: position of a list entry on that scale (-1 = not a
// frequency list). migrateListIndex: index saved by v0.6 or older (1/3-octave lists) ->
// index in the current list (same frequency).
bool isFrequencyList (List l);
int scaleIndex (List l, int index);
int migrateListIndex (List l, int oldIndex);
constexpr int listFormat = 2;    // version of the lists stored in states / memories

juce::String formatValue (int pid, float value);       // LCD / host text
float stepValue (int pid, float value, int direction); // value up/down keys
// v0.7: parameters whose values follow a table of the unit (REV TIME, envelope times);
// empty = regular steps. tableIndex: nearest entry (-1 if no table).
const std::vector<float>& valueTable (int pid);
int tableIndex (int pid, float value);

// v0.9: words of a memory record / edit buffer of the firmware (ROM mode) <-> plugin values.
// Choice lists: frequency lists = index on the 1/6-octave scale, others = entry index; table
// parameters = table index (REV TIME starts at word 3 = 0.3 s); 0.1 units (s, ms, Hz, ratios,
// sizes) = value x 10; everything else = the value. Signed words are two's complement.
int romWordOf (int pid, float value);
float valueOfRomWord (int pid, int word);

// global parameter IDs
namespace gid
{
    inline const char* power   = "power";
    inline const char* input   = "input";
    inline const char* balance = "balance";
    inline const char* output  = "output";
    inline const char* bypass  = "bypass";
    inline const char* program = "program";
    inline const char* trigger = "trigger";
    inline const char* vintage = "vintage";
    inline const char* abEngine = "engine";   // v0.9: A/B listening with a ROM (0 = A ROM, 1 = B built-in)
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

// INPUT knob 0..10 -> linear gain (8 = unity, 10 = +10 dB)
float inputGain (float knob);
}
