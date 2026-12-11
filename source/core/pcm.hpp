#pragma once

// Short PCM sound effects: WAV parsing and 3su's own synthesized default
// sounds (generated at startup, so no third-party audio ships with 3su).

#include <cstdint>
#include <string>
#include <vector>

namespace core {

struct PcmSample {
    int rate = 44100;
    int channels = 1;
    std::vector<int16_t> data; // interleaved
    size_t frames() const { return channels > 0 ? data.size() / static_cast<size_t>(channels) : 0; }
};

// RIFF/WAVE with PCM 8/16/24/32-bit or 32-bit float, mono or stereo (more
// channels are mixed down to stereo). Returns false for anything else.
bool parseWav(const std::string& bytes, PcmSample& out, std::string* error = nullptr);

// Default sounds, by name: "<bank>-hitnormal|hitwhistle|hitfinish|hitclap",
// "<bank>-slidertick" (bank normal/soft/drum), "spinnerbonus", "combobreak",
// "menu-select", "menu-confirm", "menu-back", "menu-hover". Returns false for an unknown name.
bool synthesizeDefault(const std::string& name, PcmSample& out);

// Path of a bundled CC BY-NC sample (resources/osu-resources, packed into
// RomFS) for a sound name, relative to the RomFS root, or "" if none.
// Extra names with no synthesized fallback: "failsound", "rank-pass", "rank-fail".
std::string bundledSoundPath(const std::string& name);

} // namespace core
