#include "storyboard.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <unordered_map>

#include "easing.hpp"
#include "hitsounds.hpp"

namespace core {
namespace {

constexpr double kMaxCoordinate = 131072.0; // lazer's Parsing.MAX_COORDINATE_VALUE
constexpr size_t kMaxLoopCommands = 20000;   // per sprite, after expanding loops

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        size_t p = s.find(sep, start);
        out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos) break;
        start = p + 1;
    }
    return out;
}

// Strict number parsing: a bad field drops the line, as lazer's decoder does.
bool toDouble(const std::string& field, double& out, double limit = 2147483647.0) {
    std::string f = trim(field);
    if (f.empty()) return false;
    char* end = nullptr;
    out = std::strtod(f.c_str(), &end);
    if (!end || *end != '\0' || !std::isfinite(out)) return false;
    return std::fabs(out) <= limit;
}

bool toFloat(const std::string& field, float& out, double limit = 2147483647.0) {
    double d;
    if (!toDouble(field, d, limit)) return false;
    out = static_cast<float>(d);
    return true;
}

bool toInt(const std::string& field, int& out) {
    double d;
    if (!toDouble(field, d)) return false;
    out = static_cast<int>(d);
    return d == std::floor(d);
}

// Event types, layers and origins may be written as names or numbers.
int enumValue(const std::string& field, const std::vector<std::string>& names) {
    std::string f = trim(field);
    for (size_t i = 0; i < names.size(); ++i)
        if (f == names[i]) return static_cast<int>(i);
    int n;
    if (toInt(f, n)) return n;
    return -1;
}

const std::vector<std::string> kEventNames = {"Background", "Video", "Break", "Colour", "Sprite", "Sample", "Animation"};
const std::vector<std::string> kLayerNames = {"Background", "Fail", "Pass", "Foreground", "Overlay", "Video"};
const std::vector<std::string> kOriginNames = {"TopLeft",      "Centre", "CentreLeft",  "TopRight",   "BottomCentre",
                                               "TopCentre",    "Custom", "CentreRight", "BottomLeft", "BottomRight"};

bool parseLayer(const std::string& f, SbLayer& out) {
    int v = enumValue(f, kLayerNames);
    if (v < 0 || v > 5) return false;
    out = v == 5 ? SbLayer::Background : static_cast<SbLayer>(v);
    return true;
}

SbOrigin parseOrigin(const std::string& f) {
    switch (enumValue(f, kOriginNames)) {
    case 1: return SbOrigin::Centre;
    case 2: return SbOrigin::CentreLeft;
    case 3: return SbOrigin::TopRight;
    case 4: return SbOrigin::BottomCentre;
    case 5: return SbOrigin::TopCentre;
    case 7: return SbOrigin::CentreRight;
    case 8: return SbOrigin::BottomLeft;
    case 9: return SbOrigin::BottomRight;
    default: return SbOrigin::TopLeft; // TopLeft, Custom and unknown
    }
}

