#include "storage.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "skin_config.hpp"
#include "zip.hpp"

namespace platform {

const char* const kDataDir = "sdmc:/3ds/3su";
const char* const kSongsDir = "sdmc:/3ds/3su/songs";
const char* const kSettingsPath = "sdmc:/3ds/3su/settings.ini";
const char* const kRecordsPath = "sdmc:/3ds/3su/records.tsv";
const char* const kImportedDir = "sdmc:/3ds/3su/imported";
const char* const kSkinsDir = "sdmc:/3ds/3su/skins";
const char* const kCachePath = "sdmc:/3ds/3su/library.cache";

bool readTextFile(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size < 0 || size > 16 * 1024 * 1024) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<size_t>(size));
    size_t got = size > 0 ? std::fread(out.data(), 1, static_cast<size_t>(size), f) : 0;
    std::fclose(f);
    out.resize(got);
    return true;
}

bool writeTextFile(const std::string& path, const std::string& data) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t n = std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    return n == data.size();
}

std::string recordKey(const SongEntry& song) {
    std::string prefix = std::string(kSongsDir) + "/";
    return song.osuPath.compare(0, prefix.size(), prefix) == 0 ? song.osuPath.substr(prefix.size()) : song.osuPath;
}

void loadRecords(core::Records& records) {
    std::string text;
    std::string tmp = std::string(kRecordsPath) + ".tmp";
    // A save cut off between removing the old file and renaming the new one leaves only the .tmp.
    if (readTextFile(kRecordsPath, text) || readTextFile(tmp, text)) records.parse(text);
}

bool saveRecords(const core::Records& records) {
    std::string tmp = std::string(kRecordsPath) + ".tmp";
    if (!writeTextFile(tmp, records.serialize())) return false;
    std::remove(kRecordsPath);
    return std::rename(tmp.c_str(), kRecordsPath) == 0;
}

void ensureDirectories() {
    mkdir("sdmc:/3ds", 0777);
    mkdir(kDataDir, 0777);
    mkdir(kSongsDir, 0777);
    mkdir(kSkinsDir, 0777);
}

namespace {

bool endsWithNoCase(const std::string& s, const char* suffix) {
    size_t n = std::strlen(suffix);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; ++i) {
        if (std::tolower(static_cast<unsigned char>(s[s.size() - n + i])) != suffix[i]) return false;
    }
    return true;
}

