// Multiplayer lobby, after lazer's multiplayer screens: host or join a room
// over local wireless, pick the map (host), get ready, start together, and
// see everyone's results. The room list and the room are on the touch
// screen; the map and the scoreboard on the top screen.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "background.hpp"
#include "gfx.hpp"
#include "mod_select.hpp"
#include "screens.hpp"
#include "sfx.hpp"

namespace ui {
namespace {

struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

void button(const Box& b, const char* label, Rgba fill, Rgba fg, float textScale = 0.45f) {
    skewRect(b.x + 2, b.y, b.w - 4, b.h, 4.0f, fill);
    textCentered(label, b.x + b.w / 2 + 2, b.y + b.h / 2, textScale, fg);
}

constexpr float kFooterY = 204.0f;
const Box kMenuButtons[3] = {{40, 46, 240, 40}, {40, 96, 240, 40}, {40, 146, 240, 40}};
const Box kLeftButton{4, 208, 100, 28};
const Box kMidButton{108, 208, 100, 28};
const Box kRightButton{212, 208, 104, 28};
constexpr float kRowH = 30.0f, kListTop = 30.0f;

const char* stateLabel(const core::net::Player& p, core::net::Phase phase) {
    using core::net::PlayerState;
    if (phase == core::net::Phase::Lobby) return p.ready ? "ready" : (p.hasMap ? "" : "no map");
    switch (p.state) {
    case PlayerState::Playing: return "playing";
    case PlayerState::Finished: return "finished";
    case PlayerState::Failed: return "failed";
    case PlayerState::Quit: return "quit";
    default: return "watching";
    }
}

std::string formatAcc(uint16_t acc) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.2f%%", acc / 100.0);
    return buf;
}

} // namespace

void drawStandings(const core::net::RoomInfo& room, uint16_t selfId, float x, float y, float w, int maxRows,
                   float alpha) {
    std::vector<core::net::Player> list = room.players;
    std::stable_sort(list.begin(), list.end(), [](const core::net::Player& a, const core::net::Player& b) {
        return a.score.score > b.score.score;
    });
    const float rowH = 18.0f;
    for (int i = 0; i < static_cast<int>(list.size()) && i < maxRows; ++i) {
        const core::net::Player& p = list[static_cast<size_t>(i)];
        float ry = y + i * rowH;
        bool me = p.id == selfId;
        roundRect(x, ry, w, rowH - 2, 4, (me ? theme::surfaceHigh : theme::surface).fade(0.85f * alpha));
        if (me) rect(x, ry + 3, 2, rowH - 8, theme::accent.fade(alpha));
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%d", i + 1);
        text(buf, x + 6, ry + 1, 0.4f, theme::textDim.fade(alpha));
        Rgba nameColor = p.state == core::net::PlayerState::Failed || p.state == core::net::PlayerState::Quit
                             ? theme::miss
                             : theme::text;
        text(ellipsize(p.name, 0.4f, w * 0.42f), x + 20, ry + 1, 0.4f, nameColor.fade(alpha));
        text(formatScore(p.score.score), x + w * 0.74f, ry + 1, 0.4f, theme::text.fade(alpha), Align::Right);
        text(formatAcc(p.score.accuracy), x + w - 6, ry + 1, 0.38f, theme::textDim.fade(alpha), Align::Right);
    }
}

void LobbyScreen::enter(AppContext& ctx) {
    cursor_ = 0;
    scroll_ = 0.0f;
    if (name_.empty() && ctx.multi) name_ = ctx.multi->defaultName();
    if (ctx.multi && ctx.multi->inRoom()) {
        view_ = View::Room;
        // Coming back from results: the host opens the room for the next map.
        core::net::Session* s = ctx.multi->session();
        if (s->isHost() && s->room().phase == core::net::Phase::Results) s->backToLobby();
    } else {
        view_ = View::Menu;
    }
}

