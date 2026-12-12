#include "zip.hpp"

#include <zlib.h>

#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <memory>

namespace core {
namespace {

constexpr uint32_t kEocdSig = 0x06054b50;
constexpr uint32_t kCentralSig = 0x02014b50;
constexpr uint32_t kLocalSig = 0x04034b50;
constexpr uint32_t kZip64EocdSig = 0x06064b50;
constexpr uint32_t kZip64LocatorSig = 0x07064b50;
constexpr size_t kChunk = 32 * 1024;

uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) { return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16)) | (static_cast<uint32_t>(p[3]) << 24); }
uint64_t rd64(const uint8_t* p) { return static_cast<uint64_t>(rd32(p)) | (static_cast<uint64_t>(rd32(p + 4)) << 32); }

bool seekTo(std::FILE* f, uint64_t pos) {
    if (pos > 0x7fffffffULL) return false; // archives over 2 GiB are not supported
    return std::fseek(f, static_cast<long>(pos), SEEK_SET) == 0;
}

bool fail(std::string* error, const char* msg) {
    if (error) *error = msg;
    return false;
}

bool isVideo(const std::string& name) {
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* ext : {".mp4", ".avi", ".flv", ".mkv", ".wmv", ".m4v", ".mpg", ".mpeg", ".webm", ".mov"}) {
        size_t n = std::strlen(ext);
        if (lower.size() >= n && lower.compare(lower.size() - n, n, ext) == 0) return true;
    }
    return false;
}

bool isMp4Video(const std::string& name) {
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char* ext : {".mp4", ".m4v", ".mov"}) {
        size_t n = std::strlen(ext);
        if (lower.size() >= n && lower.compare(lower.size() - n, n, ext) == 0) return true;
    }
    return false;
}

// Length of a valid UTF-8 sequence starting at s[i], or 0.
size_t utf8Length(const std::string& s, size_t i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    for (size_t k = 1; k < n; ++k)
        if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return 0;
    return n;
}

} // namespace

std::string sanitizeFileName(const std::string& name) {
    std::string out;
    for (size_t i = 0; i < name.size();) {
        size_t n = utf8Length(name, i);
        if (n == 0) {
            out += '_';
            ++i;
            continue;
        }
        if (n == 1) {
            char c = name[i];
            if (static_cast<unsigned char>(c) < 0x20 || std::strchr("<>:\"/\\|?*", c)) c = '_';
            out += c;
        } else {
            out.append(name, i, n);
        }
        i += n;
    }
    // FAT does not keep trailing dots or spaces.
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out == "." || out == "..") out.clear();
    return out;
}

std::string sanitizeArchivePath(const std::string& name) {
    std::string path = name;
    std::replace(path.begin(), path.end(), '\\', '/');
    std::string out;
    size_t start = 0;
    while (start <= path.size()) {
        size_t slash = path.find('/', start);
        if (slash == std::string::npos) slash = path.size();
        std::string part = path.substr(start, slash - start);
        start = slash + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") return "";
        if (part.size() >= 2 && part[1] == ':') return ""; // drive letter
        std::string clean = sanitizeFileName(part);
        if (clean.empty()) return "";
        if (!out.empty()) out += '/';
        out += clean;
    }
    return out;
}

ZipReader::~ZipReader() { close(); }

void ZipReader::close() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
    entries_.clear();
}

