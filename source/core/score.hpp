#pragma once

// Score, accuracy, combo and health tracking.

#include <cstdint>

namespace core {

enum class Judgement : uint8_t { None, Miss, Meh, Ok, Great };

inline int judgementValue(Judgement j) {
    switch (j) {
    case Judgement::Great: return 300;
    case Judgement::Ok: return 100;
    case Judgement::Meh: return 50;
    default: return 0;
    }
}

const char* judgementName(Judgement j);

enum class Rank : uint8_t { D, C, B, A, S, SS };
const char* rankName(Rank r);

struct ScoreState {
    int great = 0, ok = 0, meh = 0, miss = 0;
    int sliderTicksHit = 0, sliderTicksMissed = 0;
    int combo = 0;
    int maxCombo = 0;
    double health = 1.0;
    bool failed = false;
    int64_t score = 0;

    int judged() const { return great + ok + meh + miss; }
    double accuracy() const; // 0..1; 1 when nothing judged yet
    Rank rank() const;
};

// Standardised scoring, out of 1,000,000: half from combo, half from
// accuracy. Combo progress weights each combo increment by sqrt(combo).
class ScoreProcessor {
public:
    void reset(int totalJudgements, int maxComboPossible, float hpDrainRate);

    // A main judgement (circle, finished slider, spinner). Sliders pass
    // affectsCombo=false because their combo comes from their parts.
    void applyJudgement(Judgement j, bool affectsCombo = true);
    // A combo-only part of a slider (head, tick, repeat). hit=false breaks combo.
    void applySliderPart(bool hit, bool isTail);

    const ScoreState& state() const { return state_; }
    void setNoFail(bool v) { noFail_ = v; }

private:
    void addCombo(double weight);
    void breakCombo();
    void changeHealth(double delta);
    void recompute();

    ScoreState state_;
    int totalJudgements_ = 1;
    double maxComboSum_ = 1.0;
    double comboSum_ = 0.0;
    float hp_ = 5.0f;
    bool noFail_ = false;
};

} // namespace core
