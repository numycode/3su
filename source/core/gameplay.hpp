#pragma once

// Standard-mode gameplay rules: hit judgement, slider tracking, spinners.
// Input arrives as timestamped events in osu!pixel coordinates. Between
// events the simulation steps at a fixed rate (like lazer's update loop), so
// judgement does not depend on the display frame rate.
//
// Ported from osu!lazer (ppy/osu, MIT licence, commit 5d35787b):
//   osu.Game.Rulesets.Osu/UI/StartTimeOrderedHitPolicy.cs           (note lock)
//   osu.Game.Rulesets.Osu/Objects/Drawables/DrawableHitCircle.cs     (circle hits and misses)
//   osu.Game.Rulesets.Osu/Objects/Drawables/SliderInputManager.cs    (tracking, nested judgement, late heads)
//   osu.Game.Rulesets.Osu/Objects/Drawables/DrawableSpinner.cs       (spinner result, ticks)
//   osu.Game.Rulesets.Osu/Objects/Drawables/SpinnerSpinHistory.cs    (counting spins)
//   osu.Game.Rulesets.Osu/Skinning/Default/SpinnerRotationTracker.cs (rotation input)
// Touch adaptations are marked "3su:".
// See THIRD_PARTY_NOTICES.md.

#include <cstddef>
#include <vector>

#include "beatmap.hpp"
#include "difficulty.hpp"
#include "mods.hpp"
#include "score.hpp"

namespace core {

struct GameInput {
    enum class Kind : uint8_t { PenDown, PenMove, PenUp, ButtonDown, ButtonUp };
    Kind kind = Kind::PenMove;
    double time = 0.0; // song time in ms
    Vec2 pos;          // osu!px, used by pen events
};

// SpinnerSpinHistory: counts full spins without letting back-and-forth wiggles add up.
class SpinHistory {
public:
    void reportDelta(double time, float deltaDegrees);
    float totalRotation() const { return 360.0f * static_cast<float>(completedSpins_) + currentSpinMaxRotation_; }
    int completedSpins() const { return completedSpins_; }

private:
    int completedSpins_ = 0;
    float totalAccumulatedRotation_ = 0.0f;
    float totalAccumulatedRotationAtLastCompletion_ = 0.0f;
    float currentSpinMaxRotation_ = 0.0f;
};

struct ObjectState {
    // Visual/summary result: circles and spinners have their own; sliders use
    // their head's result (lazer gives sliders themselves no judgement).
    Judgement result = Judgement::None;
    bool finished = false; // all judgements for this object are done
    double judgedAt = 0.0; // song time it finished
    // Circle / slider head.
    bool headJudged = false;
    bool headHit = false;
    double headTime = 0.0;
    // Slider.
    size_t nextNested = 0; // index into HitObject::nested
    bool tracking = false; // also: a spinner is being held during its time
    // Spinner.
    SpinHistory spin;
    float spinAngle = 0.0f; // radians, for drawing
    float lastAngle = 0.0f; // degrees
    bool hasAngle = false;
    int ticksJudged = 0;
    float rotations() const { return spin.totalRotation() / 360.0f; }
};

struct HitEvent {
    double time = 0.0;
    Vec2 pos;
    Judgement judgement = Judgement::None;
    int objectIndex = -1;
    double offset = 0.0; // hit error in ms (negative = early); 0 for timeouts
    bool timedOut = false;
};

struct GameplayOptions {
    // Difficulty mods (EZ/HR) must already be applied to the beatmap with
    // applyMods(); these are used for fail rules, Relax and the score multiplier.
    ModSet mods;
};

class Gameplay {
public:
    static constexpr double kStepMs = 4.0; // simulation step between inputs (~250 Hz)

    void load(const Beatmap& map, const GameplayOptions& options = {});

    // Feed input in time order. Advances the simulation to input.time first.
    void handle(const GameInput& input);
    // Advance to `time`.
    void update(double time);

    bool finished() const { return finished_; }
    bool failed() const { return state_.failed; }
    double time() const { return time_; }

    const Beatmap& beatmap() const { return *map_; }
    const DifficultyAttributes& difficulty() const { return diff_; }
    const ScoreState& score() const { return state_; }
    const std::vector<ObjectState>& states() const { return states_; }
    const std::vector<HitEvent>& hitEvents() const { return hitEvents_; }
    const std::vector<JudgementResult>& results() const { return results_; }
    double drainRate() const { return health_.drainRate(); }

    const ModSet& mods() const { return mods_; }
    int livesLeft() const { return livesLeft_; }
    bool penDown() const { return penDown_; }
    Vec2 penPos() const { return penPos_; }
    size_t firstActive() const { return firstActive_; }

private:
    void advanceTo(double t);
    void step(double t);
    void processObject(size_t index, double t);
    void processSlider(size_t index, double t);
    void processSpinner(size_t index, double t);
    void tryHit(double t);
    void hitHead(size_t index, HitResult r, double t);
    void postProcessHeadJudgement(size_t index, double t);
    bool inFollowArea(const HitObject& o, double t, bool expanded) const;
    void updateTracking(size_t index, double t, bool validPosition);
    void applyResult(size_t index, JudgedKind kind, HitResult type, double t, double offset, Vec2 pos);
    void finishObject(size_t index, double t);
    void judgeSliderNested(size_t index, size_t nestedIndex, bool hit, double t);
    void triggerFailure();
    void relaxStep(double t);

    const Beatmap* map_ = nullptr;
    DifficultyAttributes diff_;
    ScoreProcessor score_;
    HealthProcessor health_;
    ScoreState state_;
    ModSet mods_;
    int livesLeft_ = 0;
    std::vector<ObjectState> states_;
    std::vector<HitEvent> hitEvents_;
    std::vector<JudgementResult> results_;
    size_t firstActive_ = 0;
    double time_ = -1e9;
    bool started_ = false;
    bool penDown_ = false;
    Vec2 penPos_;
    bool finished_ = false;
};

// Slider ball position at song time `time`.
Vec2 sliderBallPosition(const HitObject& o, double time);
// Progress (0..1) along the path for `time`, accounting for repeats.
float sliderPathProgress(const HitObject& o, double time);

// Results of a perfect play in lazer's simulation order (nested first, then
// the parent object, in beatmap order). Used for score and health maximums.
std::vector<JudgementResult> simulatePerfectPlay(const Beatmap& map);

// Perfect-play input stream, used by tests and the Auto mod.
std::vector<GameInput> generateAutoplay(const Beatmap& map);

// Highest combo you can get.
int maxComboOf(const Beatmap& map);

} // namespace core
