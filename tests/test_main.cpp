// Host-side tests for the portable core. Build with CMake (see README).

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "beatmap.hpp"
#include "curve.hpp"
#include "difficulty.hpp"
#include "gameplay.hpp"
#include "storage.hpp"
#include "zip.hpp"

#include <sys/stat.h>
#include <cerrno>

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        ++g_checks;                                                                   \
        if (!(cond)) {                                                                \
            ++g_failures;                                                             \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
        }                                                                             \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                         \
    do {                                                                              \
        ++g_checks;                                                                   \
        double va = (a), vb = (b);                                                    \
        if (std::fabs(va - vb) > (eps)) {                                             \
            ++g_failures;                                                             \
            std::printf("  FAIL %s:%d: %s = %f, expected %f\n", __FILE__, __LINE__, #a, va, vb); \
        }                                                                             \
    } while (0)

std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string g_dataDir = "tests/data";

core::Beatmap loadTestMap() {
    core::Beatmap m;
    std::string err;
    bool ok = core::parseBeatmap(readFile(g_dataDir + "/test_map.osu"), m, &err);
    if (!ok) std::printf("  parse error: %s\n", err.c_str());
    CHECK(ok);
    return m;
}

void testParse() {
    std::printf("parse\n");
    core::Beatmap m = loadTestMap();
    CHECK(m.formatVersion == 14);
    CHECK(m.title == "Test Pattern");
    CHECK(m.artist == "3su test suite");
    CHECK(m.version == "Unit");
    CHECK(m.audioFilename == "audio.mp3");
    CHECK(m.backgroundFile == "bg.jpg");
    CHECK_NEAR(m.circleSize, 4.0, 1e-6);
    CHECK_NEAR(m.ar(), 9.0, 1e-6);
    CHECK(m.objects.size() == 10);
    CHECK(m.circleCount == 5 && m.sliderCount == 4 && m.spinnerCount == 1);
    CHECK(m.timingPoints.size() == 2);
    CHECK(m.comboColors.size() == 2);
    CHECK_NEAR(m.sliderVelocityAt(4000), 1.0, 1e-9);
    CHECK_NEAR(m.sliderVelocityAt(5000), 2.0, 1e-9);
    CHECK_NEAR(m.beatLengthAt(0), 500.0, 1e-9);
}

void testMetadataOnly() {
    std::printf("metadata only\n");
    core::Beatmap m;
    core::ParseOptions opt;
    opt.metadataOnly = true;
    CHECK(core::parseBeatmap(readFile(g_dataDir + "/test_map.osu"), m, nullptr, opt));
    CHECK(m.objects.empty());
    CHECK(m.circleCount + m.sliderCount + m.spinnerCount == 10);
    CHECK_NEAR(m.firstTimeMs, 1000.0, 1e-9);
    CHECK_NEAR(m.lastTimeMs, 9100.0, 1e-9);
}

void testRejects() {
    std::printf("rejects\n");
    core::Beatmap m;
    std::string err;
    CHECK(!core::parseBeatmap("not a beatmap", m, &err));
    CHECK(!core::parseBeatmap("osu file format v14\n[General]\nMode: 3\n[HitObjects]\n1,1,1,1,0\n", m, &err));
    CHECK(err == "not a standard-mode map");
}

void testSliders() {
    std::printf("sliders\n");
    core::Beatmap m = loadTestMap();
    const auto& lin = m.objects[3];
    CHECK(lin.type == core::ObjectType::Slider);
    CHECK_NEAR(lin.spanDuration, 500.0, 1e-6);
    CHECK_NEAR(lin.endTime, 3000.0, 1e-6);
    CHECK_NEAR(lin.pathLength.back(), 140.0, 1e-3);
    CHECK_NEAR(lin.endPos().x, 240.0, 1e-3);
    CHECK(lin.ticks.empty());

    const auto& rep = m.objects[4];
    CHECK(rep.slides == 2);
    CHECK_NEAR(rep.endTime, 4500.0, 1e-6);
    CHECK(rep.repeatTimes.size() == 1);
    CHECK_NEAR(rep.pathLength.back(), 140.0, 1e-2);
    CHECK_NEAR(rep.endPos().x, rep.pos.x, 1e-3); // even slides end at the head

    const auto& circ = m.objects[6];
    CHECK(circ.curveType == core::CurveType::PerfectCircle);
    CHECK_NEAR(circ.spanDuration, 250.0, 1e-6); // SV x2
    CHECK_NEAR(circ.pathLength.back(), 140.0, 1e-2);
    // The arc bulges upwards (towards y = 20).
    core::Vec2 mid = core::pathPositionAt(circ.path, circ.pathLength, 0.5f);
    CHECK(mid.y < 50.0f);

    const auto& cat = m.objects[7];
    CHECK(cat.curveType == core::CurveType::Catmull);
    CHECK_NEAR(cat.pathLength.back(), 70.0, 1e-2);

    // Ball position: half way through the first span of the linear slider.
    core::Vec2 ball = core::sliderBallPosition(lin, 2750.0);
    CHECK_NEAR(ball.x, 170.0, 0.5);
    // Repeat slider is back at the head at the end.
    core::Vec2 back = core::sliderBallPosition(rep, 4500.0);
    CHECK_NEAR(back.x, rep.pos.x, 0.5);
}

void testTicks() {
    std::printf("ticks\n");
    core::Beatmap m;
    std::string map =
        "osu file format v14\n[General]\nMode: 0\n[Difficulty]\nCircleSize:4\nOverallDifficulty:5\n"
        "SliderMultiplier:1\nSliderTickRate:2\n[TimingPoints]\n0,1000,4,1,0,100,1,0\n"
        "[HitObjects]\n0,0,0,2,0,L|400:0,2,400\n";
    CHECK(core::parseBeatmap(map, m));
    const auto& s = m.objects[0];
    // velocity 0.1 px/ms, 4000 ms per span; tick every 50 px -> 7 ticks per span.
    CHECK_NEAR(s.spanDuration, 4000.0, 1e-6);
    CHECK(s.ticks.size() == 14);
    for (size_t i = 1; i < s.ticks.size(); ++i) CHECK(s.ticks[i].time > s.ticks[i - 1].time);
    CHECK_NEAR(s.ticks[0].time, 500.0, 1e-6);
    CHECK_NEAR(s.ticks[7].time, 4500.0, 1e-6); // first tick of the reversed span
}

void testCombos() {
    std::printf("combos and stacking\n");
    core::Beatmap m = loadTestMap();
    int numbers[] = {1, 2, 3, 1, 2, 0, 1, 2, 1, 2};
    int indices[] = {0, 0, 0, 1, 1, 1, 2, 2, 3, 3};
    for (int i = 0; i < 10; ++i) {
        CHECK(m.objects[i].comboNumber == numbers[i]);
        CHECK(m.objects[i].comboIndex == indices[i]);
    }
    CHECK(m.objects[8].stackHeight == 1);
    CHECK(m.objects[9].stackHeight == 0);
    CHECK(m.objects[8].pos.x < m.objects[9].pos.x);
    CHECK(core::maxComboOf(m) == 15);
}

void testDifficulty() {
    std::printf("difficulty\n");
    auto d = core::computeDifficulty(4.0, 9.0, 8.0);
    CHECK_NEAR(d.preempt, 600.0, 1e-6);
    // lazer: floor(range) - 0.5, radius 64 * (1 - 0.7 * (cs - 5) / 5) / 2 * 1.00041.
    CHECK_NEAR(d.window300, 31.5, 1e-6);
    CHECK_NEAR(d.window100, 75.5, 1e-6);
    CHECK_NEAR(d.window50, 119.5, 1e-6);
    CHECK_NEAR(d.missWindow, 400.0, 1e-6);
    CHECK_NEAR(d.radius, 64.0 * (1.0 - 0.7 * (4.0 - 5.0) / 5.0) / 2.0 * 1.00041, 1e-4);
    CHECK_NEAR(d.fadeIn, 400.0, 1e-6);
    auto d10 = core::computeDifficulty(5.0, 10.0, 10.0);
    CHECK_NEAR(d10.preempt, 450.0, 1e-6);
    CHECK_NEAR(d10.window300, 19.5, 1e-6);
    // Spinner requirements (one second at OD5: 2.5 rps clear, 6.33 rps complete).
    auto d55 = core::computeDifficulty(5.0, 5.0, 5.0);
    CHECK(core::spinsRequired(d55, 1000.0) == 2);
    CHECK(core::maximumBonusSpins(d55, 1000.0) == 2);
    auto d5 = core::computeDifficulty(5.0, 5.0, 5.0);
    CHECK_NEAR(d5.preempt, 1200.0, 1e-6);
    auto d0 = core::computeDifficulty(5.0, 0.0, 5.0);
    CHECK_NEAR(d0.preempt, 1800.0, 1e-6);
}

void runInputs(core::Gameplay& g, const std::vector<core::GameInput>& inputs, double endTime) {
    for (const auto& in : inputs) g.handle(in);
    g.update(endTime);
}

void testAutoplay() {
    std::printf("autoplay\n");
    core::Beatmap m = loadTestMap();
    core::Gameplay g;
    g.load(m);
    runInputs(g, core::generateAutoplay(m), m.lastObjectEndTime() + 1000.0);
    const auto& s = g.score();
    CHECK(g.finished());
    CHECK(s.great == 10);
    CHECK(s.miss == 0);
    CHECK(s.largeTickMiss == 0);
    CHECK(s.sliderTailMiss == 0);
    CHECK(s.maxCombo == core::maxComboOf(m));
    CHECK_NEAR(s.accuracy, 1.0, 1e-9);
    // Standardised score: 1,000,000 plus spinner bonus.
    const auto& sp = m.objects[5];
    int bonusTicks = sp.maximumBonusSpins;
    CHECK(s.smallBonus == sp.spinsRequired + core::kBonusSpinsGap);
    CHECK(s.largeBonus == bonusTicks);
    CHECK(s.score == 1000000 + 10 * s.smallBonus + 50 * s.largeBonus);
    CHECK(s.rank() == core::Rank::SS);
    CHECK(!g.failed());
}

void testNoInput() {
    std::printf("no input\n");
    core::Beatmap m = loadTestMap();
    core::Gameplay g;
    core::GameplayOptions opt;
    opt.mods.set(core::Mod::NoFail, true);
    g.load(m, opt);
    g.update(m.lastObjectEndTime() + 1000.0);
    const auto& s = g.score();
    CHECK(g.finished());
    CHECK(s.miss == 10);
    CHECK(s.maxCombo == 0);
    CHECK(s.score == 0);
    CHECK(s.rank() == core::Rank::D);
}

void testFail() {
    std::printf("fail\n");
    core::Beatmap m = loadTestMap();
    core::Gameplay g;
    g.load(m);
    g.update(m.lastObjectEndTime() + 1000.0);
    CHECK(g.failed());
}

void testTiming() {
    std::printf("hit windows\n");
    core::Beatmap m = loadTestMap();
    core::Vec2 p = m.objects[0].pos;
    struct Case { double offset; core::Judgement expected; };
    Case cases[] = {
        {0.0, core::Judgement::Great},  {-31.0, core::Judgement::Great}, {-32.0, core::Judgement::Ok},
        {40.0, core::Judgement::Ok},
        {-100.0, core::Judgement::Meh}, {-200.0, core::Judgement::Miss},
    };
    for (const auto& c : cases) {
        core::Gameplay g;
        g.load(m);
        g.handle({core::GameInput::Kind::PenDown, 1000.0 + c.offset, p});
        CHECK(g.states()[0].result == c.expected);
    }
    // Way too early: ignored, then times out as a miss.
    core::Gameplay g;
    g.load(m);
    g.handle({core::GameInput::Kind::PenDown, 1000.0 - 500.0, p});
    CHECK(g.states()[0].result == core::Judgement::None);
    // Outside the circle: ignored.
    g.handle({core::GameInput::Kind::PenUp, 990.0, p});
    g.handle({core::GameInput::Kind::PenDown, 1000.0, p + core::Vec2{60.0f, 0.0f}});
    CHECK(g.states()[0].result == core::Judgement::None);
    // A button press while touching counts as a click.
    g.handle({core::GameInput::Kind::PenMove, 1005.0, p});
    g.handle({core::GameInput::Kind::ButtonDown, 1010.0, {}});
    CHECK(g.states()[0].result == core::Judgement::Great);
    CHECK_NEAR(g.hitEvents().back().offset, 10.0, 1e-9);
}

void testSliderBreak() {
    std::printf("slider break\n");
    core::Beatmap m = loadTestMap();
    // Hit the repeat slider's head, then lift: the repeat is missed, the slider is not a Great.
    const auto& o = m.objects[4];
    core::Gameplay g;
    core::GameplayOptions opt;
    opt.mods.set(core::Mod::NoFail, true);
    g.load(m, opt);
    g.handle({core::GameInput::Kind::PenDown, o.time, o.pos});
    g.handle({core::GameInput::Kind::PenUp, o.time + 50.0, o.pos});
    g.update(o.endTime + 1.0);
    // lazer: the slider has no judgement of its own; the repeat is a LargeTickMiss
    // (breaks combo), the tail an IgnoreMiss.
    CHECK(g.states()[4].headHit);
    CHECK(g.states()[4].result == core::Judgement::Great);
    int repeatMiss = 0, tailMiss = 0;
    for (const auto& r : g.results()) {
        if (r.objectIndex != 4) continue;
        if (r.kind == core::JudgedKind::SliderRepeat && r.type == core::HitResult::LargeTickMiss) ++repeatMiss;
        if (r.kind == core::JudgedKind::SliderTail && r.type == core::HitResult::IgnoreMiss) ++tailMiss;
    }
    CHECK(repeatMiss == 1);
    CHECK(tailMiss == 1);
    CHECK(g.score().combo == 0);
}

void testSliderTailLeniency() {
    std::printf("slider tail leniency\n");
    core::Beatmap m = loadTestMap();
    const auto& o = m.objects[3]; // linear slider
    core::Gameplay g;
    core::GameplayOptions opt;
    opt.mods.set(core::Mod::NoFail, true);
    g.load(m, opt);
    g.update(o.time - 10.0);
    g.handle({core::GameInput::Kind::PenDown, o.time, o.pos});
    for (double t = o.time + 8.0; t < o.endTime - 30.0; t += 8.0)
        g.handle({core::GameInput::Kind::PenMove, t, core::sliderBallPosition(o, t)});
    // Let go 30 ms early: inside the 36 ms tail leniency, still a hit.
    g.handle({core::GameInput::Kind::PenUp, o.endTime - 30.0, o.endPos()});
    g.update(o.endTime + 5.0);
    CHECK(g.states()[3].finished);
    CHECK(g.score().sliderTailHit == 1);
    CHECK(g.score().sliderTailMiss == 0);
}

void testNoteLock() {
    std::printf("note lock\n");
    core::Beatmap m = loadTestMap();
    core::Gameplay g;
    g.load(m);
    // Clicking the second circle before the first one's time: blocked (shake).
    g.handle({core::GameInput::Kind::PenDown, 950.0, m.objects[1].pos});
    CHECK(g.states()[1].result == core::Judgement::None);
    g.handle({core::GameInput::Kind::PenUp, 960.0, m.objects[1].pos});
    // After the first circle's time it goes through and misses the first.
    g.handle({core::GameInput::Kind::PenDown, 1150.0, m.objects[1].pos});
    CHECK(g.states()[0].result == core::Judgement::Miss);
    CHECK(g.states()[1].result == core::Judgement::Miss); // 350 ms early: inside the miss window
}

void testSpinHistory() {
    std::printf("spin history\n");
    core::SpinHistory h;
    for (int i = 0; i < 36; ++i) h.reportDelta(i, 10.0f);
    CHECK(h.completedSpins() == 1);
    // Wiggling back and forth does not add spins.
    for (int i = 0; i < 100; ++i) h.reportDelta(100 + i, (i % 2) ? 90.0f : -90.0f);
    CHECK(h.completedSpins() == 1);
    for (int i = 0; i < 36; ++i) h.reportDelta(300 + i, -10.0f);
    CHECK(h.completedSpins() == 2);
}

void testHealth() {
    std::printf("health\n");
    core::Beatmap m = loadTestMap();
    core::Gameplay g;
    g.load(m);
    CHECK(g.drainRate() >= 0.0);
    runInputs(g, core::generateAutoplay(m), m.lastObjectEndTime() + 1000.0);
    CHECK(g.score().health > 0.0);
    CHECK(g.score().health <= 1.0);
}

void testModSet() {
    std::printf("mod set\n");
    using core::Mod;
    core::ModSet m;
    CHECK_NEAR(m.scoreMultiplier(), 1.0, 1e-12);
    m.set(Mod::Easy, true);
    m.set(Mod::HardRock, true);
    CHECK(!m.has(Mod::Easy) && m.has(Mod::HardRock));
    m.set(Mod::DoubleTime, true);
    m.set(Mod::HalfTime, true);
    CHECK(!m.has(Mod::DoubleTime) && m.has(Mod::HalfTime));
    m.set(Mod::NoFail, true);
    m.set(Mod::SuddenDeath, true);
    CHECK(!m.has(Mod::NoFail) && m.has(Mod::SuddenDeath));
    m.set(Mod::Perfect, true);
    CHECK(!m.has(Mod::SuddenDeath) && m.has(Mod::Perfect));
    m.set(Mod::Relax, true);
    m.set(Mod::Autoplay, true);
    CHECK(!m.has(Mod::Relax) && m.has(Mod::Autoplay));
    CHECK(m.acronyms() == "HT HR PF AT");
    CHECK_NEAR(m.rate(), 0.75, 1e-12);

    // OsuScoreMultiplierCalculatorV2 at default settings.
    auto mult = [](std::initializer_list<Mod> mods) {
        core::ModSet s;
        for (Mod x : mods) s.set(x, true);
        return s.scoreMultiplier();
    };
    CHECK_NEAR(mult({Mod::Easy}), 0.8, 1e-9);
    CHECK_NEAR(mult({Mod::NoFail}), 0.5, 1e-9);
    CHECK_NEAR(mult({Mod::HalfTime}), 0.55, 1e-9);
    CHECK_NEAR(mult({Mod::HardRock}), 1.09, 1e-9);
    CHECK_NEAR(mult({Mod::DoubleTime}), 1.23, 1e-9);
    CHECK_NEAR(mult({Mod::Nightcore}), 1.23, 1e-9);
    CHECK_NEAR(mult({Mod::Hidden}), 1.04, 1e-9);
    CHECK_NEAR(mult({Mod::Relax}), 0.1, 1e-9);
    CHECK_NEAR(mult({Mod::Hidden, Mod::HardRock, Mod::DoubleTime}), 1.04 * 1.09 * 1.23, 1e-9);
    CHECK(core::ModSet::fromBits(m.bits()).bits() == m.bits());
}

void testApplyMods() {
    std::printf("apply mods\n");
    core::ModSet hr;
    hr.set(core::Mod::HardRock, true);
    core::Beatmap m = loadTestMap();
    core::applyMods(m, hr);
    CHECK_NEAR(m.circleSize, 5.2, 1e-5);
    CHECK_NEAR(m.overallDifficulty, 10.0, 1e-6);
    CHECK_NEAR(m.approachRate, 10.0, 1e-6);
    CHECK_NEAR(m.hpDrainRate, 7.0, 1e-5);
    CHECK_NEAR(m.objects[0].pos.y, 384.0 - 100.0, 1e-4);
    CHECK_NEAR(m.objects[3].endPos().y, 384.0 - 200.0, 1e-3);
    CHECK_NEAR(m.objects[5].pos.y, 192.0, 1e-4);

    core::ModSet ez;
    ez.set(core::Mod::Easy, true);
    core::Beatmap e = loadTestMap();
    core::applyMods(e, ez);
    CHECK_NEAR(e.circleSize, 2.0, 1e-6);
    CHECK_NEAR(e.approachRate, 4.5, 1e-6);
    CHECK_NEAR(e.overallDifficulty, 4.0, 1e-6);
    CHECK_NEAR(e.hpDrainRate, 2.5, 1e-6);
    CHECK_NEAR(e.objects[0].pos.y, 100.0, 1e-4);

    // Autoplay on HD HR: full combo, score scaled by the multiplier.
    core::ModSet hdhr = hr;
    hdhr.set(core::Mod::Hidden, true);
    core::Gameplay g;
    core::GameplayOptions opt;
    opt.mods = hdhr;
    g.load(m, opt);
    runInputs(g, core::generateAutoplay(m), m.lastObjectEndTime() + 1000.0);
    const auto& s = g.score();
    CHECK(s.miss == 0);
    CHECK(s.scoreWithoutMods == 1000000 + 10 * s.smallBonus + 50 * s.largeBonus);
    CHECK(s.score == std::llround(static_cast<double>(s.scoreWithoutMods) * 1.04 * 1.09));
}

void testFailMods() {
    std::printf("fail mods\n");
    core::Beatmap m = loadTestMap();
    // Sudden Death: the first miss fails.
    {
        core::Gameplay g;
        core::GameplayOptions opt;
        opt.mods.set(core::Mod::SuddenDeath, true);
        g.load(m, opt);
        g.update(1200.0);
        CHECK(g.failed());
        CHECK(g.score().miss == 1);
        CHECK(g.score().rank() == core::Rank::F);
    }
    // Perfect: an Ok fails.
    {
        core::Gameplay g;
        core::GameplayOptions opt;
        opt.mods.set(core::Mod::Perfect, true);
        g.load(m, opt);
        g.handle({core::GameInput::Kind::PenDown, 1050.0, m.objects[0].pos});
        CHECK(g.states()[0].result == core::Judgement::Ok);
        CHECK(g.failed());
        CHECK(opt.mods.restartOnFail());
    }
    // Perfect: a Great does not.
    {
        core::Gameplay g;
        core::GameplayOptions opt;
        opt.mods.set(core::Mod::Perfect, true);
        g.load(m, opt);
        g.handle({core::GameInput::Kind::PenDown, 1000.0, m.objects[0].pos});
        CHECK(!g.failed());
    }
    // Easy: extra lives refill health before failing.
    {
        core::ModSet ez;
        ez.set(core::Mod::Easy, true);
        // 60 circles, never hit.
        std::string text =
            "osu file format v14\n[General]\nMode: 0\n[Difficulty]\nHPDrainRate:6\nCircleSize:4\n"
            "OverallDifficulty:5\nApproachRate:5\nSliderMultiplier:1\nSliderTickRate:1\n"
            "[TimingPoints]\n0,500,4,1,0,100,1,0\n[HitObjects]\n";
        for (int i = 0; i < 60; ++i) text += std::to_string(100 + (i % 3) * 100) + ",100," + std::to_string(1000 + i * 500) + ",1,0\n";
        core::Beatmap e;
        CHECK(core::parseBeatmap(text, e));
        core::applyMods(e, ez);
        core::Gameplay g;
        core::GameplayOptions opt;
        opt.mods = ez;
        g.load(e, opt);
        CHECK(g.livesLeft() == 2);
        g.update(e.lastObjectEndTime() + 1000.0);
        CHECK(g.score().livesUsed == 2);
        CHECK(g.failed());
    }
}

void testRelax() {
    std::printf("relax\n");
    core::Beatmap m = loadTestMap();
    core::Gameplay g;
    core::GameplayOptions opt;
    opt.mods.set(core::Mod::Relax, true);
    opt.mods.set(core::Mod::NoFail, true);
    g.load(m, opt);
    core::Vec2 p = m.objects[0].pos;
    // Touching the circle early does not click it.
    g.handle({core::GameInput::Kind::PenDown, 900.0, p});
    CHECK(g.states()[0].result == core::Judgement::None);
    // From 12 ms before, the touch clicks it by itself.
    g.update(990.0);
    CHECK(g.states()[0].result == core::Judgement::Great);
    // Sliding onto the next circle hits it without lifting.
    g.handle({core::GameInput::Kind::PenMove, 1495.0, m.objects[1].pos});
    g.update(1500.0);
    CHECK(g.states()[1].result == core::Judgement::Great);
}

void testHidden() {
    std::printf("hidden\n");
    core::HitObject o;
    o.time = 1000.0;
    o.endTime = 1000.0;
    auto f = core::hiddenFadeFor(o, 600.0, false);
    CHECK_NEAR(f.fadeInDuration, 240.0, 1e-9);
    CHECK_NEAR(f.fadeOutStart, 640.0, 1e-9);
    CHECK_NEAR(f.fadeOutDuration, 180.0, 1e-9);
    CHECK_NEAR(core::hiddenAlpha(f, 400.0, 520.0), 0.5, 1e-6);
    CHECK_NEAR(core::hiddenAlpha(f, 400.0, 700.0), 2.0 / 3.0, 1e-6);
    CHECK_NEAR(core::hiddenAlpha(f, 400.0, 830.0), 0.0, 1e-6);
    core::HitObject sl = o;
    sl.endTime = 2000.0;
    auto fs = core::hiddenFadeFor(sl, 600.0, true);
    CHECK_NEAR(fs.fadeInDuration, 400.0, 1e-9);
    CHECK_NEAR(fs.fadeOutStart, 800.0, 1e-9);
    CHECK_NEAR(fs.fadeOutDuration, 1200.0, 1e-9);
}

void testSanitize() {
    std::printf("archive paths\n");
    CHECK(core::sanitizeArchivePath("a/b.osu") == "a/b.osu");
    CHECK(core::sanitizeArchivePath("sb\\bg.png") == "sb/bg.png");
    CHECK(core::sanitizeArchivePath("../x").empty());
    CHECK(core::sanitizeArchivePath("a/../../x").empty());
    CHECK(core::sanitizeArchivePath("/etc/passwd") == "etc/passwd");
    CHECK(core::sanitizeArchivePath("C:/x").empty());
    CHECK(core::sanitizeArchivePath("what?.osu") == "what_.osu");
    CHECK(core::sanitizeArchivePath("bad\xff.png") == "bad_.png");
    CHECK(core::sanitizeArchivePath("\xe3\x81\x82.osu") == "\xe3\x81\x82.osu");
    CHECK(core::sanitizeFileName("Song. ") == "Song");
    CHECK(core::sanitizeFileName("..").empty());
}

void testZip() {
    std::printf("zip\n");
    core::ZipReader zip;
    std::string err;
    CHECK(zip.open(g_dataDir + "/test_set.osz", &err));
    CHECK(zip.entries().size() == 6);
    std::string osu;
    const core::ZipEntry* osuEntry = nullptr;
    for (const auto& e : zip.entries())
        if (e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".osu") == 0) osuEntry = &e;
    CHECK(osuEntry != nullptr);
    if (osuEntry) {
        CHECK(zip.extractToMemory(*osuEntry, osu, &err));
        CHECK(osu == readFile(g_dataDir + "/test_map.osu"));
    }
    zip.close();

    // Full extraction into a temporary folder.
    char tmpl[] = "/tmp/3su_zip_test_XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    std::string dest = std::string(dir) + "/set";
    int progressCalls = 0;
    core::ExtractOptions opt;
    opt.progress = [&](int done, int total) {
        ++progressCalls;
        return done <= total;
    };
    auto makeDir = [](const std::string& p) { return mkdir(p.c_str(), 0755) == 0 || errno == EEXIST; };
    CHECK(core::extractArchive(g_dataDir + "/test_set.osz", dest, makeDir, opt, &err));
    CHECK(progressCalls == 4); // .osu, audio, sb/bg.txt, ../evil.txt (skipped); video skipped
    CHECK(readFile(dest + "/Artist - Title (Mapper) [Normal].osu") == osu);
    CHECK(readFile(dest + "/sb/bg.txt") == "hello storyboard");
    CHECK(readFile(dest + "/audio.mp3").size() == 3 + 256 * 8);
    std::FILE* evil = std::fopen((std::string(dir) + "/evil.txt").c_str(), "rb");
    CHECK(evil == nullptr);
    if (evil) std::fclose(evil);
    std::FILE* video = std::fopen((dest + "/video.mp4").c_str(), "rb");
    CHECK(video == nullptr);
    if (video) std::fclose(video);

    // A file that is not a zip.
    CHECK(!zip.open(g_dataDir + "/test_map.osu", &err));
    std::string cmd = std::string("rm -rf '") + dir + "'";
    CHECK(std::system(cmd.c_str()) == 0);
}

