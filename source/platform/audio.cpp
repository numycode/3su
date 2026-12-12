#include "audio.hpp"

#include <mpg123.h>
#include <tremor/ivorbiscodec.h>
#include <tremor/ivorbisfile.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace platform {
namespace {

bool g_ndspReady = false;
bool g_mpg123Ready = false;

std::string lowerExt(const std::string& path) {
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return "";
    std::string ext = path.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}

// Read through stdio with a large buffer. mpg123's own reader calls read()
// once per frame (~1 KB); on the SD card every call is a slow FS request, so
// seeking forward (skipping an intro, starting at the preview point) took
// seconds while mpg123 walked the file frame by frame.
constexpr size_t kFileBuffer = 64 * 1024;

mpg123_ssize_t bufferedRead(void* handle, void* buf, size_t n) {
    size_t got = std::fread(buf, 1, n, static_cast<FILE*>(handle));
    if (got == 0 && std::ferror(static_cast<FILE*>(handle))) return -1;
    return static_cast<mpg123_ssize_t>(got);
}

off_t bufferedSeek(void* handle, off_t offset, int whence) {
    FILE* f = static_cast<FILE*>(handle);
    if (fseeko(f, offset, whence) != 0) return -1;
    return ftello(f);
}

void bufferedClose(void* handle) { std::fclose(static_cast<FILE*>(handle)); }

class Mp3Decoder final : public Decoder {
public:
    ~Mp3Decoder() override {
        if (mh_) {
            mpg123_close(mh_);
            mpg123_delete(mh_);
        }
    }

    bool open(const std::string& path, std::string* error) {
        int err = MPG123_OK;
        mh_ = mpg123_new(nullptr, &err);
        if (!mh_) {
            if (error) *error = "mpg123_new failed";
            return false;
        }
        mpg123_param(mh_, MPG123_FLAGS, MPG123_QUIET | MPG123_FORCE_STEREO, 0.0);
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) {
            if (error) *error = "cannot open " + path;
            return false;
        }
        std::setvbuf(f, nullptr, _IOFBF, kFileBuffer);
        if (mpg123_replace_reader_handle(mh_, bufferedRead, bufferedSeek, bufferedClose) != MPG123_OK ||
            mpg123_open_handle(mh_, f) != MPG123_OK) {
            if (error) *error = std::string("cannot open mp3: ") + mpg123_strerror(mh_);
            std::fclose(f);
            return false;
        }
        long rate = 0;
        int ch = 0, enc = 0;
        if (mpg123_getformat(mh_, &rate, &ch, &enc) != MPG123_OK) {
            if (error) *error = "cannot read mp3 format";
            return false;
        }
        mpg123_format_none(mh_);
        mpg123_format(mh_, rate, MPG123_STEREO, MPG123_ENC_SIGNED_16);
        rate_ = static_cast<int>(rate);
        return true;
    }

    int rate() const override { return rate_; }
    int channels() const override { return 2; }

    int read(int16_t* out, int frames) override {
        size_t wanted = static_cast<size_t>(frames) * 2 * sizeof(int16_t);
        size_t total = 0;
        while (total < wanted) {
            size_t done = 0;
            int r = mpg123_read(mh_, reinterpret_cast<unsigned char*>(out) + total, wanted - total, &done);
            total += done;
            if (r == MPG123_NEW_FORMAT) continue;
            if (r != MPG123_OK) break; // MPG123_DONE or an error: stop here
            if (done == 0) break;
        }
        return static_cast<int>(total / (2 * sizeof(int16_t)));
    }

    bool seek(int64_t frame) override { return mpg123_seek(mh_, static_cast<off_t>(frame), SEEK_SET) >= 0; }

private:
    mpg123_handle* mh_ = nullptr;
    int rate_ = 44100;
};

class VorbisDecoder final : public Decoder {
public:
    ~VorbisDecoder() override {
        if (opened_) ov_clear(&vf_);
    }

