// Host-side tests for the portable core. Build with CMake (see README).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "beatmap.hpp"
#include "curve.hpp"
#include "difficulty.hpp"
#include "gameplay.hpp"
#include "hitsounds.hpp"
#include "image.hpp"
#include "pcm.hpp"
#include "storage.hpp"
#include "zip.hpp"
#include "storyboard.hpp"
#include "easing.hpp"
#include "mp4.hpp"
#include "skin_config.hpp"
#include "md5.hpp"
#include "json.hpp"
#include "listing.hpp"
#include "records.hpp"
#include "timestretch.hpp"
#include "triangles.hpp"
#include "netplay.hpp"
#include <deque>
#include <map>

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

    // Kiai flash: 500 ms beats from 0, kiai from 1000.
    core::Beatmap k;
    core::TimingPoint a, b;
    a.time = 0;
    a.beatLength = 500;
    b.time = 1000;
    b.beatLength = -100;
    b.uninherited = false;
    b.kiai = true;
    k.timingPoints = {a, b};
    CHECK(k.kiaiFlash(400) == 0.0f);                       // the flash for 500 starts at 420, no kiai there
    CHECK(k.kiaiFlash(950) > 0.0f && k.kiaiFlash(950) < 0.25f); // 1000's flash ramps up from 920
    CHECK_NEAR(k.kiaiFlash(1000), 0.25f, 1e-6);                  // full at the beat
    CHECK(k.kiaiFlash(1440) > 0.0f && k.kiaiFlash(1440) < 0.25f);
    CHECK(k.kiaiFlash(1419) > 0.0f && k.kiaiFlash(1419) < 0.05f); // nearly faded before the next beat
    core::Beatmap none;
    CHECK(none.kiaiFlash(1000) == 0.0f);

    // Triangles-skin circle triangles: stable per seed, rising, gone after a while.
    core::CircleTriangle t0[core::kCircleTriangles], t1[core::kCircleTriangles];
    int n0 = core::circleTriangles(7, 0, t0), n1 = core::circleTriangles(7, 0, t1);
    CHECK(n0 == n1 && n0 > 0 && n0 <= core::kCircleTriangles);
    CHECK(n0 > 0 && t0[0].v[0] == t1[0].v[0]);
    int later = core::circleTriangles(7, 500, t1);
    CHECK(later <= n0 && (later == 0 || t1[0].v[0].y <= t0[0].v[0].y));
    CHECK(core::circleTriangles(7, 60000, t1) == 0);
    // Clipping to a disc.
    core::Vec2 tri[3] = {{0, -20}, {-20, 20}, {20, 20}}, out[3 + 32];
    int clippedCount = core::clipToDisc(tri, 3, {0, 0}, 10, out);
    CHECK(clippedCount >= 3);
    for (int i = 0; i < clippedCount; ++i) CHECK(out[i].length() <= 10.1f);
    core::Vec2 small[3] = {{0, -1}, {-1, 1}, {1, 1}};
    CHECK(core::clipToDisc(small, 3, {0, 0}, 10, out) == 3 && out[0] == small[0]);
    core::Vec2 away[3] = {{50, 50}, {60, 50}, {55, 60}};
    CHECK(core::clipToDisc(away, 3, {0, 0}, 10, out) == 0);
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

    // Pathological sliders: lazer refuses over 9000 repeats; ticks stay bounded.
    auto slider = [](const std::string& repeats) {
        return "osu file format v14\n[Difficulty]\nSliderTickRate: 100000\n[TimingPoints]\n0,500,4,1,0,100,1,0\n"
               "[HitObjects]\n256,192,1000,2,0,L|500:192," + repeats + ",50\n";
    };
    CHECK(!core::parseBeatmap(slider("200000000"), m, &err));
    CHECK(err == "slider repeat count is way too high");
    core::ParseOptions meta;
    meta.metadataOnly = true;
    CHECK(!core::parseBeatmap(slider("9001"), m, &err, meta)); // the library skips it too
    CHECK(core::parseBeatmap(slider("9000"), m, &err));
    CHECK(m.objects.size() == 1 && m.objects[0].slides == 9000 && m.objects[0].ticks.size() <= 8192);
    CHECK(core::parseBeatmap(slider("100"), m, &err) && m.objects[0].ticks.size() <= 8192);
    // Absurd times must not overflow (UBSan in CI).
    CHECK(core::parseBeatmap("osu file format v14\n[TimingPoints]\n0,500,4,1,0,100,1,0\n[HitObjects]\n"
                             "256,192,-2147483649,1,0\n256,192,nan,1,0\n256,192,9000,1,0\n256,192,1000,8,0,99999999999\n", m, &err));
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
    int progressCalls = 0, fileCalls = 0;
    uint64_t lastBytes = 0, totalBytes = 0;
    bool monotonic = true;
    core::ExtractOptions opt;
    opt.bufferBytes = 1024; // small blocks: the 2 KiB audio file reports progress mid-file
    opt.progress = [&](const core::ExtractProgress& p) {
        ++progressCalls;
        monotonic = monotonic && p.bytes >= lastBytes && p.bytes <= p.totalBytes && p.files <= p.totalFiles;
        if (p.bytes == lastBytes) ++fileCalls;
        lastBytes = p.bytes;
        totalBytes = p.totalBytes;
        return true;
    };
    auto makeDir = [](const std::string& p) { return mkdir(p.c_str(), 0755) == 0 || errno == EEXIST; };
    CHECK(core::extractArchive(g_dataDir + "/test_set.osz", dest, makeDir, opt, &err));
    CHECK(fileCalls == 4); // .osu, audio, sb/bg.txt, ../evil.txt (skipped); video skipped
    CHECK(progressCalls > 6);
    CHECK(monotonic && lastBytes == totalBytes && totalBytes > 2048);
    CHECK(readFile(dest + "/Artist - Title (Mapper) [Normal].osu") == osu);
    CHECK(readFile(dest + "/sb/bg.txt") == "hello storyboard");
    CHECK(readFile(dest + "/audio.mp3").size() == 3 + 256 * 8);
    std::FILE* evil = std::fopen((std::string(dir) + "/evil.txt").c_str(), "rb");
    CHECK(evil == nullptr);
    if (evil) std::fclose(evil);
    std::FILE* video = std::fopen((dest + "/video.mp4").c_str(), "rb");
    CHECK(video == nullptr);
    if (video) std::fclose(video);
    // Asked to keep MP4 videos, the same archive extracts one more file.
    std::string dest2 = std::string(dir) + "/set2";
    core::ExtractOptions keep;
    keep.keepMp4Videos = true;
    CHECK(core::extractArchive(g_dataDir + "/test_set.osz", dest2, makeDir, keep, &err));
    video = std::fopen((dest2 + "/video.mp4").c_str(), "rb");
    CHECK(video != nullptr);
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
    a.effectVolume = 0.3f;
    a.mods = 0x123;
    a.lastSong = "sdmc:/3ds/3su/songs/x/y.osu";
    a.playfieldScalePercent = 60;
    a.showHitErrorMeter = false;
    a.showJudgementCounts = false;
    a.showHealthWhenNoFail = false;
    a.buttonsClick = false;
    a.padCursor = true;
    a.backgroundDimPercent = 35;
    a.backgroundBlurPercent = 60;
    a.showStoryboard = false;
    a.showVideo = false;
    a.skin = "user:My Skin";
    a.relayServer = "relay.example.net:4000";
    platform::Settings b;
    b.parse(a.serialize());
    CHECK(b.audioOffsetMs == -35);
    CHECK_NEAR(b.musicVolume, 0.45, 1e-6);
    CHECK_NEAR(b.effectVolume, 0.3, 1e-6);
    CHECK(b.mods == 0x123);
    CHECK(b.lastSong == a.lastSong);
    CHECK(b.playfieldScalePercent == 60);
    CHECK(!b.showHitErrorMeter && !b.showJudgementCounts && !b.showHealthWhenNoFail && !b.buttonsClick);
    CHECK(b.padCursor && !platform::Settings{}.padCursor);
    CHECK(b.backgroundDimPercent == 35 && b.backgroundBlurPercent == 60 && !b.showStoryboard && !b.showVideo);
    CHECK(b.skin == "user:My Skin" && b.relayServer == a.relayServer);
    platform::Settings defaults;
    CHECK(defaults.backgroundDimPercent == 70 && defaults.backgroundBlurPercent == 0 && defaults.showStoryboard && defaults.showVideo && defaults.skin == "argon" && defaults.relayServer.empty());
    platform::Settings clamped;
    clamped.parse("background_dim=250\nbackground_blur=-4\n");
    CHECK(clamped.backgroundDimPercent == 100 && clamped.backgroundBlurPercent == 0);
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
    // Skins: .osk in the skins folder and in the songs folder.
    std::string skins = std::string(dir) + "/skins";
    mkdir(skins.c_str(), 0755);
    CHECK(copy(g_dataDir + "/test_skin.osk", skins + "/Cool Skin.osk"));
    CHECK(copy(g_dataDir + "/test_skin.osk", songs + "/Other.osk"));
    int lastArchive = 0, total = 0;
    r = platform::importArchivesIn(songs, imported, [&](const platform::ImportProgress& p) {
        lastArchive = p.archive;
        total = p.archives;
        return true;
    }, false, skins);
    CHECK(r.imported == 2 && r.failed == 0);
    CHECK(lastArchive == 2 && total == 2);
    auto folders = platform::listSkinFoldersIn(skins);
    CHECK(folders.size() == 2 && folders[0] == "Cool Skin" && folders[1] == "Other");
    CHECK(platform::skinFolderPath(skins, "Cool Skin") == skins + "/Cool Skin/Wrapped Skin");
    CHECK(readFile(platform::skinFolderPath(skins, "Other") + "/skin.ini").find("Wrapped") != std::string::npos);
    CHECK(readFile(skins + "/imported/Cool Skin.osk").size() > 0);
    CHECK(readFile(imported + "/Other.osk").size() > 0);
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

