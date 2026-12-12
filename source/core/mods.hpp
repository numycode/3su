#pragma once

// Gameplay mods for the standard ruleset.
//
// Ported from osu!lazer (ppy/osu, MIT licence, commit 5d35787b):
//   osu.Game/Rulesets/Mods/ModEasy.cs, ModEasyWithExtraLives.cs   (EZ difficulty, extra lives)
//   osu.Game.Rulesets.Osu/Mods/OsuModEasy.cs                      (EZ also halves OD)
//   osu.Game/Rulesets/Mods/ModHardRock.cs                         (HR drain)
//   osu.Game.Rulesets.Osu/Mods/OsuModHardRock.cs                  (HR CS/OD/AR, vertical flip)
//   osu.Game.Rulesets.Osu/Mods/OsuModHidden.cs                    (HD fade-in and fade-out times)
//   osu.Game/Rulesets/Mods/ModDoubleTime.cs, ModHalfTime.cs, ModNightcore.cs (rates)
//   osu.Game/Rulesets/Mods/ModSuddenDeath.cs, ModPerfect.cs       (fail conditions)
//   osu.Game/Rulesets/Mods/ModNoFail.cs                           (fail override)
//   osu.Game.Rulesets.Osu/Mods/OsuModRelax.cs                     (automatic clicks)
//   osu.Game.Rulesets.Osu/Scoring/OsuScoreMultiplierCalculatorV2.cs (score multipliers)
//   each mod's IncompatibleMods                                    (which mods exclude each other)
// See THIRD_PARTY_NOTICES.md.

#include <cstdint>
#include <string>

#include "beatmap.hpp"
#include "score.hpp"

namespace core {

enum class Mod : uint8_t {
    Easy,
    NoFail,
    HalfTime,
    HardRock,
    SuddenDeath,
    Perfect,
    DoubleTime,
    Nightcore,
    Hidden,
    Relax,
    Autoplay,
    Count,
};

const char* modAcronym(Mod m);
const char* modName(Mod m);

class ModSet {
public:
    bool has(Mod m) const { return (bits_ >> static_cast<int>(m)) & 1u; }
    // Turning a mod on drops the mods it is incompatible with (lazer's mod select does the same).
    void set(Mod m, bool on);
    void toggle(Mod m) { set(m, !has(m)); }
    bool empty() const { return bits_ == 0; }
    uint32_t bits() const { return bits_; }
    static ModSet fromBits(uint32_t bits);

    // Playback rate: DT/NC 1.5, HT 0.75, otherwise 1.
    double rate() const;
    // Nightcore keeps the pitch shift; DT and HT keep the pitch (time stretching).
    bool pitchFollowsRate() const { return has(Mod::Nightcore); }
    double tempo() const { return pitchFollowsRate() ? 1.0 : rate(); }     // AudioStream::setTempo
    double pitchRate() const { return pitchFollowsRate() ? rate() : 1.0; } // AudioStream::setRate

    double scoreMultiplier() const;
    bool canFail() const { return !has(Mod::NoFail); }
    int extraLives() const { return has(Mod::Easy) ? 2 : 0; }
    // PF restarts on fail by default in lazer; SD does not.
    bool restartOnFail() const { return has(Mod::Perfect); }

    // "HD HR DT", or "" for no mods.
    std::string acronyms() const;

private:
    uint32_t bits_ = 0;
};

bool areCompatible(Mod a, Mod b);

// Difficulty settings after EZ/HR (ModEasy/ModHardRock.ApplyToDifficulty).
struct DifficultySettings {
    float cs = 5.0f, ar = 5.0f, od = 5.0f, hp = 5.0f;
};
DifficultySettings adjustedDifficulty(const Beatmap& map, const ModSet& mods);
// AR and OD as they feel at the mod's playback rate (for display, like lazer's
// song select): preempt and the Great window shrink by the rate.
DifficultySettings rateAdjustedForDisplay(const DifficultySettings& d, double rate);

// Apply difficulty changes (EZ/HR) and the HR flip, then rebuild derived data.
// Call once on a freshly parsed beatmap.
void applyMods(Beatmap& map, const ModSet& mods);

// SD: any combo-affecting miss. PF: anything below the best result for a
// judgement that affects accuracy or combo.
bool modFailCondition(const ModSet& mods, const JudgementResult& r);

// Hidden visibility (OsuModHidden): circles fade in over 0.4 x preempt and
// fade out over 0.3 x preempt, starting once the fade-in ends; slider bodies
// fade out from then until the slider ends.
struct HiddenFade {
    double fadeInDuration = 0.0;
    double fadeOutStart = 0.0;
    double fadeOutDuration = 0.0;
};
constexpr double kHiddenFadeInMultiplier = 0.4;
constexpr double kHiddenFadeOutMultiplier = 0.3;
HiddenFade hiddenFadeFor(const HitObject& o, double preempt, bool sliderBody);

// Opacity under Hidden at `time` (1 = fully visible).
float hiddenAlpha(const HiddenFade& f, double appearTime, double time);

// Relax: clicks happen automatically from this much before an object.
constexpr double kRelaxLeniency = 12.0;

} // namespace core
