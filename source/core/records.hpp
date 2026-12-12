#pragma once

// Local scores and per-map offsets: the best play on each map and the
// map's own audio offset (lazer's BeatmapOffset, added to the global one).
// Saved as one tab-separated line per map; the key is the .osu path inside
// the songs folder.

#include <cstdint>
#include <map>
#include <string>

namespace core {

struct MapRecord {
    int64_t score = 0;    // best score (with the mod multiplier)
    int accuracy = 0;     // of that play, 0..10000
    int maxCombo = 0;
    std::string rank;     // "SS", "S", ... ("" for no play yet)
    uint32_t mods = 0;    // ModSet bits of that play
    int offsetMs = 0;     // this map's offset, -300..300
    bool played() const { return !rank.empty(); }
};

class Records {
public:
    // A file from the SD card: bad lines are skipped, numbers clamped.
    void parse(const std::string& text);
    std::string serialize() const;

    const MapRecord* find(const std::string& key) const;
    // A finished play; true if it is the map's new best.
    bool submit(const std::string& key, int64_t score, int accuracy, int maxCombo, const std::string& rank,
                uint32_t mods);
    void setOffset(const std::string& key, int offsetMs);
    int offset(const std::string& key) const;

private:
    std::map<std::string, MapRecord> maps_;
};

} // namespace core
