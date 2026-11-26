#pragma once
#include <juce_core/juce_core.h>

// A/B bench: built-in engine against the ROM mode (see AbBench.cpp)
namespace ab
{
// returns the number of comparisons outside tolerance; verbose = full report with the extra
// parameter cases; 'only' = run the cases whose label contains this text
int run (const juce::File& romFile, bool verbose, const juce::String& only);
void grid (const juce::File& romFile);   // ROM-side measurements for the reverb model
void tailCalibration (const juce::File& romFile);
void erPatterns (const juce::File& romFile);
}
