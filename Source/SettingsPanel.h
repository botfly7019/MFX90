#pragma once
#include "PluginProcessor.h"

// v0.9: settings window, opened by the gear on the panel. It is drawn inside the plugin
// window (an overlay, not a separate native window: hosts such as Carla on Wayland handle
// child windows of plugins badly). A click outside the window or CLOSE hides it.
class SettingsPanel : public juce::Component
{
public:
    // actions the editor carries out (file choosers, message boxes)
    std::function<void()> onLoadRom, onExport, onImport, onAbout, onMemoryInitialize;

    explicit SettingsPanel (MFX90Processor& p);
    ~SettingsPanel() override;

    void refresh();                    // state of the processor -> controls (editor timer)
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> box() const;
    void setParam (const char* id, float value);

    MFX90Processor& proc;
    juce::LookAndFeel_V4 lnf;
    juce::TextButton vintage { "VINTAGE" }, hifi { "HI-FI" };
    juce::TextButton romOn { "ON" }, romOff { "OFF" }, loadRom { "LOAD ROM FILE..." }, forgetRom { "FORGET ROM" },
                     initRom { "MEMORY INITIALIZE" };
    juce::TextButton listenA { "A: ROM" }, listenB { "B: BUILT-IN" };
    juce::TextButton exportBank { "EXPORT 31-90..." }, importBank { "IMPORT 31-90..." };
    juce::TextButton about { "ABOUT" }, close { "CLOSE" };
    juce::String status, path;
    bool romKnown = false, romActive = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPanel)
};