ScreenId LobbyScreen::update(AppContext& ctx, const FrameInput& in) {
    Multiplayer& mp = *ctx.multi;
    auto& sfx = platform::Sfx::get();
    std::string closed = mp.takeClosedReason();
    if (!closed.empty()) {
        message_ = closed;
        view_ = View::Menu;
        sfx.play("menu-back");
    }

    switch (view_) {
    case View::Menu: {
        int before = cursor_;
        if (in.repeat & kMenuUp) cursor_ = (cursor_ + 2) % 3;
        if (in.repeat & kMenuDown) cursor_ = (cursor_ + 1) % 3;
        int choice = (in.down & KEY_A) ? cursor_ : -1;
        if (in.down & KEY_B) choice = 2;
        if (in.touch.down)
            for (int i = 0; i < 3; ++i)
                if (kMenuButtons[i].contains(in.touch.x, in.touch.y)) choice = i;
        if (cursor_ != before) sfx.play("menu-hover");
        if (choice == 0) {
            std::string error;
            if (mp.host(name_, &error)) {
                sfx.play("menu-confirm");
                message_.clear();
                view_ = View::Room;
                cursor_ = 0;
            } else {
                message_ = error;
            }
        } else if (choice == 1) {
            std::string error;
            if (mp.startScan(&error)) {
                sfx.play("menu-select");
                message_.clear();
                view_ = View::Searching;
                cursor_ = 0;
            } else {
                message_ = error;
            }
        } else if (choice == 2) {
            return ScreenId::SongSelect;
        }
        break;
    }
    case View::Searching:
        if (mp.scanDone() && !mp.scanning()) {
            view_ = View::Rooms;
            cursor_ = 0;
            if (!mp.scanError().empty()) message_ = mp.scanError();
        }
        break;
    case View::Rooms: {
        const auto& rooms = mp.rooms();
        int n = static_cast<int>(rooms.size());
        if (n > 0) {
            if (in.repeat & kMenuUp) cursor_ = (cursor_ + n - 1) % n;
            if (in.repeat & kMenuDown) cursor_ = (cursor_ + 1) % n;
        }
        int join = (n > 0 && (in.down & KEY_A)) ? cursor_ : -1;
        bool refresh = (in.down & KEY_Y) != 0, back = (in.down & KEY_B) != 0;
        if (in.touch.down) {
            if (kLeftButton.contains(in.touch.x, in.touch.y)) refresh = true;
            else if (kRightButton.contains(in.touch.x, in.touch.y)) back = true;
            else
                for (int i = 0; i < n; ++i) {
                    float ry = kListTop + i * kRowH;
                    if (in.touch.y >= ry && in.touch.y < ry + kRowH - 2 && in.touch.y < kFooterY) join = i;
                }
        }
        if (back) {
            view_ = View::Menu;
            cursor_ = 1;
            break;
        }
        if (refresh) {
            std::string error;
            if (mp.startScan(&error)) view_ = View::Searching;
            else message_ = error;
            break;
        }
        if (join >= 0) {
            std::string error;
            if (mp.join(static_cast<size_t>(join), name_, &error)) {
                sfx.play("menu-confirm");
                message_.clear();
                view_ = View::Room;
                cursor_ = 0;
            } else {
                message_ = error;
            }
        }
        break;
    }
    case View::Room: {
        core::net::Session* s = mp.session();
        if (!s) {
            view_ = View::Menu;
            break;
        }
        u64 zeroTick = 0;
        if (mp.takeStart(zeroTick)) {
            const core::net::Player* me = s->self();
            if (me && me->state == core::net::PlayerState::Playing && mp.roomSong() >= 0) {
                ctx.selected = mp.roomSong();
                ctx.multiPlay.active = true;
                ctx.multiPlay.zeroTick = zeroTick;
                ctx.multiPlay.mods = s->room().map.mods;
                return ScreenId::Play;
            }
        }
        const auto& room = s->room();
        bool host = s->isHost();
        bool choose = host && (in.down & KEY_X);
        bool primary = (in.down & KEY_A) != 0;
        bool leave = (in.down & KEY_B) != 0;
        if (in.touch.down) {
            if (host && kLeftButton.contains(in.touch.x, in.touch.y)) choose = true;
            else if (kMidButton.contains(in.touch.x, in.touch.y)) primary = true;
            else if (kRightButton.contains(in.touch.x, in.touch.y)) leave = true;
        }
        if (leave) {
            mp.leave();
            mp.takeClosedReason();
            sfx.play("menu-back");
            view_ = View::Menu;
            cursor_ = 0;
            break;
        }
        if (choose && room.phase != core::net::Phase::Playing) {
            ctx.multiPick = true;
            sfx.play("menu-select");
            return ScreenId::SongSelect;
        }
        if (primary) {
            if (host) {
                if (room.phase == core::net::Phase::Results) s->backToLobby();
                else if (s->canStart() && s->start(Multiplayer::nowMs(), 3000)) sfx.play("menu-confirm");
                else sfx.play("menu-back");
            } else if (room.phase == core::net::Phase::Lobby) {
                if (mp.roomSong() >= 0) {
                    mp.setReady(!mp.wantsReady());
                    sfx.play("menu-select");
                } else {
                    sfx.play("menu-back");
                }
            }
        }
        break;
    }
    }
    return ScreenId::Lobby;
}

