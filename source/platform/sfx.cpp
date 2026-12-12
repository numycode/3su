#include "sfx.hpp"

#include <dirent.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "audio.hpp"
#include "pcm.hpp"

namespace platform {
namespace {

const char* const kClassicOverrideDir = "sdmc:/3ds/3su/skin";
constexpr u32 kMaxFrames = 44100 * 6; // longer files are cut (hit sounds are short)

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::unordered_set<std::string> listFolder(const std::string& dir) {
    std::unordered_set<std::string> names;
    DIR* d = opendir(dir.c_str());
    if (!d) return names;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] != '.') names.insert(lower(e->d_name));
    }
    closedir(d);
    return names;
}

bool readAll(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > 8 * 1024 * 1024) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<size_t>(size));
    bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

Sound toSound(const core::PcmSample& p) {
    Sound s;
    u32 frames = std::min<u32>(static_cast<u32>(p.frames()), kMaxFrames);
    if (frames == 0) return s;
    size_t bytes = static_cast<size_t>(frames) * static_cast<size_t>(p.channels) * sizeof(int16_t);
    s.data = static_cast<int16_t*>(linearAlloc(bytes));
    if (!s.data) return s;
    std::memcpy(s.data, p.data.data(), bytes);
    DSP_FlushDataCache(s.data, static_cast<u32>(bytes));
    s.frames = frames;
    s.channels = p.channels;
    s.rate = p.rate;
    return s;
}

// WAV parsed in the core; Ogg/MP3 through the music decoders.
Sound loadFile(const std::string& path) {
    std::string ext = lower(path.substr(path.find_last_of('.') + 1));
    core::PcmSample p;
    if (ext == "wav") {
        std::string bytes;
        if (readAll(path, bytes) && core::parseWav(bytes, p)) return toSound(p);
        return {};
    }
    std::string err;
    auto dec = openDecoder(path, &err);
    if (!dec || dec->channels() < 1 || dec->channels() > 2) return {};
    p.rate = dec->rate();
    p.channels = dec->channels();
    int16_t buf[2048 * 2];
    while (p.frames() < kMaxFrames) {
        int n = dec->read(buf, 2048);
        if (n <= 0) break;
        p.data.insert(p.data.end(), buf, buf + n * p.channels);
    }
    return toSound(p);
}

void freeSound(Sound& s) {
    if (s.data) linearFree(s.data);
    s = {};
}

} // namespace

Sfx& Sfx::get() {
    static Sfx instance;
    return instance;
}

const Sound* Sfx::skinSound(const std::string& name) {
    auto it = skin_.find(name);
    if (it != skin_.end()) return it->second.data ? &it->second : nullptr;
    // The folder a skin's own sounds come from: the user skin's folder, or
    // the Classic override folder.
    std::string dir = kind_ == core::SkinKind::User ? userPath_
                      : kind_ == core::SkinKind::Classic ? std::string(kClassicOverrideDir)
                                                         : std::string();
    if (!skinListed_) {
        if (!dir.empty()) skinFiles_ = listFolder(dir);
        skinListed_ = true;
    }
    Sound s;
    for (const char* ext : {".wav", ".ogg", ".mp3"}) {
        std::string file = lower(name) + ext;
        if (!dir.empty() && skinFiles_.count(file)) {
            s = loadFile(dir + "/" + file);
            if (s.data) break;
        }
    }
    // Bundled CC BY-NC samples in RomFS (resources/osu-resources), in the
    // built-in skin's order.
    for (const std::string& path : core::skinSoundPaths(kind_, name)) {
        if (s.data) break;
        s = loadFile("romfs:/" + path);
    }
    if (!s.data) {
        core::PcmSample p;
        if (core::synthesizeDefault(name, p)) s = toSound(p);
    }
    if (!s.data && name.rfind("rank-", 0) == 0) {
        const Sound* confirm = skinSound("menu-confirm");
        if (confirm) s = *confirm; // shares the buffer; skin sounds live until exit
    }
    Sound& slot = skin_[name];
    slot = s;
    return slot.data ? &slot : nullptr;
}

