#include "hitsounds.hpp"

namespace core {
namespace {

constexpr double kControlPointLeniency = 5.0;

const TimingPoint* samplePointAt(const Beatmap& map, double time) {
    const TimingPoint* found = nullptr;
    for (const auto& tp : map.timingPoints) {
        if (tp.time > time + kControlPointLeniency) break;
        found = &tp;
    }
    if (!found && !map.timingPoints.empty()) found = &map.timingPoints.front();
    return found;
}

struct Resolved {
    int normalSet, additionSet, index, volume;
};

Resolved resolve(const Beatmap& map, const SampleSettings& s, int normalSet, int additionSet, double time) {
    const TimingPoint* tp = samplePointAt(map, time);
    Resolved r;
    r.normalSet = normalSet != 0 ? normalSet : (tp && tp->sampleSet != 0 ? tp->sampleSet : 1);
    r.additionSet = additionSet != 0 ? additionSet : r.normalSet;
    r.index = s.index != 0 ? s.index : (tp ? tp->sampleIndex : 0);
    r.volume = s.volume != 0 ? s.volume : (tp ? tp->volume : 100);
    if (r.volume <= 0) r.volume = 100;
    return r;
}

} // namespace

const char* bankName(int sampleSet) {
    switch (sampleSet) {
    case 2: return "soft";
    case 3: return "drum";
    default: return "normal";
    }
}

std::vector<SampleRequest> hitSamples(const Beatmap& map, const HitObject& o, int edge) {
    int sounds = o.hitSound;
    int normalSet = o.samples.normalSet, additionSet = o.samples.additionSet;
    double time = o.type == ObjectType::Spinner ? o.endTime : o.time;
    if (o.type == ObjectType::Slider && edge >= 0) {
        time = o.time + o.spanDuration * edge;
        if (static_cast<size_t>(edge) < o.edges.size()) {
            const EdgeSound& e = o.edges[static_cast<size_t>(edge)];
            sounds = e.sounds;
            if (e.normalSet != 0) normalSet = e.normalSet;
            if (e.additionSet != 0) additionSet = e.additionSet;
        }
    }
    Resolved r = resolve(map, o.samples, normalSet, additionSet, time);

    std::vector<SampleRequest> out;
    if (!o.samples.filename.empty()) {
        out.push_back({"", r.index, r.volume, o.samples.filename});
        return out;
    }
    auto add = [&](int set, const char* sound) {
        out.push_back({std::string(bankName(set)) + "-hit" + sound, r.index, r.volume, ""});
    };
    add(r.normalSet, "normal");
    if (sounds & 2) add(r.additionSet, "whistle");
    if (sounds & 4) add(r.additionSet, "finish");
    if (sounds & 8) add(r.additionSet, "clap");
    return out;
}

SampleRequest sliderTickSample(const Beatmap& map, const HitObject& o, double time) {
    Resolved r = resolve(map, o.samples, o.samples.normalSet, o.samples.additionSet, time);
    return {std::string(bankName(r.normalSet)) + "-slidertick", r.index, r.volume, ""};
}

std::vector<std::string> beatmapSampleFiles(const SampleRequest& r) {
    if (!r.filename.empty()) return {r.filename};
    if (r.index == 0) return {};
    std::string base = r.name + (r.index > 1 ? std::to_string(r.index) : "");
    return {base + ".wav", base + ".ogg", base + ".mp3"};
}

} // namespace core