bool ZipReader::open(const std::string& path, std::string* error) {
    close();
    file_ = std::fopen(path.c_str(), "rb");
    if (!file_) return fail(error, "cannot open archive");
    if (std::fseek(file_, 0, SEEK_END) != 0) return fail(error, "cannot seek archive");
    long sizeL = std::ftell(file_);
    if (sizeL < 22) return fail(error, "not a zip archive");
    uint64_t size = static_cast<uint64_t>(sizeL);

    // End of central directory: in the last 22 + 65535 bytes.
    size_t tail = static_cast<size_t>(std::min<uint64_t>(size, 22 + 65535));
    std::vector<uint8_t> buf(tail);
    if (!seekTo(file_, size - tail) || std::fread(buf.data(), 1, tail, file_) != tail) return fail(error, "cannot read archive");
    long eocd = -1;
    for (long i = static_cast<long>(tail) - 22; i >= 0; --i) {
        if (rd32(&buf[static_cast<size_t>(i)]) == kEocdSig) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) return fail(error, "not a zip archive");
    const uint8_t* e = &buf[static_cast<size_t>(eocd)];
    uint64_t count = rd16(e + 10);
    uint64_t cdSize = rd32(e + 12);
    uint64_t cdOffset = rd32(e + 16);

    // Zip64 end of central directory, when the 32-bit fields overflow.
    if ((count == 0xFFFF || cdOffset == 0xFFFFFFFF) && eocd >= 20 && rd32(e - 20) == kZip64LocatorSig) {
        uint64_t z64 = rd64(e - 20 + 8);
        uint8_t z[56];
        if (!seekTo(file_, z64) || std::fread(z, 1, sizeof(z), file_) != sizeof(z) || rd32(z) != kZip64EocdSig)
            return fail(error, "broken zip64 directory");
        count = rd64(z + 32);
        cdSize = rd64(z + 40);
        cdOffset = rd64(z + 48);
    }
    if (cdOffset + cdSize > size || cdSize > 64u * 1024 * 1024) return fail(error, "broken central directory");

    std::vector<uint8_t> cd(static_cast<size_t>(cdSize));
    if (!seekTo(file_, cdOffset) || (cdSize && std::fread(cd.data(), 1, cd.size(), file_) != cd.size()))
        return fail(error, "cannot read central directory");

    size_t p = 0;
    for (uint64_t i = 0; i < count; ++i) {
        if (p + 46 > cd.size() || rd32(&cd[p]) != kCentralSig) return fail(error, "broken central directory");
        const uint8_t* h = &cd[p];
        ZipEntry entry;
        entry.flags = rd16(h + 8);
        entry.method = rd16(h + 10);
        entry.crc = rd32(h + 16);
        entry.compressedSize = rd32(h + 20);
        entry.size = rd32(h + 24);
        size_t nameLen = rd16(h + 28), extraLen = rd16(h + 30), commentLen = rd16(h + 32);
        entry.localHeaderOffset = rd32(h + 42);
        if (p + 46 + nameLen + extraLen + commentLen > cd.size()) return fail(error, "broken central directory");
        entry.name.assign(reinterpret_cast<const char*>(h + 46), nameLen);

        // Zip64 extra field.
        const uint8_t* x = h + 46 + nameLen;
        for (size_t k = 0; k + 4 <= extraLen;) {
            uint16_t id = rd16(x + k), len = rd16(x + k + 2);
            if (k + 4 + len > extraLen) break;
            if (id == 0x0001) {
                const uint8_t* v = x + k + 4;
                size_t off = 0;
                if (entry.size == 0xFFFFFFFF && off + 8 <= len) { entry.size = rd64(v + off); off += 8; }
                if (entry.compressedSize == 0xFFFFFFFF && off + 8 <= len) { entry.compressedSize = rd64(v + off); off += 8; }
                if (entry.localHeaderOffset == 0xFFFFFFFF && off + 8 <= len) { entry.localHeaderOffset = rd64(v + off); }
            }
            k += 4 + len;
        }
        entries_.push_back(std::move(entry));
        p += 46 + nameLen + extraLen + commentLen;
    }
    return true;
}

bool ZipReader::readEntryData(const ZipEntry& e, const std::function<bool(const uint8_t*, size_t)>& sink,
                              std::string* error, size_t kChunk) {
    kChunk = std::clamp<size_t>(kChunk, 512, 4 * 1024 * 1024);
    if (!file_) return fail(error, "archive not open");
    if (e.flags & 1) return fail(error, "encrypted entry");
    if (e.method != 0 && e.method != 8) return fail(error, "unsupported compression method");

    uint8_t lh[30];
    if (!seekTo(file_, e.localHeaderOffset) || std::fread(lh, 1, sizeof(lh), file_) != sizeof(lh) || rd32(lh) != kLocalSig)
        return fail(error, "broken local header");
    uint64_t dataStart = e.localHeaderOffset + 30 + rd16(lh + 26) + rd16(lh + 28);
    if (!seekTo(file_, dataStart)) return fail(error, "cannot seek entry");

    std::unique_ptr<uint8_t[]> in(new uint8_t[kChunk]);
    uLong crc = crc32(0L, Z_NULL, 0);
    uint64_t remaining = e.compressedSize;
    uint64_t written = 0;

    if (e.method == 0) {
        while (remaining > 0) {
            size_t n = static_cast<size_t>(std::min<uint64_t>(remaining, kChunk));
            if (std::fread(in.get(), 1, n, file_) != n) return fail(error, "truncated entry");
            crc = crc32(crc, in.get(), static_cast<uInt>(n));
            if (!sink(in.get(), n)) return fail(error, "write failed");
            remaining -= n;
            written += n;
        }
    } else {
        std::unique_ptr<uint8_t[]> out(new uint8_t[kChunk]);
        z_stream zs;
        std::memset(&zs, 0, sizeof(zs));
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return fail(error, "inflate init failed");
        int ret = Z_OK;
        while (ret != Z_STREAM_END) {
            if (zs.avail_in == 0) {
                if (remaining == 0) break;
                size_t n = static_cast<size_t>(std::min<uint64_t>(remaining, kChunk));
                if (std::fread(in.get(), 1, n, file_) != n) {
                    inflateEnd(&zs);
                    return fail(error, "truncated entry");
                }
                remaining -= n;
                zs.next_in = in.get();
                zs.avail_in = static_cast<uInt>(n);
            }
            zs.next_out = out.get();
            zs.avail_out = static_cast<uInt>(kChunk);
            ret = inflate(&zs, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END) {
                inflateEnd(&zs);
                return fail(error, "corrupt deflate data");
            }
            size_t n = kChunk - zs.avail_out;
            if (n) {
                crc = crc32(crc, out.get(), static_cast<uInt>(n));
                written += n;
                if (written > e.size || !sink(out.get(), n)) {
                    inflateEnd(&zs);
                    return fail(error, written > e.size ? "entry larger than declared" : "write failed");
                }
            }
        }
        inflateEnd(&zs);
        if (ret != Z_STREAM_END) return fail(error, "truncated deflate data");
    }
    if (written != e.size) return fail(error, "size mismatch");
    if (static_cast<uint32_t>(crc) != e.crc) return fail(error, "CRC mismatch");
    return true;
}