bool isDirectory(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::string lowerCopy(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

} // namespace

std::string SongEntry::displayTitle() const {
    return meta.titleUnicode.empty() ? meta.title : meta.titleUnicode;
}

std::string SongEntry::displayArtist() const {
    return meta.artistUnicode.empty() ? meta.artist : meta.artistUnicode;
}

namespace {

constexpr const char* kCacheHeader = "3su-library-cache 1";

// Tabs and newlines would break the line format; metadata never needs them.
std::string cacheField(const std::string& s) {
    std::string r = s;
    for (char& c : r)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return r;
}

void splitTabs(const std::string& line, std::vector<std::string>& out) {
    out.clear();
    size_t start = 0;
    while (true) {
        size_t tab = line.find('\t', start);
        out.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
}

} // namespace

std::string serializeCacheEntry(const std::string& path, long long size, long long mtime, const core::Beatmap& m) {
    char nums[512];
    std::snprintf(nums, sizeof(nums), "%lld\t%lld\t%d\t%d\t%d\t%.9g\t%.9g\t%.9g\t%.9g\t%d\t%d\t%d\t%.17g\t%.17g\t%.17g\t%.17g\t%.17g",
                  size, mtime, m.formatVersion, m.mode, m.previewTime, static_cast<double>(m.circleSize),
                  static_cast<double>(m.overallDifficulty), static_cast<double>(m.approachRate),
                  static_cast<double>(m.hpDrainRate), m.circleCount, m.sliderCount, m.spinnerCount, m.firstTimeMs,
                  m.lastTimeMs, m.bpmMin, m.bpmMax, m.bpmMain);
    std::string out = cacheField(path) + "\t" + nums;
    for (const std::string* f : {&m.title, &m.titleUnicode, &m.artist, &m.artistUnicode, &m.creator, &m.version,
                                 &m.source, &m.audioFilename, &m.backgroundFile})
        out += "\t" + cacheField(*f);
    return out;
}

bool parseCacheEntry(const std::string& line, std::string& path, long long& size, long long& mtime, core::Beatmap& m) {
    std::vector<std::string> f;
    splitTabs(line, f);
    if (f.size() != 1 + 17 + 9) return false;
    path = f[0];
    size = std::atoll(f[1].c_str());
    mtime = std::atoll(f[2].c_str());
    m = core::Beatmap{};
    m.formatVersion = std::atoi(f[3].c_str());
    m.mode = std::atoi(f[4].c_str());
    m.previewTime = std::atoi(f[5].c_str());
    m.circleSize = static_cast<float>(std::atof(f[6].c_str()));
    m.overallDifficulty = static_cast<float>(std::atof(f[7].c_str()));
    m.approachRate = static_cast<float>(std::atof(f[8].c_str()));
    m.hpDrainRate = static_cast<float>(std::atof(f[9].c_str()));
    m.circleCount = std::atoi(f[10].c_str());
    m.sliderCount = std::atoi(f[11].c_str());
    m.spinnerCount = std::atoi(f[12].c_str());
    m.firstTimeMs = std::atof(f[13].c_str());
    m.lastTimeMs = std::atof(f[14].c_str());
    m.bpmMin = std::atof(f[15].c_str());
    m.bpmMax = std::atof(f[16].c_str());
    m.bpmMain = std::atof(f[17].c_str());
    std::string* fields[] = {&m.title, &m.titleUnicode, &m.artist, &m.artistUnicode, &m.creator, &m.version,
                             &m.source, &m.audioFilename, &m.backgroundFile};
    for (size_t i = 0; i < 9; ++i) *fields[i] = f[18 + i];
    return true;
}

ScanResult scanSongs() { return scanSongsIn(kSongsDir, kCachePath); }

ScanResult scanSongsIn(const std::string& songsDir, const std::string& cachePath) {
    ScanResult result;
    DIR* root = opendir(songsDir.c_str());
    if (!root) return result;

    std::vector<std::string> folders;
    while (struct dirent* e = readdir(root)) {
        std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        std::string full = songsDir + "/" + name;
        if (endsWithNoCase(name, ".osz")) {
            ++result.archives;
            continue;
        }
        if (endsWithNoCase(name, ".part")) continue; // unfinished import
        if (isDirectory(full)) folders.push_back(full);
    }
    closedir(root);

    // Load the cache: path -> (size, mtime, metadata).
    struct Cached {
        long long size, mtime;
        core::Beatmap meta;
    };
    std::vector<std::pair<std::string, Cached>> cache;
    std::string text;
    if (!cachePath.empty() && readTextFile(cachePath, text) && text.compare(0, std::strlen(kCacheHeader), kCacheHeader) == 0) {
        size_t pos = text.find('\n');
        while (pos != std::string::npos && pos + 1 < text.size()) {
            size_t nl = text.find('\n', pos + 1);
            std::string line = text.substr(pos + 1, nl == std::string::npos ? std::string::npos : nl - pos - 1);
            pos = nl;
            Cached c;
            std::string path;
            if (parseCacheEntry(line, path, c.size, c.mtime, c.meta)) cache.emplace_back(std::move(path), std::move(c));
        }
        std::sort(cache.begin(), cache.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    }
    text.clear();
    text.shrink_to_fit();

    std::string newCache = std::string(kCacheHeader) + "\n";
    bool cacheChanged = false;
    size_t cacheHits = 0;
    core::ParseOptions opt;
    opt.metadataOnly = true;
    for (const std::string& folder : folders) {
        DIR* d = opendir(folder.c_str());
        if (!d) continue;
        while (struct dirent* e = readdir(d)) {
            std::string name = e->d_name;
            if (!endsWithNoCase(name, ".osu")) continue;
            SongEntry entry;
            entry.folder = folder;
            entry.osuPath = folder + "/" + name;
            struct stat st;
            if (stat(entry.osuPath.c_str(), &st) != 0) continue;
            long long size = static_cast<long long>(st.st_size), mtime = static_cast<long long>(st.st_mtime);

            auto it = std::lower_bound(cache.begin(), cache.end(), entry.osuPath,
                                       [](const auto& c, const std::string& p) { return c.first < p; });
            if (it != cache.end() && it->first == entry.osuPath && it->second.size == size && it->second.mtime == mtime) {
                entry.meta = std::move(it->second.meta);
                ++cacheHits;
            } else {
                cacheChanged = true;
                if (!readTextFile(entry.osuPath, text) || !core::parseBeatmap(text, entry.meta, nullptr, opt)) {
                    // Remember unusable files (other modes, broken) so they are not re-read every launch.
                    entry.meta = core::Beatmap{};
                    entry.meta.mode = -1;
                }
            }
            newCache += serializeCacheEntry(entry.osuPath, size, mtime, entry.meta) + "\n";
            if (entry.meta.mode != 0) {
                ++result.skipped;
                continue;
            }
            result.songs.push_back(std::move(entry));
        }
        closedir(d);
    }
    // Rewrite when something was added, changed or removed.
    if (!cachePath.empty() && (cacheChanged || cacheHits != cache.size())) writeTextFile(cachePath, newCache);

    std::sort(result.songs.begin(), result.songs.end(), [](const SongEntry& a, const SongEntry& b) {
        std::string ka = lowerCopy(a.meta.artist + " - " + a.meta.title);
        std::string kb = lowerCopy(b.meta.artist + " - " + b.meta.title);
        if (ka != kb) return ka < kb;
        if (a.folder != b.folder) return a.folder < b.folder;
        // Within a set: roughly by difficulty (OD + AR + CS), then name.
        float da = a.meta.overallDifficulty + static_cast<float>(a.meta.ar()) + a.meta.circleSize;
        float db = b.meta.overallDifficulty + static_cast<float>(b.meta.ar()) + b.meta.circleSize;
        if (da != db) return da < db;
        return a.meta.version < b.meta.version;
    });
    return result;
}

bool pathExists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

namespace {

// "name", or "name (2)", "name (3)"... whichever is free under `dir`.
std::string freeName(const std::string& dir, const std::string& name, bool keepExtension = false) {
    // Keep a file extension at the end: "set (2).osz".
    size_t dot = keepExtension ? name.rfind('.') : std::string::npos;
    std::string stem = dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
    std::string ext = stem.size() == name.size() ? "" : name.substr(stem.size());
    std::string candidate = name;
    for (int n = 2; pathExists(dir + "/" + candidate) || pathExists(dir + "/" + candidate + ".part"); ++n)
        candidate = stem + " (" + std::to_string(n) + ")" + ext;
    return candidate;
}

std::vector<std::string> listArchives(const std::string& dir, const char* ext) {
    std::vector<std::string> out;
    if (DIR* root = opendir(dir.c_str())) {
        while (struct dirent* e = readdir(root)) {
            std::string name = e->d_name;
            if (endsWithNoCase(name, ext) && !isDirectory(dir + "/" + name)) out.push_back(name);
        }
        closedir(root);
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

bool hasArchivesToImport() {
    return !listArchives(kSongsDir, ".osz").empty() || !listArchives(kSongsDir, ".osk").empty() ||
           !listArchives(kSkinsDir, ".osk").empty();
}

ImportResult importArchives(const std::function<bool(const ImportProgress&)>& progress, bool keepVideos) {
    return importArchivesIn(kSongsDir, kImportedDir, progress, keepVideos, kSkinsDir);
}

namespace {

// Extracts every `ext` archive in `srcDir` into its own folder under
// `destDir`, then moves the archive to `importedDir`.
ImportResult importFolder(const std::string& srcDir, const std::string& destDir, const std::string& importedDir,
                          const char* ext, const std::function<bool(const ImportProgress&)>& progress,
                          bool keepVideos, ImportProgress& p, int archiveBase, int archiveTotal) {
    ImportResult result;
    std::vector<std::string> archives = listArchives(srcDir, ext);
    if (archives.empty()) return result;
    mkdir(destDir.c_str(), 0777);
    mkdir(importedDir.c_str(), 0777);
    p.archives = archiveTotal;
    auto makeDir = [](const std::string& path) { return mkdir(path.c_str(), 0777) == 0 || isDirectory(path); };

    for (size_t i = 0; i < archives.size(); ++i) {
        const std::string& file = archives[i];
        p.archive = archiveBase + static_cast<int>(i) + 1;
        p.name = file;
        p.file = p.files = 0;
        p.bytes = p.totalBytes = 0;
        if (progress && !progress(p)) break;

        std::string stem = core::skinFolderFromArchive(file);
        if (stem == "skin" && std::string(ext) == ".osz") stem = "beatmap";
        // Reuse a ".part" folder left by an interrupted import instead of piling up new ones.
        std::string folder = pathExists(destDir + "/" + stem + ".part") ? stem : freeName(destDir, stem);
        std::string partDir = destDir + "/" + folder + ".part";
        std::string zipPath = srcDir + "/" + file;

        core::ExtractOptions opt;
        opt.keepMp4Videos = keepVideos;
        bool stopped = false;
        opt.progress = [&](const core::ExtractProgress& e) {
            p.file = e.files;
            p.files = e.totalFiles;
            p.bytes = e.bytes;
            p.totalBytes = e.totalBytes;
            if (progress && !progress(p)) stopped = true;
            return !stopped;
        };
        std::string error;
        bool ok = core::extractArchive(zipPath, partDir, makeDir, opt, &error);
        std::string finalDir = destDir + "/" + folder;
        if (pathExists(finalDir)) finalDir = destDir + "/" + freeName(destDir, folder);
        if (ok && std::rename(partDir.c_str(), finalDir.c_str()) != 0) {
            ok = false;
            error = "cannot rename folder";
        }
        if (ok) {
            std::string moved = importedDir + "/" + freeName(importedDir, file, true);
            std::rename(zipPath.c_str(), moved.c_str()); // if this fails the archive simply stays
            ++result.imported;
        } else {
            ++result.failed;
            result.lastError = file + ": " + error;
        }
        if (stopped) {
            result.stopped = true;
            break;
        }
    }
    return result;
}

void addResult(ImportResult& into, const ImportResult& r) {
    into.imported += r.imported;
    into.failed += r.failed;
    if (!r.lastError.empty()) into.lastError = r.lastError;
    into.stopped = into.stopped || r.stopped;
}

} // namespace

ImportResult importArchivesIn(const std::string& songsDir, const std::string& importedDir,
                              const std::function<bool(const ImportProgress&)>& progress, bool keepVideos,
                              const std::string& skinsDir) {
    ImportProgress p;
    const std::string skinsImported = skinsDir.empty() ? std::string() : skinsDir + "/imported";
    int songArchives = static_cast<int>(listArchives(songsDir, ".osz").size());
    int skinArchives = 0;
    if (!skinsDir.empty())
        skinArchives = static_cast<int>(listArchives(songsDir, ".osk").size() + listArchives(skinsDir, ".osk").size());
    const int total = songArchives + skinArchives;
    ImportResult result = importFolder(songsDir, songsDir, importedDir, ".osz", progress, keepVideos, p, 0, total);
    if (skinsDir.empty() || result.stopped) return result;
    // Skins dropped in the songs folder by mistake are picked up too.
    int base = songArchives;
    int inSongs = static_cast<int>(listArchives(songsDir, ".osk").size());
    addResult(result, importFolder(songsDir, skinsDir, importedDir, ".osk", progress, false, p, base, total));
    if (result.stopped) return result;
    addResult(result, importFolder(skinsDir, skinsDir, skinsImported, ".osk", progress, false, p, base + inSongs, total));
    return result;
}

std::vector<std::string> listSkinFolders() { return listSkinFoldersIn(kSkinsDir); }

std::vector<std::string> listSkinFoldersIn(const std::string& skinsDir) {
    std::vector<std::string> out;
    if (DIR* root = opendir(skinsDir.c_str())) {
        while (struct dirent* e = readdir(root)) {
            std::string name = e->d_name;
            if (name.empty() || name[0] == '.' || name == "imported" || endsWithNoCase(name, ".part")) continue;
            if (isDirectory(skinsDir + "/" + name)) out.push_back(name);
        }
        closedir(root);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string skinFolderPath(const std::string& skinsDir, const std::string& folder) {
    std::string dir = skinsDir + "/" + folder;
    // Many .osk archives wrap the skin in one more folder: use it when the
    // top level has no skin.ini and exactly one subfolder.
    if (pathExists(dir + "/skin.ini")) return dir;
    std::string only;
    int dirs = 0, files = 0;
    if (DIR* d = opendir(dir.c_str())) {
        while (struct dirent* e = readdir(d)) {
            std::string name = e->d_name;
            if (name == "." || name == "..") continue;
            if (isDirectory(dir + "/" + name)) {
                ++dirs;
                only = name;
            } else {
                ++files;
            }
        }
        closedir(d);
    }
    if (dirs == 1 && files == 0) return dir + "/" + only;
    return dir;
}


void Settings::load() {
    std::string text;
    if (readTextFile(kSettingsPath, text)) parse(text);
}

void Settings::save() const { writeTextFile(kSettingsPath, serialize()); }

void Settings::parse(const std::string& text) {
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string value = line.substr(eq + 1);
        if (key == "audio_offset_ms") audioOffsetMs = std::clamp(std::atoi(value.c_str()), -300, 300);
        else if (key == "music_volume") musicVolume = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.0f, 1.0f);
        else if (key == "effect_volume") effectVolume = std::clamp(static_cast<float>(std::atof(value.c_str())), 0.0f, 1.0f);
        else if (key == "playfield_scale") playfieldScalePercent = std::clamp(std::atoi(value.c_str()), 50, 62);
        else if (key == "hit_error_meter") showHitErrorMeter = value == "1";
        else if (key == "judgement_counts") showJudgementCounts = value == "1";
        else if (key == "health_with_no_fail") showHealthWhenNoFail = value == "1";
        else if (key == "buttons_click") buttonsClick = value == "1";
        else if (key == "pad_cursor") padCursor = value == "1";
        else if (key == "background_dim") backgroundDimPercent = std::clamp(std::atoi(value.c_str()), 0, 100);
        else if (key == "background_blur") backgroundBlurPercent = std::clamp(std::atoi(value.c_str()), 0, 100);
        else if (key == "storyboard") showStoryboard = value == "1";
        else if (key == "video") showVideo = value == "1";
        else if (key == "skin") skin = value;
        else if (key == "song_sort") songSort = std::clamp(std::atoi(value.c_str()), 0, 5);
        else if (key == "relay_server") relayServer = value.substr(0, 128);
        else if (key == "perf_overlay") perfOverlay = value == "1";
        else if (key == "mods") mods = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
        else if (key == "last_song") lastSong = value;
    }
}

std::string Settings::serialize() const {
    char buf[128];
    std::string out;
    std::snprintf(buf, sizeof(buf), "audio_offset_ms=%d\n", audioOffsetMs);
    out += buf;
    std::snprintf(buf, sizeof(buf), "music_volume=%.2f\n", static_cast<double>(musicVolume));
    out += buf;
    std::snprintf(buf, sizeof(buf), "effect_volume=%.2f\n", static_cast<double>(effectVolume));
    out += buf;
    std::snprintf(buf, sizeof(buf), "mods=%lu\n", static_cast<unsigned long>(mods));
    out += buf;
    std::snprintf(buf, sizeof(buf), "playfield_scale=%d\n", playfieldScalePercent);
    out += buf;
    out += std::string("hit_error_meter=") + (showHitErrorMeter ? "1" : "0") + "\n";
    out += std::string("judgement_counts=") + (showJudgementCounts ? "1" : "0") + "\n";
    out += std::string("health_with_no_fail=") + (showHealthWhenNoFail ? "1" : "0") + "\n";
    out += std::string("buttons_click=") + (buttonsClick ? "1" : "0") + "\n";
    out += std::string("pad_cursor=") + (padCursor ? "1" : "0") + "\n";
    std::snprintf(buf, sizeof(buf), "background_dim=%d\nbackground_blur=%d\n", backgroundDimPercent, backgroundBlurPercent);
    out += buf;
    out += std::string("storyboard=") + (showStoryboard ? "1" : "0") + "\n";
    out += std::string("video=") + (showVideo ? "1" : "0") + "\n";
    out += "skin=" + skin + "\n";
    out += "song_sort=" + std::to_string(songSort) + "\n";
    out += "relay_server=" + relayServer + "\n";
    out += std::string("perf_overlay=") + (perfOverlay ? "1" : "0") + "\n";
    out += "last_song=" + lastSong + "\n";
    return out;
}

} // namespace platform
