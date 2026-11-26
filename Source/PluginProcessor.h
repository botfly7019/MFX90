#pragma once
#include "Engine.h"
#include "Panel.h"
#include "RomEngine.h"
#include "RomFile.h"

class MFX90Processor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    MFX90Processor();
    ~MFX90Processor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MFX90"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return mfx::numMemories; }
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<mfx::Panel> panel;

    std::atomic<float> meterLevel { 0.0f };   // input peak (linear), read by the GUI

    // ---------------------------------------------------------------- ROM mode
    // The user's SPX90 ROM is read from its file at every start (path in the user
    // settings, never in the project); without a valid ROM the built-in engine runs.
    mfx::RomEngine rom;
    bool romMode() const { return rom.isInstalled(); }
    // message thread; 'remember' stores the path in the user settings
    bool loadRom (const juce::File& f, bool remember, juce::String& message);
    void removeRom();                         // back to the built-in engine, path forgotten
    // v0.9: ROM mode off / on without forgetting the file (on = read the remembered file again)
    bool setRomEnabled (bool on, juce::String& message);
    juce::File romFileForReload() const;      // last loaded file, else the remembered one
    void romMemoryInitialize();               // next ROM boot: MEMORY INITIALIZE (31-90 = factory)
    juce::String romStatus() const { return romStatusText; }
    juce::File rememberedRomFile() const;
    static juce::File sharedRomRamFile();     // battery RAM shared by new instances
    static bool useUserFiles;                 // ROM path / shared RAM files (tests: off)

    // ---------------------------------------------------------------- A/B listening (v0.9)
    // With a ROM loaded the built-in engine (B) runs next to the ROM mode (A) on the program
    // the firmware is running (read from its edit buffer), with its LFOs in step with the MOD
    // chip; the A/B ENGINE parameter crossfades between the two in 20 ms.
    bool listeningToB() const { return romMode() && pAbEngine->load() > 0.5f; }
    void setListenB (bool b);                 // message thread
    // what engine B runs (tests, audio thread data)
    int engineBProgram() const { return programB; }
    float engineBValue (int pid) const { return valuesB[pid]; }
    float engineBBalance() const { return balanceB; }

private:
    void handleAsyncUpdate() override;
    juce::PropertiesFile& userSettings();
    void saveSharedRomRam() const;

    std::unique_ptr<juce::PropertiesFile> settings;
    juce::String romStatusText { "ROM: none (built-in engine)" };
    juce::File lastRomFile;                   // last file loaded by this instance
    bool romLoading = false;
    // ROM mode, audio thread: edges of the host BYPASS / TRIGGER parameters
    bool lastHostBypass = false, lastRomTrigger = false, lastLine = false;
    int lastRomMemory = 0, lastBootCount = 0;
    static constexpr double romBootDry = 1.5;   // s: firmware logo (about 1.2 s) and first program
    std::atomic<bool> lineState { false };

    std::atomic<int> baseProgram { 1 }, actionBits { 0 }, triggerCount { 0 };
    int lastTriggerCount = 0;
    bool lastTriggerParam = false;

    mfx::Engine engine;
    mfx::Engine engineB;                      // built-in engine next to the ROM mode
    void updateEngineB (mfx::Ctx& ctx, const juce::MidiBuffer& midi);
    float valuesB[mfx::NUM_ALGO_PARAMS] {};
    int programB = 1, lastFootPresses = 0;
    float balanceB = 100.0f, outputB = 100.0f;
    double oscPhase[16] {};
    std::vector<float> wetBL, wetBR, ringAL, ringAR, ringBL, ringBR;
    // VINTAGE: dry signal through the converters of the built-in engine (v0.9)
    std::vector<float> dryInL, dryInR, dryCL, dryCR, ringDL, ringDR;
    float abMix = 0.0f, abStep = 0.001f;
    std::atomic<float>* pAbEngine = nullptr;
    std::array<std::atomic<float>*, mfx::NUM_ALGO_PARAMS> raw {};
    float values[mfx::NUM_ALGO_PARAMS] {};
    std::atomic<float>* pPower = nullptr; std::atomic<float>* pInput = nullptr;
    std::atomic<float>* pBalance = nullptr; std::atomic<float>* pOutput = nullptr;
    std::atomic<float>* pBypass = nullptr; std::atomic<float>* pTrigger = nullptr;
    std::atomic<float>* pVintage = nullptr;

    std::vector<float> mono, wetL, wetR;
    // delay of the dry and bypass signals, so they stay aligned with the wet path
    std::vector<float> dlyMono, dlyL, dlyR, dlyGain, gains;
    float envL = 0.0f, envR = 0.0f, envCoeff = 0.001f;
    int dlyW = 0, dlyMask = 0, latency = 0;
    float bypassMix = 0.0f, bypassStep = 0.001f;
    bool lastPowerOn = false;
    int powerHold = 0, powerHoldLen = 48000;   // power-up: dry for about 1 s (display test)
    juce::SmoothedValue<float> balanceSm, outputSm, inputSm;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MFX90Processor)
};