void testHitSounds() {
    std::printf("hit sounds\n");
    const char* osu =
        "osu file format v14\n[General]\nSampleSet: Soft\n[Difficulty]\nSliderMultiplier:1.4\nSliderTickRate:1\n"
        "[TimingPoints]\n0,500,4\n2000,-100,4,3,2,40,0,0\n"
        "[HitObjects]\n"
        "100,100,1000,1,0,0:0:0:0:\n"           // plain: soft hitnormal (General default)
        "100,100,1100,1,10,1:0:0:0:\n"          // whistle+clap, normal bank, additions inherit normal
        "100,100,1200,1,4,0:3:0:70:\n"          // finish from the drum bank, volume 70
        "100,100,2000,1,0,0:0:0:0:\n"           // timing point at 2000: drum, index 2, volume 40
        "100,100,2500,1,8,0:0:0:0:shot.wav\n"   // explicit file
        "100,100,3000,2,0,L|300:100,2,200,2|0|4,1:0|0:0|3:2,0:0:0:0:\n";
    core::Beatmap m;
    std::string err;
    CHECK(core::parseBeatmap(osu, m, &err));
    if (m.objects.size() != 6) {
        CHECK(m.objects.size() == 6);
        return;
    }
    CHECK(m.timingPoints[0].sampleSet == 2); // default from [General]
    auto a = core::hitSamples(m, m.objects[0]);
    CHECK(a.size() == 1 && a[0].name == "soft-hitnormal" && a[0].volume == 100 && a[0].index == 0);
    CHECK(core::beatmapSampleFiles(a[0]).empty()); // index 0: skin/default only
    auto b = core::hitSamples(m, m.objects[1]);
    CHECK(b.size() == 3 && b[0].name == "normal-hitnormal" && b[1].name == "normal-hitwhistle" && b[2].name == "normal-hitclap");
    auto c = core::hitSamples(m, m.objects[2]);
    CHECK(c.size() == 2 && c[0].name == "soft-hitnormal" && c[1].name == "drum-hitfinish" && c[1].volume == 70);
    auto d = core::hitSamples(m, m.objects[3]);
    CHECK(d.size() == 1 && d[0].name == "drum-hitnormal" && d[0].index == 2 && d[0].volume == 40);
    auto files = core::beatmapSampleFiles(d[0]);
    CHECK(files.size() == 3 && files[0] == "drum-hitnormal2.wav" && files[1] == "drum-hitnormal2.ogg");
    auto e = core::hitSamples(m, m.objects[4]);
    CHECK(e.size() == 1 && e[0].filename == "shot.wav");
    CHECK(core::beatmapSampleFiles(e[0]).size() == 1);
    const auto& sl = m.objects[5];
    CHECK(sl.edges.size() == 3);
    auto h0 = core::hitSamples(m, sl, 0);
    CHECK(h0.size() == 2 && h0[0].name == "normal-hitnormal" && h0[1].name == "normal-hitwhistle");
    auto h1 = core::hitSamples(m, sl, 1);
    CHECK(h1.size() == 1 && h1[0].name == "drum-hitnormal");
    auto h2 = core::hitSamples(m, sl, 2);
    CHECK(h2.size() == 2 && h2[0].name == "drum-hitnormal" && h2[1].name == "soft-hitfinish");
    CHECK(core::sliderTickSample(m, sl, sl.time + 100).name == "drum-slidertick");
    CHECK(std::string(core::bankName(9)) == "normal");
}

std::string wavBytes(int format, int channels, int rate, int bits, const std::string& data, bool extensible = false) {
    auto le = [](uint32_t v, int n) {
        std::string s;
        for (int i = 0; i < n; ++i) s += static_cast<char>((v >> (8 * i)) & 0xFF);
        return s;
    };
    int align = channels * bits / 8;
    std::string fmt = le(extensible ? 0xFFFE : static_cast<uint32_t>(format), 2) + le(static_cast<uint32_t>(channels), 2) +
                      le(static_cast<uint32_t>(rate), 4) + le(static_cast<uint32_t>(rate * align), 4) +
                      le(static_cast<uint32_t>(align), 2) + le(static_cast<uint32_t>(bits), 2);
    if (extensible) fmt += le(22, 2) + le(static_cast<uint32_t>(bits), 2) + le(3, 4) + le(static_cast<uint32_t>(format), 2) + std::string(14, '\0');
    std::string body = "WAVE" + std::string("fmt ") + le(static_cast<uint32_t>(fmt.size()), 4) + fmt +
                       "LIST" + le(3, 4) + "abc" + std::string(1, '\0') + // odd chunk with pad byte
                       "data" + le(static_cast<uint32_t>(data.size()), 4) + data;
    return "RIFF" + le(static_cast<uint32_t>(body.size()), 4) + body;
}

void testWav() {
    std::printf("wav\n");
    core::PcmSample p;
    std::string err;
    std::string s16 = std::string("\x00\x40\x00\xC0", 4); // 16384, -16384
    CHECK(core::parseWav(wavBytes(1, 1, 22050, 16, s16), p, &err));
    CHECK(p.rate == 22050 && p.channels == 1 && p.data.size() == 2 && p.data[0] == 16384 && p.data[1] == -16384);
    CHECK(core::parseWav(wavBytes(1, 2, 44100, 8, std::string("\x80\xFF\x00\x80", 4)), p));
    CHECK(p.channels == 2 && p.frames() == 2 && p.data[0] == 0 && p.data[1] == 127 * 256 && p.data[2] == -32768);
    float f[2] = {0.5f, -2.0f};
    CHECK(core::parseWav(wavBytes(3, 1, 48000, 32, std::string(reinterpret_cast<char*>(f), 8), true), p));
    CHECK(p.data.size() == 2 && std::abs(p.data[0] - 16383) <= 1 && p.data[1] == -32768);
    std::string s24 = std::string("\x00\x00\x40\x00\x00\xC0", 6);
    CHECK(core::parseWav(wavBytes(1, 1, 44100, 24, s24), p));
    CHECK(p.data.size() == 2 && p.data[0] == 16384 && p.data[1] == -16384);
    // Four channels mix down to stereo.
    std::string quad = std::string("\x00\x10\x00\x20\x00\x10\x00\x20", 8);
    CHECK(core::parseWav(wavBytes(1, 4, 44100, 16, quad), p));
    CHECK(p.channels == 2 && p.data.size() == 2 && p.data[0] == 0x1000 && p.data[1] == 0x2000);
    CHECK(!core::parseWav("RIFF", p, &err));
    CHECK(!core::parseWav(wavBytes(2, 1, 44100, 4, "xx"), p, &err)); // ADPCM
    // Truncated data still yields the whole frames that are there.
    std::string w = wavBytes(1, 1, 44100, 16, std::string("\x01\x00\x02\x00\x03\x00", 6));
    CHECK(core::parseWav(w.substr(0, w.size() - 3), p) && p.data.size() == 1);
}

void testDefaultSounds() {
    std::printf("default sounds\n");
    const char* names[] = {"normal-hitnormal", "soft-hitwhistle", "drum-hitfinish", "normal-hitclap", "soft-slidertick",
                           "spinnerbonus", "combobreak", "menu-select", "menu-hover", "menu-confirm", "menu-back"};
    for (const char* n : names) {
        core::PcmSample p;
        bool ok = core::synthesizeDefault(n, p);
        CHECK(ok);
        int peak = 0;
        for (int16_t v : p.data) peak = std::max(peak, std::abs(static_cast<int>(v)));
        CHECK(p.rate == 44100 && p.channels == 1 && p.frames() > 1000 && p.frames() < 44100);
        CHECK(peak > 3000 && peak <= 32767);
        CHECK(std::abs(p.data[0]) < 100); // fades in, no click
    }
    core::PcmSample p;
    CHECK(!core::synthesizeDefault("normal-nonsense", p));
}