void testSettings() {
    std::printf("settings\n");
    platform::Settings a;
    a.audioOffsetMs = -35;
    a.musicVolume = 0.45f;
    a.mods = 0x123;
    a.lastSong = "sdmc:/3ds/3su/songs/x/y.osu";
    a.playfieldScalePercent = 60;
    a.showHitErrorMeter = false;
    a.showJudgementCounts = false;
    a.showHealthWhenNoFail = false;
    a.buttonsClick = false;
    platform::Settings b;
    b.parse(a.serialize());
    CHECK(b.audioOffsetMs == -35);
    CHECK_NEAR(b.musicVolume, 0.45, 1e-6);
    CHECK(b.mods == 0x123);
    CHECK(b.lastSong == a.lastSong);
    CHECK(b.playfieldScalePercent == 60);
    CHECK(!b.showHitErrorMeter && !b.showJudgementCounts && !b.showHealthWhenNoFail && !b.buttonsClick);
    platform::Settings c;
    c.parse("audio_offset_ms=9999\r\nplayfield_scale=10\nunknown=1\nmusic_volume=7\n");
    CHECK(c.audioOffsetMs == 300);
    CHECK(c.playfieldScalePercent == 50);
    CHECK_NEAR(c.musicVolume, 1.0, 1e-6);
}

