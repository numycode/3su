#include "input.hpp"

#include <algorithm>

namespace platform {
namespace {

// Layout used by libctru's hidScanInput (services/hid.c):
//   pad section at word 0, latest index at word 4, entries of 4 words from word 10
//   touch section at word 42, latest index at word 42+4, entries of 2 words from word 42+8
constexpr int kPadIndexWord = 4;
constexpr int kPadEntryWord = 10;
constexpr int kTouchBase = 42;

} // namespace

InputSampler::InputSampler() {
    LightLock_Init(&lock_);
    queue_.reserve(256);
}

InputSampler::~InputSampler() { stop(); }

void InputSampler::start() {
    if (thread_ || !hidSharedMem) return;
    quit_ = false;
    lastTouchIndex_ = hidSharedMem[kTouchBase + 4] & 7;
    lastPadIndex_ = hidSharedMem[kPadIndexWord] & 7;
    u32 touchEntry = kTouchBase + 8 + lastTouchIndex_ * 2;
    penDown_ = hidSharedMem[touchEntry + 1] != 0;
    lastButtons_ = hidSharedMem[kPadEntryWord + lastPadIndex_ * 4] & kClickButtons;

    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio = std::clamp<s32>(prio - 2, 0x18, 0x3F);
    thread_ = threadCreate(&InputSampler::threadMain, this, 8 * 1024, prio, -1, false);
}

void InputSampler::stop() {
    if (!thread_) return;
    quit_ = true;
    threadJoin(thread_, U64_MAX);
    threadFree(thread_);
    thread_ = nullptr;
    LightLock_Lock(&lock_);
    queue_.clear();
    LightLock_Unlock(&lock_);
}

void InputSampler::drain(std::vector<RawInput>& out) {
    LightLock_Lock(&lock_);
    out.insert(out.end(), queue_.begin(), queue_.end());
    queue_.clear();
    LightLock_Unlock(&lock_);
}

void InputSampler::push(const RawInput& e) {
    LightLock_Lock(&lock_);
    if (queue_.size() < 4096) queue_.push_back(e);
    LightLock_Unlock(&lock_);
}

void InputSampler::threadMain(void* arg) { static_cast<InputSampler*>(arg)->run(); }

void InputSampler::run() {
    while (!quit_) {
        poll();
        svcSleepThread(1000000LL); // 1 ms
    }
}

void InputSampler::poll() {
    const u64 now = svcGetSystemTick();

    // Touch: walk every ring entry written since the last poll.
    u32 touchIndex = hidSharedMem[kTouchBase + 4] & 7;
    while (lastTouchIndex_ != touchIndex) {
        lastTouchIndex_ = (lastTouchIndex_ + 1) & 7;
        u32 word = kTouchBase + 8 + lastTouchIndex_ * 2;
        u32 xy = hidSharedMem[word];
        bool valid = hidSharedMem[word + 1] != 0;
        u16 x = static_cast<u16>(xy & 0xFFFF);
        u16 y = static_cast<u16>(xy >> 16);
        if (valid && !penDown_) {
            penDown_ = true;
            lastX_ = x;
            lastY_ = y;
            push({RawInput::Kind::PenDown, now, x, y, 0});
        } else if (valid) {
            if (x != lastX_ || y != lastY_) {
                lastX_ = x;
                lastY_ = y;
                push({RawInput::Kind::PenMove, now, x, y, 0});
            }
        } else if (penDown_) {
            penDown_ = false;
            push({RawInput::Kind::PenUp, now, lastX_, lastY_, 0});
        }
    }

    // Buttons: edge detection on the latest pad state.
    u32 padIndex = hidSharedMem[kPadIndexWord] & 7;
    if (padIndex != lastPadIndex_) {
        lastPadIndex_ = padIndex;
        u32 held = hidSharedMem[kPadEntryWord + padIndex * 4] & kClickButtons;
        u32 down = held & ~lastButtons_;
        u32 up = lastButtons_ & ~held;
        lastButtons_ = held;
        for (u32 bit = 1; bit != 0; bit <<= 1) {
            if (down & bit) push({RawInput::Kind::ButtonDown, now, lastX_, lastY_, bit});
            if (up & bit) push({RawInput::Kind::ButtonUp, now, lastX_, lastY_, bit});
        }
    }
}

} // namespace platform
