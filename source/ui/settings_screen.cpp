// Settings, laid out like lazer's settings panel (sections with a list of
// options), split across the two screens: the list on the touch screen, the
// highlighted option's description and a preview on the top screen.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gfx.hpp"
#include "screens.hpp"
#include "sfx.hpp"
#include "skin.hpp"
#include "skin_draw.hpp"
#include "storage.hpp"

namespace ui {
namespace {

enum class Kind { Slider, Toggle, Choice, Action };

struct Item {
    const char* section;
    const char* label;
    const char* help;
    Kind kind;
};

enum ItemId {
    kSkin,
    kMusicVolume,
    kEffectVolume,
    kAudioOffset,
    kPlayfieldScale,
    kHitErrorMeter,
    kJudgementCounts,
    kHealthNoFail,
    kBackgroundDim,
    kBackgroundBlur,
    kStoryboard,
    kVideo,
    kButtonsClick,
    kPadCursor,
    kPerfOverlay,
    kBack,
    kItemCount
};

const Item kItems[kItemCount] = {
    {"Skin", "Skin",
     "Argon (lazer's default), Argon Pro, Triangles, Classic, or a skin you imported. Put .osk files in "
     "sdmc:/3ds/3su/skins/ and they are imported at the next start. Left/right or A to change.",
     Kind::Choice},
    {"Audio", "Music volume", "Volume of the music in song select and gameplay.", Kind::Slider},
    {"Audio", "Effect volume",
     "Volume of hit sounds and menu sounds. Beatmaps' own samples are used first, then the skin's, then 3su's "
     "built-in sounds.",
     Kind::Slider},
    {"Audio", "Audio offset",
     "Positive values judge notes later. Raise it if you hit late on beat, lower it if you hit early. After a play, "
     "Y sets it from how early or late you hit on average. Each map can add its own with L/R in song select.",
     Kind::Slider},
    {"Gameplay", "Playfield size",
     "How much of the bottom screen the playfield fills. Bigger is easier to aim; smaller keeps edge notes on screen.",
     Kind::Slider},
    {"Gameplay", "Hit error meter", "Show the timing bar under the score on the top screen.", Kind::Toggle},
    {"Gameplay", "Judgement counter", "Show Great/Ok/Meh/Miss counts on the top screen.", Kind::Toggle},
    {"Gameplay", "Health bar with No Fail", "Keep showing the health bar when you cannot fail.", Kind::Toggle},
    {"Background", "Background dim", "How dark the background, storyboard and video are during play (lighter in breaks).",
     Kind::Slider},
    {"Background", "Background blur", "Blur the beatmap background during play.", Kind::Slider},
    {"Background", "Storyboard", "Show the beatmap's storyboard on the top screen during play.", Kind::Toggle},
    {"Background", "Video",
     "Play the beatmap's background video during play (New 3DS only; low resolution). Other models keep the still "
     "background.",
     Kind::Toggle},
    {"Input", "Buttons click", "Face buttons, D-pad, L and R click at the stylus position while you touch the screen.",
     Kind::Toggle},
    {"Input", "Circle pad cursor",
     "Play without a stylus: the circle pad (and the C-stick on New models) moves the cursor, and A, B, X, Y, L, R or "
     "the D-pad click. Hold a button through sliders. The stylus still works.",
     Kind::Toggle},
    {"Debug", "Performance overlay",
     "Show CPU and GPU frame times, drawing load, audio underruns and clock drift. Useful when testing on an Old 3DS.",
     Kind::Toggle},
    {"", "Back", "Save and return to song select.", Kind::Action},
};

constexpr float kRowH = 21.0f, kListTop = 4.0f;

bool sectionStart(int i) { return i == 0 || std::string(kItems[i].section) != kItems[i - 1].section; }

// Each named section gets a header line, like lazer's settings sections.
float rowY(int i) {
    float y = kListTop;
    for (int k = 0; k <= i; ++k) {
        if (sectionStart(k)) y += kItems[k].section[0] ? 18.0f : 6.0f;
        if (k < i) y += kRowH;
    }
    return y;
}

bool toggleValue(const platform::Settings& s, int id) {
    switch (id) {
    case kHitErrorMeter: return s.showHitErrorMeter;
    case kJudgementCounts: return s.showJudgementCounts;
    case kHealthNoFail: return s.showHealthWhenNoFail;
    case kButtonsClick: return s.buttonsClick;
    case kPadCursor: return s.padCursor;
    case kStoryboard: return s.showStoryboard;
    case kVideo: return s.showVideo;
    case kPerfOverlay: return s.perfOverlay;
    default: return false;
    }
}

void flip(platform::Settings& s, int id) {
    switch (id) {
    case kHitErrorMeter: s.showHitErrorMeter = !s.showHitErrorMeter; break;
    case kJudgementCounts: s.showJudgementCounts = !s.showJudgementCounts; break;
    case kHealthNoFail: s.showHealthWhenNoFail = !s.showHealthWhenNoFail; break;
    case kButtonsClick: s.buttonsClick = !s.buttonsClick; break;
    case kPadCursor: s.padCursor = !s.padCursor; break;
    case kStoryboard: s.showStoryboard = !s.showStoryboard; break;
    case kVideo: s.showVideo = !s.showVideo; break;
    case kPerfOverlay: s.perfOverlay = !s.perfOverlay; break;
    default: break;
    }
}

// Slider value in 0..1 and its text.
float sliderValue(const platform::Settings& s, int id, char* buf, size_t n) {
    switch (id) {
    case kMusicVolume:
        std::snprintf(buf, n, "%d%%", static_cast<int>(s.musicVolume * 100.0f + 0.5f));
        return s.musicVolume;
    case kEffectVolume:
        std::snprintf(buf, n, "%d%%", static_cast<int>(s.effectVolume * 100.0f + 0.5f));
        return s.effectVolume;
    case kAudioOffset:
        std::snprintf(buf, n, "%+d ms", s.audioOffsetMs);
        return (s.audioOffsetMs + 300) / 600.0f;
    case kPlayfieldScale:
        std::snprintf(buf, n, "%d%%", s.playfieldScalePercent);
        return (s.playfieldScalePercent - 50) / 12.0f;
    case kBackgroundDim:
        std::snprintf(buf, n, "%d%%", s.backgroundDimPercent);
        return s.backgroundDimPercent / 100.0f;
    case kBackgroundBlur:
        std::snprintf(buf, n, "%d%%", s.backgroundBlurPercent);
        return s.backgroundBlurPercent / 100.0f;
    default: buf[0] = 0; return 0.0f;
    }
}

void setSlider(platform::Settings& s, int id, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (id) {
    case kMusicVolume: s.musicVolume = static_cast<float>(static_cast<int>(t * 20.0f + 0.5f)) / 20.0f; break;
    case kEffectVolume: s.effectVolume = static_cast<float>(static_cast<int>(t * 20.0f + 0.5f)) / 20.0f; break;
    case kAudioOffset: s.audioOffsetMs = static_cast<int>((t * 600.0f - 300.0f) / 5.0f + (t >= 0.5f ? 0.5f : -0.5f)) * 5; break;
    case kPlayfieldScale: s.playfieldScalePercent = 50 + static_cast<int>(t * 12.0f + 0.5f); break;
    case kBackgroundDim: s.backgroundDimPercent = static_cast<int>(t * 20.0f + 0.5f) * 5; break;
    case kBackgroundBlur: s.backgroundBlurPercent = static_cast<int>(t * 20.0f + 0.5f) * 5; break;
    default: break;
    }
}

void stepSlider(platform::Settings& s, int id, int dir) {
    switch (id) {
    case kMusicVolume: s.musicVolume = std::clamp(s.musicVolume + 0.05f * dir, 0.0f, 1.0f); break;
    case kEffectVolume: s.effectVolume = std::clamp(s.effectVolume + 0.05f * dir, 0.0f, 1.0f); break;
    case kAudioOffset: s.audioOffsetMs = std::clamp(s.audioOffsetMs + 5 * dir, -300, 300); break;
    case kPlayfieldScale: s.playfieldScalePercent = std::clamp(s.playfieldScalePercent + dir, 50, 62); break;
    case kBackgroundDim: s.backgroundDimPercent = std::clamp(s.backgroundDimPercent + 5 * dir, 0, 100); break;
    case kBackgroundBlur: s.backgroundBlurPercent = std::clamp(s.backgroundBlurPercent + 5 * dir, 0, 100); break;
    default: break;
    }
}

constexpr float kSliderX = 170.0f, kSliderW = 100.0f;

} // namespace

void SettingsScreen::enter(AppContext& ctx) {
    cursor_ = 0;
    dragging_ = -1;
    scroll_ = 0.0f;
    skins_ = core::skinChoices(platform::listSkinFolders());
    skinIndex_ = 0;
    core::SkinChoice current = core::parseSkinChoice(ctx.settings.skin);
    for (size_t i = 0; i < skins_.size(); ++i)
        if (skins_[i] == current) skinIndex_ = static_cast<int>(i);
}

void SettingsScreen::stepSkin(AppContext& ctx, int dir) {
    if (skins_.empty()) return;
    int n = static_cast<int>(skins_.size());
    skinIndex_ = ((skinIndex_ + dir) % n + n) % n;
    ctx.settings.skin = core::skinChoiceValue(skins_[static_cast<size_t>(skinIndex_)]);
    applySkinSetting(ctx.settings.skin);
    platform::Sfx::get().play("normal-hitnormal"); // the new skin's hit sound
}

namespace {

// Lazer's "calibrate using last play": the offset that would have centred the
// last play's hits (at least 10 of them, not autoplay). False if there is none.
bool offsetFromLastPlay(const AppContext& ctx, int& offset, double& meanMs) {
    const PlayResult& r = ctx.lastResult;
    if (r.autoplay || r.hitOffsets.size() < 10) return false;
    double sum = 0;
    for (double o : r.hitOffsets) sum += o;
    meanMs = sum / static_cast<double>(r.hitOffsets.size()) / r.mods.rate(); // song ms -> real ms
    offset = std::clamp(static_cast<int>(std::lround((ctx.settings.audioOffsetMs + meanMs) / 5.0)) * 5, -300, 300);
    return true;
}

} // namespace

ScreenId SettingsScreen::update(AppContext& ctx, const FrameInput& in) {
    auto& s = ctx.settings;
    float before = s.musicVolume, effectBefore = s.effectVolume;
    int cursorBefore = cursor_;
    auto& sfx = platform::Sfx::get();

    if (in.repeat & kMenuUp) cursor_ = (cursor_ + kItemCount - 1) % kItemCount;
    if (in.repeat & kMenuDown) cursor_ = (cursor_ + 1) % kItemCount;
    const Item& item = kItems[cursor_];
    if (item.kind == Kind::Slider) {
        if (in.repeat & (kMenuLeft | KEY_L)) stepSlider(s, cursor_, -1);
        if (in.repeat & (kMenuRight | KEY_R)) stepSlider(s, cursor_, +1);
    }
    if (item.kind == Kind::Choice) {
        if (in.down & (kMenuLeft | KEY_L)) stepSkin(ctx, -1);
        if (in.down & (kMenuRight | KEY_R | KEY_A)) stepSkin(ctx, +1);
    }
    int calibrated;
    double mean;
    if (cursor_ == kAudioOffset && (in.down & KEY_Y) && offsetFromLastPlay(ctx, calibrated, mean)) {
        s.audioOffsetMs = calibrated;
        ctx.lastResult.hitOffsets.clear(); // used up until the next play
        sfx.play("menu-confirm");
    }
    bool leave = (in.down & (KEY_B | KEY_START)) != 0;
    if (in.down & KEY_A) {
        if (item.kind == Kind::Toggle) {
            flip(s, cursor_);
            sfx.play("menu-select");
        }
        if (item.kind == Kind::Action) leave = true;
    }

    // Touch: tap a row to select it; tap toggles; drag sliders.
    // Keep the highlighted row on screen when the list is taller than it.
    float listEnd = rowY(kItemCount - 1) + kRowH + kListTop;
    float target = std::clamp(rowY(cursor_) + kRowH / 2 - kScreenHeight / 2, 0.0f, std::max(0.0f, listEnd - kScreenHeight));
    scroll_ += (target - scroll_) * 0.3f;

    if (in.touch.down) {
        for (int i = 0; i < kItemCount; ++i) {
            float y = rowY(i) - scroll_;
            if (in.touch.y < y || in.touch.y > y + kRowH - 2) continue;
            cursor_ = i;
            if (kItems[i].kind == Kind::Toggle) {
                flip(s, i);
                sfx.play("menu-select");
            }
            if (kItems[i].kind == Kind::Action) leave = true;
            if (kItems[i].kind == Kind::Choice) stepSkin(ctx, in.touch.x < 160 ? -1 : +1);
            if (kItems[i].kind == Kind::Slider && in.touch.x >= kSliderX - 8) dragging_ = i;
        }
    }
    if (in.touch.held && dragging_ >= 0) setSlider(s, dragging_, (in.touch.x - kSliderX) / kSliderW);
    if (!in.touch.held) dragging_ = -1;

    if (s.musicVolume != before && ctx.music.isOpen()) ctx.music.setVolume(s.musicVolume * 0.7f);
    if (s.effectVolume != effectBefore) {
        sfx.setVolume(s.effectVolume);
        sfx.play("normal-hitnormal"); // preview at the new volume
    }
    if (cursor_ != cursorBefore) sfx.play("menu-hover");

    if (leave) {
        sfx.play("menu-back");
        s.save();
        return ScreenId::SongSelect;
    }
    return ScreenId::Settings;
}

void SettingsScreen::draw(AppContext& ctx) {
    const auto& s = ctx.settings;

    // ---- Top: section header, description, preview ----
    beginTop(theme::background);
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);
    rect(0, 0, kTopWidth, 26, Rgba::hex(0x101117, 0.92f));
    text("3su", 10, 3, 0.62f, theme::accent);
    text("settings", 46, 7, 0.45f, theme::textDim);
    // Where files go on the SD card (the .cia gives no other hint).
    text(std::string("beatmaps (.osz): ") + platform::kSongsDir + "/", 392, 1, 0.36f, theme::textDim, Align::Right);
    text(std::string("skins (.osk): ") + platform::kSkinsDir + "/", 392, 13, 0.36f, theme::textDim, Align::Right);
    const Item& item = kItems[cursor_];
    text(item.section, 16, 40, 0.5f, theme::accentAlt);
    text(item.label, 16, 58, 0.75f, theme::text);
    // Word-wrap the help text.
    {
        std::string help = item.help, line;
        float y = 92.0f;
        size_t pos = 0;
        while (pos < help.size()) {
            size_t sp = help.find(' ', pos);
            std::string word = help.substr(pos, sp == std::string::npos ? std::string::npos : sp - pos);
            std::string trial = line.empty() ? word : line + " " + word;
            if (textWidth(trial, 0.5f) > 368.0f && !line.empty()) {
                text(line, 16, y, 0.5f, theme::textDim);
                y += 18.0f;
                line = word;
            } else {
                line = trial;
            }
            if (sp == std::string::npos) break;
            pos = sp + 1;
        }
        if (!line.empty()) text(line, 16, y, 0.5f, theme::textDim);
    }
    if (cursor_ == kAudioOffset) {
        int calibrated;
        double mean;
        char line[96];
        if (offsetFromLastPlay(ctx, calibrated, mean)) {
            std::snprintf(line, sizeof(line), "Last play: %.0f ms %s on average.", std::fabs(mean),
                          mean >= 0 ? "late" : "early");
            text(line, 16, 180, 0.5f, theme::text);
            std::snprintf(line, sizeof(line), "Y: set the offset to %+d ms", calibrated);
            text(line, 16, 200, 0.5f, theme::accent);
        } else {
            text("Play a map to calibrate from it.", 16, 190, 0.45f, theme::textDim);
        }
    }
    if (cursor_ == kSkin) {
        // A preview of the skin: a circle with its approach circle, a short
        // slider and the cursor.
        double t = static_cast<double>(svcGetSystemTick()) / (SYSCLOCK_ARM11 / 1000.0);
        double phase = std::fmod(t, 1200.0);
        float r = 26.0f;
        Rgba c0 = Rgba(1, 1, 1, 1), c1 = c0;
        const auto& combo = skin().comboColours();
        if (combo.size() >= 2) {
            c0 = Rgba(combo[0].r / 255.0f, combo[0].g / 255.0f, combo[0].b / 255.0f, 1);
            c1 = Rgba(combo[1].r / 255.0f, combo[1].g / 255.0f, combo[1].b / 255.0f, 1);
        }
        core::Vec2 a{110, 185}, b{230, 185}, e{320, 185};
        if (phase < 800.0) {
            look::hitCircle(a, r, c0, 1.0f, 1, false);
            look::approach(a, r, 1.0f + 2.0f * static_cast<float>(1.0 - phase / 800.0), c0, 1.0f);
        } else {
            look::hitCircleHit(a, r, c0, phase - 800.0);
        }
        look::BodyStyle st = look::sliderBody(r, c1, 1.0f, theme::background);
        for (int pass = 0; pass < st.passes; ++pass)
            for (int i = 0; i <= 12; ++i) {
                float x = b.x + (e.x - b.x) * static_cast<float>(i) / 12.0f;
                circle(x, b.y, st.radius[pass], st.colour[pass]);
            }
        look::reverseArrow(e, core::Vec2{-1, 0}, r, c1, 1.0f, t);
        float k = static_cast<float>(phase / 1200.0);
        core::Vec2 ball{b.x + (e.x - b.x) * k, b.y};
        look::sliderBall(ball, r, c1, 0.0f, phase, 0.3);
        look::FollowAnim held;
        held.press(0);
        look::followCircle(ball, r * 0.5f, c1, held, 1000);
        look::hitCircle(b, r, c1, 1.0f, 2, true);
        look::cursor(core::Vec2{ball.x + 6, ball.y + 10}, 0.55f);
    }
    if (cursor_ == kPlayfieldScale) {
        // Playfield outline at the chosen size, scaled to the top screen.
        float k = s.playfieldScalePercent / 100.0f;
        float w = core::kPlayfieldWidth * k * 0.5f, h = core::kPlayfieldHeight * k * 0.5f;
        float sw = kBottomWidth * 0.5f, sh = kScreenHeight * 0.5f;
        float x0 = 200 - sw / 2, y0 = 160;
        roundRect(x0, y0, sw, sh, 4, theme::surface);
        rect(200 - w / 2, y0 + (sh - h) / 2, w, h, theme::accent.withAlpha(0.35f));
    }