const Sound* Sfx::beatmapSound(const std::string& file) {
    std::string key = lower(file);
    if (!beatmapFiles_.count(key)) return nullptr;
    auto it = beatmap_.find(key);
    if (it != beatmap_.end()) return it->second.data ? &it->second : nullptr;
    Sound& slot = beatmap_[key];
    slot = loadFile(folder_ + "/" + file);
    return slot.data ? &slot : nullptr;
}

// Storyboard samples can live in subfolders, so these skip the listing
// (the SD card's FAT file system ignores case anyway).
const Sound* Sfx::beatmapPathSound(const std::string& relPath) {
    if (folder_.empty() || relPath.empty() || relPath.find("..") != std::string::npos) return nullptr;
    std::string key = lower(relPath);
    auto it = beatmap_.find(key);
    if (it != beatmap_.end()) return it->second.data ? &it->second : nullptr;
    Sound& slot = beatmap_[key];
    slot = loadFile(folder_ + "/" + relPath);
    return slot.data ? &slot : nullptr;
}

void Sfx::playBeatmapFile(const std::string& relPath, float volume) { start(beatmapPathSound(relPath), volume, 0.0f); }
void Sfx::preloadBeatmapFile(const std::string& relPath) { beatmapPathSound(relPath); }

void Sfx::setSkin(core::SkinKind kind, const std::string& userPath) {
    if (kind == kind_ && userPath == userPath_) return;
    stopAll();
    // Some names share a buffer (rank-* falls back to menu-confirm).
    std::unordered_set<int16_t*> freed;
    for (auto& [k, snd] : skin_) {
        if (snd.data && freed.insert(snd.data).second) linearFree(snd.data);
        snd = {};
    }
    skin_.clear();
    skinFiles_.clear();
    skinListed_ = false;
    kind_ = kind;
    userPath_ = userPath;
}

void Sfx::setBeatmapFolder(const std::string& folder) {
    if (folder == folder_) return;
    clearBeatmapSounds();
    folder_ = folder;
    beatmapFiles_ = listFolder(folder);
}

void Sfx::clearBeatmapSounds() {
    stopAll();
    for (auto& [k, s] : beatmap_) freeSound(s);
    beatmap_.clear();
    beatmapFiles_.clear();
    folder_.clear();
}

void Sfx::stopAll() {
    if (!audioAvailable()) return;
    for (int i = 0; i < kVoices; ++i) {
        ndspChnWaveBufClear(kFirstChannel + i);
        playing_[i] = nullptr;
    }
}

void Sfx::start(const Sound* s, float volume, float pan) {
    if (!s || !audioAvailable()) return;
    float v = volume * volume_;
    if (v <= 0.001f) return;
    // A free voice if there is one, otherwise the oldest.
    int voice = next_;
    for (int i = 0; i < kVoices; ++i) {
        int c = (next_ + i) % kVoices;
        if (!ndspChnIsPlaying(kFirstChannel + c)) {
            voice = c;
            break;
        }
    }
    next_ = (voice + 1) % kVoices;
    int ch = kFirstChannel + voice;
    ndspChnWaveBufClear(ch);
    ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
    ndspChnSetRate(ch, static_cast<float>(s->rate));
    ndspChnSetFormat(ch, s->channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
    float mix[12] = {};
    pan = std::clamp(pan, -1.0f, 1.0f);
    mix[0] = v * std::min(1.0f, 1.0f - pan);
    mix[1] = v * std::min(1.0f, 1.0f + pan);
    ndspChnSetMix(ch, mix);
    ndspWaveBuf& wb = waveBufs_[voice];
    std::memset(&wb, 0, sizeof(wb));
    wb.data_pcm16 = s->data;
    wb.nsamples = s->frames;
    wb.looping = false;
    playing_[voice] = s;
    ndspChnWaveBufAdd(ch, &wb);
}

void Sfx::play(const std::string& name, float volume, float pan) { start(skinSound(name), volume, pan); }

void Sfx::play(const core::SampleRequest& r, float pan) {
    float vol = static_cast<float>(std::clamp(r.volume, 0, 100)) / 100.0f;
    for (const std::string& file : core::beatmapSampleFiles(r)) {
        if (const Sound* s = beatmapSound(file)) {
            start(s, vol, pan);
            return;
        }
    }
    if (r.name.empty()) return; // an explicit file that isn't there plays nothing
    start(skinSound(r.name), vol, pan);
}

} // namespace platform