void testImage() {
    std::printf("image\n");
    // 8x4 source: left half red, right half blue. Cover into 2x2 crops the sides.
    std::vector<uint8_t> src(8 * 4 * 3, 0);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x) {
            uint8_t* p = &src[static_cast<size_t>(y * 8 + x) * 3];
            if (x < 4) p[0] = 200; else p[2] = 100;
        }
    core::RgbImage a = core::scaleCover(src.data(), 8, 4, 2, 2);
    CHECK(a.width == 2 && a.height == 2 && a.rgb.size() == 12);
    CHECK(a.rgb[0] == 200 && a.rgb[2] == 0);  // top-left from the red half
    CHECK(a.rgb[3] == 0 && a.rgb[5] == 100);  // top-right from the blue half
    // Shrinking averages: 2x2 of grey 0 and 100 into 1x1 gives 50.
    std::vector<uint8_t> g = {0, 0, 0, 100, 100, 100, 0, 0, 0, 100, 100, 100};
    core::RgbImage b = core::scaleCover(g.data(), 2, 2, 1, 1);
    CHECK(b.rgb.size() == 3 && b.rgb[0] == 50);
    // Enlarging a flat image keeps the colour.
    std::vector<uint8_t> flat(3 * 3 * 3, 77);
    core::RgbImage c = core::scaleCover(flat.data(), 3, 3, 10, 6);
    bool allFlat = true;
    for (uint8_t v : c.rgb) allFlat = allFlat && v == 77;
    CHECK(c.width == 10 && c.height == 6 && allFlat);
    CHECK(core::scaleCover(nullptr, 1, 1, 1, 1).rgb.empty());

    CHECK(core::decodeScaleDenominator(1920, 1080, 400, 240) == 4);
    CHECK(core::decodeScaleDenominator(1366, 768, 400, 240) == 2);
    CHECK(core::decodeScaleDenominator(400, 240, 400, 240) == 1);
    CHECK(core::decodeScaleDenominator(8000, 8000, 400, 240) == 8);

    CHECK(core::tiledIndex(0, 0, 512) == 0);
    CHECK(core::tiledIndex(1, 0, 512) == 1);
    CHECK(core::tiledIndex(0, 1, 512) == 2);
    CHECK(core::tiledIndex(1, 1, 512) == 3);
    CHECK(core::tiledIndex(2, 0, 512) == 4);
    CHECK(core::tiledIndex(7, 7, 512) == 63);
    CHECK(core::tiledIndex(8, 0, 512) == 64);
    CHECK(core::tiledIndex(0, 8, 512) == 64 * 64);
    std::vector<uint16_t> tex(16 * 8, 0xFFFF);
    core::RgbImage px;
    px.width = 9;
    px.height = 1;
    px.rgb.assign(27, 0);
    px.rgb[24] = 255; // pixel (8, 0) pure red
    core::tileRgb565(px, 16, 8, tex.data());
    CHECK(tex[core::tiledIndex(8, 0, 16)] == 0xF800);
    CHECK(tex[0] == 0 && tex[core::tiledIndex(15, 7, 16)] == 0);

    // RGBA: a 4x2 image, left half opaque red, right half transparent green.
    core::RgbaImage ra;
    ra.width = 4;
    ra.height = 2;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 4; ++x) {
            if (x < 2) ra.rgba.insert(ra.rgba.end(), {255, 0, 0, 255});
            else ra.rgba.insert(ra.rgba.end(), {0, 255, 0, 0});
        }
    core::RgbaImage rs = core::shrinkRgba(ra, 2);
    CHECK(rs.width == 2 && rs.height == 1 && rs.rgba.size() == 8);
    CHECK(rs.rgba[0] == 255 && rs.rgba[1] == 0 && rs.rgba[3] == 255);
    CHECK(rs.rgba[7] == 0);
    // Half-transparent mix keeps the opaque colour, not a darkened one.
    core::RgbaImage mix;
    mix.width = 2;
    mix.height = 1;
    mix.rgba = {200, 100, 50, 255, 0, 0, 0, 0};
    core::RgbaImage ms = core::shrinkRgba(mix, 1);
    CHECK(ms.width == 1 && ms.rgba[0] == 200 && ms.rgba[1] == 100 && ms.rgba[2] == 50 && ms.rgba[3] == 128);
    CHECK(core::shrinkRgba(ra, 8).width == 4);
    CHECK(core::textureSide(1) == 8 && core::textureSide(8) == 8 && core::textureSide(9) == 16 && core::textureSide(128) == 128);
    std::vector<uint32_t> t32(8 * 8, 0xFFFFFFFF);
    core::tileRgba8(rs, 8, 8, t32.data());
    CHECK(t32[0] == 0xFF0000FF);
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&t32[0]);
    CHECK(bytes[0] == 0xFF && bytes[3] == 0xFF && bytes[1] == 0 && bytes[2] == 0); // A, B, G, R
    CHECK(t32[core::tiledIndex(7, 7, 8)] == 0);

    core::RgbaImage bl;
    bl.width = 3;
    bl.height = 1;
    bl.rgba = {10, 20, 30, 255, 0, 0, 0, 0, 0, 0, 0, 0};
    core::bleedTransparent(bl, 1);
    CHECK(bl.rgba[4] == 10 && bl.rgba[6] == 30 && bl.rgba[7] == 0); // colour spread, still transparent
    CHECK(bl.rgba[8] == 0);                                         // two away: needs a second pass
    core::bleedTransparent(bl, 2);
    CHECK(bl.rgba[8] == 10 && bl.rgba[11] == 0);
}

void testTile565() {
    std::printf("tile 565\n");
    std::vector<uint16_t> src(10 * 3);
    for (size_t i = 0; i < src.size(); ++i) src[i] = static_cast<uint16_t>(i + 1);
    std::vector<uint16_t> tex(16 * 8, 0xBEEF);
    core::tile565Raster(src.data(), 9, 3, 10, 16, 8, tex.data()); // stride 10, only 9 used
    CHECK(tex[core::tiledIndex(0, 0, 16)] == 1);
    CHECK(tex[core::tiledIndex(8, 0, 16)] == 9);
    CHECK(tex[core::tiledIndex(8, 2, 16)] == 29);
    CHECK(tex[core::tiledIndex(9, 0, 16)] == 0xBEEF); // column 9 is past the width
    CHECK(tex[core::tiledIndex(0, 3, 16)] == 0xBEEF);
}

void testBlur() {
    std::printf("blur\n");
    core::RgbImage img;
    img.width = 9;
    img.height = 5;
    img.rgb.assign(static_cast<size_t>(9 * 5 * 3), 0);
    for (int y = 0; y < 5; ++y) img.rgb[static_cast<size_t>((y * 9 + 4) * 3)] = 255; // a red vertical line
    core::RgbImage same = img;
    core::blurRgb(same, 0);
    CHECK(same.rgb == img.rgb);
    core::blurRgb(img, 1);
    int centre = img.rgb[static_cast<size_t>((2 * 9 + 4) * 3)];
    int side = img.rgb[static_cast<size_t>((2 * 9 + 3) * 3)];
    int far = img.rgb[static_cast<size_t>((2 * 9 + 0) * 3)];
    CHECK(centre < 255 && centre > side && side > far);
    CHECK(img.rgb[static_cast<size_t>((2 * 9 + 4) * 3 + 1)] == 0); // green untouched
    // Flat images stay flat; the total stays about the same.
    core::RgbImage flat;
    flat.width = 4;
    flat.height = 4;
    flat.rgb.assign(48, 90);
    core::blurRgb(flat, 3);
    bool allSame = true;
    for (uint8_t v : flat.rgb) allSame = allSame && v == 90;
    CHECK(allSame);
}

void testBundledSounds() {
    std::printf("bundled sounds\n");
    std::string root = g_dataDir + "/../../resources/osu-resources/";
    const char* names[] = {"normal-hitnormal", "soft-hitwhistle", "drum-hitfinish", "normal-hitclap", "soft-slidertick",
                           "drum-slidertick", "spinnerbonus", "failsound", "menu-select", "menu-hover", "menu-confirm",
                           "menu-back", "rank-pass", "rank-fail"};
    for (const char* n : names) {
        std::string path = core::bundledSoundPath(n);
        CHECK(!path.empty());
        core::PcmSample p;
        std::string err;
        bool ok = core::parseWav(readFile(root + path), p, &err);
        if (!ok) std::printf("  %s: %s\n", path.c_str(), err.c_str());
        CHECK(ok && p.frames() > 100 && p.channels >= 1 && p.channels <= 2);
    }
    CHECK(core::bundledSoundPath("combobreak") == "Samples/Gameplay/combobreak.mp3");
    CHECK(!readFile(root + "Samples/Gameplay/combobreak.mp3").empty());
    CHECK(core::bundledSoundPath("menu-nonsense").empty());
}