    // ---- Bottom: the list ----
    beginBottom(theme::background);
    for (int i = 0; i < kItemCount; ++i) {
        const Item& it = kItems[i];
        float y = rowY(i) - scroll_;
        if (y - 18 > kScreenHeight || y + kRowH < 0) continue;
        bool sel = i == cursor_;
        if (sectionStart(i) && it.section[0]) {
            text(it.section, 10, y - 16, 0.44f, theme::accent);
            rect(10 + textWidth(it.section, 0.44f) + 6, y - 9, 300 - textWidth(it.section, 0.44f) - 6, 1, Rgba(1, 1, 1, 0.1f));
        }
        roundRect(6, y, 308, kRowH - 2, 6, sel ? theme::surfaceHigh : theme::surface);
        if (sel) rect(6, y + 4, 3, kRowH - 10, theme::accent);
        text(it.label, 16, y + 3, 0.45f, sel ? theme::text : theme::textDim);
        char buf[24];
        switch (it.kind) {
        case Kind::Slider: {
            float v = sliderValue(s, i, buf, sizeof(buf));
            roundRect(kSliderX, y + 8, kSliderW, 4, 2, theme::background);
            roundRect(kSliderX, y + 8, std::max(4.0f, kSliderW * v), 4, 2, theme::accent);
            circle(kSliderX + kSliderW * v, y + 10, 5, sel ? theme::text : theme::textDim);
            text(buf, 308, y + 3, 0.42f, theme::text, Align::Right);
            break;
        }
        case Kind::Toggle: {
            bool on = toggleValue(s, i);
            roundRect(270, y + 3, 36, 14, 7, on ? theme::accent : theme::background);
            circle(on ? 299 : 277, y + 10, 5, theme::text);
            break;
        }
        case Kind::Choice: {
            std::string label = skins_.empty() ? std::string("Argon")
                                               : core::skinChoiceLabel(skins_[static_cast<size_t>(skinIndex_)]);
            label = ellipsize(label, 0.42f, 120.0f);
            text("<", 166, y + 3, 0.42f, theme::textDim);
            text(label, 237, y + 3, 0.42f, theme::text, Align::Center);
            text(">", 308, y + 3, 0.42f, theme::textDim, Align::Right);
            break;
        }
        case Kind::Action: break;
        }
    }
}

} // namespace ui
