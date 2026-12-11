#pragma once

// Standard-mode gameplay rules: hit judgement, slider tracking, spinners.
// Input arrives as timestamped events in osu!pixel coordinates; the engine
// never looks at frames, so judgement precision is the input sampling rate.

#include <cstddef>
#include <vector>

#include "beatmap.hpp"
#include "difficulty.hpp"
#include "score.hpp"

namespace core {

struct GameInput {
    enum class Kind : uint8_t { PenDown, PenMove, PenUp, ButtonDown, ButtonUp };
    Kind kind = Kind::PenMove;
    double time = 0.0; // song time in ms
    Vec2 pos;          // osu!px, used by pen events
};

struct ObjectState {
    Judgement result = Judgement::None; // final judgement
    double judgedAt = 0.0;              // song time the final judgement happened
    // Circle / slider head.
    bool headJudged = false;
    bool headHit = false;
    double headTime = 0.0; // when the head was hit or missed
    // Slider.
    size_t nextTick = 0;
    size_t nextRepeat = 0;
    bool tailDone = false;
    int partsHit = 0;
    int partsTotal = 0;
    bool tracking = false;
    // Spinner.
    float spinTotal = 0.0f; // radians, signed
    float lastAngle = 0.0f;
    bool hasAngle = false;
    float rotations() const;
};

struct HitEvent {
    double time = 0.0;
    Vec2 pos;
    Judgement judgement = Judgement::None;
    int objectIndex = -1;
    double offset = 0.0; // hit error in ms (negative = early); 0 for non-click results
};

struct GameplayOptions {
    bool noFail = false;
};

class Gameplay {
public:
    void load(const Beatmap& map, const GameplayOptions& options = {});

    // Feed input in time order. Advances the simulation to input.time first.
    void handle(const GameInput& input);
    // Advance timeouts, ticks and spinners up to `time`.
    void update(double time);

    bool finished() const { return finished_; }
    bool failed() const { return score_.state().failed; }
    double time() const { return time_; }

    const Beatmap& beatmap() const { return *map_; }
    const DifficultyAttributes& difficulty() const { return diff_; }
    const ScoreState& score() const { return score_.state(); }
    const std::vector<ObjectState>& states() const { return states_; }
    const std::vector<HitEvent>& hitEvents() const { return hitEvents_; }

    bool penDown() const { return penDown_; }
    Vec2 penPos() const { return penPos_; }
    size_t firstActive() const { return firstActive_; }

    // Radius in which a slider counts as tracked.
    float followRadius(bool wasTracking) const;

private:
    void advanceTo(double t);
    void processObject(size_t index, double t);
    void tryHit(double t);
    void judge(size_t index, Judgement j, double t, Vec2 pos, double offset, bool affectsCombo);
    bool sliderTracked(const HitObject& o, ObjectState& s, double t);
    void spin(double t, Vec2 pos);

    const Beatmap* map_ = nullptr;
    DifficultyAttributes diff_;
    ScoreProcessor score_;
    std::vector<ObjectState> states_;
    std::vector<HitEvent> hitEvents_;
    size_t firstActive_ = 0;
    double time_ = -1e9;
    bool penDown_ = false;
    int buttonsDown_ = 0;
    Vec2 penPos_;
    bool finished_ = false;
};

// Slider ball position at song time `time`.
Vec2 sliderBallPosition(const HitObject& o, double time);
// Progress (0..1) along the path for `time`, accounting for repeats.
float sliderPathProgress(const HitObject& o, double time);

// Perfect-play input stream, used by tests and the Auto mod.
std::vector<GameInput> generateAutoplay(const Beatmap& map);

// Combo you get from a perfect play.
int maxComboOf(const Beatmap& map);

} // namespace core
