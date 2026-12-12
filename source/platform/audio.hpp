#pragma once

// Streamed music playback through NDSP with a sample-accurate position.
// Decoding (MP3 via mpg123, Ogg Vorbis via Tremor) runs on its own thread.

#include <3ds.h>

#include <memory>
#include <string>
#include <vector>

#include "timestretch.hpp"

namespace platform {

class Decoder {
public:
    virtual ~Decoder() = default;
    virtual int rate() const = 0;
    virtual int channels() const = 0;
    // Decode up to `frames` frames of interleaved s16. Returns frames written, 0 at end.
    virtual int read(int16_t* out, int frames) = 0;
    virtual bool seek(int64_t frame) = 0;
};

std::unique_ptr<Decoder> openDecoder(const std::string& path, std::string* error);

// Must be called once at startup; returns false when the DSP firmware is missing.
bool audioSystemInit();
void audioSystemExit();
bool audioAvailable();

class AudioStream {
public:
    AudioStream();
    ~AudioStream();
    AudioStream(const AudioStream&) = delete;
    AudioStream& operator=(const AudioStream&) = delete;

    bool open(const std::string& path, std::string* error);
    void close();
    bool isOpen() const { return decoder_ != nullptr; }
    const std::string& path() const { return path_; }

    // Start playback at `ms` into the track.
    void play(double ms = 0.0);
    void setPaused(bool paused);
    bool paused() const { return paused_; }
    bool playing() const { return started_ && !paused_ && !ended(); }
    bool ended() const;
    void setVolume(float v);
    // Playback rate (NC 1.5, the fail slow-down). Changes the DSP sample rate,
    // so the pitch moves with it; positionMs stays in track time.
    void setRate(double rate);
    double rate() const { return rate_; }
    // Tempo that keeps the pitch (DT 1.5, HT 0.75), through core::TimeStretch.
    // Changing it while playing restarts the stream where it is.
    void setTempo(double tempo);
    double tempo() const { return tempo_; }

    // Position of the sample the DSP is playing now, in ms. Advances in
    // DSP-frame steps (~5 ms); smooth it with GameClock.
    double positionMs() const;
    // Times the decoder fell behind and the DSP ran out of audio (perf overlay).
    int underruns() const { return underruns_; }

private:
    static void threadMain(void* arg);
    static void ndspCallback(void* arg);
    void run();
    bool fill(int index);
    void stopThread();

    std::unique_ptr<Decoder> decoder_;
    std::string path_;
    Thread thread_ = nullptr;
    LightEvent event_;
    LightLock lock_;
    volatile bool quit_ = false;
    volatile bool eof_ = false;
    bool started_ = false;
    bool paused_ = false;
    int channel_ = 0;
    float volume_ = 1.0f;
    double rate_ = 1.0;
    double tempo_ = 1.0;
    core::TimeStretch stretch_;
    std::vector<int16_t> stretchIn_; // decoded frames on their way into stretch_
    double nextSource_ = 0.0;        // source frame of the next stretched output
    volatile int underruns_ = 0;

    static constexpr int kBufferCount = 6;
    static constexpr int kFramesPerBuffer = 2048;
    ndspWaveBuf waveBufs_[kBufferCount];
    int64_t bufStartFrame_[kBufferCount];
    int16_t* pcm_ = nullptr;
    int64_t nextFrame_ = 0;
    int64_t startFrame_ = 0;
};

// Song clock: system ticks between audio updates, pulled towards the audio
// position so it never drifts. Before the music starts it runs on ticks alone.
class GameClock {
public:
    void reset(double songMs);
    // Song ms per real ms (the mod playback rate).
    void setRate(double rate);
    double rate() const { return rate_; }
    double now() const { return at(svcGetSystemTick()); }
    double at(u64 tick) const;
    void setPaused(bool paused);
    bool paused() const { return paused_; }
    // Feed the audio position once per frame while music plays.
    void sync(double audioMs);

private:
    u64 baseTick_ = 0;
    double baseMs_ = 0.0;
    bool paused_ = false;
    double pausedAt_ = 0.0;
    double lastAudioMs_ = -1e9;
    double rate_ = 1.0;
};

} // namespace platform