bool ZipReader::extract(const ZipEntry& e, const std::string& outPath, std::string* error,
                        const std::function<bool(size_t)>& onWrite, size_t bufferBytes) {
    bufferBytes = std::clamp<size_t>(bufferBytes, 512, 4 * 1024 * 1024);
    std::FILE* out = std::fopen(outPath.c_str(), "wb");
    if (!out) return fail(error, "cannot create file");
    // We batch writes ourselves, so stdio buffering would only add a copy.
    std::setvbuf(out, nullptr, _IONBF, 0);
    // Sizing the file first saves the SD driver from growing it per write.
    if (e.size > 0 && e.size < 0x7fffffffULL) {
        if (ftruncate(fileno(out), static_cast<off_t>(e.size)) != 0) { /* fine: it just grows as we write */ }
    }
    std::unique_ptr<uint8_t[]> buf(new uint8_t[bufferBytes]);
    size_t used = 0;
    bool cancelled = false, writeFailed = false;
    auto flush = [&]() {
        if (used == 0) return true;
        if (std::fwrite(buf.get(), 1, used, out) != used) {
            writeFailed = true;
            return false;
        }
        size_t n = used;
        used = 0;
        if (onWrite && !onWrite(n)) {
            cancelled = true;
            return false;
        }
        return true;
    };
    bool ok = readEntryData(e, [&](const uint8_t* d, size_t n) {
        while (n > 0) {
            size_t take = std::min(n, bufferBytes - used);
            std::memcpy(buf.get() + used, d, take);
            used += take;
            d += take;
            n -= take;
            if (used == bufferBytes && !flush()) return false;
        }
        return true;
    }, error, bufferBytes);
    if (ok && !flush()) ok = false;
    if (cancelled) ok = fail(error, "cancelled");
    else if (writeFailed) ok = fail(error, "write failed (is the SD card full?)");
    if (std::fclose(out) != 0 && ok) ok = fail(error, "write failed");
    if (!ok) std::remove(outPath.c_str());
    return ok;
}

bool ZipReader::extractToMemory(const ZipEntry& e, std::string& out, std::string* error) {
    out.clear();
    if (e.size > 64u * 1024 * 1024) return fail(error, "entry too large");
    out.reserve(static_cast<size_t>(e.size));
    return readEntryData(e, [&](const uint8_t* d, size_t n) {
        out.append(reinterpret_cast<const char*>(d), n);
        return true;
    }, error);
}

bool extractArchive(const std::string& zipPath, const std::string& destDir,
                    const std::function<bool(const std::string&)>& makeDir, const ExtractOptions& options,
                    std::string* error) {
    ZipReader zip;
    if (!zip.open(zipPath, error)) return false;
    if (!makeDir(destDir)) return fail(error, "cannot create folder");

    std::vector<const ZipEntry*> files;
    ExtractProgress p;
    for (const auto& e : zip.entries()) {
        if (e.isDirectory()) continue;
        if (options.skipVideos && isVideo(e.name) && !(options.keepMp4Videos && isMp4Video(e.name))) continue;
        files.push_back(&e);
        if (!sanitizeArchivePath(e.name).empty()) p.totalBytes += e.size;
    }
    p.totalFiles = static_cast<int>(files.size());
    auto report = [&]() { return !options.progress || options.progress(p); };
    std::string lastDir;
    for (const ZipEntry* e : files) {
        std::string rel = sanitizeArchivePath(e->name);
        if (!rel.empty()) {
            // Create parent folders (once per folder in a row of files).
            size_t lastSlash = rel.rfind('/');
            std::string dir = lastSlash == std::string::npos ? std::string() : rel.substr(0, lastSlash);
            if (!dir.empty() && dir != lastDir) {
                for (size_t slash = rel.find('/'); slash != std::string::npos; slash = rel.find('/', slash + 1)) {
                    if (!makeDir(destDir + "/" + rel.substr(0, slash))) return fail(error, "cannot create folder");
                }
            }
            lastDir = dir;
            auto onWrite = [&](size_t n) {
                p.bytes += n;
                return report();
            };
            if (!zip.extract(*e, destDir + "/" + rel, error, onWrite, options.bufferBytes)) return false;
        }
        ++p.files;
        if (!report()) return fail(error, "cancelled");
    }
    return true;
}

} // namespace core