void testEasing() {
    std::printf("easing\n");
    for (int e = 0; e <= 35; ++e) {
        CHECK(std::fabs(core::applyEasing(e, 0.0)) < 1e-9);
        CHECK(std::fabs(core::applyEasing(e, 1.0) - 1.0) < 1e-9);
        // Curves meet their end points from inside too (offset-corrected ones).
        CHECK(std::fabs(core::applyEasing(e, 1e-9)) < 1e-3);
        CHECK(std::fabs(core::applyEasing(e, 1.0 - 1e-9) - 1.0) < 1e-3);
    }
    CHECK(std::fabs(core::applyEasing(0, 0.25) - 0.25) < 1e-9);
    CHECK(std::fabs(core::applyEasing(3, 0.5) - 0.25) < 1e-9);   // InQuad
    CHECK(std::fabs(core::applyEasing(4, 0.5) - 0.75) < 1e-9);   // OutQuad
    CHECK(std::fabs(core::applyEasing(17, 0.5) - 0.5) < 1e-9);   // InOutSine
    CHECK(core::applyEasing(29, 0.2) < 0.0);                     // InBack dips below 0
    CHECK(core::applyEasing(30, 0.8) > 1.0);                     // OutBack overshoots
    CHECK(std::fabs(core::applyEasing(33, 1.0 / 2.75) - 1.0) < 1e-9); // OutBounce's first landing
}

void testStoryboardScheduling() {
    std::printf("storyboard scheduling\n");
    const char* osb =
        "[Events]\n"
        "Sprite,Background,Centre,\"a.png\",0,0\n"
        " F,0,0,1000,1,1\n"
        "Sprite,Foreground,Centre,\"B.png\",0,0\n"
        " S,0,500,1500,0.5,2\n"
        " V,0,500,1500,1,1,0.5,3\n"
        "Sprite,Foreground,Centre,\"a.png\",0,0\n"
        " F,0,2000,3000,1,1\n"
        "Animation,Foreground,Centre,\"f.png\",0,0,2,100\n"
        " F,0,200,300,1,1\n";
    core::Storyboard sb;
    core::parseStoryboard(osb, sb);
    core::finalizeStoryboard(sb);
    CHECK(sb.sprites.size() == 4);
    if (sb.sprites.size() != 4) return;
    CHECK(core::maxDrawScale(sb.sprites[0]) == 1.0f && std::fabs(core::maxDrawScale(sb.sprites[1]) - 6.0f) < 1e-4f);
    auto uses = core::imageUses(sb);
    CHECK(uses.size() == 4); // a.png, f0.png, f1.png, B.png
    if (uses.size() == 4) {
        CHECK(uses[0].path == "a.png" && uses[0].first == 0 && uses[0].last == 3000);
        CHECK(uses[1].path == "f0.png" && uses[2].path == "f1.png" && uses[3].path == "B.png");
        CHECK(std::fabs(uses[3].scale - 6.0f) < 1e-4f && uses[3].first == 500);
    }
    core::SbActiveSet act;
    auto ids = [&](double t) { return act.at(sb, t); };
    CHECK((ids(0) == std::vector<uint32_t>{0}));
    CHECK((ids(600) == std::vector<uint32_t>{0, 1}));
    CHECK((ids(1200) == std::vector<uint32_t>{1}));
    CHECK((ids(1190) == std::vector<uint32_t>{1}));   // small step back: kept as is
    CHECK((ids(250) == std::vector<uint32_t>{0, 3})); // big step back: rebuilt
    CHECK((ids(2500) == std::vector<uint32_t>{2}));
    CHECK(ids(4000).empty());

    core::RgbaImage px{2, 1, {255, 0, 0, 255, 0, 255, 0, 255}};
    std::vector<uint16_t> t16(64);
    CHECK(core::tileRgba16(px, 8, 8, t16.data()) && t16[0] == 0xF800 && t16[1] == 0x07E0);
    px.rgba[3] = 0x80;
    CHECK(!core::tileRgba16(px, 8, 8, t16.data()) && t16[0] == 0xF008 && t16[1] == 0x0F0F);
}

