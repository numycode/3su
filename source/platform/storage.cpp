#include "storage.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace platform {

const char* const kDataDir = "sdmc:/3ds/3su";
const char* const kSongsDir = "sdmc:/3ds/3su/songs";
const char* const kSettingsPath = "sdmc:/3ds/3su/settings.ini";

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

void Settings::load() {
    std::string text;
    if (!readTextFile(kSettingsPath, text)) return;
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
        else if (key == "no_fail") noFail = value == "1";
        else if (key == "autoplay") autoplay = value == "1";
        else if (key == "last_song") lastSong = value;
    }
}

void Settings::save() const {
    char buf[128];
    std::string out;
    std::snprintf(buf, sizeof(buf), "audio_offset_ms=%d\n", audioOffsetMs);
    out += buf;
    std::snprintf(buf, sizeof(buf), "music_volume=%.2f\n", static_cast<double>(musicVolume));
    out += buf;
    out += std::string("no_fail=") + (noFail ? "1" : "0") + "\n";
    out += std::string("autoplay=") + (autoplay ? "1" : "0") + "\n";
    out += "last_song=" + lastSong + "\n";
    writeTextFile(kSettingsPath, out);
}

} // namespace platform
