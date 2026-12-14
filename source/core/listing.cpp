#include "listing.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "json.hpp"

namespace core::listing {

const char* const kMirrorBase = "https://catboy.best";

std::string urlEncode(const std::string& s) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

const char* statusFilterName(StatusFilter f) {
    static const char* const names[] = {"leaderboard", "ranked", "loved", "any status"};
    return names[static_cast<int>(f) % static_cast<int>(StatusFilter::Count)];
}

const char* sortOrderName(SortOrder s) {
    static const char* const names[] = {"most played", "relevance", "newest", "favourites"};
    return names[static_cast<int>(s) % static_cast<int>(SortOrder::Count)];
}

std::string searchUrl(const std::string& query, int offset, StatusFilter status, SortOrder sort) {
    std::string url = std::string(kMirrorBase) + "/api/v2/search?query=" + urlEncode(query) +
                      "&limit=" + std::to_string(kPageSize) + "&offset=" + std::to_string(std::max(0, offset)) +
                      "&mode=0";
    switch (sort) {
    case SortOrder::Plays: url += "&sort=play_count:desc"; break;
    case SortOrder::Newest: url += "&sort=ranked_date:desc"; break;
    case SortOrder::Favourites: url += "&sort=favourite_count:desc"; break;
    default: break; // relevance: the mirror's own order
    }
    switch (status) {
    case StatusFilter::Leaderboard: url += "&status=1&status=2&status=3&status=4"; break;
    case StatusFilter::Ranked: url += "&status=1&status=2"; break;
    case StatusFilter::Loved: url += "&status=4"; break;
    default: break;
    }
    return url;
}

std::string downloadUrl(int setId) { return std::string(kMirrorBase) + "/d/" + std::to_string(setId) + "n"; }
std::string previewAudioUrl(int beatmapId) {
    return std::string(kMirrorBase) + "/preview/audio/" + std::to_string(beatmapId);
}
std::string previewBackgroundUrl(int beatmapId) {
    return std::string(kMirrorBase) + "/preview/background/" + std::to_string(beatmapId);
}

namespace {

// osu!'s numeric "ranked" field, for answers without a "status" string.
std::string statusFromRanked(double r) {
    switch (std::isfinite(r) ? static_cast<int>(std::clamp(r, -9.0, 9.0)) : 9) {
    case -2: return "graveyard";
    case -1: return "wip";
    case 0: return "pending";
    case 1: return "ranked";
    case 2: return "approved";
    case 3: return "qualified";
    case 4: return "loved";
    default: return "";
    }
}

long long toCount(double v) { return std::isfinite(v) && v > 0 ? static_cast<long long>(std::min(v, 1e15)) : 0; }

int toId(double v) { return std::isfinite(v) && v > 0 && v < 2e9 ? static_cast<int>(v) : 0; }

bool isStandard(const json::Value& b) {
    if (const json::Value* m = b.get("mode_int")) return m->type == json::Value::Type::Number && m->number == 0;
    if (const json::Value* m = b.get("mode")) {
        if (m->type == json::Value::Type::String) return m->string == "osu";
        if (m->type == json::Value::Type::Number) return m->number == 0;
    }
    return false;
}

std::string clip(std::string s, size_t max) {
    if (s.size() <= max) return s;
    s.resize(max);
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back(); // continuation bytes
    if (!s.empty() && (static_cast<unsigned char>(s.back()) & 0x80)) s.pop_back();          // dangling lead byte
    return s;
}

} // namespace

bool parseSearch(const std::string& text, std::vector<RemoteSet>& out) {
    out.clear();
    json::Value root;
    if (!json::parse(text, root) || !root.isArray()) return false;
    for (const json::Value& s : root.items) {
        if (!s.isObject()) continue;
        RemoteSet set;
        set.id = toId(s.num("id"));
        if (set.id == 0) continue;
        set.title = clip(s.str("title"), 200);
        set.artist = clip(s.str("artist"), 200);
        set.creator = clip(s.str("creator"), 60);
        set.status = clip(s.str("status"), 20);
        if (set.status.empty()) set.status = statusFromRanked(s.num("ranked", 99));
        set.bpm = s.num("bpm");
        set.playCount = toCount(s.num("play_count"));
        set.favourites = toCount(s.num("favourite_count"));
        const json::Value* maps = s.get("beatmaps");
        if (!maps || !maps->isArray()) continue;
        for (const json::Value& b : maps->items) {
            if (!b.isObject() || !isStandard(b)) continue;
            RemoteMap m;
            m.id = toId(b.num("id"));
            if (m.id == 0) continue;
            m.version = clip(b.str("version"), 120);
            m.stars = b.num("difficulty_rating");
            if (!std::isfinite(m.stars) || m.stars < 0) m.stars = 0;
            set.lengthSec = std::max(set.lengthSec, static_cast<int>(std::clamp(b.num("total_length"), 0.0, 36000.0)));
            set.maps.push_back(std::move(m));
        }
        if (set.maps.empty()) continue;
        std::stable_sort(set.maps.begin(), set.maps.end(),
                         [](const RemoteMap& a, const RemoteMap& b) { return a.stars < b.stars; });
        out.push_back(std::move(set));
    }
    return true;
}

bool allowedUrl(const std::string& url) {
    const std::string scheme = "https://";
    if (url.compare(0, scheme.size(), scheme) != 0) return false;
    size_t end = url.find_first_of("/?#", scheme.size());
    std::string host = url.substr(scheme.size(), end == std::string::npos ? std::string::npos : end - scheme.size());
    if (host.find('@') != std::string::npos) return false; // no user info tricks
    size_t colon = host.find(':');
    if (colon != std::string::npos) {
        if (host.substr(colon) != ":443") return false;
        host.resize(colon);
    }
    for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::string base = "catboy.best";
    if (host == base) return true;
    return host.size() > base.size() + 1 && host.compare(host.size() - base.size() - 1, std::string::npos, "." + base) == 0;
}

std::string archiveName(const RemoteSet& set) {
    std::string name = std::to_string(set.id) + " " + set.artist + " - " + set.title;
    std::string safe;
    for (char c : name) {
        unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || std::string("/\\:*?\"<>|").find(c) != std::string::npos) safe += '_';
        else safe += c;
    }
    safe = clip(safe, 120);
    while (!safe.empty() && (safe.back() == ' ' || safe.back() == '.')) safe.pop_back();
    return safe + ".osz";
}

} // namespace core::listing
