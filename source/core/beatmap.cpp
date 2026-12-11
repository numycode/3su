#include "beatmap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "curve.hpp"
#include "difficulty.hpp"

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
    return end == buf ? fallback : v;
}

int toInt(std::string_view s, int fallback = 0) {
    double v = toDouble(s, static_cast<double>(fallback));
    if (!std::isfinite(v)) return fallback;
    return static_cast<int>(v);
}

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
}

void parseTimingPoint(Beatmap& m, std::string_view line, std::vector<std::string_view>& parts) {
    split(line, ',', parts);
    if (parts.size() < 2) return;
    TimingPoint tp;
    tp.time = toDouble(parts[0]);
    tp.beatLength = toDouble(parts[1], 500.0);
    if (parts.size() > 2) tp.meter = toInt(parts[2], 4);
    if (parts.size() > 3) tp.sampleSet = toInt(parts[3]);
    if (parts.size() > 4) tp.sampleIndex = toInt(parts[4]);
    if (parts.size() > 5) tp.volume = toInt(parts[5], 100);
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

void parseHitObject(Beatmap& m, std::string_view line, std::vector<std::string_view>& parts,
                    std::vector<std::string_view>& sub, bool countOnly) {
    split(line, ',', parts);
    if (parts.size() < 4) return;
    int type = toInt(parts[3]);
    double time = toDouble(parts[2]);

    if (m.circleCount + m.sliderCount + m.spinnerCount == 0) m.firstTimeMs = time;
    m.lastTimeMs = std::max(m.lastTimeMs, time);

    if (type & 1) ++m.circleCount;
    else if (type & 2) ++m.sliderCount;
    else if (type & 8) ++m.spinnerCount;
    else return; // mania holds or unknown
    if (countOnly) return;

    HitObject o;
    o.rawPos = {static_cast<float>(toDouble(parts[0])), static_cast<float>(toDouble(parts[1]))};
    o.pos = o.rawPos;
    o.time = time;
    o.endTime = time;
    o.newCombo = (type & 4) != 0;
    o.comboSkip = (type >> 4) & 7;
    if (parts.size() > 4) o.hitSound = toInt(parts[4]);

    if (type & 1) {
        o.type = ObjectType::Circle;
    } else if (type & 2) {
        o.type = ObjectType::Slider;
        if (parts.size() < 8) return;
        split(parts[5], '|', sub);
        if (sub.empty()) return;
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
    } else {
        o.type = ObjectType::Spinner;
        o.rawPos = o.pos = {kPlayfieldWidth / 2.0f, kPlayfieldHeight / 2.0f};
        if (parts.size() > 5) o.endTime = std::max(time, toDouble(parts[5], time));
        o.newCombo = true;
    }
    m.objects.push_back(std::move(o));
}

void computeSlider(const Beatmap& m, HitObject& o) {
    double beatLength = m.beatLengthAt(o.time);
    double sv = m.sliderVelocityAt(o.time);
    double scoringDistance = 100.0 * m.sliderMultiplier * sv;
    o.velocity = scoringDistance / beatLength;

    buildSliderPath(o.curveType, o.controlPoints, o.pixelLength, o.path, o.pathLength);
    if (o.pixelLength <= 0.0 && !o.pathLength.empty()) o.pixelLength = o.pathLength.back();
    double length = o.pathLength.empty() ? 0.0 : o.pathLength.back();
    if (length <= 0.0 || o.velocity <= 0.0) {
        o.spanDuration = 1.0;
    } else {
        o.spanDuration = length / o.velocity;
    }
    o.endTime = o.time + o.spanDuration * o.slides;

    // Repeats.
    o.repeatTimes.clear();
    for (int s = 1; s < o.slides; ++s) o.repeatTimes.push_back(o.time + o.spanDuration * s);

    // Ticks.
    o.ticks.clear();
    double tickDistance = scoringDistance / std::max(0.01, m.sliderTickRate);
    if (m.formatVersion < 8 && sv > 0.0) tickDistance /= sv;
    double minDistanceFromEnd = o.velocity * 10.0;
    if (tickDistance > 0.0 && length > 0.0 && length / tickDistance < 1000.0) {
        for (int s = 0; s < o.slides; ++s) {
            double spanStart = o.time + o.spanDuration * s;
            bool reversed = (s & 1) != 0;
            std::vector<SliderTick> spanTicks;
            for (double d = tickDistance; d < length - minDistanceFromEnd; d += tickDistance) {
                double p = d / length;
                SliderTick t;
                t.progress = static_cast<float>(p);
                t.time = spanStart + (reversed ? (1.0 - p) : p) * o.spanDuration;
                t.span = s;
                spanTicks.push_back(t);
            }
            if (reversed) std::reverse(spanTicks.begin(), spanTicks.end());
            o.ticks.insert(o.ticks.end(), spanTicks.begin(), spanTicks.end());
        }
    }

    // Legacy behaviour: the tail is judged up to 36 ms before the real end.
    double duration = o.endTime - o.time;
    o.tailJudgeTime = std::max(o.time + duration / 2.0, o.endTime - 36.0);
}

// Classic stacking: objects that sit on top of each other within the
// stack threshold get shifted up-left so they stay readable.
void applyStacking(Beatmap& m) {
    if (m.objects.empty()) return;
    DifficultyAttributes d = computeDifficulty(m);
    const double stackThreshold = d.preempt * m.stackLeniency;
    const float stackDistance = 3.0f;
    auto& objs = m.objects;

    for (auto& o : objs) o.stackHeight = 0;

    for (int i = static_cast<int>(objs.size()) - 1; i > 0; --i) {
        int n = i;
        HitObject* objectI = &objs[i];
        if (objectI->stackHeight != 0 || objectI->type == ObjectType::Spinner) continue;

        if (objectI->type == ObjectType::Circle) {
            while (--n >= 0) {
                HitObject* objectN = &objs[n];
                if (objectN->type == ObjectType::Spinner) continue;
                if (objectI->time - objectN->endTime > stackThreshold) break;

                Vec2 nEnd = objectN->type == ObjectType::Slider ? objectN->endPos() : objectN->rawPos;
                if (objectN->type == ObjectType::Slider && distance(nEnd, objectI->rawPos) < stackDistance) {
                    int offset = objectI->stackHeight - objectN->stackHeight + 1;
                    for (int j = n + 1; j <= i; ++j) {
                        if (distance(nEnd, objs[j].rawPos) < stackDistance) objs[j].stackHeight -= offset;
                    }
                    break;
                }
                if (distance(objectN->rawPos, objectI->rawPos) < stackDistance) {
                    objectN->stackHeight = objectI->stackHeight + 1;
                    objectI = objectN;
                }
            }
        } else if (objectI->type == ObjectType::Slider) {
            while (--n >= 0) {
                HitObject* objectN = &objs[n];
                if (objectN->type == ObjectType::Spinner) continue;
                if (objectI->time - objectN->time > stackThreshold) break;
                Vec2 nEnd = objectN->type == ObjectType::Slider ? objectN->endPos() : objectN->rawPos;
                if (distance(nEnd, objectI->rawPos) < stackDistance) {
                    objectN->stackHeight = objectI->stackHeight + 1;
                    objectI = objectN;
                }
            }
        }
    }

    const float offsetPerStack = static_cast<float>(d.radius) * -0.1f;
    for (auto& o : objs) {
        if (o.stackHeight == 0) continue;
        Vec2 offset{offsetPerStack * o.stackHeight, offsetPerStack * o.stackHeight};
        o.pos = o.rawPos + offset;
        for (auto& p : o.path) p += offset;
    }
}

void assignCombos(Beatmap& m) {
    int comboIndex = 0;
    int number = 0;
    bool forceNew = true;
    for (size_t i = 0; i < m.objects.size(); ++i) {
        HitObject& o = m.objects[i];
        if (o.type == ObjectType::Spinner) {
            forceNew = true; // the object after a spinner always starts a new combo
            o.comboIndex = comboIndex;
            o.comboNumber = 0;
            continue;
        }
        if (i == 0) {
            number = 1;
        } else if (o.newCombo || forceNew) {
            comboIndex += 1 + o.comboSkip;
            number = 1;
        } else {
            ++number;
        }
        forceNew = false;
        o.comboIndex = comboIndex;
        o.comboNumber = number;
    }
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
            if (!options.metadataOnly) parseTimingPoint(m, line, parts);
            break;
        case Section::Colours:
            if (splitKeyValue(line, key, value)) parseColour(m, key, value, parts);
            break;
        case Section::HitObjects:
            parseHitObject(m, line, parts, sub, options.metadataOnly);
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
    if (options.metadataOnly) return true;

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

    for (auto& o : m.objects) {
        if (o.type == ObjectType::Slider) computeSlider(m, o);
    }
    assignCombos(m);
    applyStacking(m);

    if (m.comboColors.empty()) m.comboColors = defaultComboColors();
    m.firstTimeMs = m.objects.front().time;
    m.lastTimeMs = m.lastObjectEndTime();
    return true;
}

} // namespace core
