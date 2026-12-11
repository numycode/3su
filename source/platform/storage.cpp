#include "storage.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "zip.hpp"

namespace platform {

const char* const kDataDir = "sdmc:/3ds/3su";
const char* const kSongsDir = "sdmc:/3ds/3su/songs";
const char* const kSettingsPath = "sdmc:/3ds/3su/settings.ini";
const char* const kImportedDir = "sdmc:/3ds/3su/imported";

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

void ensureDirectories() {
    mkdir("sdmc:/3ds", 0777);
    mkdir(kDataDir, 0777);
    mkdir(kSongsDir, 0777);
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

ScanResult scanSongs() {
    ScanResult result;
    DIR* root = opendir(kSongsDir);
    if (!root) return result;

    std::vector<std::string> folders;
    while (struct dirent* e = readdir(root)) {
        std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        std::string full = std::string(kSongsDir) + "/" + name;
        if (endsWithNoCase(name, ".osz")) {
            ++result.archives;
            continue;
        }
        if (endsWithNoCase(name, ".part")) continue; // unfinished import
        if (isDirectory(full)) folders.push_back(full);
    }
    closedir(root);

    std::string text;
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
            if (!readTextFile(entry.osuPath, text) || !core::parseBeatmap(text, entry.meta, nullptr, opt)) {
                ++result.skipped;
                continue;
            }
            result.songs.push_back(std::move(entry));
        }
        closedir(d);
    }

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

namespace {

bool pathExists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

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

} // namespace

ImportResult importArchives(const std::function<bool(const ImportProgress&)>& progress) {
    return importArchivesIn(kSongsDir, kImportedDir, progress);
}

ImportResult importArchivesIn(const std::string& songsDir, const std::string& importedDir,
                              const std::function<bool(const ImportProgress&)>& progress) {
    ImportResult result;
    std::vector<std::string> archives;
    if (DIR* root = opendir(songsDir.c_str())) {
        while (struct dirent* e = readdir(root)) {
            std::string name = e->d_name;
            if (endsWithNoCase(name, ".osz") && !isDirectory(songsDir + "/" + name)) archives.push_back(name);
        }
        closedir(root);
    }
    std::sort(archives.begin(), archives.end());
    if (archives.empty()) return result;
    mkdir(importedDir.c_str(), 0777);

    ImportProgress p;
    p.archives = static_cast<int>(archives.size());
    auto makeDir = [](const std::string& path) { return mkdir(path.c_str(), 0777) == 0 || isDirectory(path); };

    for (size_t i = 0; i < archives.size(); ++i) {
        const std::string& file = archives[i];
        p.archive = static_cast<int>(i) + 1;
        p.name = file;
        p.file = p.files = 0;
        if (progress && !progress(p)) break;

        std::string stem = core::sanitizeFileName(file.substr(0, file.size() - 4));
        if (stem.empty()) stem = "beatmap";
        // Reuse a ".part" folder left by an interrupted import instead of piling up new ones.
        std::string folder = pathExists(songsDir + "/" + stem + ".part") ? stem : freeName(songsDir, stem);
        std::string partDir = songsDir + "/" + folder + ".part";
        std::string zipPath = songsDir + "/" + file;

        core::ExtractOptions opt;
        bool stopped = false;
        opt.progress = [&](int done, int total) {
            p.file = done;
            p.files = total;
            if (progress && !progress(p)) stopped = true;
            return !stopped;
        };
        std::string error;
        bool ok = core::extractArchive(zipPath, partDir, makeDir, opt, &error);
        std::string finalDir = songsDir + "/" + folder;
        if (pathExists(finalDir)) finalDir = songsDir + "/" + freeName(songsDir, folder);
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
        if (stopped) break;
    }
    return result;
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
        else if (key == "playfield_scale") playfieldScalePercent = std::clamp(std::atoi(value.c_str()), 50, 62);
        else if (key == "hit_error_meter") showHitErrorMeter = value == "1";
        else if (key == "judgement_counts") showJudgementCounts = value == "1";
        else if (key == "health_with_no_fail") showHealthWhenNoFail = value == "1";
        else if (key == "buttons_click") buttonsClick = value == "1";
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
    std::snprintf(buf, sizeof(buf), "mods=%lu\n", static_cast<unsigned long>(mods));
    out += buf;
    std::snprintf(buf, sizeof(buf), "playfield_scale=%d\n", playfieldScalePercent);
    out += buf;
    out += std::string("hit_error_meter=") + (showHitErrorMeter ? "1" : "0") + "\n";
    out += std::string("judgement_counts=") + (showJudgementCounts ? "1" : "0") + "\n";
    out += std::string("health_with_no_fail=") + (showHealthWhenNoFail ? "1" : "0") + "\n";
    out += std::string("buttons_click=") + (buttonsClick ? "1" : "0") + "\n";
    out += "last_song=" + lastSong + "\n";
    return out;
}

} // namespace platform