void testImport() {
    std::printf("import\n");
    char tmpl[] = "/tmp/3su_import_test_XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    std::string songs = std::string(dir) + "/songs", imported = std::string(dir) + "/imported";
    mkdir(songs.c_str(), 0755);
    auto copy = [](const std::string& from, const std::string& to) {
        std::string data = readFile(from);
        std::FILE* f = std::fopen(to.c_str(), "wb");
        if (!f) return false;
        bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
        return std::fclose(f) == 0 && ok;
    };
    CHECK(copy(g_dataDir + "/test_set.osz", songs + "/123 Artist - Title.osz"));
    CHECK(copy(g_dataDir + "/test_map.osu", songs + "/broken.osz")); // not a zip
    int calls = 0;
    auto r = platform::importArchivesIn(songs, imported, [&](const platform::ImportProgress& p) {
        ++calls;
        return p.archive >= 1 && p.archive <= p.archives;
    });
    CHECK(r.imported == 1);
    CHECK(r.failed == 1);
    CHECK(calls > 2);
    CHECK(readFile(songs + "/123 Artist - Title/sb/bg.txt") == "hello storyboard");
    CHECK(readFile(imported + "/123 Artist - Title.osz").size() > 0);
    std::FILE* still = std::fopen((songs + "/broken.osz").c_str(), "rb"); // a failed archive stays put
    CHECK(still != nullptr);
    if (still) std::fclose(still);
    // Importing the same set again lands in a new folder.
    CHECK(copy(g_dataDir + "/test_set.osz", songs + "/123 Artist - Title.osz"));
    std::remove((songs + "/broken.osz").c_str());
    r = platform::importArchivesIn(songs, imported, nullptr);
    CHECK(r.imported == 1 && r.failed == 0);
    CHECK(readFile(songs + "/123 Artist - Title (2)/sb/bg.txt") == "hello storyboard");
    CHECK(readFile(imported + "/123 Artist - Title (2).osz").size() > 0);
    std::string cmd = std::string("rm -rf '") + dir + "'";
    CHECK(std::system(cmd.c_str()) == 0);
}

