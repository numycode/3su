#pragma once

// A small MP4/MOV demuxer for beatmap background videos: finds the first
// H.264 video track and builds its sample table (file offset, size, decode
// and presentation time, keyframe flag) plus the SPS/PPS from avcC, so the
// 3DS's hardware decoder can be fed NAL units straight from the SD card.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace core {

struct Mp4Sample {
    uint64_t offset = 0;
    uint32_t size = 0;
    double dtsMs = 0;  // decode time
    double ptsMs = 0;  // presentation time (edit list applied)
    bool keyframe = false;
};

struct Mp4Video {
    int width = 0, height = 0;
    int nalLengthSize = 4; // bytes before each NAL unit in a sample
    std::vector<std::vector<uint8_t>> sps, pps;
    std::vector<Mp4Sample> samples; // decode order
    double durationMs = 0;
};

// Reads `n` bytes at `offset` into `buf`; false on a short read.
using Mp4Read = std::function<bool(uint64_t offset, void* buf, size_t n)>;

bool parseMp4(const Mp4Read& read, uint64_t fileSize, Mp4Video& out, std::string* error = nullptr);

// Split one sample (length-prefixed NAL units) into its units: pairs of
// (start, length) inside `data`. Stops at the first malformed length.
std::vector<std::pair<size_t, size_t>> splitNalUnits(const uint8_t* data, size_t size, int nalLengthSize);

// Index of the last keyframe at or before `ms` (by presentation time), or 0.
size_t keyframeBefore(const Mp4Video& v, double ms);

// Presentation times sorted ascending: a decoder outputs frames in this
// order, so the k-th frame out shows at the k-th entry.
std::vector<double> presentationTimes(const Mp4Video& v);

} // namespace core
