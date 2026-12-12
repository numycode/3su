#include "mp4.hpp"

#include <algorithm>
#include <cstring>

namespace core {
namespace {

constexpr size_t kMaxSamples = 2000000;   // ~9 hours at 60 fps
constexpr uint64_t kMaxBoxRead = 64u << 20; // sample tables bigger than this are refused

uint32_t be32(const uint8_t* p) { return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) | (uint32_t{p[2]} << 8) | p[3]; }
uint64_t be64(const uint8_t* p) { return (uint64_t{be32(p)} << 32) | be32(p + 4); }
uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }

bool fail(std::string* e, const char* msg) {
    if (e) *e = msg;
    return false;
}

struct Box {
    uint32_t type = 0;
    uint64_t start = 0;   // payload start
    uint64_t size = 0;    // payload size
};

constexpr uint32_t fourcc(const char* s) {
    return (uint32_t(uint8_t(s[0])) << 24) | (uint32_t(uint8_t(s[1])) << 16) | (uint32_t(uint8_t(s[2])) << 8) | uint8_t(s[3]);
}

// Boxes inside [begin, end) of the file.
bool listBoxes(const Mp4Read& read, uint64_t begin, uint64_t end, std::vector<Box>& out) {
    out.clear();
    uint64_t pos = begin;
    while (pos + 8 <= end) {
        uint8_t h[16];
        if (!read(pos, h, 8)) return false;
        uint64_t size = be32(h);
        uint32_t type = be32(h + 4);
        uint64_t header = 8;
        if (size == 1) {
            if (pos + 16 > end || !read(pos + 8, h + 8, 8)) return false;
            size = be64(h + 8);
            header = 16;
        } else if (size == 0) {
            size = end - pos; // to the end
        }
        if (size < header || pos + size > end) return false;
        out.push_back({type, pos + header, size - header});
        pos += size;
    }
    return true;
}

const Box* find(const std::vector<Box>& boxes, const char* type) {
    for (const Box& b : boxes)
        if (b.type == fourcc(type)) return &b;
    return nullptr;
}

bool readBox(const Mp4Read& read, const Box& b, std::vector<uint8_t>& out) {
    if (b.size > kMaxBoxRead) return false;
    out.resize(static_cast<size_t>(b.size));
    return b.size == 0 || read(b.start, out.data(), out.size());
}

struct Track {
    bool video = false;
    uint32_t timescale = 0;
    int width = 0, height = 0;
    bool avc = false;
    int nalLengthSize = 4;
    std::vector<std::vector<uint8_t>> sps, pps;
    std::vector<uint8_t> stts, ctts, stsc, stsz, stco, co64, stss, elst;
    double durationMs = 0;
};

bool parseAvcC(const uint8_t* p, size_t n, Track& t) {
    if (n < 7) return false;
    t.nalLengthSize = (p[4] & 3) + 1;
    size_t pos = 5;
    int numSps = p[pos++] & 0x1F;
    for (int i = 0; i < numSps; ++i) {
        if (pos + 2 > n) return false;
        size_t len = be16(p + pos);
        pos += 2;
        if (pos + len > n) return false;
        t.sps.emplace_back(p + pos, p + pos + len);
        pos += len;
    }
    if (pos >= n) return false;
    int numPps = p[pos++];
    for (int i = 0; i < numPps; ++i) {
        if (pos + 2 > n) return false;
        size_t len = be16(p + pos);
        pos += 2;
        if (pos + len > n) return false;
        t.pps.emplace_back(p + pos, p + pos + len);
        pos += len;
    }
    return !t.sps.empty() && !t.pps.empty();
}

