#pragma once

// Judgement results, scoring and health.
//
// Ported from osu!lazer (ppy/osu, MIT licence, commit 5d35787b):
//   osu.Game/Rulesets/Scoring/HitResult.cs              (result categories)
//   osu.Game/Rulesets/Scoring/ScoreProcessor.cs         (standardised score, accuracy, combo, rank)
//   osu.Game.Rulesets.Osu/Scoring/OsuScoreProcessor.cs  (S/SS need no misses)
//   osu.Game/Rulesets/Scoring/HealthProcessor.cs        (fail condition)
//   osu.Game/Rulesets/Scoring/DrainingHealthProcessor.cs (drain rate search, breaks)
//   osu.Game.Rulesets.Osu/Scoring/OsuHealthProcessor.cs (health per result, combo-end bonus)
// See THIRD_PARTY_NOTICES.md.

#include <cstdint>
#include <vector>

#include "beatmap.hpp"

namespace core {

// Subset of lazer's HitResult used by the osu! ruleset, in lazer's order.
enum class HitResult : uint8_t {
    None,
    Miss,
    Meh,
    Ok,
    Great,
    LargeTickMiss,
    LargeTickHit,
    SmallBonus,
    LargeBonus,
    IgnoreMiss,
    IgnoreHit,
    SliderTailHit,
};

// What produced a result (lazer's nested hit object types).
enum class JudgedKind : uint8_t { Circle, SliderHead, SliderTick, SliderRepeat, SliderTail, Slider, Spinner, SpinnerTick, SpinnerBonusTick };

HitResult maxResultFor(JudgedKind kind);
HitResult minResultFor(JudgedKind kind);

bool isHit(HitResult r);
bool affectsCombo(HitResult r);
bool increasesCombo(HitResult r);
bool breaksCombo(HitResult r);
bool isBonus(HitResult r);
bool isScorable(HitResult r);
bool affectsAccuracy(HitResult r);
int baseScoreFor(HitResult r);

struct JudgementResult {
    JudgedKind kind = JudgedKind::Circle;
    HitResult type = HitResult::None;
    int objectIndex = -1;
    double time = 0.0;   // song time the result was applied
    double offset = 0.0; // time - object time (hit error for circles and heads)
    Vec2 pos;
    bool newCombo = false;    // the judged object's NewCombo (top-level objects only)
    bool lastInCombo = false; // the judged object's LastInCombo (top-level objects only)
    HitResult maxResult() const { return maxResultFor(kind); }
};

// Kept for the UI: the four "basic" results.
enum class Judgement : uint8_t { None, Miss, Meh, Ok, Great };
Judgement toJudgement(HitResult r);
const char* judgementName(Judgement j);

enum class Rank : uint8_t { F, D, C, B, A, S, SS };
const char* rankName(Rank r);

struct ScoreState {
    int great = 0, ok = 0, meh = 0, miss = 0;
    int largeTickHit = 0, largeTickMiss = 0;
    int sliderTailHit = 0, sliderTailMiss = 0;
    int smallBonus = 0, largeBonus = 0;
    int combo = 0;
    int maxCombo = 0;
    double accuracy = 1.0;
    double health = 1.0;
    bool failed = false;
    int64_t score = 0;            // with the mod multiplier
    int64_t scoreWithoutMods = 0;
    int livesUsed = 0;            // Easy's extra lives spent

    int judged() const { return great + ok + meh + miss; }
    Rank rank() const;
};

class ScoreProcessor {
public:
    // `perfect` is the list of results of a perfect play in lazer's simulation
    // order (nested objects first, then their parent, in beatmap order).
    void reset(const std::vector<JudgementResult>& perfect);
    void apply(const JudgementResult& r, ScoreState& s);
    void setScoreMultiplier(double m) { scoreMultiplier_ = m; }

private:
    void updateScore(ScoreState& s) const;

    double scoreMultiplier_ = 1.0;

    double maximumComboPortion_ = 0.0;
    int maximumAccuracyJudgementCount_ = 0;
    double currentMaximumBaseScore_ = 0.0;
    double currentBaseScore_ = 0.0;
    int currentAccuracyJudgementCount_ = 0;
    double currentComboPortion_ = 0.0;
    double currentBonusPortion_ = 0.0;
};

class HealthProcessor {
public:
    void reset(const Beatmap& map, const std::vector<JudgementResult>& perfect);
    // Health change and fail check for one result.
    void apply(const JudgementResult& r, ScoreState& s);
    // Passive drain between song times.
    void drain(double fromTime, double toTime, ScoreState& s) const;
    double drainRate() const { return drainRate_; }

private:
    double healthIncreaseFor(const JudgementResult& r, bool simulating);
    double baseHealthIncrease(const JudgementResult& r) const;
    bool inNoDrainPeriod(double time) const;

    struct Period {
        double start, end;
    };
    std::vector<Period> noDrain_;
    float hp_ = 5.0f;
    double drainStartTime_ = 0.0;
    double gameplayEndTime_ = 0.0;
    double drainRate_ = 0.0;
    int comboResult_ = 2; // 2 = perfect, 1 = good, 0 = none
};

} // namespace core
