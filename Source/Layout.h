#pragma once
#include <juce_graphics/juce_graphics.h>

// Control rectangles in px at @1x on the 1211x400 canvas (from layout.csv, GUI v1.4)
namespace Layout
{
    constexpr float W = 1211.0f, H = 400.0f;
    inline const juce::Rectangle<float> key_power { 130.3f, 74.6f, 67.9f, 67.9f };
    inline const juce::Rectangle<float> knob_input { 244.0f, 82.8f, 45.8f, 45.8f };
    inline const juce::Rectangle<float> meter_seg_1 { 618.0f, 138.2f, 21.9f, 7.8f };
    inline const juce::Rectangle<float> meter_seg_2 { 618.0f, 126.5f, 21.9f, 7.8f };
    inline const juce::Rectangle<float> meter_seg_3 { 618.0f, 114.7f, 21.9f, 7.8f };
    inline const juce::Rectangle<float> meter_seg_4 { 618.0f, 103.0f, 21.9f, 7.8f };
    inline const juce::Rectangle<float> meter_seg_5 { 618.0f, 91.3f, 21.9f, 7.8f };
    inline const juce::Rectangle<float> meter_seg_6 { 618.0f, 79.6f, 21.9f, 7.8f };
    inline const juce::Rectangle<float> meter_seg_7 { 618.0f, 67.9f, 21.9f, 7.8f };
    inline const juce::Rectangle<float> seg_display { 677.2f, 62.3f, 91.8f, 66.8f };
    inline const juce::Rectangle<float> lcd_window { 814.7f, 82.1f, 257.1f, 48.1f };
    inline const juce::Rectangle<float> key_parameter { 95.0f, 254.2f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> led_parameter { 118.8f, 262.4f, 26.9f, 6.5f };
    inline const juce::Rectangle<float> key_value_up { 181.0f, 216.3f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> key_value_down { 181.0f, 293.5f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> key_balance { 267.0f, 254.2f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> led_balance { 290.8f, 262.4f, 26.9f, 6.5f };
    inline const juce::Rectangle<float> key_store { 432.4f, 254.2f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> key_mem_up { 518.4f, 216.3f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> key_mem_down { 518.4f, 293.5f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> key_recall { 604.4f, 254.2f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> key_utility { 770.5f, 254.2f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> led_utility { 794.3f, 262.4f, 26.9f, 6.5f };
    inline const juce::Rectangle<float> key_foot_trigger { 856.8f, 216.3f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> led_foot_trigger { 880.6f, 224.8f, 26.9f, 6.5f };
    inline const juce::Rectangle<float> key_bypass { 856.8f, 293.5f, 74.5f, 66.2f };
    inline const juce::Rectangle<float> led_bypass { 880.6f, 302.0f, 26.9f, 6.5f };
    inline const juce::Rectangle<float> jack_memory_trigger { 1011.0f, 227.4f, 42.5f, 42.5f };
    inline const juce::Rectangle<float> jack_bypass { 1011.0f, 305.3f, 42.5f, 42.5f };
}
