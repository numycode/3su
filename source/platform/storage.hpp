#pragma once

// SD card layout, the song library and persistent settings.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "beatmap.hpp"
#include "records.hpp"

namespace platform {

// sdmc:/3ds/3su/...
extern const char* const kDataDir;
extern const char* const kSongsDir;
extern const char* const kSettingsPath;
extern const char* const kRecordsPath;
extern const char* const kImportedDir; // archives go here after a successful import
extern const char* const kCachePath;   // song metadata cache
extern const char* const kSkinsDir;   // one folder per imported skin; .osk archives go here

bool readTextFile(const std::string& path, std::string& out);
bool writeTextFile(const std::string& path, const std::string& data);
void ensureDirectories();
bool pathExists(const std::string& path);

struct SongEntry {
    std::string folder;    // full path of the song folder
    std::string osuPath;   // full path of the .osu file
    core::Beatmap meta;    // metadata-only parse

    std::string audioPath() const { return folder + "/" + meta.audioFilename; }
    std::string backgroundPath() const { return meta.backgroundFile.empty() ? std::string() : folder + "/" + meta.backgroundFile; }
    std::string displayTitle() const;
    std::string displayArtist() const;
};

// core::Records key of a map: its .osu path inside the songs folder.
std::string recordKey(const SongEntry& song);
void loadRecords(core::Records& records);
bool saveRecords(const core::Records& records); // via a temporary file, so a power cut keeps the old one

struct ScanResult {
    std::vector<SongEntry> songs;
    int skipped = 0;     // files that failed to parse or were not standard mode
    int archives = 0;    // .osz files found (not extracted yet)
};

// Scans the songs folder. Metadata comes from a cache file keyed by path,
// size and modification time, so only new or changed .osu files are read.
ScanResult scanSongs();
// Same with explicit paths (host tests). `cachePath` may be empty for no cache.
ScanResult scanSongsIn(const std::string& songsDir, const std::string& cachePath);

// Library cache lines (exposed for tests).
std::string serializeCacheEntry(const std::string& path, long long size, long long mtime, const core::Beatmap& meta);
bool parseCacheEntry(const std::string& line, std::string& path, long long& size, long long& mtime, core::Beatmap& meta);

struct ImportProgress {
    int archive = 0, archives = 0; // 1-based index of the archive being extracted
    int file = 0, files = 0;       // files done in that archive
    uint64_t bytes = 0, totalBytes = 0; // uncompressed bytes written / to write for that archive
    std::string name;              // archive file name
};

struct ImportResult {
    int imported = 0;
    int failed = 0;
    std::string lastError; // "name: reason" of the last failure
    bool stopped = false;  // progress() asked to stop
};

// Extract every .osz in the songs folder into its own folder (through a
// ".part" folder that is renamed when complete), then move the archive to
// kImportedDir. Skins (.osk, in the skins or the songs folder) go to their
// own folder under kSkinsDir. Nothing is deleted. `progress` returns false
// to stop.
// keepVideos: keep MP4/MOV background videos (for New 3DS video playback).
ImportResult importArchives(const std::function<bool(const ImportProgress&)>& progress, bool keepVideos = false);
bool hasArchivesToImport(); // any .osz or .osk waiting
// Same, with explicit folders (used by the host tests). An empty skinsDir
// skips skins.
ImportResult importArchivesIn(const std::string& songsDir, const std::string& importedDir,
                              const std::function<bool(const ImportProgress&)>& progress, bool keepVideos = false,
                              const std::string& skinsDir = std::string());

// Imported skin folders (names under kSkinsDir), sorted.
std::vector<std::string> listSkinFolders();
std::vector<std::string> listSkinFoldersIn(const std::string& skinsDir);
// The folder holding the skin's files: skinsDir/folder, or its only
// subfolder when the archive wrapped everything in one.
std::string skinFolderPath(const std::string& skinsDir, const std::string& folder);

struct Settings {
    int audioOffsetMs = 0; // positive: notes are judged later
    float musicVolume = 0.8f;
    float effectVolume = 0.8f; // hit sounds and menu sounds
    uint32_t mods = 0;     // core::ModSet bits
    std::string lastSong;  // osuPath of the last selection
    int songSort = 0;      // song select sort: folder, title, artist, mapper, bpm, length

    // Gameplay display.
    int playfieldScalePercent = 55;   // of the 512x384 playfield on the 320x240 screen (50..62)
    bool showHitErrorMeter = true;
    bool showJudgementCounts = true;
    bool showHealthWhenNoFail = true; // lazer: ShowHealthDisplayWhenCantFail
    // Background (lazer: DimLevel, BlurLevel, ShowStoryboard; video has its own switch here).
    int backgroundDimPercent = 70;  // 0..100
    int backgroundBlurPercent = 0;  // 0..100
    bool showStoryboard = true;
    bool showVideo = true;          // New 3DS only; others keep the still background
    // Skin (core::parseSkinChoice): argon, argon-pro, triangles, classic or user:<folder>.
    std::string skin = "argon";
    std::string relayServer; // online rooms: "host" or "host:port" of a 3su relay; empty = off
    // Input.
    bool buttonsClick = true;          // face buttons/D-pad/L/R click while the stylus touches
    bool padCursor = false;            // aim with the circle pad, click with buttons (no stylus needed)
    // Debug.
    bool perfOverlay = false;          // frame times, vertex use, audio underruns

    void load();
    void save() const;
    void parse(const std::string& text); // settings.ini contents; unknown keys are ignored
    std::string serialize() const;
};

} // namespace platform
