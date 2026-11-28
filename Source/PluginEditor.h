#pragma once
#include "PluginProcessor.h"
#include "Layout.h"
#include "SettingsPanel.h"

class MFX90Editor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MFX90Editor (MFX90Processor&);
    ~MFX90Editor() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    enum class Key
    {
        None, Power, Knob, Parameter, ValueUp, ValueDown, Balance, Store, MemUp, MemDown,
        Recall, Utility, FootTrigger, Bypass, JackTrigger, JackBypass, Lcd, Gear
    };

    void timerCallback() override;
    float scale() const { return (float) getWidth() / Layout::W; }
    Key hitTest (juce::Point<float> p) const;
    juce::Rectangle<float> rectFor (Key k) const;
    void press (Key k);
    void repeatStep();
    void showSettings();
    void showAbout();
    void memoryInitialize();
    void drawGear (juce::Graphics&, juce::Rectangle<float> r, bool on);
    void chooseBankFile (bool save);
    void chooseRomFile();
    bool romMode() const;
    static int romKey (Key k);
    void valueStep (int dir);
    bool powerOn() const;
    float param (const char* id) const;
    void setParam (const char* id, float value);

    void drawLcd (juce::Graphics&, bool allCells);
    void drawDigits (juce::Graphics&, int number, bool all);
    void drawSegments (juce::Graphics&, int tensMask, int unitsMask);
    void drawLcdText (juce::Graphics&, const juce::String& line0, const juce::String& line1, int cursorCol);
    void drawMeter (juce::Graphics&);
    void drawLed (juce::Graphics&, juce::Rectangle<float> r, bool lit);

    MFX90Processor& proc;
    mfx::Panel& panel;
    juce::Image bg2, bg4, bgOff2, bgOff4, knobImg, powerOnImg, powerOffImg;
    juce::Typeface::Ptr lcdFace;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<SettingsPanel> settings;

    Key pressed = Key::None;
    juce::uint32 pressTime = 0, lastRepeat = 0;
    float dragStartY = 0.0f, dragStartValue = 0.0f, lcdDragAcc = 0.0f;
    float meterDb = -100.0f;
    bool lastPower = true;
    juce::uint32 powerUpUntil = 0;
    int ticks = 0;                       // timer ticks since opening

    // v0.9: drawing cost. The static layer (background, POWER key, slots, labels) is rendered
    // once at the physical pixel scale and then only copied; the timer repaints only the
    // regions whose content changed (meter, LEDs, digits, LCD, knob).
    juce::Image staticLayer;
    float staticScale = 0.0f;
    bool staticOn = true;
    void paintStatic (juce::Graphics& g, bool on);
    void repaintArea (juce::Rectangle<float> r);
    struct Shown
    {
        bool valid = false, on = true, rom = false, powerUp = false;
        int meter = -1, leds = -1, digits = -1;
        float knob = -1.0f;
        juce::String lcd;
    } shown;
    Shown currentState() const;
    int romHeld = -1;                    // ROM mode: matrix key held by the mouse

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MFX90Editor)
};
