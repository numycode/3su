// 3su: a circle-clicking rhythm game for the Nintendo 3DS family.
// Plays standard-mode .osu beatmaps from the SD card with the stylus.

#include <3ds.h>

#include <cstdio>
#include <string>

#include "audio.hpp"
#include "background.hpp"
#include "gfx.hpp"
#include "screens.hpp"
#include "sfx.hpp"
#include "storage.hpp"

namespace {

ui::FrameInput readFrameInput(bool& wasTouching) {
    ui::FrameInput in;
    hidScanInput();
    in.down = hidKeysDown();
    in.held = hidKeysHeld();
    in.repeat = hidKeysDownRepeat();
    bool touching = (in.held & KEY_TOUCH) != 0;
    touchPosition tp;
    hidTouchRead(&tp);
    in.touch.held = touching;
    in.touch.down = touching && !wasTouching;
    in.touch.released = !touching && wasTouching;
    in.touch.x = tp.px;
    in.touch.y = tp.py;
    wasTouching = touching;
    return in;
}

// Import .osz archives from the songs folder, drawing progress. B stops
// after the current file (the rest are picked up next launch).
void importWithProgress(ui::AppContext& ctx) {
    u64 lastDraw = 0;
    const u64 drawEvery = SYSCLOCK_ARM11 / 30;
    platform::ImportResult r = platform::importArchives([&](const platform::ImportProgress& p) {
        if (!aptMainLoop()) return false;
        hidScanInput();
        if (hidKeysDown() & KEY_B) return false;
        u64 now = svcGetSystemTick();
        if (now - lastDraw < drawEvery && p.file != 0 && p.file != p.files) return true;
        lastDraw = now;
        ui::beginFrame();
        ui::backgrounds().prepare();
        ui::beginTop(ui::theme::background);
        ui::text("3su", 10, 3, 0.62f, ui::theme::accent);
        ui::textCentered("Importing beatmaps", 200, 80, 0.8f, ui::theme::text);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "archive %d of %d", p.archive, p.archives);
        ui::textCentered(buf, 200, 110, 0.5f, ui::theme::textDim);
        ui::textCentered(ui::ellipsize(p.name, 0.45f, 360.0f), 200, 132, 0.45f, ui::theme::accentAlt);
        float k = p.files > 0 ? static_cast<float>(p.file) / static_cast<float>(p.files) : 0.0f;
        ui::roundRect(60, 156, 280, 8, 4, ui::theme::surfaceHigh);
        if (k > 0.0f) ui::roundRect(60, 156, 280 * k, 8, 4, ui::theme::accent);
        ui::beginBottom(ui::theme::background);
        ui::textCentered("B: stop after this file", 160, 120, 0.45f, ui::theme::textDim);
        ui::endFrame();
        return true;
    });
    if (r.failed > 0) ctx.message = "Import failed: " + r.lastError;
    else if (r.imported > 0) ctx.message.clear();
}

void drawPerfOverlay(const ui::AppContext& ctx) {
    const ui::FrameStats& st = ui::lastFrameStats();
    char buf[128];
    std::snprintf(buf, sizeof(buf), "CPU %.1f ms  GPU %.1f ms  verts %d  underruns %d  drift %+.1f ms",
                  static_cast<double>(st.cpuMs), static_cast<double>(st.gpuMs), st.vertices, ctx.music.underruns(),
                  ctx.clockDriftMs);
    ui::selectTop();
    ui::rect(0, 228, ui::kTopWidth, 12, ui::Rgba(0, 0, 0, 0.75f));
    ui::text(buf, 4, 228, 0.36f, st.cpuMs > 16.0f || st.gpuMs > 16.0f ? ui::theme::miss : ui::theme::ok);
}

} // namespace

int main(int, char**) {
    ui::init();
    hidSetRepeatParameters(18, 5);

    bool isNew3ds = false;
    APT_CheckNew3DS(&isNew3ds);
    if (isNew3ds) osSetSpeedupEnable(true);

    // Static so the large objects stay off the main thread's stack.
    static ui::AppContext ctx;
    ctx.audioOk = platform::audioSystemInit();
    platform::ensureDirectories();
    ctx.settings.load();
    platform::Sfx::get().setVolume(ctx.settings.effectVolume);
    importWithProgress(ctx);
    ctx.library = platform::scanSongs();

    static ui::SongSelectScreen songSelect;
    static ui::PlayScreen play;
    static ui::ResultsScreen results;
    static ui::SettingsScreen settings;

    ui::ScreenId screen = ui::ScreenId::SongSelect;
    songSelect.enter(ctx);
    bool wasTouching = false;

    while (aptMainLoop() && screen != ui::ScreenId::Quit) {
        ui::FrameInput in = readFrameInput(wasTouching);
        ui::ScreenId next = screen;

        switch (screen) {
        case ui::ScreenId::SongSelect: next = songSelect.update(ctx, in); break;
        case ui::ScreenId::Play: next = play.update(ctx, in); break;
        case ui::ScreenId::Results: next = results.update(ctx, in); break;
        case ui::ScreenId::Settings: next = settings.update(ctx, in); break;
        case ui::ScreenId::Quit: break;
        }

        if (next != screen) {
            auto& sfx = platform::Sfx::get();
            if (next == ui::ScreenId::Play && screen == ui::ScreenId::SongSelect) sfx.play("menu-confirm");
            else if (next == ui::ScreenId::Play) sfx.play("menu-select"); // retry
            else if (next == ui::ScreenId::Settings) sfx.play("menu-select");
            else if (next == ui::ScreenId::SongSelect && screen != ui::ScreenId::Settings) sfx.play("menu-back");
            if (next == ui::ScreenId::Play) {
                std::string error;
                const auto& song = ctx.library.songs[static_cast<size_t>(ctx.selected)];
                if (screen == ui::ScreenId::Play) play.leave(ctx);
                if (!play.load(ctx, song, &error)) {
                    ctx.message = "Cannot play: " + error;
                    next = ui::ScreenId::SongSelect;
                } else {
                    ctx.message.clear();
                }
            }
            if (next == ui::ScreenId::SongSelect && screen != ui::ScreenId::Settings) songSelect.enter(ctx);
            if (next == ui::ScreenId::Settings) settings.enter(ctx);
            screen = next;
        }

        ui::beginFrame();
        switch (screen) {
        case ui::ScreenId::SongSelect: songSelect.draw(ctx); break;
        case ui::ScreenId::Play: play.draw(ctx); break;
        case ui::ScreenId::Results: results.draw(ctx); break;
        case ui::ScreenId::Settings: settings.draw(ctx); break;
        case ui::ScreenId::Quit: break;
        }
        if (ctx.settings.perfOverlay) drawPerfOverlay(ctx);
        ui::endFrame();
    }

    if (screen == ui::ScreenId::Play) play.leave(ctx);
    ctx.settings.save();
    ctx.input.stop();
    ctx.music.close();
    platform::Sfx::get().stopAll();
    platform::audioSystemExit();
    ui::exit();
    return 0;
}
