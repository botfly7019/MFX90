#pragma once
#include "Programs.h"
#include <array>
#include <atomic>

namespace mfx
{
// Front-panel logic of the unit (message thread): memories, edit buffer,
// keys, UTILITY functions, footswitch, MIDI banks and LCD text.
// Behaviour follows the owner's manual (pages 3, 7-10).
class Panel : private juce::AsyncUpdater,
              private juce::AudioProcessorValueTreeState::Listener
{
public:
    Panel (juce::AudioProcessorValueTreeState& state,
           std::atomic<int>& baseProgram,
           std::atomic<int>& actionBits,
           std::atomic<int>& triggerCount);
    ~Panel() override;

    // keys
    void keyParameter();
    void keyValue (int direction);
    void keyBalance();
    void keyStore();
    void keyRecall();
    void keyMemory (int direction);
    void keyUtility();
    void keyFootTrigger();                   // FOOT TRIGGER key: on / off
    void footswitch();                       // MEMORY TRIGGER jack (message thread)
    void requestFootswitch();                // same, from any thread (host TRIGGER)
    void toggleBypass();
    void togglePower();

    // memories
    void recallMemory (int number);          // message thread
    void requestRecall (int number);         // any thread
    int currentMemory() const { return current; }
    juce::String memoryTitle (int number) const;

    // display and LEDs
    juce::String lcdLine (int line) const;   // 0 or 1, 16 characters
    int displayNumber() const { return previewActive() ? selected : current; }
    bool displayBlinking() const { return previewActive(); }
    int titleCursor() const;                 // EDIT TITLE cursor column, -1 if none
    bool parameterLed() const;
    bool balanceLed() const;
    bool utilityLed() const { return util != Util::None; }
    bool footTriggerLed() const { return footTriggerOn.load(); }

    // MIDI (any thread): memory for a program change, -1 if no bank listens
    int midiMemory (int channel, int program) const;   // channel 1-16, program 0-127
    bool midiAccepts (int channel) const;

    // state
    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree& t);
    // while a saved state is loaded: program changes are not recalls, and a
    // recall still queued from before the load is dropped
    void setLoading (bool b) { loading = b; if (b) { pendingRecall.store (-1); pendingFootswitch.store (0); } }

    // user bank as JSON (settings drawer)
    bool exportJson (const juce::File& f) const;
    bool importJson (const juce::File& f);
    void showMessage (const juce::String& text, int ms = 1500);

    static constexpr int channelOff = 0, channelOmni = 17;
    static bool useBankFile;                 // shared user bank file (tests: off)

private:
    enum class Mode { Param, Balance, Output };
    enum class Util { None, Title, MidiCtrl, MidiPgm, FswRange };

    // memory preview: MEMORY up/down shows the selected memory for 5 s,
    // without loading it, until RECALL or STORE
    static constexpr juce::uint32 previewMs = 5000;
    bool previewActive() const;
    int effectiveSelected() const { return previewActive() ? selected : current; }
    void endPreview() { selected = current; previewUntil = 0; }

    void handleAsyncUpdate() override;
    void parameterChanged (const juce::String& id, float value) override;

    Memory captureEditBuffer() const;
    void setParam (const juce::String& id, float value);
    float getParam (const juce::String& id) const;
    void setProgramParam (int number);
    void editTitleChar (int direction);

    juce::ValueTree utilityTree() const;
    void utilityFromTree (const juce::ValueTree& t);
    juce::ValueTree bankTree() const;
    void bankFromTree (const juce::ValueTree& t);
    static juce::File bankFile();
    void loadBank();
    void saveBank() const;

    juce::AudioProcessorValueTreeState& apvts;
    std::atomic<int>& base;
    std::atomic<int>& actions;
    std::atomic<int>& triggers;

    std::array<Memory, numMemories> memories;
    int current = 1, selected = 1, page = 0;
    Mode mode = Mode::Param;
    Util util = Util::None;
    int cursor = 0, bankSel = 0, pgmSel = 1;
    juce::String title;
    juce::String message;
    juce::uint32 messageUntil = 0;
    juce::uint32 previewUntil = 0;
    bool settingProgram = false, loading = false;
    std::atomic<int> pendingRecall { -1 };
    std::atomic<int> pendingFootswitch { 0 };

    // UTILITY settings (unit memory: saved in the project and in the bank file)
    std::atomic<bool> footTriggerOn { false };
    int fswStart = 1, fswEnd = 30;
    std::array<std::atomic<int>, 4> bankChannel;                       // 0 OFF, 1-16, 17 OMNI
    std::array<std::array<std::atomic<int>, 128>, 4> pgmTable;        // memory 1-90
};
}
