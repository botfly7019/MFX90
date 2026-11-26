#pragma once
#include <juce_core/juce_core.h>
#include <vector>

namespace mfx
{
// Recognition of the user's firmware ROM (ROM mode). The ROM is read from the user's
// file into memory only: it is never copied, stored in a project or packaged.
struct RomCheck
{
    enum class Result { Ok, UnknownVersion, Invalid };
    Result result = Result::Invalid;
    juce::String sha1;          // hex, lower case
    juce::String version;       // version string found in the ROM, if any
    juce::String message;       // short text for the user (ASCII)
};

// SHA-1 of a buffer, hex lower case
juce::String sha1Hex (const uint8_t* data, size_t size);

// Size 32768 + known SHA-1 = Ok (V1.2 8706); size 32768 + version string = UnknownVersion
// (accepted with a warning); anything else = Invalid.
RomCheck checkRom (const std::vector<uint8_t>& data);

// Reads a candidate ROM file (refuses anything that is not exactly 32768 bytes).
bool readRomFile (const juce::File& f, std::vector<uint8_t>& data, juce::String& error);

constexpr size_t romSize = 32768;
constexpr const char* knownSha1 = "34fb5160a50d02198539bf8c52ec6aec823115a1";
}