void testStoryboard() {
    std::printf("storyboard\n");
    const char* osb =
        "[Variables]\r\n"
        "$c=Centre\r\n"
        "[Events]\r\n"
        "//Storyboard Layer 0 (Background)\r\n"
        "Sprite,Background,$c,\"sb\\bg.jpg\",320,240\r\n"
        " F,0,1000,2000,0,1\r\n"
        " M,1,1000,2000,0,0,100,200\r\n"
        " S,0,1000,,0.5\r\n"
        " R,0,0,1000,0,1.5\r\n"
        " C,0,0,1000,255,0,0,0,0,255\r\n"
        " P,0,1500,1500,A\r\n"
        " P,0,0,500,H\r\n"
        "Animation,Foreground,TopLeft,\"anim.png\",10,20,3,100,LoopOnce\r\n"
        " F,0,0,0,1\r\n"
        "Sprite,Overlay,BottomRight,\"loop.png\",0,0\r\n"
        " L,1000,3\r\n"
        "  F,0,0,100,0,1\r\n"
        "  F,0,100,200,1,0\r\n"
        "Sprite,Pass,Centre,\"trig.png\",0,0\r\n"
        " F,0,0,100,1\r\n"
        " T,HitSoundClap,0,5000\r\n"
        "  F,0,0,100,0\r\n"
        "Sprite,Foreground,Centre,\"bad.png\",x,0\r\n"
        " F,0,0,100,1\r\n"
        "Sprite,Foreground,Centre,\"lead.png\",0,0\r\n"
        " F,0,0,500,0\r\n"
        " F,0,3000,3100,0,1\r\n"
        "Sample,1234,Foreground,\"s.wav\",60\r\n"
        "Video,-50,\"clip.mp4\"\r\n";
    core::Storyboard sb;
    core::parseStoryboard(osb, sb);
    core::finalizeStoryboard(sb);
    CHECK(sb.sprites.size() == 5); // "bad.png" is dropped
    if (sb.sprites.size() != 5) return;
    const core::SbSprite& a = sb.sprites[0];
    CHECK(a.layer == core::SbLayer::Background && a.origin == core::SbOrigin::Centre && a.path == "sb/bg.jpg");
    CHECK(a.startTime == 1000.0 && a.endTime == 2000.0); // life starts at the first visible fade
    core::SbState st = core::evaluate(a, 500);
    CHECK(st.alpha == 0.0f);                 // before the first F: its start value
    CHECK(st.x == 0.0f && st.y == 0.0f);     // before the first M: its start value
    CHECK(std::fabs(st.rotation - 0.75f) < 1e-4f);
    CHECK(std::fabs(st.colour.r - 0.5f) < 1e-3f && std::fabs(st.colour.b - 0.5f) < 1e-3f);
    CHECK(!st.flipH && st.additive); // ranged flip ended at 500; zero-length P applies from the start (lazer)
    CHECK(core::evaluate(a, 250).flipH);
    st = core::evaluate(a, 1500);
    CHECK(std::fabs(st.alpha - 0.5f) < 1e-4f);
    CHECK(std::fabs(st.x - 50.0f) > 1.0f && st.x > 50.0f); // easing 1 = Out: ahead of linear
    CHECK(st.scaleX == 0.5f && st.scaleY == 0.5f);         // empty end time means start time
    CHECK(st.additive && !st.flipH);                        // zero-length P stays; ranged P ends
    st = core::evaluate(a, 5000);
    CHECK(st.alpha == 1.0f && st.x == 100.0f && st.y == 200.0f && st.additive);

    const core::SbSprite& anim = sb.sprites[1];
    CHECK(anim.frameCount == 3 && anim.loopOnce && anim.frameDelay == 100.0);
    CHECK(core::animationFrame(anim, 0) == 0 && core::animationFrame(anim, 150) == 1 && core::animationFrame(anim, 900) == 2);
    CHECK(core::animationFramePath("sb/anim.png", 2) == "sb/anim2.png");
    CHECK(core::animationFramePath("noext", 1) == "noext1");

    const core::SbSprite& loop = sb.sprites[2];
    CHECK(loop.startTime == 1000.0 && loop.endTime == 1600.0);
    CHECK(loop.tracks.alpha.cmds.size() == 6);
    CHECK(std::fabs(core::evaluate(loop, 1350).alpha - 0.5f) < 1e-4f); // second iteration, fading in
    CHECK(core::evaluate(loop, 1450).alpha > 0.4f);

    const core::SbSprite& trig = sb.sprites[3];
    CHECK(trig.tracks.alpha.cmds.size() == 1); // trigger commands stay out of the sprite's own tracks
    CHECK(trig.triggers.size() == 1 && trig.triggers[0].name == "HitSoundClap" && trig.triggers[0].end == 5000);
    const core::SbSprite& lead = sb.sprites[4];
    CHECK(lead.startTime == 3000.0); // leading 0 -> 0 fade does not start its life

    CHECK(sb.samples.size() == 1 && sb.samples[0].time == 1234 && sb.samples[0].volume == 60);
    CHECK(sb.videoPath == "clip.mp4" && sb.videoOffset == -50);
    CHECK(core::storyboardUsesFile(sb, "SB\\BG.jpg"));
    CHECK(!core::storyboardUsesFile(sb, "other.jpg"));
    float fx, fy;
    core::originOffset(core::SbOrigin::BottomCentre, fx, fy);
    CHECK(fx == 0.5f && fy == 1.0f);

    // Old format animation delays, and widescreen from [General].
    core::Storyboard old;
    core::parseStoryboard("[General]\nWidescreenStoryboard: 1\n[Events]\nAnimation,Foreground,Centre,a.png,0,0,2,100\n F,0,0,10,1\n", old, 5);
    core::finalizeStoryboard(old);
    CHECK(old.widescreen && old.sprites.size() == 1);
    CHECK(!old.sprites.empty() && std::fabs(old.sprites[0].frameDelay - 2 * 1.186 * 1000 / 60.0) < 1e-6);
    // A huge loop is capped.
    core::Storyboard big;
    core::parseStoryboard("[Events]\nSprite,Foreground,Centre,a.png,0,0\n L,0,1000000\n  F,0,0,10,1\n", big);
    core::finalizeStoryboard(big);
    CHECK(!big.sprites.empty() && big.sprites[0].tracks.alpha.cmds.size() <= 20000);
    CHECK(!big.sprites.empty() && big.sprites[0].endTime == 10.0 * 1000000);

    // Trigger groups (lazer's StoryboardTriggerController).
    core::Storyboard tg;
    core::parseStoryboard("[Events]\nSprite,Foreground,Centre,a.png,0,0\n F,0,0,10000,1\n T,Failing\n  F,0,0,100,0.5\n"
                          " T,HitObjectHit,1000,2000\n  F,0,0,100,1,0\n F,0,3000,3000,0.8\n",
                          tg);
    core::finalizeStoryboard(tg);
    CHECK(tg.sprites.size() == 1);
    if (tg.sprites.size() == 1) {
        core::SbSprite& s = tg.sprites[0];
        CHECK(s.triggers.size() == 2 && s.tracks.alpha.cmds.size() == 2);
        CHECK_NEAR(core::evaluate(s, 500).alpha, 1.0f, 1e-6);
        core::fireTriggers(tg, "HitObjectHit", 500); // before its range: nothing
        core::fireTriggers(tg, "HitObjectHit", 1500);
        CHECK(s.fired.size() == 1);
        CHECK_NEAR(core::evaluate(s, 1400).alpha, 1.0f, 1e-6); // not fired yet at 1400
        CHECK_NEAR(core::evaluate(s, 1550).alpha, 0.5f, 1e-5);   // halfway through its fade
        CHECK_NEAR(core::evaluate(s, 2500).alpha, 0.0f, 1e-6);   // holds the end value
        CHECK_NEAR(core::evaluate(s, 3500).alpha, 0.8f, 1e-6);   // a later sprite command takes over
        core::fireTriggers(tg, "Failing", 4000);
        CHECK_NEAR(core::evaluate(s, 4200).alpha, 0.5f, 1e-6);
        for (int i = 0; i < 20; ++i) core::fireTriggers(tg, "Failing", 5000 + i);
        CHECK(s.fired.size() <= 8);
        core::clearFiredTriggers(tg);
        CHECK(s.fired.empty() && std::fabs(core::evaluate(s, 4200).alpha - 0.8f) < 1e-6);
    }
    // HitSound trigger names against played samples.
    auto req = [](const char* name, int index) {
        core::SampleRequest r;
        r.name = name;
        r.index = index;
        return r;
    };
    std::vector<core::SampleRequest> softClap = {req("soft-hitnormal", 1), req("drum-hitclap", 1)};
    CHECK(core::hitSoundTriggerMatches("HitSound", softClap));
    CHECK(core::hitSoundTriggerMatches("HitSoundClap", softClap));
    CHECK(core::hitSoundTriggerMatches("hitsoundsoft", softClap));
    CHECK(!core::hitSoundTriggerMatches("HitSoundNormal", softClap));
    CHECK(!core::hitSoundTriggerMatches("HitSoundWhistle", softClap));
    CHECK(core::hitSoundTriggerMatches("HitSoundDrumClap", softClap));     // one bank: the addition's
    CHECK(!core::hitSoundTriggerMatches("HitSoundSoftClap", softClap));
    CHECK(core::hitSoundTriggerMatches("HitSoundSoftDrumClap", softClap)); // normal bank, addition bank
    CHECK(core::hitSoundTriggerMatches("HitSoundAllDrum", softClap));
    CHECK(!core::hitSoundTriggerMatches("HitSoundClap2", softClap));
    CHECK(core::hitSoundTriggerMatches("HitSoundClap2", {req("soft-hitnormal", 2), req("soft-hitclap", 2)}));
    CHECK(!core::hitSoundTriggerMatches("HitSoundClapX", softClap));
    CHECK(!core::hitSoundTriggerMatches("Passing", softClap));
}

core::Mp4Read memoryReader(const std::string& bytes) {
    return [&bytes](uint64_t off, void* buf, size_t n) {
        if (off > bytes.size() || n > bytes.size() - off) return false;
        std::memcpy(buf, bytes.data() + off, n);
        return true;
    };
}

void testMp4() {
    std::printf("mp4\n");
    // Expected values are what ffprobe reports for these files.
    std::string base = readFile(g_dataDir + "/video_baseline.mp4");
    core::Mp4Video v;
    std::string err;
    CHECK(core::parseMp4(memoryReader(base), base.size(), v, &err));
    if (!err.empty()) std::printf("  %s\n", err.c_str());
    CHECK(v.width == 64 && v.height == 48 && v.nalLengthSize == 4);
    CHECK(v.sps.size() == 1 && v.pps.size() == 1 && !v.sps.empty() && (v.sps[0][0] & 0x1F) == 7);
    CHECK(v.samples.size() == 10);
    if (v.samples.size() == 10) {
        CHECK(v.samples[0].offset == 48 && v.samples[0].size == 1341 && v.samples[0].keyframe);
        CHECK(v.samples[1].offset == 1389 && v.samples[1].size == 89 && !v.samples[1].keyframe);
        CHECK(v.samples[5].keyframe && v.samples[5].offset == 1804);
        CHECK(std::fabs(v.samples[3].ptsMs - 300.0) < 0.01 && std::fabs(v.samples[3].dtsMs - 300.0) < 0.01);
        CHECK(core::keyframeBefore(v, 450.0) == 0 && core::keyframeBefore(v, 700.0) == 5);
        // Each sample is a run of length-prefixed NAL units that fills it.
        auto nals = core::splitNalUnits(reinterpret_cast<const uint8_t*>(base.data() + v.samples[0].offset),
                                        v.samples[0].size, v.nalLengthSize);
        size_t covered = 0;
        bool idr = false;
        for (auto& [o, n] : nals) {
            covered += n + 4;
            idr = idr || (static_cast<uint8_t>(base[v.samples[0].offset + o]) & 0x1F) == 5;
        }
        CHECK(!nals.empty() && covered == v.samples[0].size && idr);
    }
    CHECK(std::fabs(v.durationMs - 1000.0) < 1.0);

    std::string bf = readFile(g_dataDir + "/video_bframes.mp4");
    CHECK(core::parseMp4(memoryReader(bf), bf.size(), v, &err));
    CHECK(v.samples.size() == 10);
    if (v.samples.size() == 10) {
        // B-frames: decode order differs from presentation order; the edit
        // list moves the first frame to 0.
        CHECK(std::fabs(v.samples[0].ptsMs) < 0.01 && std::fabs(v.samples[0].dtsMs + 200.0) < 0.01);
        CHECK(std::fabs(v.samples[1].ptsMs - 300.0) < 0.01 && std::fabs(v.samples[2].ptsMs - 100.0) < 0.01);
        CHECK(v.samples[2].offset == 1592 && v.samples[2].size == 12);
        auto order = core::presentationTimes(v);
        bool sorted = true;
        for (size_t i = 0; i < order.size(); ++i) sorted = sorted && std::fabs(order[i] - 100.0 * static_cast<double>(i)) < 0.01;
        CHECK(sorted);
    }

    // Broken input is refused, not trusted.
    CHECK(!core::parseMp4(memoryReader(base), 100, v, &err));
    std::string cut = base.substr(0, base.size() / 2);
    CHECK(!core::parseMp4(memoryReader(cut), cut.size(), v, &err) || v.samples.empty());
    std::string junk(64, '\xff');
    CHECK(!core::parseMp4(memoryReader(junk), junk.size(), v, &err));
    const uint8_t badNal[] = {0, 0, 0, 9, 1, 2};
    CHECK(core::splitNalUnits(badNal, sizeof(badNal), 4).empty());
}

} // namespace

