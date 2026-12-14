#pragma once

// The in-game beatmap listing: searches and downloads go to Mino
// (catboy.best), a community beatmap mirror. Never to official osu! servers.
// Endpoints as Mino's API and its public clients use them:
//   GET /api/v2/search?query=&limit=&offset=&mode=&sort=field:dir&status=N...
//       array of beatmap sets; status repeats, numbers as osu!'s ranked field
//       (sort and status names as osu-droid's and Interlude's Mino clients send them)
//   GET /d/{setId}n                                  .osz without video
//   GET /preview/audio/{beatmapId}, /preview/background/{beatmapId}
// Mino answers 403 to requests without an app User-Agent.

#include <string>
#include <vector>

namespace core::listing {

extern const char* const kMirrorBase;  // "https://catboy.best"
constexpr int kPageSize = 30;

struct RemoteMap {
    int id = 0;
    std::string version;
    double stars = 0.0;
};

struct RemoteSet {
    int id = 0;
    std::string title, artist, creator, status; // status: "ranked", "loved", ...
    double bpm = 0.0;
    long long playCount = 0, favourites = 0;
    int lengthSec = 0;
    std::vector<RemoteMap> maps; // standard-mode difficulties, easiest first
};

std::string urlEncode(const std::string& s);
// What the listing asks for, after lazer's listing filters.
enum class StatusFilter { Leaderboard, Ranked, Loved, Any, Count }; // Leaderboard: ranked, approved, qualified, loved
enum class SortOrder { Plays, Relevance, Newest, Favourites, Count };
const char* statusFilterName(StatusFilter f);
const char* sortOrderName(SortOrder s);

std::string searchUrl(const std::string& query, int offset, StatusFilter status = StatusFilter::Leaderboard,
                      SortOrder sort = SortOrder::Plays);
std::string downloadUrl(int setId);
std::string previewAudioUrl(int beatmapId);
std::string previewBackgroundUrl(int beatmapId);

// Parses a search answer. Sets without a standard-mode difficulty are left
// out. False if the text is not a JSON array.
bool parseSearch(const std::string& json, std::vector<RemoteSet>& out);

// Only Mino's own hosts (https://catboy.best and its regional
// *.catboy.best servers); redirects anywhere else are refused.
bool allowedUrl(const std::string& url);

// "123 Artist - Title.osz", safe for the SD card.
std::string archiveName(const RemoteSet& set);

} // namespace core::listing
