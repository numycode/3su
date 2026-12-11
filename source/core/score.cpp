#include "score.hpp"

#include <algorithm>
#include <cmath>

namespace core {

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
    default: return "D";
    }
}

double ScoreState::accuracy() const {
    int n = judged();
    if (n == 0) return 1.0;
    return (300.0 * great + 100.0 * ok + 50.0 * meh) / (300.0 * n);
}

Rank ScoreState::rank() const {
    double acc = accuracy();
    if (acc >= 1.0) return Rank::SS;
    if (acc >= 0.95 && miss == 0) return Rank::S;
    if (acc >= 0.90) return Rank::A;
    if (acc >= 0.80) return Rank::B;
    if (acc >= 0.70) return Rank::C;
    return Rank::D;
}

void ScoreProcessor::reset(int totalJudgements, int maxComboPossible, float hpDrainRate) {
    state_ = ScoreState{};
    totalJudgements_ = std::max(1, totalJudgements);
    hp_ = hpDrainRate;
    comboSum_ = 0.0;
    maxComboSum_ = 0.0;
    for (int c = 1; c <= maxComboPossible; ++c) maxComboSum_ += std::sqrt(static_cast<double>(c));
    if (maxComboSum_ <= 0.0) maxComboSum_ = 1.0;
}

void ScoreProcessor::addCombo(double weight) {
    ++state_.combo;
    state_.maxCombo = std::max(state_.maxCombo, state_.combo);
    comboSum_ += weight * std::sqrt(static_cast<double>(state_.combo));
}

void ScoreProcessor::breakCombo() { state_.combo = 0; }

void ScoreProcessor::changeHealth(double delta) {
    state_.health = std::clamp(state_.health + delta, 0.0, 1.0);
    if (state_.health <= 0.0 && !noFail_) state_.failed = true;
}

void ScoreProcessor::applyJudgement(Judgement j, bool affectsCombo) {
    if (affectsCombo) {
        switch (j) {
        case Judgement::Great: addCombo(1.0); break;
        case Judgement::Ok: addCombo(1.0 / 3.0); break;
        case Judgement::Meh: addCombo(1.0 / 6.0); break;
        case Judgement::Miss: breakCombo(); break;
        default: break;
        }
    }
    // Drain scales from gentle (HP 0) to harsh (HP 10).
    const double harsh = hp_ / 10.0;
    switch (j) {
    case Judgement::Great: ++state_.great; changeHealth(0.04 * (1.0 - 0.5 * harsh)); break;
    case Judgement::Ok: ++state_.ok; changeHealth(0.015 * (1.0 - 0.5 * harsh)); break;
    case Judgement::Meh: ++state_.meh; changeHealth(-0.01 * harsh); break;
    case Judgement::Miss: ++state_.miss; changeHealth(-(0.05 + 0.1 * harsh)); break;
    default: break;
    }
    recompute();
}

void ScoreProcessor::applySliderPart(bool hit, bool isTail) {
    if (hit) {
        ++state_.sliderTicksHit;
        addCombo(1.0);
        changeHealth(0.01);
    } else {
        ++state_.sliderTicksMissed;
        // Missing a slider tail drops the part but keeps combo (classic behaviour).
        if (!isTail) {
            breakCombo();
            changeHealth(-0.02 * (1.0 + hp_ / 10.0));
        }
    }
    recompute();
}

void ScoreProcessor::recompute() {
    double comboPortion = std::min(1.0, comboSum_ / maxComboSum_);
    double progress = std::min(1.0, static_cast<double>(state_.judged()) / totalJudgements_);
    double accPortion = std::pow(state_.accuracy(), 5.0) * progress;
    state_.score = static_cast<int64_t>(std::llround(500000.0 * comboPortion + 500000.0 * accPortion));
}

} // namespace core
