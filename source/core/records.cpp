#include "records.hpp"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace core {

namespace {

bool toInt64(const std::string& s, int64_t& out, int64_t lo, int64_t hi) {
    if (s.empty() || s.size() > 19) return false;
    char* end = nullptr;
    long long v = std::strtoll(s.c_str(), &end, 10);
    if (end != s.c_str() + s.size()) return false;
    out = std::clamp<int64_t>(v, lo, hi);
    return true;
}

bool validRank(const std::string& r) {
    return r.empty() || r == "SS" || r == "S" || r == "A" || r == "B" || r == "C" || r == "D" || r == "F";
}

} // namespace

void Records::parse(const std::string& text) {
    maps_.clear();
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f;
        size_t start = 0;
        for (size_t tab; (tab = line.find('\t', start)) != std::string::npos; start = tab + 1)
            f.push_back(line.substr(start, tab - start));
        f.push_back(line.substr(start));
        // key, score, accuracy, max combo, rank, mods, offset
        if (f.size() != 7 || f[0].empty() || f[0].size() > 512 || !validRank(f[4])) continue;
        MapRecord r;
        int64_t v[5];
        if (!toInt64(f[1], v[0], 0, INT64_C(1) << 40) || !toInt64(f[2], v[1], 0, 10000) ||
            !toInt64(f[3], v[2], 0, 1 << 20) || !toInt64(f[5], v[3], 0, 0xFFFFFFFF) || !toInt64(f[6], v[4], -300, 300))
            continue;
        r.score = v[0];
        r.accuracy = static_cast<int>(v[1]);
        r.maxCombo = static_cast<int>(v[2]);
        r.rank = f[4];
        r.mods = static_cast<uint32_t>(v[3]);
        r.offsetMs = static_cast<int>(v[4]);
        maps_[f[0]] = r;
    }
}

std::string Records::serialize() const {
    std::string out;
    for (const auto& [key, r] : maps_) {
        out += key + '\t' + std::to_string(r.score) + '\t' + std::to_string(r.accuracy) + '\t' +
               std::to_string(r.maxCombo) + '\t' + r.rank + '\t' + std::to_string(r.mods) + '\t' +
               std::to_string(r.offsetMs) + '\n';
    }
    return out;
}

const MapRecord* Records::find(const std::string& key) const {
    auto it = maps_.find(key);
    return it == maps_.end() ? nullptr : &it->second;
}

bool Records::submit(const std::string& key, int64_t score, int accuracy, int maxCombo, const std::string& rank,
                     uint32_t mods) {
    if (key.empty() || key.find_first_of("\t\r\n") != std::string::npos || !validRank(rank) || rank.empty())
        return false;
    MapRecord& r = maps_[key];
    if (r.played() && score <= r.score) return false;
    r.score = std::max<int64_t>(0, score);
    r.accuracy = std::clamp(accuracy, 0, 10000);
    r.maxCombo = std::max(0, maxCombo);
    r.rank = rank;
    r.mods = mods;
    return true;
}

void Records::setOffset(const std::string& key, int offsetMs) {
    if (key.empty() || key.find_first_of("\t\r\n") != std::string::npos) return;
    maps_[key].offsetMs = std::clamp(offsetMs, -300, 300);
}

int Records::offset(const std::string& key) const {
    const MapRecord* r = find(key);
    return r ? r->offsetMs : 0;
}

} // namespace core