// Quotes removed and '\' made '/', like lazer's CleanFilename.
std::string cleanFilename(std::string s) {
    s = trim(s);
    s.erase(std::remove(s.begin(), s.end(), '"'), s.end());
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

template <typename T>
void add(SbTrack<T>& t, int easing, double start, double end, T from, T to) {
    if (end < start) end = start; // as in lazer's StoryboardCommand
    t.cmds.push_back({start, end, easing, from, to});
}

template <typename T>
void sortTrack(SbTrack<T>& t) {
    std::stable_sort(t.cmds.begin(), t.cmds.end(), [](const SbCommand<T>& a, const SbCommand<T>& b) {
        return a.start != b.start ? a.start < b.start : a.end < b.end;
    });
}

template <typename F>
void forEachTrack(SbTracks& t, F f) {
    f(t.mx);
    f(t.my);
    f(t.scale);
    f(t.rotation);
    f(t.alpha);
    f(t.vscale);
    f(t.colour);
    f(t.additive);
    f(t.flipH);
    f(t.flipV);
}

template <typename T>
void groupSpan(const SbTrack<T>& t, double& lo, double& hi) {
    for (const auto& c : t.cmds) {
        lo = std::min(lo, c.start);
        hi = std::max(hi, c.end);
    }
}

void tracksSpan(SbTracks& t, double& lo, double& hi) {
    lo = std::numeric_limits<double>::max();
    hi = std::numeric_limits<double>::lowest();
    forEachTrack(t, [&](const auto& tr) { groupSpan(tr, lo, hi); });
}

size_t commandCount(SbTracks& t) {
    size_t n = 0;
    forEachTrack(t, [&](const auto& tr) { n += tr.cmds.size(); });
    return n;
}

// Loop iteration k runs each command again k * (group duration) later,
// like the framework's Loop(pause, iterations) that lazer uses.
template <typename T>
void expandInto(SbTrack<T>& dst, const SbTrack<T>& src, double loopStart, double period, int iterations) {
    for (int k = 0; k < iterations; ++k)
        for (const auto& c : src.cmds) {
            double off = loopStart + period * k;
            dst.cmds.push_back({c.start + off, c.end + off, c.easing, c.from, c.to});
        }
}

float lerp(float a, float b, double k) { return a + (b - a) * static_cast<float>(k); }
SbVec lerp(SbVec a, SbVec b, double k) { return {lerp(a.x, b.x, k), lerp(a.y, b.y, k)}; }
SbColour lerp(SbColour a, SbColour b, double k) { return {lerp(a.r, b.r, k), lerp(a.g, b.g, k), lerp(a.b, b.b, k)}; }

// Value of an interpolated property: the latest command that has started
// decides it (lazer applies them in start order, later ones override).
template <typename T>
T valueAt(const SbTrack<T>& t, double time, T fallback) {
    if (t.cmds.empty()) return fallback;
    auto it = std::upper_bound(t.cmds.begin(), t.cmds.end(), time,
                               [](double v, const SbCommand<T>& c) { return v < c.start; });
    if (it == t.cmds.begin()) return t.cmds.front().from;
    const SbCommand<T>& c = *(it - 1);
    if (time >= c.end || c.end <= c.start) return c.to;
    return lerp(c.from, c.to, applyEasing(c.easing, (time - c.start) / (c.end - c.start)));
}

// Flips and additive blending switch on at the start and to the end value
// at the end. Before any command, only a zero-length one sets the value.
bool flagAt(const SbTrack<bool>& t, double time) {
    if (t.cmds.empty()) return false;
    auto it = std::upper_bound(t.cmds.begin(), t.cmds.end(), time,
                               [](double v, const SbCommand<bool>& c) { return v < c.start; });
    if (it == t.cmds.begin()) {
        const auto& first = t.cmds.front();
        return first.start == first.end ? first.from : false;
    }
    const auto& c = *(it - 1);
    return time >= c.end ? c.to : c.from;
}

bool parseCommand(const std::vector<std::string>& f, SbTracks& g) {
    if (f.size() < 4) return false;
    std::string type = trim(f[0]);
    int easing;
    double start, end;
    std::string endField = trim(f[3]).empty() ? f[2] : f[3];
    if (!toInt(f[1], easing) || !toDouble(f[2], start) || !toDouble(endField, end)) return false;

    auto one = [&](SbTrack<float>& t, float mul = 1.0f) {
        float a, b;
        if (f.size() < 5 || !toFloat(f[4], a)) return false;
        b = a;
        if (f.size() > 5 && !toFloat(f[5], b)) return false;
        add(t, easing, start, end, a * mul, b * mul);
        return true;
    };
    auto two = [&](float& ax, float& ay, float& bx, float& by) {
        if (f.size() < 6 || !toFloat(f[4], ax) || !toFloat(f[5], ay)) return false;
        bx = ax;
        by = ay;
        if (f.size() > 6 && !toFloat(f[6], bx)) return false;
        if (f.size() > 7 && !toFloat(f[7], by)) return false;
        return true;
    };

    if (type == "F") return one(g.alpha);
    if (type == "S") return one(g.scale);
    if (type == "R") return one(g.rotation); // radians in the file
    if (type == "MX") return one(g.mx);
    if (type == "MY") return one(g.my);
    if (type == "M") {
        float ax, ay, bx, by;
        if (!two(ax, ay, bx, by)) return false;
        add(g.mx, easing, start, end, ax, bx);
        add(g.my, easing, start, end, ay, by);
        return true;
    }
    if (type == "V") {
        float ax, ay, bx, by;
        if (!two(ax, ay, bx, by)) return false;
        add(g.vscale, easing, start, end, SbVec{ax, ay}, SbVec{bx, by});
        return true;
    }
    if (type == "C") {
        float c[6];
        if (f.size() < 7) return false;
        for (int i = 0; i < 3; ++i)
            if (!toFloat(f[4 + static_cast<size_t>(i)], c[i])) return false;
        for (int i = 0; i < 3; ++i) {
            c[3 + i] = c[i];
            if (f.size() > static_cast<size_t>(7 + i) && !toFloat(f[7 + static_cast<size_t>(i)], c[3 + i])) return false;
        }
        add(g.colour, easing, start, end, SbColour{c[0] / 255, c[1] / 255, c[2] / 255},
            SbColour{c[3] / 255, c[4] / 255, c[5] / 255});
        return true;
    }
    if (type == "P") {
        if (f.size() < 5) return false;
        std::string p = trim(f[4]);
        bool stays = start == end; // a zero-length P lasts for good
        SbTrack<bool>* t = p == "A" ? &g.additive : p == "H" ? &g.flipH : p == "V" ? &g.flipV : nullptr;
        if (!t) return false;
        add(*t, easing, start, end, true, stays);
        return true;
    }
    return false;
}

} // namespace

