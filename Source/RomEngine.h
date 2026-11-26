#pragma once
#include "Engine.h"
#include "Spx90.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace mfx
{
// ROM mode (engine A): the original firmware runs on an emulation of the hardware
// (HD6303 CPU + YM3804 DSP + YM3807 MOD, see spx90core). The front panel drives the
// firmware through the key matrix and shows what the firmware displays.
//
// Threads: the machine belongs to the audio thread. The message thread hands over a
// new machine, keys, RAM to load and recall requests through a small locked mailbox;
// the audio thread only ever TRIES that lock (never waits). The panel reads LCD,
// 7-segment digits and LEDs from atomics written at the end of each audio block.
class RomEngine : public ExternalDsp
{
public:
    // key matrix code = row * 8 + bit (rows read at 0x2002 / 0x2004, active low)
    enum Key
    {
        kRecall = 0, kMemDown = 1, kMemUp = 2, kStore = 3, kBalance = 4, kValueDown = 5,
        kValueUp = 6, kParameter = 7,
        kFootSwitch = 8,      // MEMORY TRIGGER jack (foot switch)
        kBypass = 9,          // BYPASS key
        kBypassJack = 13,     // BYPASS foot switch jack
        kFootTrigger = 14,    // FOOT TRIGGER key
        kUtility = 15
    };
    // LED bits at RAM 0x4021
    enum Led { ledFootTrigger = 0x02, ledBypass = 0x04, ledUtility = 0x08, ledBalance = 0x10, ledParameter = 0x20 };

    static constexpr int ramSize = spx90::Spx90::kBatterySize;
    static constexpr int maxEditWords = 9;   // 11 words of a memory record: BALANCE, OUT LVL, 9 parameters

    RomEngine();
    ~RomEngine() override;

    // ---- message thread
    // Installs a machine running 'rom' (32768 bytes, already checked). It boots on the
    // audio thread with the battery RAM known at that moment.
    void install (const std::vector<uint8_t>& rom);
    void uninstall();
    bool isInstalled() const { return installed.load(); }

    // battery-backed RAM 0x4000-0x5FFF: the copy kept here follows the running machine
    // (refreshed every audio block); setRam() reboots the machine with the given RAM
    bool getRam (juce::MemoryBlock& out) const;
    void setRam (const juce::MemoryBlock& ram);
    void clearRam();                          // next boot: MEMORY INITIALIZE
    juce::String memoryTitle (int number) const;   // 1-90, as stored by the firmware

    // ---- any thread
    void keyDown (int key);
    void keyUp (int key);
    void tap (int key);
    void requestRecall (int memory);          // 1-90 (does nothing if it is the current one)

    // ---- audio thread
    bool isRunning() const { return machine != nullptr; }   // audio thread only
    void setPower (bool on);                  // before run(); off = machine stopped
    void handleMailbox();                     // once per block, before the engine runs
    void queueMidi (const juce::MidiBuffer& midi);
    void tapAudio (int key);                  // key press decided on the audio thread
    void run (const float* in, float* outL, float* outR, int n) override;
    void publish();                           // once per block, after the engine ran
    void setTriggerThreshold (double t) { trigThreshold = t; if (machine) machine->setTriggerThreshold (t); }

    // v0.9, A/B listening (audio thread): the program the firmware is running, read from its
    // edit buffer (RAM 0x5015: BALANCE, OUT LVL, parameter words in page order, 0x502B program
    // number, bit 7 = bypass). False while the machine is stopped or booting.
    struct EditBuffer
    {
        int program = 1;                 // 1..30
        int balance = 100, output = 100; // percent
        int words[maxEditWords] {};      // parameter words, page order (FREEZE actions excluded)
    };
    bool readEditBuffer (EditBuffer& e) const;
    // phase (0..1) of the oscillator of each of the 16 MOD channels (without the channel offset)
    void oscillatorPhases (double* ph16) const;
    // presses of the MEMORY TRIGGER jack applied to the key matrix (any thread)
    int footSwitchPresses() const { return footPresses.load(); }

    // ---- panel snapshot (any thread, lock free)
    bool snapshotRunning() const { return snapRunning.load(); }
    juce::String lcdLine (int line) const;
    uint8_t segTens() const { return (uint8_t) (snapPanel.load() >> 8); }
    uint8_t segUnits() const { return (uint8_t) snapPanel.load(); }
    uint8_t leds() const { return (uint8_t) (snapPanel.load() >> 16); }
    bool bypassLine() const { return ((snapPanel.load() >> 24) & 0x10) != 0; }
    int currentMemory() const { return snapCurrent.load(); }
    int bootCount() const { return boots.load(); }   // incremented at every power-on of the machine

    // timing of the key matrix in machine samples (31.25 kHz): the firmware scans a
    // column every 3 ticks of 4.1 ms and ignores the keys for 10 ticks after a change
    static constexpr int keyHold = 2200;      // 70 ms
    static constexpr int keyGap = 2200;       // 70 ms between two key events
    static constexpr int initHold = 18750;    // 0.6 s: MEMORY INITIALIZE keys at power-on

private:
    enum class Ev : uint8_t { Down, Up, Tap, Recall };
    struct Event { Ev type; uint8_t value; };

    void boot();
    void scheduleKeys();
    void pushEvent (Event e);

    // audio thread state
    std::unique_ptr<spx90::Spx90> machine;
    bool power = false, lastPower = false, needBoot = false;
    uint64_t now = 0, nextEvent = 0, initUntil = 0;
    std::array<uint64_t, 16> downAt {};
    uint16_t held = 0, appliedMask = 0;
    uint64_t bootAt = 0;
    std::array<Event, 64> local {};
    int localHead = 0, localCount = 0;
    double trigThreshold = 1.0 / 4096.0;

    // mailbox (lock: message thread waits, audio thread only tries)
    juce::SpinLock lock;
    std::unique_ptr<spx90::Spx90> pendingMachine, retired;
    bool pendingRemove = false;
    std::vector<uint8_t> romImage;            // the user's ROM, in memory only
    std::array<uint8_t, ramSize> ram {};      // battery RAM copy
    bool ramValid = false, ramToLoad = false;
    std::array<Event, 64> mailbox {};
    int mailCount = 0;

    std::atomic<bool> installed { false };

    // snapshot
    std::array<std::atomic<uint32_t>, 8> snapLcd {};
    std::atomic<uint32_t> snapPanel { 0 };
    std::atomic<int> snapCurrent { 1 };
    std::atomic<bool> snapRunning { false };
    std::atomic<int> boots { 0 };
    std::atomic<int> footPresses { 0 };
};
}
