#include "pcm.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace core {
namespace {

uint16_t rd16(const unsigned char* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16)) | (static_cast<uint32_t>(p[3]) << 24);
}

bool fail(std::string* e, const char* msg) {
    if (e) *e = msg;
    return false;
}

int16_t clamp16(double v) { return static_cast<int16_t>(std::clamp(v, -32768.0, 32767.0)); }

} // namespace

bool parseWav(const std::string& bytes, PcmSample& out, std::string* error) {
    const auto* b = reinterpret_cast<const unsigned char*>(bytes.data());
    size_t n = bytes.size();
    if (n < 12 || std::memcmp(b, "RIFF", 4) != 0 || std::memcmp(b + 8, "WAVE", 4) != 0) return fail(error, "not a WAV file");

    int format = 0, channels = 0, bits = 0, blockAlign = 0;
    uint32_t rate = 0;
    const unsigned char* data = nullptr;
    size_t dataSize = 0;
    for (size_t p = 12; p + 8 <= n;) {
        uint32_t size = rd32(b + p + 4);
        size_t body = p + 8;
        size_t avail = std::min<size_t>(size, n - body);
        if (std::memcmp(b + p, "fmt ", 4) == 0 && avail >= 16) {
            format = rd16(b + body);
            channels = rd16(b + body + 2);
            rate = rd32(b + body + 4);
            blockAlign = rd16(b + body + 12);
            bits = rd16(b + body + 14);
            if (format == 0xFFFE && avail >= 26) format = rd16(b + body + 24); // WAVE_FORMAT_EXTENSIBLE subformat
        } else if (std::memcmp(b + p, "data", 4) == 0) {
            data = b + body;
            dataSize = avail; // tolerate a truncated or oversized data chunk
        }
        p = body + size + (size & 1);
        if (data && format) break;
    }
    if (!data || !format) return fail(error, "missing fmt or data chunk");
    if (channels < 1 || channels > 8 || rate < 1000 || rate > 192000) return fail(error, "unsupported WAV layout");
    bool isFloat = format == 3;
    if (format != 1 && !isFloat) return fail(error, "unsupported WAV encoding");
    if (isFloat ? bits != 32 : (bits != 8 && bits != 16 && bits != 24 && bits != 32)) return fail(error, "unsupported sample size");
    int bytesPer = bits / 8;
    if (blockAlign < bytesPer * channels) blockAlign = bytesPer * channels;

    int outChannels = std::min(channels, 2);
    size_t frames = dataSize / static_cast<size_t>(blockAlign);
    out.rate = static_cast<int>(rate);
    out.channels = outChannels;
    out.data.assign(frames * static_cast<size_t>(outChannels), 0);
    for (size_t f = 0; f < frames; ++f) {
        const unsigned char* frame = data + f * static_cast<size_t>(blockAlign);
        double acc[2] = {0, 0};
        for (int c = 0; c < channels; ++c) {
            const unsigned char* s = frame + c * bytesPer;
            double v;
            if (isFloat) {
                uint32_t u = rd32(s);
                float fv;
                std::memcpy(&fv, &u, 4);
                v = std::isfinite(fv) ? fv * 32767.0 : 0.0;
            } else if (bits == 8) {
                v = (static_cast<int>(s[0]) - 128) * 256.0;
            } else if (bits == 16) {
                v = static_cast<int16_t>(rd16(s));
            } else if (bits == 24) {
                int32_t x = static_cast<int32_t>((static_cast<uint32_t>(s[0]) << 8) | (static_cast<uint32_t>(s[1]) << 16) |
                                                 (static_cast<uint32_t>(s[2]) << 24));
                v = (x >> 8) / 256.0;
            } else {
                v = static_cast<int32_t>(rd32(s)) / 65536.0;
            }
            // Mix extra channels into the first two.
            acc[outChannels == 1 ? 0 : (c % 2)] += v;
        }
        if (channels > 2) {
            acc[0] /= (channels + 1) / 2;
            acc[1] /= channels / 2;
        }
        for (int c = 0; c < outChannels; ++c) out.data[f * static_cast<size_t>(outChannels) + static_cast<size_t>(c)] = clamp16(acc[c]);
    }
    return true;
}

