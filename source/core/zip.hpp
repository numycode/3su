#pragma once

// Minimal zip reader for .osz beatmap archives: reads the central directory
// and extracts entries (stored or deflate) to files, streaming through a small
// buffer so large archives never have to fit in memory. Uses stdio and zlib,
// so it runs on the host (tests) and on the 3DS alike.

#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace core {

struct ZipEntry {
    std::string name;      // path inside the archive, '/' separated
    uint16_t method = 0;   // 0 stored, 8 deflate
    uint16_t flags = 0;
    uint32_t crc = 0;
    uint64_t compressedSize = 0;
    uint64_t size = 0;
    uint64_t localHeaderOffset = 0;
    bool isDirectory() const { return !name.empty() && name.back() == '/'; }
};

class ZipReader {
public:
    ~ZipReader();
    bool open(const std::string& path, std::string* error = nullptr);
    void close();
    const std::vector<ZipEntry>& entries() const { return entries_; }

    // Extract one entry to `outPath` (overwrites). Checks the CRC.
    bool extract(const ZipEntry& e, const std::string& outPath, std::string* error = nullptr);
    // Extract one entry into memory (for small files such as .osu).
    bool extractToMemory(const ZipEntry& e, std::string& out, std::string* error = nullptr);

private:
    bool readEntryData(const ZipEntry& e, const std::function<bool(const uint8_t*, size_t)>& sink, std::string* error);

    std::FILE* file_ = nullptr;
    std::vector<ZipEntry> entries_;
};

// Turns an archive path into a safe relative path, or "" to skip it:
// no absolute paths, no "..", backslashes become '/', characters FAT cannot
// store become '_', and invalid UTF-8 bytes become '_'.
std::string sanitizeArchivePath(const std::string& name);

// Same rules for a single folder or file name (no '/').
std::string sanitizeFileName(const std::string& name);

struct ExtractOptions {
    // Skip video files: the 3DS cannot play them and they are large.
    bool skipVideos = true;
    // Called after each file with (done, total); return false to cancel.
    std::function<bool(int, int)> progress;
};

// Extract every file of the archive at `zipPath` into the directory
// `destDir` (created, with subdirectories, through `makeDir`). Returns false on
// a broken archive or a write error.
bool extractArchive(const std::string& zipPath, const std::string& destDir,
                    const std::function<bool(const std::string&)>& makeDir, const ExtractOptions& options = {},
                    std::string* error = nullptr);

} // namespace core
