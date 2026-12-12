#include "timestretch.hpp"

#include <algorithm>
#include <cmath>

namespace core {

void TimeStretch::reset(int channels, int sampleRate, double tempo) {
    ch_ = channels == 1 ? 1 : 2;
    tempo_ = std::isfinite(tempo) ? std::clamp(tempo, 0.25, 4.0) : 1.0;
    int rate = std::clamp(sampleRate, 8000, 96000);
    // SoundTouch-like sizes: 40 ms windows, 8 ms cross-fades, 10 ms search.
    seq_ = rate * 40 / 1000;
    overlap_ = rate * 8 / 1000;
    seek_ = rate * 10 / 1000;
    carry_ = 0.0;
    in_.clear();
    out_.clear();
    mid_.assign(static_cast<size_t>(overlap_ * ch_), 0);
    inPos_ = outPos_ = inEnd_ = 0;
    haveMid_ = finished_ = false;
}

void TimeStretch::put(const int16_t* frames, int count) {
    if (finished_ || count <= 0) return;
    in_.insert(in_.end(), frames, frames + static_cast<size_t>(count) * ch_);
    inEnd_ += static_cast<size_t>(count);
}

void TimeStretch::finish() {
    if (finished_) return;
    // Silence past the end so the last windows can be taken.
    in_.insert(in_.end(), static_cast<size_t>(seq_ + seek_) * ch_, 0);
    finished_ = true;
}

// How well the input at frame `at` continues the last window's tail
// (normalised cross-correlation on a mono mix, every other frame).
float TimeStretch::match(size_t at) const {
    float corr = 0, norm = 0;
    for (int i = 0; i < overlap_; i += 2) {
        const int16_t* a = &mid_[static_cast<size_t>(i) * ch_];
        const int16_t* b = &in_[(at + static_cast<size_t>(i)) * ch_];
        float x = ch_ == 2 ? a[0] + a[1] : a[0];
        float y = ch_ == 2 ? b[0] + b[1] : b[0];
        corr += x * y;
        norm += y * y;
    }
    return corr / std::sqrt(norm + 1.0f);
}

bool TimeStretch::step() {
    size_t frames = in_.size() / static_cast<size_t>(ch_);
    if (inPos_ + static_cast<size_t>(seq_ + seek_) > frames) return false;
    if (finished_ && inPos_ >= inEnd_) return false;
    size_t best = inPos_;
    if (haveMid_) {
        float bestScore = -1e30f;
        for (int off = 0; off < seek_; off += 2) {
            float score = match(inPos_ + static_cast<size_t>(off));
            if (score > bestScore) {
                bestScore = score;
                best = inPos_ + static_cast<size_t>(off);
            }
        }
    }
    const int16_t* src = &in_[best * ch_];
    // Cross-fade from the last window's tail, then the middle as it is.
    for (int i = 0; i < overlap_; ++i) {
        float w = static_cast<float>(i) / overlap_;
        for (int c = 0; c < ch_; ++c) {
            size_t k = static_cast<size_t>(i) * ch_ + c;
            float v = haveMid_ ? mid_[k] * (1 - w) + src[k] * w : src[k];
            out_.push_back(static_cast<int16_t>(std::lround(std::clamp(v, -32768.0f, 32767.0f))));
        }
    }
    out_.insert(out_.end(), src + overlap_ * ch_, src + (seq_ - overlap_) * ch_);
    std::copy(src + (seq_ - overlap_) * ch_, src + seq_ * ch_, mid_.begin());
    haveMid_ = true;
    // Advance by the nominal amount, so the tempo stays exact over time.
    double skip = (seq_ - overlap_) * tempo_ + carry_;
    size_t whole = static_cast<size_t>(skip);
    carry_ = skip - static_cast<double>(whole);
    inPos_ += whole;
    // Drop input nobody will read again.
    if (inPos_ > static_cast<size_t>(seq_) * 8) {
        in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(inPos_ * ch_));
        inEnd_ -= std::min(inEnd_, inPos_);
        inPos_ = 0;
    }
    return true;
}

int TimeStretch::take(int16_t* out, int maxFrames) {
    if (maxFrames <= 0) return 0;
    while ((out_.size() - outPos_) / static_cast<size_t>(ch_) < static_cast<size_t>(maxFrames) && step()) {
    }
    size_t avail = (out_.size() - outPos_) / static_cast<size_t>(ch_);
    size_t n = std::min(avail, static_cast<size_t>(maxFrames));
    std::copy(out_.begin() + static_cast<std::ptrdiff_t>(outPos_),
              out_.begin() + static_cast<std::ptrdiff_t>(outPos_ + n * ch_), out);
    outPos_ += n * ch_;
    if (outPos_ == out_.size()) {
        out_.clear();
        outPos_ = 0;
    }
    return static_cast<int>(n);
}

} // namespace core