bool SbTracks::empty() const {
    return mx.empty() && my.empty() && scale.empty() && rotation.empty() && alpha.empty() && vscale.empty() &&
           colour.empty() && additive.empty() && flipH.empty() && flipV.empty();
}

void parseStoryboard(const std::string& text, Storyboard& sb, int formatVersion) {
    enum class Section { None, General, Events, Variables, Other } section = Section::None;
    std::vector<std::pair<std::string, std::string>> variables;
    SbSprite* sprite = nullptr;
    SbTracks* group = nullptr; // where commands go: the sprite, a loop, or nowhere (trigger)
    bool inTrigger = false;

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = nl == std::string::npos ? text.size() + 1 : nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string t = trim(line);
        if (t.empty() || t.rfind("//", 0) == 0) continue;
        if (t.front() == '[' && t.back() == ']') {
            std::string name = t.substr(1, t.size() - 2);
            section = name == "General" ? Section::General
                      : name == "Events" ? Section::Events
                      : name == "Variables" ? Section::Variables
                                            : Section::Other;
            sprite = nullptr;
            group = nullptr;
            continue;
        }
        if (section == Section::General) {
            size_t c = t.find(':');
            if (c != std::string::npos && trim(t.substr(0, c)) == "WidescreenStoryboard")
                sb.widescreen = trim(t.substr(c + 1)) == "1";
            continue;
        }
        if (section == Section::Variables) {
            size_t e = t.find('=');
            if (e != std::string::npos) variables.emplace_back(trim(t.substr(0, e)), t.substr(e + 1));
            continue;
        }
        if (section != Section::Events) continue;

        if (line.find('$') != std::string::npos)
            for (const auto& v : variables) {
                if (v.first.empty()) continue;
                size_t at = 0;
                while ((at = line.find(v.first, at)) != std::string::npos) {
                    line.replace(at, v.first.size(), v.second);
                    at += v.second.size();
                }
            }

        size_t depth = 0;
        while (depth < line.size() && (line[depth] == ' ' || line[depth] == '_')) ++depth;
        std::vector<std::string> f = split(line.substr(depth), ',');

        if (depth == 0) {
            sprite = nullptr;
            group = nullptr;
            inTrigger = false;
            int type = enumValue(f[0], kEventNames);
            if (type == 1 && f.size() >= 3) { // Video
                std::string path = cleanFilename(f[2]);
                std::string ext = lower(path.substr(path.find_last_of('.') == std::string::npos ? path.size()
                                                                                                  : path.find_last_of('.')));
                double offset = 0;
                bool isVideo = ext == ".mp4" || ext == ".mov" || ext == ".avi" || ext == ".flv" || ext == ".mpg" ||
                               ext == ".wmv" || ext == ".m4v";
                if (isVideo && toDouble(f[1], offset)) {
                    sb.videoPath = path;
                    sb.videoOffset = offset;
                }
            } else if ((type == 4 && f.size() >= 6) || (type == 6 && f.size() >= 8)) { // Sprite, Animation
                SbSprite s;
                if (!parseLayer(f[1], s.layer)) continue;
                s.origin = parseOrigin(f[2]);
                s.path = cleanFilename(f[3]);
                if (!toFloat(f[4], s.x, kMaxCoordinate) || !toFloat(f[5], s.y, kMaxCoordinate)) continue;
                if (type == 6) {
                    if (!toInt(f[6], s.frameCount) || !toDouble(f[7], s.frameDelay)) continue;
                    s.frameCount = std::max(1, s.frameCount);
                    if (formatVersion < 6) // straight from osu-stable, via lazer
                        s.frameDelay = std::round(0.015 * s.frameDelay) * 1.186 * (1000 / 60.0);
                    s.loopOnce = f.size() > 8 && enumValue(f[8], {"LoopForever", "LoopOnce"}) == 1;
                }
                sb.sprites.push_back(std::move(s));
                sprite = &sb.sprites.back();
                group = &sprite->tracks;
            } else if (type == 5 && f.size() >= 4) { // Sample
                SbSample smp;
                if (!toDouble(f[1], smp.time) || !parseLayer(f[2], smp.layer)) continue;
                smp.path = cleanFilename(f[3]);
                float vol = 100;
                if (f.size() > 4 && !toFloat(f[4], vol)) continue;
                smp.volume = static_cast<int>(vol);
                sb.samples.push_back(std::move(smp));
            }
            continue;
        }

        if (!sprite) continue;
        if (depth < 2) {
            group = &sprite->tracks;
            inTrigger = false;
        }
        std::string type = trim(f[0]);
        if (type == "T") {
            // T,name[,start[,end[,group]]] (lazer's decoder; the group number is unused)
            SbSprite::Trigger trig;
            if (f.size() < 2) {
                group = nullptr;
                inTrigger = true;
                continue;
            }
            trig.name = trim(f[1]);
            double v;
            if (f.size() > 2 && toDouble(f[2], v)) trig.start = v;
            if (f.size() > 3 && toDouble(f[3], v)) trig.end = v;
            if (sprite->triggers.size() >= 64) { // shortcut: cap per sprite, raise if real maps need more
                group = nullptr;
                inTrigger = true;
                continue;
            }
            sprite->triggers.push_back(std::move(trig));
            group = &sprite->triggers.back().tracks;
            inTrigger = false;
            continue;
        }
        if (type == "L") {
            double start;
            int repeats;
            if (f.size() < 3 || !toDouble(f[1], start) || !toInt(f[2], repeats)) {
                group = nullptr;
                continue;
            }
            SbSprite::Loop loop;
            loop.start = start;
            loop.iterations = std::max(0, repeats - 1) + 1;
            sprite->loops.push_back(std::move(loop));
            group = &sprite->loops.back().tracks;
            continue;
        }
        if (group && !inTrigger) parseCommand(f, *group);
    }
}

