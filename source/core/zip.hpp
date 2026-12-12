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

    // Extract one entry to `outPath` (overwrites). Checks the CRC. The file is
    // sized up front and written in `bufferBytes` blocks (few, large writes
    // are much faster on the 3DS SD card). `onWrite(n)` runs after each block;
    // returning false cancels.
    bool extract(const ZipEntry& e, const std::string& outPath, std::string* error = nullptr,
                 const std::function<bool(size_t)>& onWrite = {}, size_t bufferBytes = 256 * 1024);
    // Extract one entry into memory (for small files such as .osu).
    bool extractToMemory(const ZipEntry& e, std::string& out, std::string* error = nullptr);

private:
    bool readEntryData(const ZipEntry& e, const std::function<bool(const uint8_t*, size_t)>& sink, std::string* error,
                       size_t chunk = 32 * 1024);

    std::FILE* file_ = nullptr;
    std::vector<ZipEntry> entries_;
};

// Turns an archive path into a safe relative path, or "" to skip it:
// no absolute paths, no "..", backslashes become '/', characters FAT cannot
// store become '_', and invalid UTF-8 bytes become '_'.
std::string sanitizeArchivePath(const std::string& name);

// Same rules for a single folder or file name (no '/').
std::string sanitizeFileName(const std::string& name);

struct ExtractProgress {
    int files = 0, totalFiles = 0;      // files finished
    uint64_t bytes = 0, totalBytes = 0; // uncompressed bytes written so far / in all
};

struct ExtractOptions {
    // Skip video files: they are large, and only MP4/MOV (H.264) can play,
    // on New 3DS models. keepMp4Videos keeps .mp4, .m4v and .mov files.
    bool skipVideos = true;
    bool keepMp4Videos = false;
    // Read/write block size.
    size_t bufferBytes = 256 * 1024;
    // Called after every block written and after each file; return false to
    // cancel (the file being written is removed).
    std::function<bool(const ExtractProgress&)> progress;
};

// Extract every file of the archive at `zipPath` into the directory
// `destDir` (created, with subdirectories, through `makeDir`). Returns false on
// a broken archive or a write error.
bool extractArchive(const std::string& zipPath, const std::string& destDir,
                    const std::function<bool(const std::string&)>& makeDir, const ExtractOptions& options = {},
                    std::string* error = nullptr);

} // namespace core
