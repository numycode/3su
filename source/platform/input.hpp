#pragma once

// High-rate input sampling. A thread polls the HID shared memory ring
// buffers about every millisecond and timestamps stylus and button edges,
// so judgement is not limited to the 60 Hz frame rate.

#include <3ds.h>

#include <vector>

namespace platform {

struct RawInput {
    enum class Kind : u8 { PenDown, PenMove, PenUp, ButtonDown, ButtonUp };
    Kind kind;
    u64 tick;   // svcGetSystemTick() when the sample was seen
    u16 x, y;   // touch position in screen pixels (pen events)
    u32 button; // KEY_* bit (button events)
};

class InputSampler {
public:
    // Buttons that count as "click" keys during play.
    static constexpr u32 kClickButtons = KEY_A | KEY_B | KEY_X | KEY_Y | KEY_L | KEY_R | KEY_DUP | KEY_DDOWN |
                                         KEY_DLEFT | KEY_DRIGHT;

    InputSampler();
    ~InputSampler();

    void start();
    void stop();
    bool running() const { return thread_ != nullptr; }

    // Moves all samples collected since the last call into `out` (appends).
    void drain(std::vector<RawInput>& out);

private:
    static void threadMain(void* arg);
    void run();
    void poll();
    void push(const RawInput& e);

    Thread thread_ = nullptr;
    volatile bool quit_ = false;
    LightLock lock_;
    std::vector<RawInput> queue_;

    u32 lastTouchIndex_ = 0;
    u32 lastPadIndex_ = 0;
    bool penDown_ = false;
    u16 lastX_ = 0, lastY_ = 0;
    u32 lastButtons_ = 0;
};

} // namespace platform