void finalizeStoryboard(Storyboard& sb) {
    for (SbSprite& s : sb.sprites) {
        forEachTrack(s.tracks, [](auto& t) { sortTrack(t); });
        for (auto& trig : s.triggers) forEachTrack(trig.tracks, [](auto& t) { sortTrack(t); });

        // Lifetime start, as lazer's StoryboardSprite.StartTime: skip leading
        // invisible alpha commands (0 -> 0) when the first alpha starts at 0.
        struct A {
            double start;
            float from, to;
        };
        std::vector<A> alphas;
        auto visible = [](const A& a) { return a.from > 0 || a.to > 0; };
        for (const auto& c : s.tracks.alpha.cmds) {
            alphas.push_back({c.start, c.from, c.to});
            if (visible(alphas.back())) break;
        }
        double earliest, latest;
        tracksSpan(s.tracks, earliest, latest);
        for (auto& l : s.loops) {
            forEachTrack(l.tracks, [](auto& t) { sortTrack(t); });
            for (const auto& c : l.tracks.alpha.cmds) {
                alphas.push_back({l.start + c.start, c.from, c.to});
                if (visible(alphas.back())) break;
            }
        }

        double endDisplay = latest;
        for (auto& l : s.loops) {
            double lo, hi;
            tracksSpan(l.tracks, lo, hi);
            if (lo > hi) continue; // empty loop
            double period = hi - lo;
            earliest = std::min(earliest, l.start + lo);
            endDisplay = std::max(endDisplay, l.start + lo + period * l.iterations);
            // Expand, keeping the sprite's command count bounded.
            size_t per = commandCount(l.tracks);
            int iterations = l.iterations;
            if (period <= 0.0) iterations = 1;
            size_t have = commandCount(s.tracks);
            if (per > 0 && have + per * static_cast<size_t>(iterations) > kMaxLoopCommands)
                iterations = static_cast<int>(std::max<size_t>(1, (kMaxLoopCommands - std::min(have, kMaxLoopCommands)) / per));
            expandInto(s.tracks.mx, l.tracks.mx, l.start, period, iterations);
            expandInto(s.tracks.my, l.tracks.my, l.start, period, iterations);
            expandInto(s.tracks.scale, l.tracks.scale, l.start, period, iterations);
            expandInto(s.tracks.rotation, l.tracks.rotation, l.start, period, iterations);
            expandInto(s.tracks.alpha, l.tracks.alpha, l.start, period, iterations);
            expandInto(s.tracks.vscale, l.tracks.vscale, l.start, period, iterations);
            expandInto(s.tracks.colour, l.tracks.colour, l.start, period, iterations);
            expandInto(s.tracks.additive, l.tracks.additive, l.start, period, iterations);
            expandInto(s.tracks.flipH, l.tracks.flipH, l.start, period, iterations);
            expandInto(s.tracks.flipV, l.tracks.flipV, l.start, period, iterations);
        }
        s.loops.clear();
        s.loops.shrink_to_fit();
        forEachTrack(s.tracks, [](auto& t) { sortTrack(t); });

        s.animStart = earliest;
        s.startTime = earliest;
        if (!alphas.empty()) {
            auto first = std::min_element(alphas.begin(), alphas.end(), [](const A& a, const A& b) { return a.start < b.start; });
            const A* firstReal = nullptr;
            for (const A& a : alphas)
                if (visible(a) && (!firstReal || a.start < firstReal->start)) firstReal = &a;
            if (first->from == 0 && firstReal) s.startTime = firstReal->start;
        }
        s.endTime = endDisplay;
    }
    std::stable_sort(sb.samples.begin(), sb.samples.end(), [](const SbSample& a, const SbSample& b) { return a.time < b.time; });
}

