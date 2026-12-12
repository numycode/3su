#include "beatmap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "curve.hpp"
#include "difficulty.hpp"
#include "easing.hpp"

namespace core {
namespace {

enum class Section { None, General, Editor, Metadata, Difficulty, Events, TimingPoints, Colours, HitObjects, Other };

std::string_view trim(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

void split(std::string_view s, char sep, std::vector<std::string_view>& out) {
    out.clear();
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == sep) {
            out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
}

double toDouble(std::string_view s, double fallback = 0.0) {
    s = trim(s);
    if (s.empty()) return fallback;
    char buf[64];
    size_t n = std::min(s.size(), sizeof(buf) - 1);
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
    char* end = nullptr;
    double v = std::strtod(buf, &end);
    return end == buf || !std::isfinite(v) ? fallback : v; // "nan" and "inf" parse too
}

int toInt(std::string_view s, int fallback = 0) {
    double v = toDouble(s, static_cast<double>(fallback));
    if (!std::isfinite(v)) return fallback;
    return static_cast<int>(std::clamp(v, -2147483648.0, 2147483647.0));
}

// Lazer's (int) cast of a time, kept within +-1e9 so differences cannot overflow.
int timeInt(double t) { return static_cast<int>(std::clamp(t, -1e9, 1e9)); }

Section sectionFromName(std::string_view name) {
    if (name == "General") return Section::General;
    if (name == "Editor") return Section::Editor;
    if (name == "Metadata") return Section::Metadata;
    if (name == "Difficulty") return Section::Difficulty;
    if (name == "Events") return Section::Events;
    if (name == "TimingPoints") return Section::TimingPoints;
    if (name == "Colours") return Section::Colours;
    if (name == "HitObjects") return Section::HitObjects;
    return Section::Other;
}

bool splitKeyValue(std::string_view line, std::string_view& key, std::string_view& value) {
    size_t c = line.find(':');
    if (c == std::string_view::npos) return false;
    key = trim(line.substr(0, c));
    value = trim(line.substr(c + 1));
    return true;
}

std::string unquote(std::string_view s) {
    s = trim(s);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return std::string(s);
}

void parseGeneral(Beatmap& m, std::string_view key, std::string_view value) {
    if (key == "AudioFilename") m.audioFilename = std::string(value);
    else if (key == "AudioLeadIn") m.audioLeadIn = toInt(value);
    else if (key == "PreviewTime") m.previewTime = toInt(value, -1);
    else if (key == "Mode") m.mode = toInt(value);
    else if (key == "StackLeniency") m.stackLeniency = static_cast<float>(toDouble(value, 0.7));
    else if (key == "SampleSet") m.defaultSampleSet = value == "Soft" ? 2 : (value == "Drum" ? 3 : 1);
    else if (key == "SampleVolume") m.defaultSampleVolume = toInt(value, 100);
}

void parseMetadata(Beatmap& m, std::string_view key, std::string_view value) {
    std::string v(value);
    if (key == "Title") m.title = v;
    else if (key == "TitleUnicode") m.titleUnicode = v;
    else if (key == "Artist") m.artist = v;
    else if (key == "ArtistUnicode") m.artistUnicode = v;
    else if (key == "Creator") m.creator = v;
    else if (key == "Version") m.version = v;
    else if (key == "Source") m.source = v;
    else if (key == "Tags") m.tags = v;
    else if (key == "BeatmapID") m.beatmapId = toInt(value);
    else if (key == "BeatmapSetID") m.beatmapSetId = toInt(value, -1);
}

void parseDifficulty(Beatmap& m, std::string_view key, std::string_view value) {
    if (key == "HPDrainRate") m.hpDrainRate = static_cast<float>(toDouble(value, 5));
    else if (key == "CircleSize") m.circleSize = static_cast<float>(toDouble(value, 5));
    else if (key == "OverallDifficulty") m.overallDifficulty = static_cast<float>(toDouble(value, 5));
    else if (key == "ApproachRate") m.approachRate = static_cast<float>(toDouble(value, -1));
    else if (key == "SliderMultiplier") m.sliderMultiplier = toDouble(value, 1.4);
    else if (key == "SliderTickRate") m.sliderTickRate = toDouble(value, 1);
}

void parseEvent(Beatmap& m, std::string_view line, std::vector<std::string_view>& parts) {
    split(line, ',', parts);
    if (parts.size() < 3) return;
    std::string_view kind = trim(parts[0]);
    if ((kind == "0" || kind == "Background") && m.backgroundFile.empty()) m.backgroundFile = unquote(parts[2]);
    if (kind == "2" || kind == "Break") {
        BreakPeriod b{toDouble(parts[1]), toDouble(parts[2])};
        if (b.end > b.start) m.breaks.push_back(b);
    }
}

void parseTimingPoint(Beatmap& m, std::string_view line, std::vector<std::string_view>& parts) {
    split(line, ',', parts);
    if (parts.size() < 2) return;
    TimingPoint tp;
    tp.time = toDouble(parts[0]);
    tp.beatLength = toDouble(parts[1], 500.0);
    if (parts.size() > 2) tp.meter = toInt(parts[2], 4);
    tp.sampleSet = parts.size() > 3 ? toInt(parts[3]) : m.defaultSampleSet;
    if (parts.size() > 4) tp.sampleIndex = toInt(parts[4]);
    tp.volume = parts.size() > 5 ? toInt(parts[5], 100) : m.defaultSampleVolume;
    if (parts.size() > 6) tp.uninherited = toInt(parts[6], 1) != 0;
    else tp.uninherited = tp.beatLength > 0.0;
    if (parts.size() > 7) tp.kiai = (toInt(parts[7]) & 1) != 0;
    if (!std::isfinite(tp.beatLength)) return;
    if (tp.uninherited && tp.beatLength <= 0.0) return; // broken point
    m.timingPoints.push_back(tp);
}

void parseColour(Beatmap& m, std::string_view key, std::string_view value, std::vector<std::string_view>& parts) {
    if (key.substr(0, 5) != "Combo") return;
    split(value, ',', parts);
    if (parts.size() < 3) return;
    Color c;
    c.r = static_cast<uint8_t>(std::clamp(toInt(parts[0]), 0, 255));
    c.g = static_cast<uint8_t>(std::clamp(toInt(parts[1]), 0, 255));
    c.b = static_cast<uint8_t>(std::clamp(toInt(parts[2]), 0, 255));
    m.comboColors.push_back(c);
}

// False when the map must be refused (ConvertHitObjectParser: repeat count over 9000).
bool parseHitObject(Beatmap& m, std::string_view line, std::vector<std::string_view>& parts,
                    std::vector<std::string_view>& sub, bool countOnly) {
    split(line, ',', parts);
    if (parts.size() < 4) return true;
    int type = toInt(parts[3]);
    double time = toDouble(parts[2]);
    if (!(type & 1) && (type & 2) && parts.size() > 6 && toInt(parts[6], 1) > 9000) return false;

    if (m.circleCount + m.sliderCount + m.spinnerCount == 0) m.firstTimeMs = time;
    m.lastTimeMs = std::max(m.lastTimeMs, time);

    if (type & 1) ++m.circleCount;
    else if (type & 2) ++m.sliderCount;
    else if (type & 8) ++m.spinnerCount;
    else return true; // mania holds or unknown
    if (countOnly) return true;

    HitObject o;
    o.rawPos = {static_cast<float>(toDouble(parts[0])), static_cast<float>(toDouble(parts[1]))};
    o.pos = o.rawPos;
    o.time = time;
    o.endTime = time;
    o.newCombo = (type & 4) != 0;
    o.comboSkip = (type >> 4) & 7;
    if (parts.size() > 4) o.hitSound = toInt(parts[4]);
    // hitSample: "normalSet:additionSet:index:volume:filename".
    auto parseSamples = [&](std::string_view field) {
        split(field, ':', sub);
        if (sub.size() > 0) o.samples.normalSet = toInt(sub[0]);
        if (sub.size() > 1) o.samples.additionSet = toInt(sub[1]);
        if (sub.size() > 2) o.samples.index = toInt(sub[2]);
        if (sub.size() > 3) o.samples.volume = toInt(sub[3]);
        if (sub.size() > 4) o.samples.filename = std::string(trim(sub[4]));
    };

    if (type & 1) {
        o.type = ObjectType::Circle;
        if (parts.size() > 5) parseSamples(parts[5]);
    } else if (type & 2) {
        o.type = ObjectType::Slider;
        if (parts.size() < 8) return true;
        split(parts[5], '|', sub);
        if (sub.empty()) return true;
        std::string_view ct = trim(sub[0]);
        if (ct == "B") o.curveType = CurveType::Bezier;
        else if (ct == "P") o.curveType = CurveType::PerfectCircle;
        else if (ct == "C") o.curveType = CurveType::Catmull;
        else o.curveType = CurveType::Linear;
        o.controlPoints.push_back(o.rawPos);
        for (size_t i = 1; i < sub.size(); ++i) {
            size_t c = sub[i].find(':');
            if (c == std::string_view::npos) continue;
            o.controlPoints.push_back({static_cast<float>(toDouble(sub[i].substr(0, c))),
                                       static_cast<float>(toDouble(sub[i].substr(c + 1)))});
        }
        o.slides = std::max(1, toInt(parts[6], 1));
        o.pixelLength = std::max(0.0, toDouble(parts[7]));
        // edgeSounds "2|0|8", edgeSets "1:2|0:0|...", then hitSample.
        o.edges.assign(static_cast<size_t>(o.slides) + 1, EdgeSound{o.hitSound, 0, 0});
        if (parts.size() > 8) {
            split(parts[8], '|', sub);
            for (size_t i = 0; i < sub.size() && i < o.edges.size(); ++i) o.edges[i].sounds = toInt(sub[i]);
        }
        if (parts.size() > 9) {
            split(parts[9], '|', sub);
            std::vector<std::string_view> sets(sub.begin(), sub.end());
            std::vector<std::string_view> pair;
            for (size_t i = 0; i < sets.size() && i < o.edges.size(); ++i) {
                split(sets[i], ':', pair);
                if (pair.size() > 0) o.edges[i].normalSet = toInt(pair[0]);
                if (pair.size() > 1) o.edges[i].additionSet = toInt(pair[1]);
            }
        }
        if (parts.size() > 10) parseSamples(parts[10]);
    } else {
        o.type = ObjectType::Spinner;
        o.rawPos = o.pos = {kPlayfieldWidth / 2.0f, kPlayfieldHeight / 2.0f};
        if (parts.size() > 5) o.endTime = std::max(time, toDouble(parts[5], time));
        if (parts.size() > 6) parseSamples(parts[6]);
        o.newCombo = true;
    }
    m.objects.push_back(std::move(o));
    return true;
}

// Slider.ApplyDefaultsToSelf + Slider.CreateNestedHitObjects + SliderEventGenerator.Generate.
void computeSlider(const Beatmap& m, HitObject& o) {
    double beatLength = m.beatLengthAt(o.time);
    double sv = m.sliderVelocityAt(o.time);
    // LegacyRulesetExtensions.GetPrecisionAdjustedBeatLength (osu!): SV as a clamped beat length multiplier.
    double bpmMultiplier = std::clamp(static_cast<float>(100.0 / sv), 10.0f, 1000.0f) / 100.0;
    o.velocity = 100.0 * m.sliderMultiplier / (beatLength * bpmMultiplier);
    double scoringDistance = o.velocity * beatLength;
    double tickDistanceMultiplier = m.formatVersion < 8 ? 1.0 / sv : 1.0;
    double tickDistance = scoringDistance / m.sliderTickRate * tickDistanceMultiplier;

    buildSliderPath(o.curveType, o.controlPoints, o.pixelLength, o.path, o.pathLength);
    if (o.pixelLength <= 0.0 && !o.pathLength.empty()) o.pixelLength = o.pathLength.back();
    double distance = o.pathLength.empty() ? 0.0 : o.pathLength.back();
    o.spanDuration = (distance > 0.0 && o.velocity > 0.0) ? distance / o.velocity : 1.0;
    o.endTime = o.time + o.spanDuration * o.slides;

    o.ticks.clear();
    o.repeatTimes.clear();
    o.nested.clear();

    const double maxLength = 100000.0;
    constexpr size_t kMaxSliderTicks = 8192;
    double length = std::min(maxLength, distance);
    if (!std::isfinite(tickDistance)) tickDistance = 0.0;
    tickDistance = std::clamp(tickDistance, 0.0, length);
    double minDistanceFromEnd = o.velocity * 10.0;

    for (int span = 0; span < o.slides; ++span) {
        double spanStartTime = o.time + span * o.spanDuration;
        bool reversed = span % 2 == 1;
        if (tickDistance != 0.0) {
            std::vector<SliderNested> ticks;
            for (double d = tickDistance; d <= length; d += tickDistance) {
                if (d >= length - minDistanceFromEnd) break;
                // shortcut: at most kMaxSliderTicks per slider (lazer has no cap); 3DS memory, raise if a real map needs more.
                if (o.ticks.size() + ticks.size() >= kMaxSliderTicks) break;
                double pathProgress = d / length;
                double timeProgress = reversed ? 1.0 - pathProgress : pathProgress;
                ticks.push_back({SliderNested::Kind::Tick, spanStartTime + timeProgress * o.spanDuration,
                                 static_cast<float>(pathProgress), span});
            }
            if (reversed) std::reverse(ticks.begin(), ticks.end());
            for (const auto& t : ticks) {
                o.nested.push_back(t);
                o.ticks.push_back({t.time, t.progress, t.span});
            }
        }
        if (span < o.slides - 1) {
            double t = spanStartTime + o.spanDuration;
            o.nested.push_back({SliderNested::Kind::Repeat, t, static_cast<float>((span + 1) % 2), span});
            o.repeatTimes.push_back(t);
        }
    }
    o.nested.push_back({SliderNested::Kind::Tail, o.endTime, static_cast<float>(o.slides % 2), o.slides - 1});
}

// OsuBeatmapProcessor.applyStacking (beatmap version >= 6).
void applyStacking(Beatmap& m, std::vector<HitObject>& objs, int startIndex, int endIndex, double preempt) {
    const float stackDistance = 3.0f;
    const float stackThreshold = static_cast<float>(static_cast<int>(preempt) * m.stackLeniency);
    auto endTimeOf = [](const HitObject& o) { return o.endTime; };
    auto rawEnd = [](const HitObject& o) { return o.type == ObjectType::Slider ? o.endPos() : o.rawPos; };
    const int count = static_cast<int>(objs.size());

    int extendedEndIndex = endIndex;
    if (endIndex < count - 1) {
        for (int i = endIndex; i >= startIndex; --i) {
            int stackBaseIndex = i;
            for (int n = stackBaseIndex + 1; n < count; ++n) {
                HitObject& stackBase = objs[stackBaseIndex];
                if (stackBase.type == ObjectType::Spinner) break;
                HitObject& objectN = objs[n];
                if (objectN.type == ObjectType::Spinner) continue;
                if (objectN.time - endTimeOf(stackBase) > stackThreshold) break;
                if (distance(stackBase.rawPos, objectN.rawPos) < stackDistance ||
                    (stackBase.type == ObjectType::Slider && distance(rawEnd(stackBase), objectN.rawPos) < stackDistance)) {
                    stackBaseIndex = n;
                    objectN.stackHeight = 0;
                }
            }
            if (stackBaseIndex > extendedEndIndex) {
                extendedEndIndex = stackBaseIndex;
                if (extendedEndIndex == count - 1) break;
            }
        }
    }

    int extendedStartIndex = startIndex;
    for (int i = extendedEndIndex; i > startIndex; --i) {
        int n = i;
        HitObject* objectI = &objs[i];
        if (objectI->stackHeight != 0 || objectI->type == ObjectType::Spinner) continue;

        if (objectI->type == ObjectType::Circle) {
            while (--n >= 0) {
                HitObject& objectN = objs[n];
                if (objectN.type == ObjectType::Spinner) continue;
                if (timeInt(objectI->time) - timeInt(endTimeOf(objectN)) > stackThreshold) break;
                if (n < extendedStartIndex) {
                    objectN.stackHeight = 0;
                    extendedStartIndex = n;
                }
                if (objectN.type == ObjectType::Slider && distance(rawEnd(objectN), objectI->rawPos) < stackDistance) {
                    int offset = objectI->stackHeight - objectN.stackHeight + 1;
                    for (int j = n + 1; j <= i; ++j) {
                        if (distance(rawEnd(objectN), objs[j].rawPos) < stackDistance) objs[j].stackHeight -= offset;
                    }
                    break;
                }
                if (distance(objectN.rawPos, objectI->rawPos) < stackDistance) {
                    objectN.stackHeight = objectI->stackHeight + 1;
                    objectI = &objectN;
                }
            }
        } else if (objectI->type == ObjectType::Slider) {
            while (--n >= startIndex) {
                HitObject& objectN = objs[n];
                if (objectN.type == ObjectType::Spinner) continue;
                if (objectI->time - objectN.time > stackThreshold) break;
                if (distance(rawEnd(objectN), objectI->rawPos) < stackDistance) {
                    objectN.stackHeight = objectI->stackHeight + 1;
                    objectI = &objectN;
                }
            }
        }
    }
}

// OsuBeatmapProcessor.applyStackingOld (beatmap version < 6).
void applyStackingOld(Beatmap& m, std::vector<HitObject>& objs, double preempt) {
    const float stackDistance = 3.0f;
    const float stackThreshold = static_cast<float>(static_cast<int>(preempt) * m.stackLeniency);
    for (size_t i = 0; i < objs.size(); ++i) {
        HitObject& curr = objs[i];
        if (curr.stackHeight != 0 && curr.type != ObjectType::Slider) continue;
        double startTime = curr.endTime;
        int sliderStack = 0;
        for (size_t j = i + 1; j < objs.size(); ++j) {
            if (objs[j].time - stackThreshold > startTime) break;
            Vec2 position2 = curr.type == ObjectType::Slider && !curr.path.empty() ? curr.path.back() : curr.rawPos;
            if (distance(objs[j].rawPos, curr.rawPos) < stackDistance) {
                curr.stackHeight++;
                startTime = objs[j].time;
            } else if (distance(objs[j].rawPos, position2) < stackDistance) {
                sliderStack++;
                objs[j].stackHeight -= sliderStack;
                startTime = objs[j].time;
            }
        }
    }
}

void applyStacking(Beatmap& m) {
    if (m.objects.empty()) return;
    DifficultyAttributes d = computeDifficulty(m);
    for (auto& o : m.objects) o.stackHeight = 0;
    if (m.formatVersion >= 6)
        applyStacking(m, m.objects, 0, static_cast<int>(m.objects.size()) - 1, d.preempt);
    else
        applyStackingOld(m, m.objects, d.preempt);

    // OsuHitObject.StackOffset: StackHeight * Scale * -6.4 (spinners never move).
    const float offsetPerStack = d.scale * -6.4f;
    for (auto& o : m.objects) {
        if (o.stackHeight == 0 || o.type == ObjectType::Spinner) continue;
        Vec2 offset{offsetPerStack * o.stackHeight, offsetPerStack * o.stackHeight};
        o.pos = o.rawPos + offset;
        for (auto& p : o.path) p += offset;
    }
}

// OsuHitObject.UpdateComboInformation.
void assignCombos(Beatmap& m) {
    HitObject* last = nullptr;
    int comboIndex = 0;       // ComboIndex
    int indexWithOffsets = 0; // ComboIndexWithOffsets
    int inCurrentCombo = 0;   // IndexInCurrentCombo
    for (auto& o : m.objects) {
        int index = last ? comboIndex : 0;
        int withOffsets = last ? indexWithOffsets : 0;
        int inCombo = last ? inCurrentCombo + 1 : 0;
        if (o.type != ObjectType::Spinner && (o.newCombo || !last || last->type == ObjectType::Spinner)) {
            inCombo = 0;
            index++;
            withOffsets += o.comboSkip + 1;
            if (last) last->lastInCombo = true;
        }
        comboIndex = index;
        indexWithOffsets = withOffsets;
        inCurrentCombo = inCombo;
        o.lastInCombo = false;
        o.comboIndex = std::max(0, withOffsets - 1);
        o.comboNumber = o.type == ObjectType::Spinner ? 0 : inCombo + 1;
        last = &o;
    }
}

void computeSpinners(Beatmap& m) {
    DifficultyAttributes d = computeDifficulty(m);
    for (auto& o : m.objects) {
        if (o.type != ObjectType::Spinner) continue;
        o.spinsRequired = spinsRequired(d, o.endTime - o.time);
        o.maximumBonusSpins = maximumBonusSpins(d, o.endTime - o.time);
    }
}

// BPM range and the most common BPM (BeatmapExtensions.GetMostCommonBeatLength
// in lazer: the beat length that lasts longest up to the last object).
void computeBpm(Beatmap& m) {
    std::vector<const TimingPoint*> points;
    for (const auto& tp : m.timingPoints)
        if (tp.uninherited && tp.beatLength > 0.0) points.push_back(&tp);
    if (points.empty()) return;
    double lastTime = m.lastTimeMs;
    double minBeat = 1e18, maxBeat = 0.0;
    std::vector<std::pair<double, double>> durations; // rounded beat length, total duration
    for (size_t i = 0; i < points.size(); ++i) {
        const TimingPoint& t = *points[i];
        double duration = 0.0;
        if (t.time <= lastTime) {
            double currentTime = i == 0 ? 0.0 : t.time;
            double nextTime = i == points.size() - 1 ? lastTime : points[i + 1]->time;
            duration = nextTime - currentTime;
            minBeat = std::min(minBeat, t.beatLength);
            maxBeat = std::max(maxBeat, t.beatLength);
        }
        double key = std::round(t.beatLength * 1000.0) / 1000.0;
        auto it = std::find_if(durations.begin(), durations.end(), [&](const auto& d) { return d.first == key; });
        if (it == durations.end()) durations.push_back({key, duration});
        else it->second += duration;
    }
    if (maxBeat == 0.0) minBeat = maxBeat = points.front()->beatLength;
    auto best = std::max_element(durations.begin(), durations.end(),
                                 [](const auto& a, const auto& b) { return a.second < b.second; });
    m.bpmMain = 60000.0 / best->first;
    m.bpmMin = 60000.0 / maxBeat;
    m.bpmMax = 60000.0 / minBeat;
}

} // namespace

Vec2 HitObject::endPos() const {
    if (type != ObjectType::Slider || path.empty()) return pos;
    return (slides % 2 == 0) ? path.front() : path.back();
}

double Beatmap::lastObjectEndTime() const {
    double t = 0.0;
    for (const auto& o : objects) t = std::max(t, o.endTime);
    return t;
}

const TimingPoint* Beatmap::uninheritedAt(double time) const {
    const TimingPoint* found = nullptr;
    for (const auto& tp : timingPoints) {
        if (!tp.uninherited) continue;
        if (tp.time <= time || !found) found = &tp;
        else break;
    }
    return found;
}

double Beatmap::beatLengthAt(double time) const {
    const TimingPoint* tp = uninheritedAt(time);
    return tp ? tp->beatLength : 500.0;
}

float Beatmap::kiaiFlash(double time) const {
    // KiaiFlash is a BeatSyncedContainer: EarlyActivationMilliseconds 80,
    // MinimumBeatLength 50; the latest beat's transforms win.
    constexpr double kEarly = 80, kFade = 80, kOpacity = 0.25;
    const double now = time + kEarly;
    const TimingPoint* tp = uninheritedAt(now);
    if (!tp || !(tp->beatLength > 0) || !std::isfinite(tp->beatLength)) return 0.0f;
    double beatLength = tp->beatLength;
    while (beatLength < 50) beatLength *= 2;
    double beat = tp->time + std::floor((now - tp->time) / beatLength) * beatLength;
    bool kiai = false; // the effect point at that beat
    for (const auto& p : timingPoints) {
        if (p.time > beat) break;
        kiai = p.kiai;
    }
    if (!kiai) return 0.0f;
    double elapsed = now - beat; // since the flash began, 80 ms before the beat
    if (elapsed < kEarly) return static_cast<float>(kOpacity * applyEasing(13, elapsed / kEarly)); // OutQuint
    double k = (elapsed - kEarly) / std::max(kFade, beatLength - kFade);
    return k >= 1.0 ? 0.0f : static_cast<float>(kOpacity * (1.0 - applyEasing(16, k))); // OutSine
}

double Beatmap::sliderVelocityAt(double time) const {
    double sv = 1.0;
    for (const auto& tp : timingPoints) {
        if (tp.time > time) break;
        if (tp.uninherited) sv = 1.0;
        else if (tp.beatLength < 0.0) sv = std::clamp(-100.0 / tp.beatLength, 0.1, 10.0);
    }
    return sv;
}

const std::vector<Color>& defaultComboColors() {
    // Original palette: warm pink, sky blue, mint, amber.
    static const std::vector<Color> colors = {
        {255, 102, 153}, {92, 184, 255}, {110, 230, 170}, {255, 196, 87}};
    return colors;
}

bool parseBeatmap(const std::string& text, Beatmap& m, std::string* error, const ParseOptions& options) {
    m = Beatmap{};
    std::string_view all(text);
    // Skip a UTF-8 BOM.
    if (all.size() >= 3 && static_cast<unsigned char>(all[0]) == 0xEF &&
        static_cast<unsigned char>(all[1]) == 0xBB && static_cast<unsigned char>(all[2]) == 0xBF)
        all.remove_prefix(3);

    Section section = Section::None;
    std::vector<std::string_view> parts, sub;
    bool sawHeader = false;

    size_t pos = 0;
    while (pos <= all.size()) {
        size_t nl = all.find('\n', pos);
        if (nl == std::string_view::npos) nl = all.size();
        std::string_view line = trim(all.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty() || line.substr(0, 2) == "//") {
            if (nl >= all.size()) break;
            continue;
        }

        if (!sawHeader) {
            constexpr std::string_view header = "osu file format v";
            if (line.substr(0, header.size()) == header) {
                m.formatVersion = toInt(line.substr(header.size()), 14);
                sawHeader = true;
                continue;
            }
        }

        if (line.front() == '[' && line.back() == ']') {
            section = sectionFromName(line.substr(1, line.size() - 2));
            continue;
        }

        std::string_view key, value;
        switch (section) {
        case Section::General:
            if (splitKeyValue(line, key, value)) parseGeneral(m, key, value);
            break;
        case Section::Metadata:
            if (splitKeyValue(line, key, value)) parseMetadata(m, key, value);
            break;
        case Section::Difficulty:
            if (splitKeyValue(line, key, value)) parseDifficulty(m, key, value);
            break;
        case Section::Events:
            parseEvent(m, line, parts);
            break;
        case Section::TimingPoints:
            parseTimingPoint(m, line, parts);
            break;
        case Section::Colours:
            if (splitKeyValue(line, key, value)) parseColour(m, key, value, parts);
            break;
        case Section::HitObjects:
            if (!parseHitObject(m, line, parts, sub, options.metadataOnly)) {
                if (error) *error = "slider repeat count is way too high";
                return false;
            }
            break;
        default:
            break;
        }
        if (nl >= all.size()) break;
    }

    if (!sawHeader) {
        if (error) *error = "missing 'osu file format' header";
        return false;
    }
    if (m.mode != 0) {
        if (error) *error = "not a standard-mode map";
        return false;
    }
    if (m.circleCount + m.sliderCount + m.spinnerCount == 0) {
        if (error) *error = "map has no hit objects";
        return false;
    }
    if (options.metadataOnly) {
        // Keep only the BPM summary; the library holds thousands of these.
        std::stable_sort(m.timingPoints.begin(), m.timingPoints.end(),
                         [](const TimingPoint& a, const TimingPoint& b) { return a.time < b.time; });
        computeBpm(m);
        m.timingPoints.clear();
        m.timingPoints.shrink_to_fit();
        return true;
    }

    if (m.timingPoints.empty()) {
        if (error) *error = "map has no timing points";
        return false;
    }

    std::stable_sort(m.timingPoints.begin(), m.timingPoints.end(), [](const TimingPoint& a, const TimingPoint& b) {
        if (a.time != b.time) return a.time < b.time;
        return a.uninherited && !b.uninherited; // uninherited first at equal times
    });
    std::stable_sort(m.objects.begin(), m.objects.end(),
                     [](const HitObject& a, const HitObject& b) { return a.time < b.time; });

    postProcessBeatmap(m);
    computeBpm(m);
    m.customComboColors = !m.comboColors.empty();
    if (m.comboColors.empty()) m.comboColors = defaultComboColors();
    return true;
}

void postProcessBeatmap(Beatmap& m) {
    for (auto& o : m.objects) {
        o.pos = o.rawPos;
        if (o.type == ObjectType::Slider) computeSlider(m, o);
    }
    assignCombos(m);
    computeSpinners(m);
    applyStacking(m);
    if (!m.objects.empty()) {
        m.firstTimeMs = m.objects.front().time;
        m.lastTimeMs = m.lastObjectEndTime();
    }
}

} // namespace core