    bool open(const std::string& path, std::string* error) {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) {
            if (error) *error = "cannot open " + path;
            return false;
        }
        std::setvbuf(f, nullptr, _IOFBF, kFileBuffer);
        if (ov_open(f, &vf_, nullptr, 0) != 0) {
            std::fclose(f);
            if (error) *error = "not a valid Ogg Vorbis file";
            return false;
        }
        opened_ = true;
        vorbis_info* vi = ov_info(&vf_, -1);
        rate_ = static_cast<int>(vi->rate);
        channels_ = vi->channels >= 2 ? 2 : 1;
        if (vi->channels > 2) {
            if (error) *error = "only mono or stereo Ogg is supported";
            return false;
        }
        return true;
    }

    int rate() const override { return rate_; }
    int channels() const override { return channels_; }

    int read(int16_t* out, int frames) override {
        int wanted = frames * channels_ * static_cast<int>(sizeof(int16_t));
        int total = 0;
        while (total < wanted) {
            int section = 0;
            long r = ov_read(&vf_, reinterpret_cast<char*>(out) + total, wanted - total, &section);
            if (r <= 0) break;
            total += static_cast<int>(r);
        }
        return total / (channels_ * static_cast<int>(sizeof(int16_t)));
    }

    bool seek(int64_t frame) override { return ov_pcm_seek(&vf_, frame) == 0; }

private:
    OggVorbis_File vf_{};
    bool opened_ = false;
    int rate_ = 44100;
    int channels_ = 2;
};

} // namespace

std::unique_ptr<Decoder> openDecoder(const std::string& path, std::string* error) {
    std::string ext = lowerExt(path);
    if (ext == "ogg") {
        auto d = std::make_unique<VorbisDecoder>();
        if (d->open(path, error)) return d;
        return nullptr;
    }
    if (ext == "mp3" || ext.empty()) {
        if (!g_mpg123Ready) {
            if (error) *error = "mp3 decoder not initialised";
            return nullptr;
        }
        auto d = std::make_unique<Mp3Decoder>();
        if (d->open(path, error)) return d;
        return nullptr;
    }
    if (error) *error = "unsupported audio format: ." + ext;
    return nullptr;
}

bool audioSystemInit() {
    if (mpg123_init() == MPG123_OK) g_mpg123Ready = true;
    g_ndspReady = R_SUCCEEDED(ndspInit());
    if (g_ndspReady) ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    return g_ndspReady;
}

void audioSystemExit() {
    if (g_ndspReady) ndspExit();
    if (g_mpg123Ready) mpg123_exit();
    g_ndspReady = false;
    g_mpg123Ready = false;
}

bool audioAvailable() { return g_ndspReady; }

// ---------------------------------------------------------------------------

AudioStream::AudioStream() {
    LightEvent_Init(&event_, RESET_ONESHOT);
    LightLock_Init(&lock_);
    std::memset(waveBufs_, 0, sizeof(waveBufs_));
}

AudioStream::~AudioStream() { close(); }

bool AudioStream::open(const std::string& path, std::string* error) {
    close();
    decoder_ = openDecoder(path, error);
    if (!decoder_) return false;
    path_ = path;
    if (!pcm_) {
        pcm_ = static_cast<int16_t*>(linearAlloc(kBufferCount * kFramesPerBuffer * 2 * sizeof(int16_t)));
        if (!pcm_) {
            if (error) *error = "out of linear memory for audio";
            decoder_.reset();
            return false;
        }
    }
    return true;
}

void AudioStream::stopThread() {
    if (thread_) {
        quit_ = true;
        LightEvent_Signal(&event_);
        threadJoin(thread_, U64_MAX);
        threadFree(thread_);
        thread_ = nullptr;
    }
    if (audioAvailable()) ndspChnReset(channel_);
    if (audioAvailable() && started_) ndspSetCallback(nullptr, nullptr);
    quit_ = false;
}

void AudioStream::close() {
    stopThread();
    started_ = false;
    paused_ = false;
    decoder_.reset();
    path_.clear();
    if (pcm_) {
        linearFree(pcm_);
        pcm_ = nullptr;
    }
}

