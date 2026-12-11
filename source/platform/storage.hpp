#pragma once

// SD card layout, the song library and persistent settings.

#include <string>
#include <vector>

#include "beatmap.hpp"

namespace platform {

// sdmc:/3ds/3su/...
extern const char* const kDataDir;
extern const char* const kSongsDir;
extern const char* const kSettingsPath;

bool readTextFile(const std::string& path, std::string& out);
bool writeTextFile(const std::string& path, const std::string& data);
void ensureDirectories();

struct SongEntry {
    std::string folder;    // full path of the song folder
    std::string osuPath;   // full path of the .osu file
    core::Beatmap meta;    // metadata-only parse

    std::string audioPath() const { return folder + "/" + meta.audioFilename; }
    std::string displayTitle() const;
    std::string displayArtist() const;
};

struct ScanResult {
    std::vector<SongEntry> songs;
    int skipped = 0;     // files that failed to parse or were not standard mode
    int archives = 0;    // .osz files found (not extracted yet)
};

ScanResult scanSongs();

struct Settings {
    int audioOffsetMs = 0; // positive: notes are judged later
    float musicVolume = 0.8f;
    bool noFail = false;
    bool autoplay = false;
    std::string lastSong;  // osuPath of the last selection

    void load();
    void save() const;
};

} // namespace platform
