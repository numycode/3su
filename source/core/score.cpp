#include "score.hpp"

#include <algorithm>
#include <cmath>

#include "difficulty.hpp"

namespace core {

// ---- HitResult categories (HitResult.cs, Judgement.cs) ----------------------

HitResult maxResultFor(JudgedKind kind) {
    switch (kind) {
    case JudgedKind::Circle:
    case JudgedKind::SliderHead:
    case JudgedKind::Spinner: return HitResult::Great;
    case JudgedKind::SliderTick:
    case JudgedKind::SliderRepeat: return HitResult::LargeTickHit;
    case JudgedKind::SliderTail: return HitResult::SliderTailHit;
    case JudgedKind::Slider: return HitResult::IgnoreHit;
    case JudgedKind::SpinnerTick: return HitResult::SmallBonus;
    case JudgedKind::SpinnerBonusTick: return HitResult::LargeBonus;
    }
    return HitResult::None;
}

HitResult minResultFor(JudgedKind kind) {
    switch (maxResultFor(kind)) {
    case HitResult::SmallBonus:
    case HitResult::LargeBonus:
    case HitResult::IgnoreHit:
    case HitResult::SliderTailHit: return HitResult::IgnoreMiss;
    case HitResult::LargeTickHit: return HitResult::LargeTickMiss;
    default: return HitResult::Miss;
    }
}

bool isHit(HitResult r) {
    switch (r) {
    case HitResult::None:
    case HitResult::IgnoreMiss:
    case HitResult::Miss:
    case HitResult::LargeTickMiss: return false;
    default: return true;
    }
}

bool affectsCombo(HitResult r) {
    switch (r) {
    case HitResult::Miss:
    case HitResult::Meh:
    case HitResult::Ok:
    case HitResult::Great:
    case HitResult::LargeTickHit:
    case HitResult::LargeTickMiss:
    case HitResult::SliderTailHit: return true;
    default: return false;
    }
}

bool increasesCombo(HitResult r) { return affectsCombo(r) && isHit(r); }
bool breaksCombo(HitResult r) { return affectsCombo(r) && !isHit(r); }
bool isBonus(HitResult r) { return r == HitResult::SmallBonus || r == HitResult::LargeBonus; }

bool isScorable(HitResult r) {
    if (r == HitResult::SliderTailHit) return true;
    return r >= HitResult::Miss && r < HitResult::IgnoreMiss;
}

bool affectsAccuracy(HitResult r) { return isScorable(r) && !isBonus(r); }

int baseScoreFor(HitResult r) {
    switch (r) {
    case HitResult::LargeTickHit: return 30;
    case HitResult::SliderTailHit: return 150;
    case HitResult::Meh: return 50;
    case HitResult::Ok: return 100;
    case HitResult::Great: return 300;
    case HitResult::SmallBonus: return 10;
    case HitResult::LargeBonus: return 50;
    default: return 0;
    }
}

Judgement toJudgement(HitResult r) {
    switch (r) {
    case HitResult::Great: return Judgement::Great;
    case HitResult::Ok: return Judgement::Ok;
    case HitResult::Meh: return Judgement::Meh;
    case HitResult::Miss: return Judgement::Miss;
    default: return Judgement::None;
    }
}

const char* judgementName(Judgement j) {
    switch (j) {
    case Judgement::Great: return "Great";
    case Judgement::Ok: return "Ok";
    case Judgement::Meh: return "Meh";
    case Judgement::Miss: return "Miss";
    default: return "";
    }
}

const char* rankName(Rank r) {
    switch (r) {
    case Rank::SS: return "SS";
    case Rank::S: return "S";
    case Rank::A: return "A";
    case Rank::B: return "B";
    case Rank::C: return "C";
    case Rank::D: return "D";
    default: return "F";
    }
}

// ScoreProcessor.RankFromScore + OsuScoreProcessor.RankFromScore.
Rank ScoreState::rank() const {
    if (failed) return Rank::F;
    Rank r = Rank::D;
    if (accuracy == 1.0) r = Rank::SS;
    else if (accuracy >= 0.95) r = Rank::S;
    else if (accuracy >= 0.9) r = Rank::A;
    else if (accuracy >= 0.8) r = Rank::B;
    else if (accuracy >= 0.7) r = Rank::C;
    if ((r == Rank::S || r == Rank::SS) && miss > 0) r = Rank::A;
    return r;
}

// ---- ScoreProcessor ---------------------------------------------------------

void ScoreProcessor::reset(const std::vector<JudgementResult>& perfect) {
    // Simulate a perfect play to find the maximums (ScoreProcessor.Reset(storeResults: true)).
    ScoreState sim;
    double multiplier = scoreMultiplier_;
    *this = ScoreProcessor{};
    scoreMultiplier_ = multiplier;
    for (const auto& r : perfect) apply(r, sim);
    maximumComboPortion_ = currentComboPortion_;
    maximumAccuracyJudgementCount_ = currentAccuracyJudgementCount_;

    currentMaximumBaseScore_ = 0.0;
    currentBaseScore_ = 0.0;
    currentAccuracyJudgementCount_ = 0;
    currentComboPortion_ = 0.0;
    currentBonusPortion_ = 0.0;
}

void ScoreProcessor::apply(const JudgementResult& r, ScoreState& s) {
    if (s.failed) return; // ApplyNewJudgementsWhenFailed is false by default

    switch (r.type) {
    case HitResult::Great: ++s.great; break;
    case HitResult::Ok: ++s.ok; break;
    case HitResult::Meh: ++s.meh; break;
    case HitResult::Miss: ++s.miss; break;
    case HitResult::LargeTickHit: ++s.largeTickHit; break;
    case HitResult::LargeTickMiss: ++s.largeTickMiss; break;
    case HitResult::SliderTailHit: ++s.sliderTailHit; break;
    case HitResult::SmallBonus: ++s.smallBonus; break;
    case HitResult::LargeBonus: ++s.largeBonus; break;
    case HitResult::IgnoreMiss:
        if (r.kind == JudgedKind::SliderTail) ++s.sliderTailMiss;
        break;
    default: break;
    }

    if (increasesCombo(r.type)) ++s.combo;
    else if (breaksCombo(r.type)) s.combo = 0;
    s.maxCombo = std::max(s.maxCombo, s.combo);

    HitResult maxResult = r.maxResult();
    if (affectsAccuracy(maxResult)) {
        currentMaximumBaseScore_ += baseScoreFor(maxResult);
        ++currentAccuracyJudgementCount_;
    }
    if (affectsAccuracy(r.type)) currentBaseScore_ += baseScoreFor(r.type);

    if (isBonus(r.type)) currentBonusPortion_ += baseScoreFor(r.type);
    else if (isScorable(r.type)) currentComboPortion_ += baseScoreFor(maxResult) * std::pow(s.combo, 0.5);

    updateScore(s);
}

void ScoreProcessor::updateScore(ScoreState& s) const {
    s.accuracy = currentMaximumBaseScore_ > 0 ? currentBaseScore_ / currentMaximumBaseScore_ : 1.0;
    double comboProgress = maximumComboPortion_ > 0 ? currentComboPortion_ / maximumComboPortion_ : 1.0;
    double accuracyProgress = maximumAccuracyJudgementCount_ > 0
                                  ? static_cast<double>(currentAccuracyJudgementCount_) / maximumAccuracyJudgementCount_
                                  : 1.0;
    double total = 500000.0 * s.accuracy * comboProgress + 500000.0 * std::pow(s.accuracy, 5) * accuracyProgress +
                   currentBonusPortion_;
    // ScoreProcessor.updateScore: the multiplier applies to the rounded total.
    s.scoreWithoutMods = static_cast<int64_t>(std::llround(total));
    s.score = static_cast<int64_t>(std::llround(static_cast<double>(s.scoreWithoutMods) * scoreMultiplier_));
}

// ---- HealthProcessor --------------------------------------------------------

double HealthProcessor::baseHealthIncrease(const JudgementResult& r) const {
    switch (r.type) {
    case HitResult::LargeTickMiss: return difficultyRange(hp_, -0.02, -0.075, -0.14);
    case HitResult::Miss: return difficultyRange(hp_, -0.03, -0.125, -0.2);
    case HitResult::SliderTailHit:
    case HitResult::LargeTickHit:
        switch (r.kind) {
        case JudgedKind::SliderTick: return 0.015;
        case JudgedKind::SliderHead:
        case JudgedKind::SliderTail:
        case JudgedKind::SliderRepeat: return 0.02;
        default: break;
        }
        break;
    case HitResult::Meh: return 0.002;
    case HitResult::Ok: return 0.011;
    case HitResult::Great: return 0.03;
    case HitResult::SmallBonus: return 0.0085;
    case HitResult::LargeBonus: return 0.01;
    default: break;
    }
    // Judgement.HealthIncreaseFor fallback (DEFAULT_MAX_HEALTH_INCREASE = 0.05).
    switch (r.type) {
    case HitResult::SliderTailHit:
    case HitResult::LargeTickHit: return 0.05;
    default: return 0.0;
    }
}

double HealthProcessor::healthIncreaseFor(const JudgementResult& r, bool simulating) {
    if (simulating) return baseHealthIncrease(r);
    if (r.newCombo) comboResult_ = 2;
    auto setComboResult = [this](int v) { comboResult_ = std::min(comboResult_, v); };
    switch (r.type) {
    case HitResult::LargeTickMiss:
    case HitResult::Ok: setComboResult(1); break;
    case HitResult::Meh:
    case HitResult::Miss: setComboResult(0); break;
    default: break;
    }
    if (r.kind == JudgedKind::SliderTail && !isHit(r.type)) setComboResult(1);
    if (r.lastInCombo && isHit(r.type)) {
        if (comboResult_ == 2) return baseHealthIncrease(r) + 0.07;
        if (comboResult_ == 1) return baseHealthIncrease(r) + 0.05;
        return baseHealthIncrease(r) + 0.03;
    }
    return baseHealthIncrease(r);
}

void HealthProcessor::reset(const Beatmap& map, const std::vector<JudgementResult>& perfect) {
    hp_ = map.hpDrainRate;
    comboResult_ = 2;
    drainRate_ = 0.0;
    noDrain_.clear();
    if (map.objects.empty()) return;

    drainStartTime_ = map.objects.front().time;
    gameplayEndTime_ = map.objects.back().endTime;

    // No drain from the last object before a break until the first object after it.
    for (const auto& b : map.breaks) {
        double start = -1e18, end = 1e18;
        for (const auto& o : map.objects) {
            if (o.endTime <= b.start) start = o.endTime;
        }
        for (const auto& o : map.objects) {
            if (o.time >= b.end) {
                end = o.time;
                break;
            }
        }
        noDrain_.push_back({start, end});
    }

    double targetMinimumHealth = std::clamp(difficultyRange(hp_, 0.99, 0.9, 0.4), 0.0, 1.0);

    struct Increase {
        double time, amount;
    };
    std::vector<Increase> increases;
    for (const auto& r : perfect) {
        if (isBonus(r.type)) continue;
        increases.push_back({r.time, healthIncreaseFor(r, true)});
    }
    if (increases.size() <= 1) return;

    // DrainingHealthProcessor.ComputeDrainRate: binary search for a drain rate
    // that leaves a perfect play with `targetMinimumHealth` at its lowest point.
    int adjustment = 1;
    double result = 1.0;
    while (adjustment > 0) {
        double currentHealth = 1.0;
        double lowestHealth = 1.0;
        size_t currentBreak = 0;
        for (size_t i = 0; i < increases.size(); ++i) {
            double currentTime = increases[i].time;
            double lastTime = i > 0 ? increases[i - 1].time : drainStartTime_;
            while (currentBreak < map.breaks.size() && map.breaks[currentBreak].end <= currentTime) {
                lastTime = currentTime;
                ++currentBreak;
            }
            currentHealth -= (currentTime - lastTime) * result;
            lowestHealth = std::min(lowestHealth, currentHealth);
            currentHealth = std::min(1.0, currentHealth + increases[i].amount);
            if (lowestHealth < 0) break;
        }
        if (std::fabs(lowestHealth - targetMinimumHealth) <= 0.01) break;
        adjustment *= 2;
        result += 1.0 / adjustment * (lowestHealth - targetMinimumHealth > 0 ? 1 : (lowestHealth - targetMinimumHealth < 0 ? -1 : 0));
    }
    drainRate_ = result;
}

void HealthProcessor::apply(const JudgementResult& r, ScoreState& s) {
    if (s.failed) return;
    s.health = std::clamp(s.health + healthIncreaseFor(r, false), 0.0, 1.0);
    // DrainingHealthProcessor.CheckDefaultFailCondition: bonus and IgnoreHit never fail.
    if (isBonus(r.maxResult()) || r.type == HitResult::IgnoreHit) return;
    if (0.0 > s.health - 1e-7) s.failed = true;
}

bool HealthProcessor::inNoDrainPeriod(double time) const {
    for (const auto& p : noDrain_) {
        if (time >= p.start && time <= p.end) return true;
    }
    return false;
}

void HealthProcessor::drain(double fromTime, double toTime, ScoreState& s) const {
    if (s.failed || toTime <= fromTime || inNoDrainPeriod(toTime)) return;
    double last = std::clamp(fromTime, drainStartTime_, gameplayEndTime_);
    double current = std::clamp(toTime, drainStartTime_, gameplayEndTime_);
    s.health = std::clamp(s.health - drainRate_ * (current - last), 0.0, 1.0);
}

} // namespace core