// ---- Synthesized defaults ---------------------------------------------------

namespace {

constexpr double kTwoPi = 6.283185307179586;
constexpr int kRate = 44100;

struct Synth {
    std::vector<double> buf;
    uint32_t seed = 0x3517u;

    explicit Synth(double seconds) : buf(static_cast<size_t>(seconds * kRate), 0.0) {}
    double noise() {
        seed = seed * 1664525u + 1013904223u;
        return ((seed >> 8) & 0xFFFF) / 32768.0 - 1.0;
    }
    // Sine with an exponential decay and a pitch glide from f0 to f1.
    void tone(double start, double f0, double f1, double decay, double amp, double length) {
        double phase = 0;
        size_t s0 = static_cast<size_t>(start * kRate), len = static_cast<size_t>(length * kRate);
        for (size_t i = 0; i < len && s0 + i < buf.size(); ++i) {
            double t = static_cast<double>(i) / kRate;
            double f = f1 + (f0 - f1) * std::exp(-t * 30.0);
            phase += kTwoPi * f / kRate;
            buf[s0 + i] += amp * std::sin(phase) * std::exp(-t / decay);
        }
    }
    // Noise burst through a one-pole filter pair (rough band-pass) with decay.
    void hiss(double start, double decay, double amp, double length, double lowCut, double highCut) {
        double lp = 0, hp = 0, prevLp = 0;
        double aLow = std::exp(-kTwoPi * highCut / kRate);  // low-pass at highCut
        double aHigh = std::exp(-kTwoPi * lowCut / kRate);  // high-pass at lowCut
        size_t s0 = static_cast<size_t>(start * kRate), len = static_cast<size_t>(length * kRate);
        for (size_t i = 0; i < len && s0 + i < buf.size(); ++i) {
            double t = static_cast<double>(i) / kRate;
            lp = (1 - aLow) * noise() + aLow * lp;
            hp = aHigh * (hp + lp - prevLp);
            prevLp = lp;
            buf[s0 + i] += amp * hp * std::exp(-t / decay);
        }
    }
    void toPcm(PcmSample& out, double gain) {
        // Short fade-in avoids a click; normalise to the gain.
        double peak = 1e-9;
        for (double v : buf) peak = std::max(peak, std::fabs(v));
        out.rate = kRate;
        out.channels = 1;
        out.data.resize(buf.size());
        for (size_t i = 0; i < buf.size(); ++i) {
            double fade = std::min(1.0, i / 32.0);
            out.data[i] = clamp16(buf[i] / peak * gain * fade * 32767.0);
        }
    }
};

} // namespace