bool parseStsd(const std::vector<uint8_t>& d, Track& t) {
    // version/flags (4), entry count (4), then sample entries.
    if (d.size() < 16) return false;
    size_t pos = 8;
    uint32_t size = be32(&d[pos]);
    uint32_t type = be32(&d[pos + 4]);
    if (size < 8 || pos + size > d.size()) return false;
    if (type != fourcc("avc1") && type != fourcc("avc3")) return true; // not H.264: track stays unusable
    // Visual sample entry: 8 header + 6 reserved + 2 index + 16 predefined
    // + width(2) height(2) + ... 78 bytes in all before child boxes.
    size_t entry = pos + 8;
    if (size < 8 + 78) return false;
    t.width = be16(&d[entry + 24]);
    t.height = be16(&d[entry + 26]);
    size_t child = entry + 78;
    size_t end = pos + size;
    while (child + 8 <= end) {
        uint32_t csize = be32(&d[child]);
        uint32_t ctype = be32(&d[child + 4]);
        if (csize < 8 || child + csize > end) break;
        if (ctype == fourcc("avcC")) t.avc = parseAvcC(&d[child + 8], csize - 8, t);
        child += csize;
    }
    return true;
}

bool parseTrak(const Mp4Read& read, const Box& trak, Track& t) {
    std::vector<Box> kids, mdia, minf, stbl;
    if (!listBoxes(read, trak.start, trak.start + trak.size, kids)) return false;
    std::vector<uint8_t> buf;
    if (const Box* edts = find(kids, "edts")) {
        std::vector<Box> e;
        if (listBoxes(read, edts->start, edts->start + edts->size, e))
            if (const Box* elst = find(e, "elst")) readBox(read, *elst, t.elst);
    }
    const Box* m = find(kids, "mdia");
    if (!m || !listBoxes(read, m->start, m->start + m->size, mdia)) return false;
    if (const Box* hdlr = find(mdia, "hdlr")) {
        if (!readBox(read, *hdlr, buf) || buf.size() < 12) return false;
        t.video = be32(&buf[8]) == fourcc("vide");
    }
    if (!t.video) return true;
    if (const Box* mdhd = find(mdia, "mdhd")) {
        if (!readBox(read, *mdhd, buf) || buf.empty()) return false;
        uint64_t duration;
        if (buf[0] == 1) {
            if (buf.size() < 32) return false;
            t.timescale = be32(&buf[20]);
            duration = be64(&buf[24]);
        } else {
            if (buf.size() < 20) return false;
            t.timescale = be32(&buf[12]);
            duration = be32(&buf[16]);
        }
        if (t.timescale) t.durationMs = static_cast<double>(duration) * 1000.0 / t.timescale;
    }
    const Box* mi = find(mdia, "minf");
    if (!mi || !listBoxes(read, mi->start, mi->start + mi->size, minf)) return false;
    const Box* st = find(minf, "stbl");
    if (!st || !listBoxes(read, st->start, st->start + st->size, stbl)) return false;
    if (const Box* b = find(stbl, "stsd")) {
        if (!readBox(read, *b, buf) || !parseStsd(buf, t)) return false;
    }
    auto grab = [&](const char* name, std::vector<uint8_t>& dst) {
        const Box* b = find(stbl, name);
        return !b || readBox(read, *b, dst);
    };
    return grab("stts", t.stts) && grab("ctts", t.ctts) && grab("stsc", t.stsc) && grab("stsz", t.stsz) &&
           grab("stco", t.stco) && grab("co64", t.co64) && grab("stss", t.stss);
}