void testSkinConfig() {
    std::printf("skin config\n");
    using core::SkinKind;
    CHECK(core::parseSkinChoice("").kind == SkinKind::Argon);
    CHECK(core::parseSkinChoice("argon-pro").kind == SkinKind::ArgonPro);
    CHECK(core::parseSkinChoice("triangles").kind == SkinKind::Triangles);
    CHECK(core::parseSkinChoice("classic").kind == SkinKind::Classic);
    core::SkinChoice u = core::parseSkinChoice("user:My Skin");
    CHECK(u.kind == SkinKind::User && u.userFolder == "My Skin");
    CHECK(core::skinChoiceValue(u) == "user:My Skin");
    CHECK(core::parseSkinChoice("user:../x").kind == SkinKind::Argon);
    CHECK(core::parseSkinChoice("user:a/b").kind == SkinKind::Argon);
    CHECK(core::parseSkinChoice("user:").kind == SkinKind::Argon);
    for (const char* v : {"argon", "argon-pro", "triangles", "classic"})
        CHECK(core::skinChoiceValue(core::parseSkinChoice(v)) == v);
    auto choices = core::skinChoices({"zeta", "Alpha", "bad/name"});
    CHECK(choices.size() == 6);
    CHECK(choices[4].userFolder == "Alpha" && choices[5].userFolder == "zeta");
    CHECK(core::skinChoiceLabel(choices[1]) == "Argon Pro");

    core::SkinIni ini;
    core::parseSkinIni("\xEF\xBB\xBF[General]\r\nName: Test Skin\r\nAuthor:someone // comment\r\n"
                       "AllowSliderBallTint: 1\nHitCircleOverlayAboveNumer: 0\n"
                       "[Colours]\nCombo1 : 255, 0, 0\nCombo2: 0,255,0,128\nCombo3: bad\nSliderBorder: 1,2,3\n"
                       "SliderTrackOverride: 4,5,6\n[Fonts]\nHitCirclePrefix: fonts\\num\nHitCircleOverlap: 5\n",
                       ini);
    CHECK(ini.name == "Test Skin" && ini.author == "someone");
    CHECK(ini.allowSliderBallTint && !ini.hitCircleOverlayAboveNumber);
    CHECK(ini.comboColours.size() == 2 && ini.comboColours[0].r == 255 && ini.comboColours[1].g == 255);
    CHECK(ini.sliderBorder.set && ini.sliderBorder.c.b == 3 && ini.sliderTrack.set && ini.sliderTrack.c.r == 4);
    CHECK(!ini.sliderBall.set);
    CHECK(ini.hitCirclePrefix == "fonts/num" && ini.hitCircleOverlap == 5);
    core::parseSkinIni("[Fonts]\nHitCirclePrefix: ../../etc\n", ini);
    CHECK(ini.hitCirclePrefix == "default" && ini.comboColours.empty());

    auto paths = core::skinSoundPaths(SkinKind::ArgonPro, "soft-hitclap");
    CHECK(paths.size() == 3 && paths[0] == "Samples/Gameplay/ArgonPro/soft-hitclap.wav" &&
          paths[1] == "Samples/Gameplay/Argon/soft-hitclap.wav" && paths[2] == "Samples/Gameplay/soft-hitclap.wav");
    paths = core::skinSoundPaths(SkinKind::Triangles, "combobreak");
    CHECK(paths.size() == 1 && paths[0] == "Samples/Gameplay/combobreak.mp3");
    paths = core::skinSoundPaths(SkinKind::Classic, "normal-hitnormal");
    CHECK(paths.size() == 3 && paths[0] == "Skins/Legacy/normal-hitnormal.wav");
    paths = core::skinSoundPaths(SkinKind::Argon, "menu-select");
    CHECK(paths.size() == 1 && paths[0] == "Samples/UI/default-select.wav");
    CHECK(core::skinSoundPaths(SkinKind::Argon, "nothing").empty());

    CHECK(core::argonComboColours().size() == 6 && core::argonComboColours()[0].r == 241);
    CHECK(core::defaultSkinComboColours().size() == 4);
    CHECK(core::skinFolderFromArchive("My Skin (v2).osk") == "My Skin (v2)");
    CHECK(core::skinFolderFromArchive("a:b?.osk") == "a_b_");
    CHECK(core::skinFolderFromArchive("imported.osk") == "skin");
    CHECK(core::skinFolderFromArchive("dots...osk") == "dots");

    core::Beatmap m;
    std::string err;
    CHECK(core::parseBeatmap("osu file format v14\n[General]\nMode: 0\n[TimingPoints]\n0,500,4,1,0,100,1,0\n[HitObjects]\n64,64,100,1,0\n", m, &err));
    CHECK(!m.customComboColors && !m.comboColors.empty());
    CHECK(core::parseBeatmap("osu file format v14\n[General]\nMode: 0\n[Colours]\nCombo1 : 1,2,3\n[TimingPoints]\n0,500,4,1,0,100,1,0\n[HitObjects]\n64,64,100,1,0\n", m, &err));
    CHECK(m.customComboColors && m.comboColors.size() == 1);
}

void testJsonAndListing() {
    std::printf("json and listing\n");
    using core::json::Value;
    Value v;
    CHECK(core::json::parse(" {\"a\": [1, -2.5e1, true, false, null, \"x\\u00e9\\ud83d\\ude00\\n\"], \"b\": {}} ", v));
    CHECK(v.isObject() && v.get("a") && v.get("a")->items.size() == 6);
    CHECK(v.get("a")->items[1].number == -25.0 && v.get("a")->items[2].boolean);
    CHECK(v.get("a")->items[5].string == "x\xc3\xa9\xf0\x9f\x98\x80\n");
    CHECK(v.str("missing", "d") == "d" && v.num("b", 7) == 7);
    const char* bad[] = {"", "[", "[1,]", "{\"a\" 1}", "\"\\ud800\"", "[1] x", "tru", "\"a\nb\"", "{\"a\":01x}", "-"};
    for (const char* b : bad) CHECK(!core::json::parse(b, v));
    std::string deep(100, '[');
    deep += std::string(100, ']');
    CHECK(!core::json::parse(deep, v));
    // Fuzz: truncations of a valid document never crash.
    std::string doc = "[{\"id\":1,\"title\":\"T\",\"beatmaps\":[{\"id\":2,\"mode_int\":0}]}]";
    for (size_t i = 0; i < doc.size(); ++i) core::json::parse(doc.substr(0, i), v);

    using namespace core::listing;
    CHECK(urlEncode("a b/é") == "a%20b%2F%C3%A9");
    CHECK(searchUrl("freedom dive", 30) ==
          "https://catboy.best/api/v2/search?query=freedom%20dive&limit=30&offset=30&mode=0"
          "&sort=play_count:desc&status=1&status=2&status=3&status=4");
    CHECK(searchUrl("x", 0, StatusFilter::Any, SortOrder::Relevance) ==
          "https://catboy.best/api/v2/search?query=x&limit=30&offset=0&mode=0");
    CHECK(searchUrl("x", 0, StatusFilter::Loved, SortOrder::Newest).find("&sort=ranked_date:desc&status=4") !=
          std::string::npos);
    CHECK(std::string(statusFilterName(StatusFilter::Ranked)) == "ranked" &&
          std::string(sortOrderName(SortOrder::Plays)) == "most played");
    CHECK(downloadUrl(39804) == "https://catboy.best/d/39804n");
    CHECK(allowedUrl(downloadUrl(1)) && allowedUrl("https://central.catboy.best/d/1n") && allowedUrl("https://CATBOY.best:443/x"));
    CHECK(!allowedUrl("http://catboy.best/d/1") && !allowedUrl("https://osu.ppy.sh/beatmapsets/1/download"));
    CHECK(!allowedUrl("https://catboy.best.evil.example/") && !allowedUrl("https://evilcatboy.best/"));
    CHECK(!allowedUrl("https://catboy.best@evil.example/") && !allowedUrl("https://catboy.best:8443/"));
    std::string answer = R"([
      {"id": 39804, "title": "FREEDOM DiVE", "artist": "xi", "creator": "Nakagawa-Kanon", "status": "ranked",
       "bpm": 222.22, "beatmaps": [
         {"id": 129891, "version": "FOUR DIMENSIONS", "difficulty_rating": 7.0, "mode": "osu", "mode_int": 0, "total_length": 258},
         {"id": 5, "version": "Taiko", "difficulty_rating": 3.0, "mode": "taiko", "mode_int": 1},
         {"id": 6, "version": "Easy", "difficulty_rating": 1.5, "mode_int": 0, "total_length": 250}]},
      {"id": 7, "title": "Mania only", "beatmaps": [{"id": 8, "mode_int": 3}]},
      {"id": "nope"}, 5, {"id": 9, "title": "No maps"},
      {"id": 10, "title": "Loved", "ranked": 4, "play_count": 1e30, "favourite_count": -3,
       "beatmaps": [{"id": 11, "mode_int": 0}]}
    ])";
    std::vector<RemoteSet> sets;
    CHECK(parseSearch(answer, sets) && sets.size() == 2);
    if (sets.size() == 2) CHECK(sets[1].status == "loved" && sets[1].playCount == 1000000000000000LL && sets[1].favourites == 0);
    if (!sets.empty()) {
        CHECK(sets[0].id == 39804 && sets[0].artist == "xi" && sets[0].maps.size() == 2);
        CHECK(sets[0].maps.size() == 2 && sets[0].maps[0].version == "Easy" && sets[0].maps[1].id == 129891);
        CHECK(sets[0].lengthSec == 258 && sets[0].status == "ranked" && sets[0].playCount == 0);
        CHECK(archiveName(sets[0]) == "39804 xi - FREEDOM DiVE.osz");
    }
    CHECK(!parseSearch("{\"error\":\"x\"}", sets) && sets.empty());
    RemoteSet odd;
    odd.id = 1;
    odd.artist = "a/b:c";
    odd.title = std::string(300, 'x') + "\xc3\xa9";
    std::string n = archiveName(odd);
    CHECK(n.find('/') == std::string::npos && n.find(':') == std::string::npos && n.size() <= 124);
}

