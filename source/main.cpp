// 3su: a circle-clicking rhythm game for the Nintendo 3DS family.
// Plays standard-mode .osu beatmaps from the SD card with the stylus.

#include <3ds.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "audio.hpp"
#include "background.hpp"
#include "gfx.hpp"
#include "screens.hpp"
#include "skin.hpp"
#include "sfx.hpp"
#include "net.hpp"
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

// Import .osz (and .osk skin) archives, drawing progress. B stops
// after the current file (the rest are picked up next launch).
// Imports run on a worker thread just below the main thread's priority, so
// extraction uses all the time the UI spends waiting for vblank and the
// progress screen still animates at 60 fps.
struct ImportJob {
    LightLock lock;
    platform::ImportProgress progress;
    platform::ImportResult result;
    volatile bool cancel = false;
    volatile bool done = false;
    bool keepVideos = false;
};

void importThread(void* arg) {
    auto* job = static_cast<ImportJob*>(arg);
    job->result = platform::importArchives([job](const platform::ImportProgress& p) {
        LightLock_Lock(&job->lock);
        job->progress = p;
        LightLock_Unlock(&job->lock);
        return !job->cancel;
    }, job->keepVideos);
    job->done = true;
}

void importWithProgress(ui::AppContext& ctx) {
    if (!platform::hasArchivesToImport()) return;
    static ImportJob job;
    LightLock_Init(&job.lock);
    // Videos only play on New 3DS models, so other models never store them.
    bool isNew3ds = false;
    APT_CheckNew3DS(&isNew3ds);
    job.keepVideos = isNew3ds && ctx.settings.showVideo;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    Thread t = threadCreate(importThread, &job, 64 * 1024, std::min<s32>(prio + 1, 0x3F), -1, false);
    if (!t) {
        importThread(&job); // no thread: import without a progress screen
    }
    u64 start = svcGetSystemTick();
    double shown = 0.0;
    while (t && !job.done) {
        if (!aptMainLoop()) job.cancel = true;
        hidScanInput();
        if (hidKeysDown() & KEY_B) job.cancel = true;
        LightLock_Lock(&job.lock);
        platform::ImportProgress p = job.progress;
        LightLock_Unlock(&job.lock);

        double k = p.totalBytes > 0 ? static_cast<double>(p.bytes) / static_cast<double>(p.totalBytes)
                                    : (p.files > 0 ? static_cast<double>(p.file) / p.files : 0.0);
        shown += (k - shown) * 0.3; // ease the bar between updates
        if (k < shown) shown = k;   // a new archive starts from zero
        double secs = (svcGetSystemTick() - start) / static_cast<double>(SYSCLOCK_ARM11);

        ui::beginFrame();
        ui::beginTop(ui::theme::background);
        ui::rectGradientV(0, 0, ui::kTopWidth, ui::kScreenHeight, ui::theme::backgroundTop, ui::theme::background);
        ui::text("3su", 10, 3, 0.62f, ui::theme::accent);
        bool skinFile = p.name.size() > 4 && (p.name.compare(p.name.size() - 4, 4, ".osk") == 0 || p.name.compare(p.name.size() - 4, 4, ".OSK") == 0);
        ui::textCentered(skinFile ? "Importing skins" : "Importing beatmaps", 200, 76, 0.8f, ui::theme::text);
        char buf[96];
        std::snprintf(buf, sizeof(buf), "archive %d of %d", p.archive, p.archives);
        ui::textCentered(buf, 200, 104, 0.5f, ui::theme::textDim);
        ui::textCentered(ui::ellipsize(p.name, 0.45f, 360.0f), 200, 126, 0.45f, ui::theme::accentAlt);
        ui::roundRect(60, 150, 280, 8, 4, ui::theme::surfaceHigh);
        if (shown > 0.0) ui::roundRect(60, 150, std::max(8.0f, 280.0f * static_cast<float>(shown)), 8, 4, ui::theme::accent);
        // Indeterminate shimmer while a block is being written.
        float phase = static_cast<float>(std::fmod(secs * 0.8, 1.0));
        ui::rect(60 + 272 * phase, 150, 8, 8, ui::Rgba(1, 1, 1, 0.25f));
        if (p.totalBytes > 0) {
            std::snprintf(buf, sizeof(buf), "%.1f / %.1f MB  -  file %d of %d", p.bytes / 1048576.0,
                          p.totalBytes / 1048576.0, std::min(p.file + 1, p.files), p.files);
            ui::textCentered(buf, 200, 172, 0.42f, ui::theme::textDim);
        }
        ui::beginBottom(ui::theme::background);
        ui::textCentered(job.cancel ? "Stopping..." : "B: stop (the rest imports next time)", 160, 120, 0.45f,
                         ui::theme::textDim);
        ui::endFrame();
    }
    if (t) {
        threadJoin(t, U64_MAX);
        threadFree(t);
    }
    const platform::ImportResult& r = job.result;
    if (r.failed > 0 && r.lastError.find(": cancelled") == std::string::npos) ctx.message = "Import failed: " + r.lastError;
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
    romfsInit(); // bundled CC BY-NC samples and skin (resources/osu-resources)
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
    platform::loadRecords(ctx.records);
    platform::Sfx::get().setVolume(ctx.settings.effectVolume);
    importWithProgress(ctx); // also imports .osk skins
    ui::applySkinSetting(ctx.settings.skin);
    ctx.library = platform::scanSongs();

    static ui::SongSelectScreen songSelect;
    static ui::PlayScreen play;
    static ui::ResultsScreen results;
    static ui::SettingsScreen settings;
    static ui::LobbyScreen lobby;
    static ui::BrowseScreen browse;
    static ui::Multiplayer multi;
    ctx.multi = &multi;

    ui::ScreenId screen = ui::ScreenId::SongSelect;
    songSelect.enter(ctx);
    bool wasTouching = false;
    u64 transitionTick = svcGetSystemTick(); // screens fade in from black, like lazer's screen stack

    while (aptMainLoop() && screen != ui::ScreenId::Quit) {
        ui::FrameInput in = readFrameInput(wasTouching);
        ui::ScreenId next = screen;
        multi.update(ctx.library); // keeps a multiplayer room alive on every screen

        switch (screen) {
        case ui::ScreenId::SongSelect: next = songSelect.update(ctx, in); break;
        case ui::ScreenId::Play: next = play.update(ctx, in); break;
        case ui::ScreenId::Results: next = results.update(ctx, in); break;
        case ui::ScreenId::Settings: next = settings.update(ctx, in); break;
        case ui::ScreenId::Lobby: next = lobby.update(ctx, in); break;
        case ui::ScreenId::Browse: next = browse.update(ctx, in); break;
        case ui::ScreenId::Quit: break;
        }

        // Song select choosing the room's map: the choice goes to the room.
        if (ctx.multiPick && screen == ui::ScreenId::SongSelect &&
            (next == ui::ScreenId::Play || next == ui::ScreenId::Lobby)) {
            if (next == ui::ScreenId::Play && !multi.offerSong(ctx.library, ctx.selected, ctx.settings.mods))
                ctx.message = "Cannot read that beatmap.";
            ctx.multiPick = false;
            next = ui::ScreenId::Lobby;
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
                    if (ctx.multiPlay.active) {
                        multi.reportScore(core::ScoreState{}, core::net::PlayerState::Quit, true);
                        ctx.multiPlay.active = false;
                        next = ui::ScreenId::Lobby;
                    }
                } else {
                    ctx.message.clear();
                }
            }
            if (ctx.importPending && next == ui::ScreenId::SongSelect) {
                // Sets downloaded in the listing: import them, then find them in song select.
                ctx.importPending = false;
                std::string selectedPath = ctx.library.songs.empty() ? std::string()
                                                                     : ctx.library.songs[static_cast<size_t>(ctx.selected)].osuPath;
                importWithProgress(ctx);
                ctx.library = platform::scanSongs();
                ctx.selected = 0;
                for (size_t i = 0; i < ctx.library.songs.size(); ++i)
                    if (ctx.library.songs[i].osuPath == selectedPath) ctx.selected = static_cast<int>(i);
            }
            if (next == ui::ScreenId::SongSelect && screen != ui::ScreenId::Settings) songSelect.enter(ctx);
            if (next == ui::ScreenId::Browse) browse.enter(ctx);
            if (next == ui::ScreenId::Settings) settings.enter(ctx);
            if (next == ui::ScreenId::Lobby) lobby.enter(ctx);
            if (next == ui::ScreenId::Results) results.enter(ctx);
            screen = next;
            transitionTick = svcGetSystemTick();
        }

        ui::beginFrame();
        ui::backgrounds().prepare(); // upload a finished background image
        switch (screen) {
        case ui::ScreenId::SongSelect: songSelect.draw(ctx); break;
        case ui::ScreenId::Play: play.draw(ctx); break;
        case ui::ScreenId::Results: results.draw(ctx); break;
        case ui::ScreenId::Settings: settings.draw(ctx); break;
        case ui::ScreenId::Lobby: lobby.draw(ctx); break;
        case ui::ScreenId::Browse: browse.draw(ctx); break;
        case ui::ScreenId::Quit: break;
        }
        {
            constexpr float kFadeMs = 280.0f;
            float t = static_cast<float>((svcGetSystemTick() - transitionTick) / CPU_TICKS_PER_MSEC) / kFadeMs;
            if (t < 1.0f) {
                ui::Rgba black(0, 0, 0, 1.0f - ui::easeOutCubic(t));
                ui::selectTop();
                ui::rect(0, 0, ui::kTopWidth, ui::kScreenHeight, black);
                ui::selectBottom();
                ui::rect(0, 0, ui::kBottomWidth, ui::kScreenHeight, black);
            }
        }
        if (ctx.settings.perfOverlay) drawPerfOverlay(ctx);
        ui::endFrame();
    }

    if (screen == ui::ScreenId::Play) play.leave(ctx);
    if (screen == ui::ScreenId::Browse) browse.leave(ctx);
    multi.shutdown();
    platform::stopSockets();
    ctx.settings.save();
    platform::saveRecords(ctx.records); // map offsets changed since the last play
    ctx.input.stop();
    ctx.music.close();
    platform::Sfx::get().stopAll();
    platform::audioSystemExit();
    ui::skin().unload();
    ui::exit();
    romfsExit();
    return 0;
}