void LobbyScreen::draw(AppContext& ctx) {
    Multiplayer& mp = *ctx.multi;
    const core::net::Session* s = mp.session();
    const double t = Multiplayer::nowMs();

    // ---- Top: header, then the room's map and scoreboard ----
    beginTop(theme::background);
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);
    if (view_ == View::Room && s && backgrounds().hasImage()) backgrounds().drawTop(0.7f);
    rect(0, 0, kTopWidth, 26, Rgba::hex(0x101117, 0.92f));
    text("3su", 10, 3, 0.62f, theme::accent);
    text("multiplayer", 46, 7, 0.45f, theme::textDim);
    text("local wireless", kTopWidth - 10, 7, 0.42f, theme::textDim, Align::Right);

    if (view_ == View::Room && s) {
        const auto& room = s->room();
        const core::net::Player* hostPlayer = room.find(room.hostId);
        std::string roomName = (hostPlayer ? hostPlayer->name : std::string("?")) + "'s room";
        text(ellipsize(roomName, 0.6f, 300), 14, 34, 0.6f, theme::text);
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%d/%d players", static_cast<int>(room.players.size()), core::net::kMaxPlayers);
        text(buf, kTopWidth - 14, 38, 0.42f, theme::textDim, Align::Right);
        roundRect(10, 60, kTopWidth - 20, 66, 8, theme::surface.fade(0.92f));
        if (room.map.empty()) {
            textCentered(s->isHost() ? "Choose a map (X)" : "Waiting for the host to choose a map", 200, 93, 0.5f,
                         theme::textDim);
        } else {
            text(ellipsize(room.map.title, 0.6f, 360), 20, 66, 0.6f, theme::text);
            text(ellipsize(room.map.artist, 0.45f, 360), 20, 86, 0.45f, theme::textDim);
            text(ellipsize("[" + room.map.version + "]", 0.45f, 240), 20, 104, 0.45f, theme::accentAlt);
            drawModTags(core::ModSet::fromBits(room.map.mods), 270, 104, 0.6f);
            if (mp.roomSong() < 0) text("not in your library", kTopWidth - 20, 66, 0.4f, theme::miss, Align::Right);
        }
        if (room.phase == core::net::Phase::Results || room.phase == core::net::Phase::Playing) {
            text(room.phase == core::net::Phase::Results ? "results" : "playing", 14, 134, 0.45f, theme::accent);
            drawStandings(room, s->selfId(), 10, 152, kTopWidth - 20, 4, 1.0f);
        } else {
            const char* status = "";
            if (s->isHost()) {
                status = room.map.empty()      ? "Choose a map with X."
                         : s->canStart()       ? "Everyone is ready: start with A."
                                               : "Waiting for everyone to get ready.";
            } else if (!s->joined()) {
                status = "Joining...";
            } else if (!room.map.empty() && mp.roomSong() < 0) {
                status = "You need this map to play. Import it and restart 3su.";
            } else if (!room.map.empty()) {
                status = mp.wantsReady() ? "Ready. Waiting for the host to start." : "Press A when you are ready.";
            }
            textCentered(status, 200, 150, 0.5f, theme::text);
        }
    } else {
        textCentered("Play with friends nearby", 200, 70, 0.7f, theme::text);
        textCentered("Every console needs 3su and the same beatmap.", 200, 100, 0.45f, theme::textDim);
        textCentered("No internet needed: the consoles talk directly.", 200, 118, 0.45f, theme::textDim);
        text("Your name: " + name_, 14, 210, 0.45f, theme::textDim);
    }
    if (!message_.empty()) {
        roundRect(10, 176, kTopWidth - 20, 24, 6, theme::miss.withAlpha(0.25f));
        textCentered(ellipsize(message_, 0.42f, kTopWidth - 30), 200, 188, 0.42f, theme::text);
    }

    // ---- Bottom ----
    beginBottom(theme::background);
    switch (view_) {
    case View::Menu: {
        const char* labels[3] = {"Host a room", "Join a room", "Back"};
        for (int i = 0; i < 3; ++i) {
            const Box& b = kMenuButtons[i];
            bool sel = i == cursor_;
            roundRect(b.x, b.y, b.w, b.h, 8, sel ? theme::surfaceHigh : theme::surface);
            if (sel) rect(b.x, b.y + 8, 3, b.h - 16, theme::accent);
            textCentered(labels[i], b.x + b.w / 2, b.y + b.h / 2, 0.55f, sel ? theme::text : theme::textDim);
        }
        break;
    }
    case View::Searching: {
        textCentered("Searching for rooms", 160, 100, 0.6f, theme::text);
        float a = static_cast<float>(std::fmod(t / 1000.0, 1.0)) * 6.2832f;
        arc(160, 140, 14, 3, a, 4.2f, theme::accent, 24);
        break;
    }
    case View::Rooms: {
        const auto& rooms = mp.rooms();
        text("Rooms nearby", 10, 6, 0.5f, theme::accent);
        if (rooms.empty()) textCentered("No rooms found. Is a friend hosting?", 160, 100, 0.45f, theme::textDim);
        for (size_t i = 0; i < rooms.size(); ++i) {
            float y = kListTop + static_cast<float>(i) * kRowH;
            if (y + kRowH > kFooterY) break;
            bool sel = static_cast<int>(i) == cursor_;
            roundRect(6, y, 308, kRowH - 2, 6, sel ? theme::surfaceHigh : theme::surface);
            if (sel) rect(6, y + 5, 3, kRowH - 12, theme::accent);
            std::string name = rooms[i].hostName.empty() ? std::string("Room") : rooms[i].hostName + "'s room";
            text(ellipsize(name, 0.45f, 200), 16, y + 2, 0.45f, theme::text);
            text(ellipsize(rooms[i].title.empty() ? std::string("choosing a map") : rooms[i].title, 0.36f, 230), 16,
                 y + 15, 0.36f, theme::textDim);
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d/%d", rooms[i].players, rooms[i].maxPlayers);
            text(buf, 306, y + 7, 0.45f, theme::textDim, Align::Right);
        }
        rect(0, kFooterY, kBottomWidth, kScreenHeight - kFooterY, Rgba(0, 0, 0, 0.75f));
        button(kLeftButton, "Refresh (Y)", theme::surfaceHigh, theme::text);
        button(kRightButton, "Back (B)", theme::surfaceHigh, theme::text);
        break;
    }
    case View::Room: {
        if (!s) break;
        const auto& room = s->room();
        text("Players", 10, 6, 0.5f, theme::accent);
        for (size_t i = 0; i < room.players.size(); ++i) {
            const core::net::Player& p = room.players[i];
            float y = kListTop + static_cast<float>(i) * 21.0f;
            if (y + 21 > kFooterY) break;
            bool me = p.id == s->selfId();
            roundRect(6, y, 308, 19, 5, me ? theme::surfaceHigh : theme::surface);
            if (p.id == room.hostId) text("host", 14, y + 3, 0.36f, theme::meh);
            text(ellipsize(p.name, 0.45f, 160), 46, y + 1, 0.45f, theme::text);
            const char* st = stateLabel(p, room.phase);
            Rgba sc = p.ready ? theme::great : (!p.hasMap && room.phase == core::net::Phase::Lobby) ? theme::miss
                                                                                                   : theme::textDim;
            text(st, 306, y + 2, 0.4f, sc, Align::Right);
        }
        rect(0, kFooterY, kBottomWidth, kScreenHeight - kFooterY, Rgba(0, 0, 0, 0.75f));
        if (s->isHost()) {
            bool playing = room.phase == core::net::Phase::Playing;
            button(kLeftButton, "Map (X)", playing ? theme::surface : theme::surfaceHigh,
                   playing ? theme::textDim : theme::text);
            const char* mid = room.phase == core::net::Phase::Results ? "Lobby (A)" : "Start (A)";
            bool can = s->canStart() || room.phase == core::net::Phase::Results;
            button(kMidButton, mid, can ? theme::accent : theme::surface, can ? theme::background : theme::textDim);
        } else {
            bool canReady = room.phase == core::net::Phase::Lobby && mp.roomSong() >= 0;
            button(kMidButton, mp.wantsReady() ? "Not ready (A)" : "Ready (A)",
                   canReady ? (mp.wantsReady() ? theme::surfaceHigh : theme::accent) : theme::surface,
                   canReady ? (mp.wantsReady() ? theme::text : theme::background) : theme::textDim);
        }
        button(kRightButton, "Leave (B)", theme::surfaceHigh, theme::text);
        break;
    }
    }
}

} // namespace ui