namespace {

// The newest fired trigger with commands for this property owns it from
// its first command on, until a sprite command starts after that (lazer
// adds the trigger's transforms later, so they win while they run).
template <typename T, typename Eval>
T propertyAt(const SbSprite& s, SbTrack<T> SbTracks::*member, double time, Eval eval) {
    for (auto it = s.fired.rbegin(); it != s.fired.rend(); ++it) {
        const SbTrack<T>& tt = s.triggers[it->first].tracks.*member;
        if (tt.empty()) continue;
        double begin = it->second + tt.cmds.front().start;
        if (time < begin) continue;
        const auto& base = (s.tracks.*member).cmds;
        auto next = std::upper_bound(base.begin(), base.end(), begin,
                                     [](double v, const SbCommand<T>& c) { return v < c.start; });
        if (next != base.end() && next->start <= time) break; // the sprite's own command took over again
        return eval(tt, time - it->second);
    }
    return eval(s.tracks.*member, time);
}

void fire(SbSprite& s, size_t index, double time) {
    // shortcut: only the 8 latest firings are kept per sprite; enough while
    // trigger commands are short, raise if long ones overlap a lot.
    if (s.fired.size() >= 8) s.fired.erase(s.fired.begin());
    s.fired.push_back({static_cast<uint16_t>(index), time});
}

bool equalsNoCase(const std::string& a, size_t pos, const char* word) {
    size_t n = std::strlen(word);
    if (a.size() - pos < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (std::tolower(static_cast<unsigned char>(a[pos + i])) != std::tolower(static_cast<unsigned char>(word[i])))
            return false;
    return true;
}

} // namespace

SbState evaluate(const SbSprite& s, double time) {
    SbState st;
    auto val = [&](auto member, auto fallback) {
        return propertyAt(s, member, time, [&](const auto& track, double t) { return valueAt(track, t, fallback); });
    };
    auto flag = [&](SbTrack<bool> SbTracks::*member) {
        return propertyAt(s, member, time, [](const SbTrack<bool>& track, double t) { return flagAt(track, t); });
    };
    st.x = val(&SbTracks::mx, s.x);
    st.y = val(&SbTracks::my, s.y);
    float uniform = val(&SbTracks::scale, 1.0f);
    SbVec v = val(&SbTracks::vscale, SbVec{1, 1});
    st.scaleX = uniform * v.x;
    st.scaleY = uniform * v.y;
    st.rotation = val(&SbTracks::rotation, 0.0f);
    st.alpha = std::clamp(val(&SbTracks::alpha, 1.0f), 0.0f, 1.0f);
    st.colour = val(&SbTracks::colour, SbColour{});
    st.additive = flag(&SbTracks::additive);
    st.flipH = flag(&SbTracks::flipH);
    st.flipV = flag(&SbTracks::flipV);
    return st;
}

void fireTriggers(Storyboard& sb, const char* kind, double time) {
    for (SbSprite& s : sb.sprites)
        for (size_t i = 0; i < s.triggers.size(); ++i) {
            const auto& t = s.triggers[i];
            if (t.name == kind && time >= t.start && time <= t.end) fire(s, i, time);
        }
}

bool hitSoundTriggerMatches(const std::string& name, const std::vector<SampleRequest>& samples) {
    // HitSound[bank1][bank2][Whistle|Clap|Finish][suffix], case-insensitive.
    if (!equalsNoCase(name, 0, "HitSound")) return false;
    size_t p = 8;
    const char* banks[] = {"All", "Normal", "Soft", "Drum"};
    auto takeBank = [&](std::string& out) {
        for (const char* b : banks)
            if (equalsNoCase(name, p, b)) {
                out = b;
                p += std::strlen(b);
                return true;
            }
        return false;
    };
    std::string bank1, bank2, addition, suffix;
    takeBank(bank1) && takeBank(bank2);
    for (const char* a : {"Whistle", "Clap", "Finish"})
        if (equalsNoCase(name, p, a)) {
            addition = a;
            p += std::strlen(a);
            break;
        }
    while (p < name.size() && std::isdigit(static_cast<unsigned char>(name[p]))) suffix += name[p++];
    if (p != name.size()) return false;
    auto lower = [](std::string v) {
        for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return v == "all" ? std::string() : v; // "All" means any bank
    };
    // One bank before an addition name is the addition's bank (stable's rule).
    bool bank1IsAddition = !bank1.empty() && bank2.empty() && !addition.empty();
    std::string normalBank = lower(bank1IsAddition ? bank2 : bank1);
    std::string additionBank = lower(bank1IsAddition ? bank1 : bank2);
    std::string additionName = addition.empty() ? std::string() : "hit" + lower(addition);

    bool foundAddition = additionName.empty();
    bool additionBankOk = additionBank.empty();
    for (const SampleRequest& r : samples) {
        size_t dash = r.name.find('-');
        if (dash == std::string::npos) continue;
        std::string bank = r.name.substr(0, dash), kind = r.name.substr(dash + 1);
        if (kind == "hitnormal") {
            if (!normalBank.empty() && bank != normalBank) return false;
        } else {
            if (!additionName.empty() && kind == additionName) foundAddition = true;
            if (!additionBank.empty() && bank == additionBank) additionBankOk = true;
        }
        std::string sampleSuffix = r.index >= 2 ? std::to_string(r.index) : std::string();
        if (!suffix.empty() && suffix != sampleSuffix) return false;
    }
    return foundAddition && additionBankOk;
}

void fireHitSoundTriggers(Storyboard& sb, const std::vector<SampleRequest>& samples, double time) {
    for (SbSprite& s : sb.sprites)
        for (size_t i = 0; i < s.triggers.size(); ++i) {
            const auto& t = s.triggers[i];
            if (time >= t.start && time <= t.end && hitSoundTriggerMatches(t.name, samples)) fire(s, i, time);
        }
}

void clearFiredTriggers(Storyboard& sb) {
    for (SbSprite& s : sb.sprites) s.fired.clear();
}

int animationFrame(const SbSprite& s, double time) {
    if (s.frameCount <= 1 || s.frameDelay <= 0.0) return 0;
    double elapsed = std::max(0.0, time - s.animStart);
    long frame = static_cast<long>(elapsed / s.frameDelay);
    if (s.loopOnce) return static_cast<int>(std::min<long>(frame, s.frameCount - 1));
    return static_cast<int>(frame % s.frameCount);
}

std::string animationFramePath(const std::string& path, int frame) {
    size_t dot = path.find_last_of('.');
    size_t slash = path.find_last_of('/');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        return path + std::to_string(frame);
    return path.substr(0, dot) + std::to_string(frame) + path.substr(dot);
}

void originOffset(SbOrigin o, float& fx, float& fy) {
    switch (o) {
    case SbOrigin::TopLeft: fx = 0.0f; fy = 0.0f; break;
    case SbOrigin::TopCentre: fx = 0.5f; fy = 0.0f; break;
    case SbOrigin::TopRight: fx = 1.0f; fy = 0.0f; break;
    case SbOrigin::CentreLeft: fx = 0.0f; fy = 0.5f; break;
    case SbOrigin::Centre: fx = 0.5f; fy = 0.5f; break;
    case SbOrigin::CentreRight: fx = 1.0f; fy = 0.5f; break;
    case SbOrigin::BottomLeft: fx = 0.0f; fy = 1.0f; break;
    case SbOrigin::BottomCentre: fx = 0.5f; fy = 1.0f; break;
    case SbOrigin::BottomRight: fx = 1.0f; fy = 1.0f; break;
    }
}

bool storyboardUsesFile(const Storyboard& sb, const std::string& file) {
    std::string want = lower(cleanFilename(file));
    if (want.empty()) return false;
    for (const SbSprite& s : sb.sprites)
        if (lower(s.path) == want) return true;
    return false;
}

float maxDrawScale(const SbSprite& s) {
    bool hasScale = false, hasVec = false;
    float scale = 0, vec = 0;
    auto scan = [&](const SbTracks& t) {
        for (const auto& c : t.scale.cmds) {
            hasScale = true;
            scale = std::max({scale, std::fabs(c.from), std::fabs(c.to)});
        }
        for (const auto& c : t.vscale.cmds) {
            hasVec = true;
            vec = std::max({vec, std::fabs(c.from.x), std::fabs(c.from.y), std::fabs(c.to.x), std::fabs(c.to.y)});
        }
    };
    scan(s.tracks);
    for (const auto& trig : s.triggers) scan(trig.tracks);
    float m = (hasScale ? scale : 1.0f) * (hasVec ? vec : 1.0f);
    return std::isfinite(m) ? std::min(m, 64.0f) : 64.0f;
}

std::vector<SbImageUse> imageUses(const Storyboard& sb) {
    std::vector<SbImageUse> out;
    std::unordered_map<std::string, size_t> index;
    auto add = [&](const std::string& path, const SbSprite& s, float scale) {
        auto [it, isNew] = index.emplace(lower(path), out.size());
        if (isNew) {
            out.push_back({path, s.startTime, s.endTime, scale});
            return;
        }
        SbImageUse& u = out[it->second];
        u.first = std::min(u.first, s.startTime);
        u.last = std::max(u.last, s.endTime);
        u.scale = std::max(u.scale, scale);
    };
    for (const SbSprite& s : sb.sprites) {
        if (s.startTime > s.endTime) continue;
        float scale = maxDrawScale(s);
        if (s.frameCount > 0)
            for (int i = 0; i < s.frameCount; ++i) add(animationFramePath(s.path, i), s, scale);
        else
            add(s.path, s, scale);
    }
    std::stable_sort(out.begin(), out.end(), [](const SbImageUse& a, const SbImageUse& b) { return a.first < b.first; });
    return out;
}

const std::vector<uint32_t>& SbActiveSet::at(const Storyboard& sb, double time) {
    const size_t n = sb.sprites.size();
    if (built_ != n) {
        byStart_.clear();
        for (uint32_t i = 0; i < n; ++i)
            if (sb.sprites[i].startTime <= sb.sprites[i].endTime) byStart_.push_back(i);
        std::stable_sort(byStart_.begin(), byStart_.end(),
                         [&](uint32_t a, uint32_t b) { return sb.sprites[a].startTime < sb.sprites[b].startTime; });
        built_ = n;
        last_ = 1e300; // force the rebuild below
    }
    if (time < last_ - 50.0) {
        active_.clear();
        next_ = 0;
        last_ = time;
    } else {
        last_ = std::max(last_, time);
    }
    while (next_ < byStart_.size() && sb.sprites[byStart_[next_]].startTime <= time) {
        uint32_t i = byStart_[next_++];
        if (sb.sprites[i].endTime >= time) active_.insert(std::lower_bound(active_.begin(), active_.end(), i), i);
    }
    active_.erase(std::remove_if(active_.begin(), active_.end(), [&](uint32_t i) { return sb.sprites[i].endTime < time; }),
                  active_.end());
    return active_;
}

} // namespace core
