#include "mods.hpp"

#include <algorithm>
#include <cmath>

#include "difficulty.hpp"

namespace core {

const char* modAcronym(Mod m) {
    switch (m) {
    case Mod::Easy: return "EZ";
    case Mod::NoFail: return "NF";
    case Mod::HalfTime: return "HT";
    case Mod::HardRock: return "HR";
    case Mod::SuddenDeath: return "SD";
    case Mod::Perfect: return "PF";
    case Mod::DoubleTime: return "DT";
    case Mod::Nightcore: return "NC";
    case Mod::Hidden: return "HD";
    case Mod::Relax: return "RX";
    case Mod::Autoplay: return "AT";
    default: return "";
    }
}

const char* modName(Mod m) {
    switch (m) {
    case Mod::Easy: return "Easy";
    case Mod::NoFail: return "No Fail";
    case Mod::HalfTime: return "Half Time";
    case Mod::HardRock: return "Hard Rock";
    case Mod::SuddenDeath: return "Sudden Death";
    case Mod::Perfect: return "Perfect";
    case Mod::DoubleTime: return "Double Time";
    case Mod::Nightcore: return "Nightcore";
    case Mod::Hidden: return "Hidden";
    case Mod::Relax: return "Relax";
    case Mod::Autoplay: return "Autoplay";
    default: return "";
    }
}

namespace {

bool isRate(Mod m) { return m == Mod::DoubleTime || m == Mod::Nightcore || m == Mod::HalfTime; }
bool isFailCondition(Mod m) { return m == Mod::SuddenDeath || m == Mod::Perfect; }

bool incompatibleOneWay(Mod a, Mod b) {
    if (a == Mod::Easy && b == Mod::HardRock) return true;             // ModEasy
    if (a == Mod::NoFail && isFailCondition(b)) return true;           // ModNoFail / ModFailCondition
    if (a == Mod::SuddenDeath && b == Mod::Perfect) return true;       // ModSuddenDeath / ModPerfect
    if (isRate(a) && isRate(b)) return true;                           // ModRateAdjust
    if (a == Mod::Relax && b == Mod::Autoplay) return true;            // ModRelax / ModAutoplay
    return false;
}

} // namespace

bool areCompatible(Mod a, Mod b) {
    if (a == b) return true;
    return !incompatibleOneWay(a, b) && !incompatibleOneWay(b, a);
}

void ModSet::set(Mod m, bool on) {
    uint32_t bit = 1u << static_cast<int>(m);
    if (!on) {
        bits_ &= ~bit;
        return;
    }
    for (int i = 0; i < static_cast<int>(Mod::Count); ++i) {
        Mod other = static_cast<Mod>(i);
        if (other != m && has(other) && !areCompatible(m, other)) bits_ &= ~(1u << i);
    }
    bits_ |= bit;
}

ModSet ModSet::fromBits(uint32_t bits) {
    ModSet s;
    for (int i = 0; i < static_cast<int>(Mod::Count); ++i)
        if ((bits >> i) & 1u) s.set(static_cast<Mod>(i), true);
    return s;
}

double ModSet::rate() const {
    if (has(Mod::DoubleTime) || has(Mod::Nightcore)) return 1.5;
    if (has(Mod::HalfTime)) return 0.75;
    return 1.0;
}

namespace {

// OsuScoreMultiplierCalculatorV2 helpers, at the default mod settings.
double halfTimeMultiplier(double speedChange) { return static_cast<int>(speedChange * 20) / 20.0 * 1.4 - 0.5; }

double doubleTimeMultiplier(double speedChange) {
    double value = static_cast<int>(speedChange * 10) / 10.0;
    double penalty = value != 1.5 && value != 1.0 ? 0.01 : 0.0;
    return (value - 1) * 0.46 + 1 - penalty;
}

} // namespace

double ModSet::scoreMultiplier() const {
    double m = 1.0;
    if (has(Mod::Easy)) m *= 0.8; // easyMultiplier with the default two extra lives
    if (has(Mod::NoFail)) m *= 0.5;
    if (has(Mod::HalfTime)) m *= halfTimeMultiplier(0.75);
    if (has(Mod::HardRock)) m *= 1.09;
    if (has(Mod::DoubleTime) || has(Mod::Nightcore)) m *= doubleTimeMultiplier(1.5);
    if (has(Mod::Hidden)) m *= 1.04;
    if (has(Mod::Relax)) m *= 0.1;
    return m;
}

std::string ModSet::acronyms() const {
    std::string out;
    for (int i = 0; i < static_cast<int>(Mod::Count); ++i) {
        Mod m = static_cast<Mod>(i);
        if (!has(m)) continue;
        if (!out.empty()) out += ' ';
        out += modAcronym(m);
    }
    return out;
}

DifficultySettings adjustedDifficulty(const Beatmap& map, const ModSet& mods) {
    // Lazer fills in AR from OD while decoding, before mods see it.
    DifficultySettings d{map.circleSize, static_cast<float>(map.ar()), map.overallDifficulty, map.hpDrainRate};
    if (mods.has(Mod::Easy)) {
        const float ratio = 0.5f;
        d.cs *= ratio;
        d.ar *= ratio;
        d.hp *= ratio;
        d.od *= ratio;
    }
    if (mods.has(Mod::HardRock)) {
        const float ratio = 1.4f;
        d.hp = std::min(d.hp * ratio, 10.0f);
        d.od = std::min(d.od * ratio, 10.0f);
        d.cs = std::min(d.cs * 1.3f, 10.0f);
        d.ar = std::min(d.ar * ratio, 10.0f);
    }
    return d;
}

DifficultySettings rateAdjustedForDisplay(const DifficultySettings& d, double rate) {
    if (rate == 1.0) return d;
    DifficultySettings out = d;
    double preempt = difficultyRange(d.ar, 1800, 1200, 450) / rate;
    out.ar = static_cast<float>(preempt > 1200 ? (1800 - preempt) / 120 : (1200 - preempt) / 150 + 5);
    double great = difficultyRange(d.od, 80, 50, 20) / rate;
    out.od = static_cast<float>((80 - great) / 6);
    return out;
}

void applyMods(Beatmap& map, const ModSet& mods) {
    DifficultySettings d = adjustedDifficulty(map, mods);
    map.circleSize = d.cs;
    map.approachRate = d.ar;
    map.overallDifficulty = d.od;
    map.hpDrainRate = d.hp;

    if (mods.has(Mod::HardRock)) {

        // OsuHitObjectGenerationUtils.ReflectVerticallyAlongPlayfield.
        for (auto& o : map.objects) {
            o.rawPos.y = kPlayfieldHeight - o.rawPos.y;
            for (auto& p : o.controlPoints) p.y = kPlayfieldHeight - p.y;
        }
    }
    if (mods.has(Mod::Easy) || mods.has(Mod::HardRock)) postProcessBeatmap(map);
}

bool modFailCondition(const ModSet& mods, const JudgementResult& r) {
    if (mods.has(Mod::SuddenDeath) && affectsCombo(r.type) && !isHit(r.type)) return true;
    if (mods.has(Mod::Perfect)) {
        auto relevant = [](HitResult h) { return affectsAccuracy(h) || affectsCombo(h); };
        HitResult maxR = maxResultFor(r.kind);
        HitResult minR = minResultFor(r.kind);
        if ((relevant(minR) || relevant(maxR) || relevant(r.type)) && r.type != maxR) return true;
    }
    return false;
}

HiddenFade hiddenFadeFor(const HitObject& o, double preempt, bool sliderBody) {
    HiddenFade f;
    double normalFadeIn = 400.0 * std::min(1.0, preempt / 450.0);
    // Sliders keep their normal fade-in; circles (and slider heads) use 0.4 x preempt.
    f.fadeInDuration = sliderBody ? normalFadeIn : preempt * kHiddenFadeInMultiplier;
    f.fadeOutStart = o.time - preempt + f.fadeInDuration;
    if (sliderBody) f.fadeOutDuration = std::max(1.0, o.endTime - f.fadeOutStart);
    else f.fadeOutDuration = preempt * kHiddenFadeOutMultiplier;
    return f;
}

float hiddenAlpha(const HiddenFade& f, double appearTime, double time) {
    double in = f.fadeInDuration > 0 ? (time - appearTime) / f.fadeInDuration : 1.0;
    double out = 1.0 - (time - f.fadeOutStart) / f.fadeOutDuration;
    double a = std::min(std::clamp(in, 0.0, 1.0), std::clamp(out, 0.0, 1.0));
    return static_cast<float>(a);
}

} // namespace core