bool AudioStream::fill(int index) {
    ndspWaveBuf& wb = waveBufs_[index];
    int16_t* data = pcm_ + index * kFramesPerBuffer * 2;
    int frames = 0;
    if (tempo_ == 1.0) {
        frames = decoder_->read(data, kFramesPerBuffer);
    } else {
        const int ch = decoder_->channels();
        while (frames < kFramesPerBuffer) {
            frames += stretch_.take(data + frames * ch, kFramesPerBuffer - frames);
            if (frames == kFramesPerBuffer || stretch_.done()) break;
            int got = decoder_->read(stretchIn_.data(), kFramesPerBuffer);
            if (got > 0) stretch_.put(stretchIn_.data(), got);
            else stretch_.finish();
        }
    }
    if (frames <= 0) {
        eof_ = true;
        return false;
    }
    LightLock_Lock(&lock_);
    bufStartFrame_[index] = nextFrame_;
    if (tempo_ == 1.0) {
        nextFrame_ += frames;
    } else {
        // Stretched output covers `tempo` source frames per frame, on average.
        bufStartFrame_[index] = static_cast<int64_t>(nextSource_);
        nextSource_ += frames * tempo_;
        nextFrame_ = static_cast<int64_t>(nextSource_);
    }
    LightLock_Unlock(&lock_);

    wb.data_vaddr = data;
    wb.nsamples = static_cast<u32>(frames);
    wb.looping = false;
    DSP_FlushDataCache(data, static_cast<u32>(frames * decoder_->channels() * sizeof(int16_t)));
    ndspChnWaveBufAdd(channel_, &wb);
    return true;
}