void testBpm() {
    std::printf("bpm\n");
    core::Beatmap m = loadTestMap();
    CHECK_NEAR(m.bpmMain, 120.0, 1e-9);
    std::string text =
        "osu file format v14\n[General]\nMode: 0\n[Difficulty]\nCircleSize:4\nOverallDifficulty:5\n"
        "SliderMultiplier:1\nSliderTickRate:1\n[TimingPoints]\n0,500,4,1,0,100,1,0\n5000,-50,4,1,0,100,0,0\n"
        "10000,400,4,1,0,100,1,0\n20000,300,4,1,0,100,1,0\n[HitObjects]\n100,100,1000,1,0\n100,100,12000,1,0\n";
    for (bool metaOnly : {false, true}) {
        core::Beatmap b;
        core::ParseOptions opt;
        opt.metadataOnly = metaOnly;
        CHECK(core::parseBeatmap(text, b, nullptr, opt));
        CHECK_NEAR(b.bpmMain, 120.0, 1e-9);
        CHECK_NEAR(b.bpmMin, 120.0, 1e-9);
        CHECK_NEAR(b.bpmMax, 150.0, 1e-9); // the 200 BPM point comes after the last object
        if (metaOnly) CHECK(b.timingPoints.empty());
    }
}

void testLibraryCache() {
    std::printf("library cache\n");
    core::Beatmap m;
    core::ParseOptions opt;
    opt.metadataOnly = true;
    CHECK(core::parseBeatmap(readFile(g_dataDir + "/test_map.osu"), m, nullptr, opt));
    m.title = "Tab\there";
    std::string line = platform::serializeCacheEntry("a/b.osu", 948, 12345, m);
    std::string path;
    long long size = 0, mtime = 0;
    core::Beatmap back;
    CHECK(platform::parseCacheEntry(line, path, size, mtime, back));
    CHECK(path == "a/b.osu" && size == 948 && mtime == 12345);
    CHECK(back.title == "Tab here");
    CHECK(back.artist == m.artist && back.version == m.version && back.audioFilename == m.audioFilename);
    CHECK(back.circleCount == m.circleCount && back.sliderCount == m.sliderCount);
    CHECK_NEAR(back.circleSize, m.circleSize, 1e-6);
    CHECK_NEAR(back.bpmMain, m.bpmMain, 1e-9);
    CHECK_NEAR(back.lastTimeMs, m.lastTimeMs, 1e-9);
    CHECK(!platform::parseCacheEntry("garbage", path, size, mtime, back));

    // Scan twice: the second scan reads the metadata from the cache.
    char tmpl[] = "/tmp/3su_scan_test_XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    std::string songs = std::string(dir) + "/songs", cache = std::string(dir) + "/library.cache";
    mkdir(songs.c_str(), 0755);
    mkdir((songs + "/set").c_str(), 0755);
    std::string osu = readFile(g_dataDir + "/test_map.osu");
    auto write = [](const std::string& p, const std::string& d) {
        std::FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) return;
        std::fwrite(d.data(), 1, d.size(), f);
        std::fclose(f);
    };
    write(songs + "/set/a.osu", osu);
    write(songs + "/set/mania.osu", "osu file format v14\n[General]\nMode: 3\n[HitObjects]\n64,192,1000,1,0\n");
    auto r1 = platform::scanSongsIn(songs, cache);
    CHECK(r1.songs.size() == 1 && r1.skipped == 1);
    std::string cached = readFile(cache);
    CHECK(cached.find("a.osu") != std::string::npos);
    // Change the cached title by hand: a cache hit must use it.
    std::string edited = cached;
    size_t at = edited.find("\t" + r1.songs[0].meta.title + "\t");
    CHECK(at != std::string::npos);
    if (at != std::string::npos) edited.replace(at + 1, r1.songs[0].meta.title.size(), "FromCache");
    write(cache, edited);
    auto r2 = platform::scanSongsIn(songs, cache);
    CHECK(r2.songs.size() == 1 && r2.skipped == 1);
    if (!r2.songs.empty()) CHECK(r2.songs[0].meta.title == "FromCache");
    // A changed file (different size) is parsed again.
    write(songs + "/set/a.osu", osu + "\n");
    auto r3 = platform::scanSongsIn(songs, cache);
    if (!r3.songs.empty()) CHECK(r3.songs[0].meta.title == r1.songs[0].meta.title);
    std::string cmd = std::string("rm -rf '") + dir + "'";
    CHECK(std::system(cmd.c_str()) == 0);
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) g_dataDir = argv[1];
    testParse();
    testMetadataOnly();
    testRejects();
    testSliders();
    testTicks();
    testCombos();
    testDifficulty();
    testAutoplay();
    testNoInput();
    testFail();
    testTiming();
    testSliderBreak();
    testSliderTailLeniency();
    testNoteLock();
    testSpinHistory();
    testHealth();
    testModSet();
    testApplyMods();
    testFailMods();
    testRelax();
    testHidden();
    testSanitize();
    testZip();
    testSettings();
    testImport();
    testBpm();
    testLibraryCache();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
