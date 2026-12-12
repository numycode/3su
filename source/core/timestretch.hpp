#pragma once

// Tempo change that keeps the pitch (DT and HT; lazer plays them through
// BASS FX tempo). WSOLA: overlapping windows taken from the input at the
// new tempo, each nudged to where it best lines up with the last one, then
// cross-faded. Interleaved 16-bit PCM, 1 or 2 channels.

#include <cstdint>
#include <vector>

namespace core {

class TimeStretch {
public:
    void reset(int channels, int sampleRate, double tempo);
    void put(const int16_t* frames, int count);
    void finish(); // no more input: let the rest out
    // Up to `maxFrames` frames of output; 0 when it needs more input (or is done).
    int take(int16_t* out, int maxFrames);
    bool done() const { return finished_ && outPos_ >= out_.size() && inPos_ >= inEnd_; }
    double tempo() const { return tempo_; }

private:
    bool step();
    float match(size_t at) const;

    int ch_ = 2;
    int seq_ = 0, overlap_ = 0, seek_ = 0; // frames
    double tempo_ = 1.0, carry_ = 0.0;
    std::vector<int16_t> in_, out_, mid_;
    size_t inPos_ = 0, outPos_ = 0, inEnd_ = 0; // inPos_, inEnd_ in frames
    bool haveMid_ = false, finished_ = false;
};

} // namespace core