void AudioStream::play(double ms) {
    if (!decoder_) return;
    stopThread();
    eof_ = false;

    int64_t frame = static_cast<int64_t>(std::max(0.0, ms) * decoder_->rate() / 1000.0);
    if (frame > 0) decoder_->seek(frame);
    else decoder_->seek(0);
    startFrame_ = nextFrame_ = frame;
    nextSource_ = static_cast<double>(frame);
    if (tempo_ != 1.0) {
        stretch_.reset(decoder_->channels(), decoder_->rate(), tempo_);
        stretchIn_.resize(static_cast<size_t>(kFramesPerBuffer) * 2);
    }

    std::memset(waveBufs_, 0, sizeof(waveBufs_));
    for (int i = 0; i < kBufferCount; ++i) {
        waveBufs_[i].status = NDSP_WBUF_DONE;
        bufStartFrame_[i] = frame;
    }

    started_ = true;
    paused_ = false;
    if (!audioAvailable()) return;

    ndspChnReset(channel_);
    ndspChnSetInterp(channel_, NDSP_INTERP_LINEAR);
    ndspChnSetRate(channel_, static_cast<float>(decoder_->rate() * rate_));
    ndspChnSetFormat(channel_, decoder_->channels() == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
    setVolume(volume_);

    // Prefill so playback starts right away.
    for (int i = 0; i < kBufferCount; ++i) {
        if (!fill(i)) break;
    }

    ndspSetCallback(&AudioStream::ndspCallback, this);

    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio = std::clamp<s32>(prio - 1, 0x18, 0x3F);
    thread_ = threadCreate(&AudioStream::threadMain, this, 32 * 1024, prio, -1, false);
}

void AudioStream::setPaused(bool p) {
    paused_ = p;
    if (audioAvailable() && started_) ndspChnSetPaused(channel_, p);
}

void AudioStream::setRate(double rate) {
    rate_ = rate > 0.0 ? rate : 1.0;
    if (audioAvailable() && started_ && decoder_) ndspChnSetRate(channel_, static_cast<float>(decoder_->rate() * rate_));
}

void AudioStream::setTempo(double tempo) {
    tempo = std::isfinite(tempo) && tempo > 0.0 ? std::clamp(tempo, 0.25, 4.0) : 1.0;
    if (tempo == tempo_) return;
    double at = started_ ? positionMs() : 0.0;
    bool wasPaused = paused_;
    tempo_ = tempo;
    if (!started_ || !decoder_) return;
    play(at);
    if (wasPaused) setPaused(true);
}

void AudioStream::setVolume(float v) {
    volume_ = std::clamp(v, 0.0f, 1.0f);
    if (!audioAvailable()) return;
    float mix[12] = {};
    mix[0] = mix[1] = volume_;
    ndspChnSetMix(channel_, mix);
}

bool AudioStream::ended() const {
    if (!started_) return false;
    if (!audioAvailable()) return false;
    if (!eof_) return false;
    for (const auto& wb : waveBufs_) {
        if (wb.status == NDSP_WBUF_QUEUED || wb.status == NDSP_WBUF_PLAYING) return false;
    }
    return true;
}

double AudioStream::positionMs() const {
    if (!decoder_ || !started_) return 0.0;
    auto* self = const_cast<AudioStream*>(this);
    int64_t frame = -1;
    LightLock_Lock(&self->lock_);
    int64_t queuedMin = -1;
    for (int i = 0; i < kBufferCount; ++i) {
        if (waveBufs_[i].status == NDSP_WBUF_PLAYING) {
            frame = bufStartFrame_[i] + static_cast<int64_t>(ndspChnGetSamplePos(channel_) * tempo_);
            break;
        }
        if (waveBufs_[i].status == NDSP_WBUF_QUEUED && (queuedMin < 0 || bufStartFrame_[i] < queuedMin))
            queuedMin = bufStartFrame_[i];
    }
    if (frame < 0) frame = queuedMin >= 0 ? queuedMin : nextFrame_;
    LightLock_Unlock(&self->lock_);
    return static_cast<double>(frame) * 1000.0 / decoder_->rate();
}

void AudioStream::ndspCallback(void* arg) {
    auto* self = static_cast<AudioStream*>(arg);
    if (!self->quit_) LightEvent_Signal(&self->event_);
}

void AudioStream::threadMain(void* arg) { static_cast<AudioStream*>(arg)->run(); }

void AudioStream::run() {
    while (!quit_) {
        // Every buffer finished before we refilled any: the DSP ran dry.
        if (!eof_ && !paused_) {
            bool anyQueued = false;
            for (const auto& wb : waveBufs_) anyQueued |= wb.status == NDSP_WBUF_QUEUED || wb.status == NDSP_WBUF_PLAYING;
            if (!anyQueued) underruns_ = underruns_ + 1; // only this thread writes it
        }
        for (int i = 0; i < kBufferCount && !quit_ && !eof_; ++i) {
            if (waveBufs_[i].status != NDSP_WBUF_DONE) continue;
            if (!fill(i)) break;
        }
        LightEvent_Wait(&event_);
    }
}

// ---------------------------------------------------------------------------

namespace {
constexpr double kTicksPerMs = static_cast<double>(SYSCLOCK_ARM11) / 1000.0;
}

void GameClock::reset(double songMs) {
    baseTick_ = svcGetSystemTick();
    baseMs_ = songMs;
    paused_ = false;
    lastAudioMs_ = -1e9;
}

double GameClock::at(u64 tick) const {
    if (paused_) return pausedAt_;
    return baseMs_ + (static_cast<double>(tick) - static_cast<double>(baseTick_)) / kTicksPerMs * rate_;
}

void GameClock::setRate(double rate) {
    double current = now();
    baseTick_ = svcGetSystemTick();
    baseMs_ = paused_ ? pausedAt_ : current;
    rate_ = rate > 0.0 ? rate : 1.0;
}

void GameClock::setPaused(bool p) {
    if (p == paused_) return;
    if (p) {
        pausedAt_ = now();
        paused_ = true;
    } else {
        paused_ = false;
        baseTick_ = svcGetSystemTick();
        baseMs_ = pausedAt_;
        lastAudioMs_ = -1e9;
    }
}

void GameClock::sync(double audioMs) {
    if (paused_) return;
    // Only correct when the DSP position actually moved; otherwise the audio
    // value is stale (buffer boundary, start-up) and ticks are more accurate.
    if (audioMs == lastAudioMs_) return;
    lastAudioMs_ = audioMs;
    double err = audioMs - now();
    if (err > 60.0 || err < -60.0) {
        baseMs_ += err; // large jump: resync immediately
    } else {
        baseMs_ += err * 0.05;
    }
}

} // namespace platform
