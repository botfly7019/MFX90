#include "RomFile.h"

namespace mfx
{
namespace
{
inline uint32_t rol (uint32_t v, int s) { return (v << s) | (v >> (32 - s)); }
}

juce::String sha1Hex (const uint8_t* data, size_t size)
{
    uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    std::vector<uint8_t> msg (data, data + size);
    const uint64_t bits = (uint64_t) size * 8u;
    msg.push_back (0x80);
    while (msg.size() % 64 != 56) msg.push_back (0);
    for (int i = 7; i >= 0; --i) msg.push_back ((uint8_t) (bits >> (8 * i)));

    for (size_t off = 0; off < msg.size(); off += 64)
    {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t) msg[off + 4 * (size_t) i] << 24) | ((uint32_t) msg[off + 4 * (size_t) i + 1] << 16)
                 | ((uint32_t) msg[off + 4 * (size_t) i + 2] << 8) | (uint32_t) msg[off + 4 * (size_t) i + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i)
        {
            uint32_t f, k;
            if (i < 20)      { f = (b & c) | (~b & d);           k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d;                    k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else             { f = b ^ c ^ d;                    k = 0xCA62C1D6u; }
            const uint32_t t = rol (a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol (b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    juce::String s;
    for (auto v : h) s << juce::String::toHexString ((int) v).paddedLeft ('0', 8);
    return s.toLowerCase();
}

RomCheck checkRom (const std::vector<uint8_t>& data)
{
    RomCheck r;
    if (data.size() != romSize)
    {
        r.message = "NOT A 32 KB ROM";
        return r;
    }
    r.sha1 = sha1Hex (data.data(), data.size());

    // version string, e.g. " YAMAHA   V1.2    SPX90   8607" (at 14530 in V1.2)
    const std::string text (data.begin(), data.end());
    const auto pos = text.find ("SPX90");
    const auto yam = text.find ("YAMAHA");
    if (yam != std::string::npos && pos != std::string::npos)
    {
        // "YAMAHA V1.2 SPX90 8607": the four words starting at YAMAHA
        const auto from = yam < pos ? yam : pos;
        juce::String v;
        for (size_t i = from; i < text.size() && i < from + 40; ++i)
        {
            const char c = text[i];
            if (c < 32 || c > 126) break;
            v << juce::String::charToString ((juce::juce_wchar) (unsigned char) c);
        }
        juce::StringArray words;
        words.addTokens (v, " ", "");
        words.removeEmptyStrings();
        while (words.size() > 4) words.remove (4);
        r.version = words.joinIntoString (" ");
    }

    if (r.sha1 == knownSha1)
    {
        r.result = RomCheck::Result::Ok;
        r.message = "ROM V1.2 OK";
    }
    else if (r.version.isNotEmpty())
    {
        r.result = RomCheck::Result::UnknownVersion;
        r.message = "UNKNOWN ROM VERSION";
    }
    else
        r.message = "NOT AN SPX90 ROM";
    return r;
}

bool readRomFile (const juce::File& f, std::vector<uint8_t>& data, juce::String& error)
{
    data.clear();
    if (! f.existsAsFile()) { error = "FILE NOT FOUND"; return false; }
    if (f.getSize() != (juce::int64) romSize) { error = "NOT A 32 KB ROM"; return false; }
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb) || mb.getSize() != romSize) { error = "FILE ERROR"; return false; }
    const auto* p = static_cast<const uint8_t*> (mb.getData());
    data.assign (p, p + mb.getSize());
    return true;
}
}