bool synthesizeDefault(const std::string& name, PcmSample& out) {
    std::string bank = "normal", sound = name;
    size_t dash = name.find('-');
    if (dash != std::string::npos && name.compare(0, 5, "menu-") != 0) {
        bank = name.substr(0, dash);
        sound = name.substr(dash + 1);
    }
    // Softer bank: lower and rounder; drum bank: more body.
    double pitch = bank == "soft" ? 0.8 : (bank == "drum" ? 0.6 : 1.0);
    double gain = bank == "soft" ? 0.6 : 0.8;

    if (sound == "hitnormal") {
        Synth s(0.09);
        s.tone(0, 1400 * pitch, 900 * pitch, 0.012, 0.6, 0.09);
        s.hiss(0, 0.008, 0.9, 0.05, 1500 * pitch, 9000);
        if (bank == "drum") s.tone(0, 160, 70, 0.03, 1.0, 0.09);
        s.toPcm(out, gain);
    } else if (sound == "hitwhistle") {
        Synth s(0.22);
        s.tone(0, 1900 * pitch, 2300 * pitch, 0.06, 0.8, 0.22);
        s.tone(0, 3800 * pitch, 4600 * pitch, 0.03, 0.25, 0.22);
        s.toPcm(out, gain * 0.7);
    } else if (sound == "hitfinish") {
        Synth s(0.7);
        s.hiss(0, 0.22, 1.0, 0.7, 3000 * pitch, 12000);
        s.tone(0, 520 * pitch, 480 * pitch, 0.25, 0.35, 0.7);
        s.toPcm(out, gain * 0.75);
    } else if (sound == "hitclap") {
        Synth s(0.16);
        s.hiss(0.000, 0.006, 0.8, 0.02, 900 * pitch, 5000);
        s.hiss(0.012, 0.006, 0.8, 0.02, 900 * pitch, 5000);
        s.hiss(0.024, 0.035, 1.0, 0.13, 900 * pitch, 5000);
        s.toPcm(out, gain * 0.8);
    } else if (sound == "slidertick") {
        Synth s(0.04);
        s.tone(0, 2600 * pitch, 2400 * pitch, 0.008, 1.0, 0.04);
        s.toPcm(out, gain * 0.45);
    } else if (name == "spinnerbonus") {
        Synth s(0.3);
        s.tone(0, 1760, 1760, 0.09, 0.8, 0.3);
        s.tone(0, 2637, 2637, 0.07, 0.4, 0.3);
        s.toPcm(out, 0.5);
    } else if (name == "combobreak") {
        Synth s(0.35);
        s.tone(0, 300, 90, 0.12, 1.0, 0.35);
        s.hiss(0, 0.05, 0.3, 0.2, 200, 2000);
        s.toPcm(out, 0.6);
    } else if (name == "menu-select") {
        Synth s(0.05);
        s.tone(0, 1500, 1500, 0.012, 1.0, 0.05);
        s.toPcm(out, 0.35);
    } else if (name == "menu-hover") {
        Synth s(0.03);
        s.tone(0, 2200, 2200, 0.006, 1.0, 0.03);
        s.toPcm(out, 0.2);
    } else if (name == "menu-confirm") {
        Synth s(0.25);
        s.tone(0.00, 880, 880, 0.05, 0.8, 0.12);
        s.tone(0.07, 1320, 1320, 0.08, 0.8, 0.18);
        s.toPcm(out, 0.45);
    } else if (name == "menu-back") {
        Synth s(0.18);
        s.tone(0.00, 990, 990, 0.04, 0.8, 0.1);
        s.tone(0.06, 660, 660, 0.06, 0.8, 0.12);
        s.toPcm(out, 0.4);
    } else {
        return false;
    }
    return true;
}

std::string bundledSoundPath(const std::string& name) {
    static const char* const kBanks[] = {"normal", "soft", "drum"};
    static const char* const kHits[] = {"hitnormal", "hitwhistle", "hitfinish", "hitclap", "slidertick"};
    for (const char* b : kBanks)
        for (const char* h : kHits)
            if (name == std::string(b) + "-" + h) return "Samples/Gameplay/" + name + ".wav";
    if (name == "spinnerbonus" || name == "failsound") return "Samples/Gameplay/" + name + ".wav";
    if (name == "combobreak") return "Samples/Gameplay/combobreak.mp3";
    if (name == "menu-hover") return "Samples/UI/default-hover.wav";
    if (name == "menu-select") return "Samples/UI/default-select.wav";
    if (name == "menu-back") return "Samples/UI/screen-back.wav";
    if (name == "menu-confirm") return "Samples/SongSelect/confirm-selection.wav";
    if (name == "rank-pass") return "Samples/Results/rank-impact-pass.wav";
    if (name == "rank-fail") return "Samples/Results/rank-impact-fail.wav";
    return "";
}

} // namespace core