void testMd5() {
    std::printf("md5\n");
    CHECK(core::md5Hex("") == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(core::md5Hex("abc") == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(core::md5Hex("The quick brown fox jumps over the lazy dog") == "9e107d9d372bb6826bd81d3542a419d6");
    std::string big(1000, 'a');
    core::Md5 m;
    for (size_t i = 0; i < big.size(); i += 7) m.update(big.data() + i, std::min<size_t>(7, big.size() - i));
    CHECK(m.hexDigest() == core::md5Hex(big));
    CHECK(core::md5Hex(std::string(64, 'x')).size() == 32);
    CHECK(core::md5File(g_dataDir + "/test_map.osu") == core::md5Hex(readFile(g_dataDir + "/test_map.osu")));
    CHECK(core::md5File(g_dataDir + "/missing.osu").empty());
}

namespace netfake {

// An in-memory network: node 1 is the host. Loses `dropPercent` of the
// packets (pseudo-randomly, the same every run).
struct Hub {
    std::map<uint16_t, std::deque<std::pair<uint16_t, std::string>>> inbox;
    std::vector<uint16_t> nodes;
    int dropPercent = 0;
    uint32_t rng = 1;
    void deliver(uint16_t src, uint16_t dst, const std::string& b) {
        rng = rng * 1103515245u + 12345u;
        if (dropPercent > 0 && static_cast<int>((rng >> 16) % 100) < dropPercent) return;
        for (uint16_t n : nodes)
            if (n != src && (dst == core::net::kBroadcast || dst == n)) inbox[n].push_back({src, b});
    }
};

struct Link : core::net::Transport {
    Hub& hub;
    uint16_t id;
    bool up = true;
    Link(Hub& h, uint16_t i) : hub(h), id(i) { hub.nodes.push_back(i); }
    uint16_t selfId() const override { return id; }
    uint16_t hostId() const override { return 1; }
    bool connected() const override { return up; }
    std::vector<uint16_t> peers() const override {
        std::vector<uint16_t> out;
        for (uint16_t n : hub.nodes)
            if (n != id) out.push_back(n);
        return out;
    }
    void send(uint16_t dst, const std::string& b) override {
        if (up) hub.deliver(id, dst, b);
    }
    bool receive(uint16_t& src, std::string& b) override {
        auto& q = hub.inbox[id];
        if (q.empty()) return false;
        src = q.front().first;
        b = q.front().second;
        q.pop_front();
        return true;
    }
    void drop() {
        up = false;
        hub.nodes.erase(std::remove(hub.nodes.begin(), hub.nodes.end(), id), hub.nodes.end());
    }
};

} // namespace netfake

void testTimeStretch() {
    std::printf("time stretch\n");
    const int rate = 44100, seconds = 3;
    for (int channels : {1, 2}) {
        for (double tempo : {1.0, 1.5, 0.75}) {
            std::vector<int16_t> in(static_cast<size_t>(rate * seconds * channels));
            for (int i = 0; i < rate * seconds; ++i)
                for (int c = 0; c < channels; ++c)
                    in[static_cast<size_t>(i * channels + c)] =
                        static_cast<int16_t>(12000 * std::sin(2 * 3.14159265 * 440.0 * i / rate));
            core::TimeStretch ts;
            ts.reset(channels, rate, tempo);
            std::vector<int16_t> out, buf(static_cast<size_t>(1000 * channels));
            for (size_t pos = 0; pos < in.size(); pos += static_cast<size_t>(4410 * channels)) {
                ts.put(&in[pos], static_cast<int>(std::min<size_t>(4410, (in.size() - pos) / channels)));
                while (int n = ts.take(buf.data(), 1000)) out.insert(out.end(), buf.begin(), buf.begin() + n * channels);
            }
            ts.finish();
            while (int n = ts.take(buf.data(), 1000)) out.insert(out.end(), buf.begin(), buf.begin() + n * channels);
            CHECK(ts.done());
            // Length follows the tempo (within a window or two)...
            double expected = rate * seconds / tempo;
            double got = static_cast<double>(out.size() / channels);
            CHECK(std::fabs(got - expected) < rate * 0.1);
            // ...and the pitch stays: 440 Hz is 880 zero crossings a second.
            int crossings = 0;
            size_t from = static_cast<size_t>(rate / 4), to = std::min(out.size() / channels, static_cast<size_t>(expected) - rate / 4);
            for (size_t i = from + 1; i < to; ++i)
                if ((out[(i - 1) * channels] < 0) != (out[i * channels] < 0)) ++crossings;
            double perSecond = crossings * static_cast<double>(rate) / static_cast<double>(to - from);
            CHECK(std::fabs(perSecond - 880.0) < 880.0 * 0.03);
            if (channels == 2) CHECK(out.size() > 2 && out[1000] == out[1001]);
        }
    }
    core::TimeStretch odd;
    odd.reset(2, 44100, std::nan(""));
    CHECK(odd.tempo() == 1.0);
}

void testRecords() {
    std::printf("records\n");
    core::Records r;
    CHECK(r.submit("a/b.osu", 1000, 9500, 100, "S", 0));
    CHECK(!r.submit("a/b.osu", 900, 10000, 200, "SS", 0)); // lower score: not a best
    CHECK(r.submit("a/b.osu", 2000, 9000, 50, "A", 8));
    CHECK(!r.submit("bad\tkey", 1, 1, 1, "D", 0));
    r.setOffset("a/b.osu", 500);
    r.setOffset("c.osu", -15);
    CHECK(r.offset("a/b.osu") == 300 && r.offset("c.osu") == -15 && r.offset("none") == 0);
    CHECK(r.find("c.osu") && !r.find("c.osu")->played());
    core::Records back;
    back.parse(r.serialize());
    const core::MapRecord* m = back.find("a/b.osu");
    CHECK(m && m->score == 2000 && m->accuracy == 9000 && m->maxCombo == 50 && m->rank == "A" && m->mods == 8);
    CHECK(back.offset("c.osu") == -15);
    // Damaged lines are skipped, numbers clamped.
    back.parse("x\t1\t2\nk\t5\t99999\t3\tS\t0\t-999\r\nq\tx\t1\t1\tS\t0\t0\nz\t1\t1\t1\tWAT\t0\t0\n");
    CHECK(!back.find("x") && !back.find("q") && !back.find("z"));
    CHECK(back.find("k") && back.find("k")->accuracy == 10000 && back.find("k")->offsetMs == -300);
}

void testNetplay() {
    std::printf("netplay\n");
    using namespace core::net;
    // Wire format.
    Message room;
    room.type = MsgType::Room;
    room.room.phase = Phase::Playing;
    room.room.hostId = 1;
    room.room.round = 7;
    room.room.map = {std::string(32, 'a'), "Title \xE2\x98\x85", "Artist", "Hard", 0x18};
    for (uint16_t i = 1; i <= 8; ++i) {
        Player p;
        p.id = i;
        p.name = "Player with a very long name " + std::to_string(i);
        p.ready = i % 2;
        p.hasMap = true;
        p.state = PlayerState::Finished;
        p.score.score = 1000000u + i;
        p.score.accuracy = 9876;
        p.score.miss = i;
        room.room.players.push_back(p);
    }
    std::string bytes = encode(room);
    CHECK(bytes.size() <= kMaxPacket);
    Message back;
    CHECK(decode(bytes.data(), bytes.size(), back));
    CHECK(back.type == MsgType::Room && back.room.round == 7 && back.room.phase == Phase::Playing);
    CHECK(back.room.map == room.room.map);
    CHECK(back.room.players.size() == 8 && back.room.players[7].score.score == 1000008u);
    CHECK(back.room.players[0].name.size() == kMaxNameBytes && back.room.players[0].ready);
    CHECK(back.room.players[3].score.miss == 4 && back.room.players[3].state == PlayerState::Finished);
    // Truncations, extra bytes and corruptions never decode into garbage.
    for (size_t n = 0; n < bytes.size(); ++n) CHECK(!decode(bytes.data(), n, back));
    std::string extra = bytes + "x";
    CHECK(!decode(extra.data(), extra.size(), back));
    uint32_t rng = 12345;
    int decodedNoise = 0;
    for (int i = 0; i < 2000; ++i) {
        std::string b = bytes;
        rng = rng * 1103515245u + 12345u;
        b[(rng >> 8) % b.size()] = static_cast<char>(rng >> 24);
        Message junk;
        if (decode(b.data(), b.size(), junk)) {
            ++decodedNoise;
            CHECK(junk.room.players.size() <= static_cast<size_t>(kMaxPlayers));
        }
    }
    CHECK(decodedNoise < 2000);
    CHECK(clampUtf8("ab\xE2\x98\x85", 4) == "ab"); // never splits the star
    Message hello;
    hello.type = MsgType::Hello;
    hello.version = 99;
    hello.name = "x";
    bytes = encode(hello);
    CHECK(decode(bytes.data(), bytes.size(), back) && back.version == 99);
    Message start;
    start.type = MsgType::Start;
    start.round = 3;
    start.delayMs = 2500;
    bytes = encode(start);
    CHECK(decode(bytes.data(), bytes.size(), back) && back.round == 3 && back.delayMs == 2500);
    bytes[2] = 2; // other protocol version
    CHECK(!decode(bytes.data(), bytes.size(), back));

    // Room rules.
    Room r(1, "host");
    CHECK(r.join(2, "a") && r.join(3, "") && !r.join(2, "again"));
    CHECK(r.info().players[2].name == "Player 3");
    CHECK(!r.canStart());
    MapInfo map{std::string(32, 'b'), "T", "A", "V", 0};
    CHECK(r.selectMap(map));
    r.setReady(2, true, true);
    CHECK(!r.canStart());
    r.setReady(3, true, false); // no map: cannot be ready
    CHECK(!r.info().find(3)->ready && !r.canStart());
    r.setReady(3, true, true);
    CHECK(r.canStart() && r.start() && r.info().round == 1 && r.info().phase == Phase::Playing);
    CHECK(!r.selectMap(map)); // not during play
    CHECK(r.join(4, "late") && r.info().find(4)->state == PlayerState::Idle);
    LiveScore s;
    s.score = 500;
    r.score(2, s, PlayerState::Playing);
    s.score = 900;
    r.score(1, s, PlayerState::Finished);
    r.score(4, s, PlayerState::Finished); // not in this round
    CHECK(r.info().find(4)->score.score == 0);
    s.score = 700;
    r.score(3, s, PlayerState::Failed);
    CHECK(r.info().phase == Phase::Playing);
    r.leave(2); // the last player still playing leaves
    CHECK(r.info().phase == Phase::Results);
    auto st = r.standings();
    CHECK(st.size() == 3 && st[0].id == 1 && st[1].id == 3 && st[2].id == 4);
    r.backToLobby();
    CHECK(r.info().phase == Phase::Lobby && !r.info().find(3)->ready);
    for (uint16_t i = 5; i <= 9; ++i) CHECK(r.join(i, "p"));
    CHECK(r.info().players.size() == 8 && !r.join(10, "full"));

    // Sessions over a lossy network.
    for (int drop : {0, 25}) {
        netfake::Hub hub;
        hub.dropPercent = drop;
        const double slack = drop ? 4.0 : 1.0; // lost packets are resent, so allow more time
        netfake::Link hl(hub, 1), al(hub, 2), bl(hub, 3);
        Session host(hl, "Host"), a(al, "Alice"), b(bl, "Bob");
        CHECK(host.isHost() && !a.isHost());
        double now = 0;
        auto run = [&](double ms) {
            for (double end = now + ms; now < end; now += 16) {
                host.update(now);
                a.update(now);
                b.update(now);
            }
        };
        run(2000);
        CHECK(a.joined() && b.joined());
        CHECK(host.room().players.size() == 3 && a.room().players.size() == 3);
        CHECK(host.selectMap(map));
        run(500 * slack);
        CHECK(a.room().map == map);
        CHECK(!host.canStart());
        if (!(a.room().map == map)) std::printf("  drop=%d map md5=%s\n", drop, a.room().map.md5.c_str());
        a.setReady(true, true);
        b.setReady(true, true);
        run(1000 * slack);
        CHECK(host.canStart());
        CHECK(host.start(now, 3000));
        double zh = 0, za = 0, zb = 0;
        uint32_t rh = 0, ra = 0, rb = 0;
        CHECK(host.takeStart(zh, rh) && rh == 1);
        CHECK(!host.takeStart(zh, rh)); // once
        bool gotA = false, gotB = false;
        for (double end = now + 2500; now < end; now += 16) {
            host.update(now);
            a.update(now);
            b.update(now);
            if (!gotA) gotA = a.takeStart(za, ra);
            if (!gotB) gotB = b.takeStart(zb, rb);
        }
        CHECK(gotA && gotB && ra == 1 && rb == 1);
        // Everyone's time zero is the same moment (within a frame or two here).
        CHECK(std::fabs(za - zh) < 40.0 && std::fabs(zb - zh) < 40.0);
        LiveScore ls;
        ls.score = 100;
        for (int i = 0; i < 8; ++i) {
            a.sendScore(ls, PlayerState::Playing, now); // the play screen sends a few times a second
            run(300);
        }
        CHECK(host.room().find(2)->score.score == 100);
        ls.score = 2000;
        a.sendScore(ls, PlayerState::Finished, now, true);
        ls.score = 3000;
        b.sendScore(ls, PlayerState::Failed, now, true);
        ls.score = 2500;
        host.sendScore(ls, PlayerState::Finished, now, true);
        run(3000);
        CHECK(host.room().phase == Phase::Results);
        CHECK(a.room().phase == Phase::Results);
        CHECK(b.room().find(2) && b.room().find(2)->score.score == 2000);
        if (a.room().phase != Phase::Results) std::printf("  drop=%d phase=%d\n", drop, (int)a.room().phase);
        host.backToLobby();
        run(500 * slack);
        CHECK(b.room().phase == Phase::Lobby);
        if (drop == 0) {
            // Chat: through the host to everyone, cleaned, rate limited per player.
            a.say("hi\n there");
            run(100);
            CHECK(b.chat().size() == 1 && b.chat()[0].name == "Alice" && b.chat()[0].text == "hi  there");
            CHECK(a.chat().size() == 1 && host.chat().size() == 1);
            a.say("too fast");
            run(100);
            CHECK(b.chat().size() == 1);
            host.say("   ");
            run(100);
            CHECK(host.chatCount() == 1);
            host.say(std::string(300, 'x'));
            run(100);
            CHECK(b.chat().size() == 2 && b.chat()[1].text.size() == kMaxChatBytes && b.chat()[1].from == 1);
            for (int i = 0; i < 12; ++i) {
                b.say("spam");
                run(1100);
            }
            CHECK(a.chat().size() == Session::kChatLines && a.chatCount() == 14);
        }
        Message chat;
        chat.type = MsgType::Chat;
        chat.from = 7;
        chat.text = "yo";
        Message back;
        std::string wire = encode(chat);
        CHECK(decode(wire.data(), wire.size(), back) && back.from == 7 && back.text == "yo");
        CHECK(!decode(wire.data(), wire.size() - 1, back));
        // A player whose console drops is removed; the host leaving closes the room.
        bl.drop();
        run(300);
        CHECK(host.room().players.size() == 2);
        host.leave();
        run(1500);
        CHECK(a.closed() || drop != 0); // the Leave packet itself may be lost...
        run(Session::kTimeoutMs + 500);
        CHECK(a.closed()); // ...then the timeout closes it
    }
    // A full room or another version is turned away.
    {
        netfake::Hub hub;
        netfake::Link hl(hub, 1), al(hub, 2);
        Session host(hl, "Host");
        al.send(1, [] {
            Message h;
            h.type = MsgType::Hello;
            h.version = 2;
            h.name = "future";
            return encode(h);
        }());
        Session a(al, "Alice");
        host.update(0);
        CHECK(host.room().players.size() == 1);
        a.update(1);
        CHECK(a.closed());
    }
}

int main(int argc, char** argv) {
    if (argc > 1) g_dataDir = argv[1];
    testParse();
    testJsonAndListing();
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
    testHitSounds();
    testWav();
    testDefaultSounds();
    testImage();
    testBundledSounds();
    testBlur();
    testTile565();
    testEasing();
    testStoryboard();
    testStoryboardScheduling();
    testMp4();
    testSkinConfig();
    testMd5();
    testNetplay();
    testTimeStretch();
    testRecords();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
