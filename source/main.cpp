// 3su: a circle-clicking rhythm game for the Nintendo 3DS family.
// Plays standard-mode .osu beatmaps from the SD card with the stylus.

#include <3ds.h>

#include <string>

#include "audio.hpp"
#include "gfx.hpp"
#include "screens.hpp"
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
    ctx.library = platform::scanSongs();

    static ui::SongSelectScreen songSelect;
    static ui::PlayScreen play;
    static ui::ResultsScreen results;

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
        case ui::ScreenId::Quit: break;
        }

        if (next != screen) {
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
            if (next == ui::ScreenId::SongSelect) songSelect.enter(ctx);
            screen = next;
        }

        ui::beginFrame();
        switch (screen) {
        case ui::ScreenId::SongSelect: songSelect.draw(ctx); break;
        case ui::ScreenId::Play: play.draw(ctx); break;
        case ui::ScreenId::Results: results.draw(ctx); break;
        case ui::ScreenId::Quit: break;
        }
        ui::endFrame();
    }

    if (screen == ui::ScreenId::Play) play.leave(ctx);
    ctx.settings.save();
    ctx.input.stop();
    ctx.music.close();
    platform::audioSystemExit();
    ui::exit();
    return 0;
}