bool buildSamples(const Track& t, Mp4Video& v, std::string* error) {
    if (t.timescale == 0) return fail(error, "no timescale");
    // Sizes.
    if (t.stsz.size() < 12) return fail(error, "no sample sizes");
    uint32_t fixed = be32(&t.stsz[4]);
    uint32_t count = be32(&t.stsz[8]);
    if (count == 0 || count > kMaxSamples) return fail(error, "bad sample count");
    if (fixed == 0 && t.stsz.size() < 12 + size_t{count} * 4) return fail(error, "short sample size table");
    v.samples.assign(count, {});
    for (uint32_t i = 0; i < count; ++i) v.samples[i].size = fixed ? fixed : be32(&t.stsz[12 + size_t{i} * 4]);

    // Chunk offsets.
    std::vector<uint64_t> chunks;
    if (t.stco.size() >= 8) {
        uint32_t n = be32(&t.stco[4]);
        if (t.stco.size() < 8 + size_t{n} * 4) return fail(error, "short chunk table");
        for (uint32_t i = 0; i < n; ++i) chunks.push_back(be32(&t.stco[8 + size_t{i} * 4]));
    } else if (t.co64.size() >= 8) {
        uint32_t n = be32(&t.co64[4]);
        if (t.co64.size() < 8 + size_t{n} * 8) return fail(error, "short chunk table");
        for (uint32_t i = 0; i < n; ++i) chunks.push_back(be64(&t.co64[8 + size_t{i} * 8]));
    }
    if (chunks.empty() || t.stsc.size() < 8) return fail(error, "no chunk table");

    // Sample-to-chunk: runs of (first chunk, samples per chunk).
    uint32_t runs = be32(&t.stsc[4]);
    if (runs == 0 || t.stsc.size() < 8 + size_t{runs} * 12) return fail(error, "short sample-to-chunk table");
    size_t sample = 0;
    for (uint32_t r = 0; r < runs && sample < count; ++r) {
        uint32_t first = be32(&t.stsc[8 + size_t{r} * 12]);
        uint32_t per = be32(&t.stsc[8 + size_t{r} * 12 + 4]);
        uint32_t last = r + 1 < runs ? be32(&t.stsc[8 + size_t{r + 1} * 12]) : static_cast<uint32_t>(chunks.size()) + 1;
        if (first == 0 || last < first) return fail(error, "bad sample-to-chunk table");
        for (uint32_t c = first; c < last && c <= chunks.size() && sample < count; ++c) {
            uint64_t off = chunks[c - 1];
            for (uint32_t k = 0; k < per && sample < count; ++k) {
                v.samples[sample].offset = off;
                off += v.samples[sample].size;
                ++sample;
            }
        }
    }
    if (sample != count) return fail(error, "chunk table does not cover every sample");

    // Decode times.
    if (t.stts.size() < 8) return fail(error, "no time table");
    uint32_t entries = be32(&t.stts[4]);
    if (t.stts.size() < 8 + size_t{entries} * 8) return fail(error, "short time table");
    uint64_t dts = 0;
    sample = 0;
    std::vector<int64_t> dtsTicks(count, 0);
    for (uint32_t e = 0; e < entries && sample < count; ++e) {
        uint32_t n = be32(&t.stts[8 + size_t{e} * 8]);
        uint32_t delta = be32(&t.stts[8 + size_t{e} * 8 + 4]);
        for (uint32_t k = 0; k < n && sample < count; ++k) {
            dtsTicks[sample++] = static_cast<int64_t>(dts);
            dts += delta;
        }
    }
    for (; sample < count; ++sample) dtsTicks[sample] = static_cast<int64_t>(dts);

    // Composition offsets (B-frames); version 1 allows negative ones.
    std::vector<int64_t> ctsTicks = dtsTicks;
    if (t.ctts.size() >= 8) {
        bool signedOffsets = t.ctts[0] == 1;
        uint32_t n = be32(&t.ctts[4]);
        if (t.ctts.size() < 8 + size_t{n} * 8) return fail(error, "short composition table");
        sample = 0;
        for (uint32_t e = 0; e < n && sample < count; ++e) {
            uint32_t run = be32(&t.ctts[8 + size_t{e} * 8]);
            uint32_t raw = be32(&t.ctts[8 + size_t{e} * 8 + 4]);
            int64_t off = signedOffsets ? static_cast<int64_t>(static_cast<int32_t>(raw)) : static_cast<int64_t>(raw);
            for (uint32_t k = 0; k < run && sample < count; ++k, ++sample) ctsTicks[sample] += off;
        }
    }

    // Edit list: the first entry's media time is where presentation starts.
    int64_t mediaStart = 0;
    if (t.elst.size() >= 8 && be32(&t.elst[4]) > 0) {
        bool v1 = t.elst[0] == 1;
        size_t base = 8;
        for (uint32_t e = 0; e < be32(&t.elst[4]); ++e) {
            size_t entry = base + e * (v1 ? 20u : 12u);
            if (t.elst.size() < entry + (v1 ? 20u : 12u)) break;
            int64_t mt = v1 ? static_cast<int64_t>(be64(&t.elst[entry + 8])) : static_cast<int32_t>(be32(&t.elst[entry + 4]));
            if (mt >= 0) { // -1 is an empty edit (a delay), not a media start
                mediaStart = mt;
                break;
            }
        }
    }

    for (uint32_t i = 0; i < count; ++i) {
        v.samples[i].dtsMs = static_cast<double>(dtsTicks[i] - mediaStart) * 1000.0 / t.timescale;
        v.samples[i].ptsMs = static_cast<double>(ctsTicks[i] - mediaStart) * 1000.0 / t.timescale;
    }

    // Keyframes (no table: every sample is one).
    if (t.stss.size() >= 8) {
        uint32_t n = be32(&t.stss[4]);
        if (t.stss.size() < 8 + size_t{n} * 4) return fail(error, "short keyframe table");
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t s = be32(&t.stss[8 + size_t{i} * 4]);
            if (s >= 1 && s <= count) v.samples[s - 1].keyframe = true;
        }
    } else {
        for (auto& s : v.samples) s.keyframe = true;
    }
    return true;
}

} // namespace

