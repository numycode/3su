#pragma once

// MD5 (RFC 1321), used to tell whether two players have the same beatmap
// file, as .osu files are identified by their MD5 hash. Not for security.

#include <cstddef>
#include <cstdint>
#include <string>

namespace core {

class Md5 {
public:
    Md5();
    void update(const void* data, size_t size);
    // Lowercase hex digest; the object must not be updated afterwards.
    std::string hexDigest();

private:
    void block(const uint8_t* p);
    uint32_t state_[4];
    uint64_t length_ = 0; // bytes
    uint8_t buffer_[64];
    size_t used_ = 0;
};

std::string md5Hex(const std::string& data);
// MD5 of a file's contents, or "" when it cannot be read.
std::string md5File(const std::string& path);

} // namespace core