bool parseMp4(const Mp4Read& read, uint64_t fileSize, Mp4Video& out, std::string* error) {
    out = {};
    std::vector<Box> top, moov;
    if (!listBoxes(read, 0, fileSize, top)) return fail(error, "not an MP4 file");
    const Box* m = find(top, "moov");
    if (!m || !listBoxes(read, m->start, m->start + m->size, moov)) return fail(error, "no movie header");
    for (const Box& b : moov) {
        if (b.type != fourcc("trak")) continue;
        Track t;
        if (!parseTrak(read, b, t)) return fail(error, "broken track");
        if (!t.video) continue;
        if (!t.avc) return fail(error, "video is not H.264");
        out.width = t.width;
        out.height = t.height;
        out.nalLengthSize = t.nalLengthSize;
        out.sps = t.sps;
        out.pps = t.pps;
        out.durationMs = t.durationMs;
        if (!buildSamples(t, out, error)) return false;
        for (const auto& s : out.samples)
            if (s.offset + s.size > fileSize) return fail(error, "sample outside the file");
        return true;
    }
    return fail(error, "no video track");
}

std::vector<std::pair<size_t, size_t>> splitNalUnits(const uint8_t* data, size_t size, int nalLengthSize) {
    std::vector<std::pair<size_t, size_t>> out;
    if (nalLengthSize < 1 || nalLengthSize > 4) return out;
    size_t pos = 0;
    while (pos + static_cast<size_t>(nalLengthSize) <= size) {
        size_t len = 0;
        for (int i = 0; i < nalLengthSize; ++i) len = (len << 8) | data[pos + static_cast<size_t>(i)];
        pos += static_cast<size_t>(nalLengthSize);
        if (len == 0 || len > size - pos) break;
        out.emplace_back(pos, len);
        pos += len;
    }
    return out;
}

size_t keyframeBefore(const Mp4Video& v, double ms) {
    size_t best = 0;
    for (size_t i = 0; i < v.samples.size(); ++i)
        if (v.samples[i].keyframe && v.samples[i].ptsMs <= ms) best = i;
    return best;
}

std::vector<double> presentationTimes(const Mp4Video& v) {
    std::vector<double> t;
    t.reserve(v.samples.size());
    for (const auto& s : v.samples) t.push_back(s.ptsMs);
    std::sort(t.begin(), t.end());
    return t;
}

} // namespace core
