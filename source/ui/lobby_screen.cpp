// Multiplayer lobby, after lazer's multiplayer screens: host or join a room
// over local wireless or online through a 3su relay server, pick the map
// (host), get ready, start together, and see everyone's results. The room list and the room are on the touch
// screen; the map and the scoreboard on the top screen.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "background.hpp"
#include "gfx.hpp"
#include "mod_select.hpp"
#include "screens.hpp"
#include "sfx.hpp"
#include "relay.hpp"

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
constexpr int kMenuCount = 4;
const Box kMenuButtons[kMenuCount] = {{40, 22, 240, 38}, {40, 68, 240, 38}, {40, 114, 240, 38}, {40, 160, 240, 38}};
const Box kPrivateToggle{196, 2, 120, 24};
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

bool askText(const char* hint, const std::string& initial, size_t maxLen, std::string& out, bool code) {
    SwkbdState kb;
    swkbdInit(&kb, SWKBD_TYPE_NORMAL, 2, static_cast<int>(maxLen));
    swkbdSetHintText(&kb, hint);
    swkbdSetInitialText(&kb, initial.c_str());
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    if (code) swkbdSetFeatures(&kb, SWKBD_PREDICTIVE_INPUT);
    char buf[256] = {};
    SwkbdButton b = swkbdInputText(&kb, buf, sizeof(buf));
    if (b != SWKBD_BUTTON_CONFIRM) return false;
    out = buf;
    return true;
}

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
    } else if (ctx.multi && ctx.multi->rejoining()) {
        view_ = View::Waiting;
    } else if (ctx.multi && ctx.multi->onlineState() == platform::RelayLink::State::Online) {
        view_ = View::Online;
        listAsked_ = 0.0;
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
        // An online room closing leaves us on the server's room list.
        view_ = mp.rejoining()                                            ? View::Waiting
                : mp.onlineState() == platform::RelayLink::State::Online ? View::Online
                                                                          : View::Menu;
        listAsked_ = 0.0;
        sfx.play("menu-back");
    }

    switch (view_) {
    case View::Menu: {
        int before = cursor_;
        if (in.repeat & kMenuUp) cursor_ = (cursor_ + kMenuCount - 1) % kMenuCount;
        if (in.repeat & kMenuDown) cursor_ = (cursor_ + 1) % kMenuCount;
        int choice = (in.down & KEY_A) ? cursor_ : -1;
        if (in.down & KEY_B) choice = 3;
        if (in.touch.down)
            for (int i = 0; i < kMenuCount; ++i)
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
            std::string address = ctx.settings.relayServer;
            if (address.empty()) {
                // Friends run their own relay (server/ in the repository).
                if (!askText("Relay server (host or host:port)", "", 128, address, false)) break;
                std::string h;
                uint16_t port = 0;
                if (!core::relay::parseServerAddress(address, h, port)) {
                    message_ = "That is not a server address.";
                    break;
                }
                ctx.settings.relayServer = address;
                ctx.settings.save();
            }
            std::string error;
            if (mp.connectOnline(address, name_, &error)) {
                sfx.play("menu-select");
                message_.clear();
                view_ = View::Connecting;
                cursor_ = 0;
            } else {
                message_ = error;
            }
        } else if (choice == 3) {
            return ScreenId::SongSelect;
        }
        break;
    }
    case View::Connecting:
    case View::Waiting: {
        using LS = platform::RelayLink::State;
        if (in.down & KEY_B) {
            mp.disconnectOnline();
            view_ = View::Menu;
            cursor_ = 2;
            break;
        }
        if (mp.inRoom()) {
            sfx.play("menu-confirm");
            view_ = View::Room;
            cursor_ = 0;
            break;
        }
        if (mp.rejoining()) break; // Multiplayer retries the connection itself
        if (mp.onlineState() == LS::Failed) {
            message_ = mp.takeOnlineError();
            mp.disconnectOnline();
            view_ = View::Menu;
            cursor_ = 2;
            break;
        }
        if (view_ == View::Connecting && mp.onlineState() == LS::Online) {
            mp.refreshOnlineRooms();
            listAsked_ = Multiplayer::nowMs();
            view_ = View::Online;
            cursor_ = 0;
            break;
        }
        if (view_ == View::Waiting && !mp.onlinePending()) {
            std::string e = mp.takeOnlineError();
            message_ = e.empty() ? std::string("Could not get into the room.") : e;
            view_ = View::Online;
        }
        break;
    }
    case View::Online: {
        if (mp.onlineState() != platform::RelayLink::State::Online) {
            message_ = mp.takeOnlineError();
            if (message_.empty()) message_ = "Lost the connection to the server.";
            mp.disconnectOnline();
            view_ = View::Menu;
            cursor_ = 2;
            break;
        }
        std::string err = mp.takeOnlineError();
        if (!err.empty()) message_ = err;
        if (Multiplayer::nowMs() - listAsked_ > 3000.0) {
            mp.refreshOnlineRooms();
            listAsked_ = Multiplayer::nowMs();
        }
        const auto& rooms = mp.onlineRooms();
        int n = static_cast<int>(rooms.size());
        if (n > 0) {
            if (in.repeat & kMenuUp) cursor_ = (cursor_ + n - 1) % n;
            if (in.repeat & kMenuDown) cursor_ = (cursor_ + 1) % n;
            cursor_ = std::min(cursor_, n - 1);
        }
        int join = (n > 0 && (in.down & KEY_A)) ? cursor_ : -1;
        bool hostRoom = (in.down & KEY_X) != 0, code = (in.down & KEY_Y) != 0, back = (in.down & KEY_B) != 0;
        bool server = (in.down & KEY_START) != 0;
        if (in.down & KEY_SELECT) privateRoom_ = !privateRoom_;
        if (in.touch.down) {
            if (kLeftButton.contains(in.touch.x, in.touch.y)) hostRoom = true;
            else if (kMidButton.contains(in.touch.x, in.touch.y)) code = true;
            else if (kRightButton.contains(in.touch.x, in.touch.y)) back = true;
            else if (kPrivateToggle.contains(in.touch.x, in.touch.y)) privateRoom_ = !privateRoom_;
            else
                for (int i = 0; i < n; ++i) {
                    float ry = kListTop + i * kRowH;
                    if (in.touch.y >= ry && in.touch.y < ry + kRowH - 2 && in.touch.y < kFooterY) join = i;
                }
        }
        if (back) {
            mp.disconnectOnline();
            sfx.play("menu-back");
            view_ = View::Menu;
            cursor_ = 2;
            break;
        }
        if (server) {
            std::string address;
            if (askText("Relay server (host or host:port)", ctx.settings.relayServer, 128, address, false)) {
                std::string h;
                uint16_t port = 0;
                if (!core::relay::parseServerAddress(address, h, port)) {
                    message_ = "That is not a server address.";
                } else {
                    ctx.settings.relayServer = address;
                    ctx.settings.save();
                    std::string error;
                    if (mp.connectOnline(address, name_, &error)) view_ = View::Connecting;
                    else {
                        message_ = error;
                        view_ = View::Menu;
                    }
                }
            }
            break;
        }
        std::string error;
        bool asked = false;
        if (hostRoom) {
            asked = mp.hostOnline(!privateRoom_, &error);
        } else if (code) {
            std::string typed;
            if (askText("Room code", "", core::relay::kCodeLength + 2, typed, true))
                asked = mp.joinOnline(typed, &error);
        } else if (join >= 0) {
            asked = mp.joinOnline(rooms[static_cast<size_t>(join)].code, &error);
        }
        if (asked) {
            sfx.play("menu-select");
            message_.clear();
            view_ = View::Waiting;
        } else if (!error.empty()) {
            message_ = error;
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
            bool online = mp.isOnline();
            mp.leave();
            mp.takeClosedReason();
            sfx.play("menu-back");
            view_ = online ? View::Online : View::Menu;
            listAsked_ = 0.0;
            cursor_ = 0;
            break;
        }
        if ((in.down & KEY_Y) && room.phase != core::net::Phase::Playing) {
            std::string line;
            if (askText("Say something", "", core::net::kMaxChatBytes, line, false)) s->say(line);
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
    const bool onlineView = view_ == View::Connecting || view_ == View::Online || view_ == View::Waiting ||
                            (view_ == View::Room && mp.isOnline());
    text(onlineView ? "online" : "local wireless", kTopWidth - 10, 7, 0.42f, theme::textDim, Align::Right);

    if (view_ == View::Room && s) {
        const auto& room = s->room();
        const core::net::Player* hostPlayer = room.find(room.hostId);
        std::string roomName = (hostPlayer ? hostPlayer->name : std::string("?")) + "'s room";
        text(ellipsize(roomName, 0.6f, 300), 14, 34, 0.6f, theme::text);
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%d/%d players", static_cast<int>(room.players.size()), core::net::kMaxPlayers);
        std::string code = mp.roomCode();
        if (code.empty()) {
            text(buf, kTopWidth - 14, 38, 0.42f, theme::textDim, Align::Right);
        } else {
            text(buf, kTopWidth - 14, 29, 0.38f, theme::textDim, Align::Right);
            text("code " + code, kTopWidth - 14, 42, 0.45f, theme::accent, Align::Right);
        }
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
            // Chat: the last few lines, newest at the bottom.
            const auto& chat = s->chat();
            size_t first = chat.size() > 4 ? chat.size() - 4 : 0;
            for (size_t i = first; i < chat.size(); ++i) {
                float y = 168 + static_cast<float>(i - first) * 15;
                std::string who = ellipsize(chat[i].name, 0.4f, 90) + ":";
                text(who, 14, y, 0.4f, theme::accentAlt);
                text(ellipsize(chat[i].text, 0.4f, kTopWidth - 34 - textWidth(who, 0.4f)), 20 + textWidth(who, 0.4f), y,
                     0.4f, theme::text);
            }
            if (chat.empty() && s->joined()) textCentered("Y: chat", 200, 176, 0.4f, theme::textDim);
        }
    } else if (onlineView) {
        textCentered("Play with friends online", 200, 60, 0.7f, theme::text);
        textCentered("Through your group's own 3su relay server:", 200, 90, 0.45f, theme::textDim);
        textCentered(ellipsize(ctx.settings.relayServer, 0.5f, 360), 200, 108, 0.5f, theme::accentAlt);
        textCentered("Share the room code so friends can join.", 200, 132, 0.45f, theme::textDim);
        textCentered("START: change server    SELECT: public/private", 200, 150, 0.4f, theme::textDim);
        text("Your name: " + name_, 14, 210, 0.45f, theme::textDim);
    } else {
        textCentered("Play with friends", 200, 70, 0.7f, theme::text);
        textCentered("Every console needs 3su and the same beatmap.", 200, 100, 0.45f, theme::textDim);
        textCentered("Nearby: the consoles talk directly, no internet.", 200, 118, 0.45f, theme::textDim);
        textCentered("Online: through a relay server you run yourselves.", 200, 136, 0.45f, theme::textDim);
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
        const char* labels[kMenuCount] = {"Host nearby", "Join nearby", "Online", "Back"};
        for (int i = 0; i < kMenuCount; ++i) {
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
    case View::Connecting:
    case View::Waiting: {
        const char* what = mp.rejoining()                ? "Getting back into the room"
                           : view_ == View::Connecting ? "Connecting to the server"
                                                       : "Opening the room";
        textCentered(what, 160, 100, 0.6f, theme::text);
        float a = static_cast<float>(std::fmod(t / 1000.0, 1.0)) * 6.2832f;
        arc(160, 140, 14, 3, a, 4.2f, theme::accent, 24);
        textCentered("B: cancel", 160, 190, 0.42f, theme::textDim);
        break;
    }
    case View::Online: {
        const auto& rooms = mp.onlineRooms();
        text("Open rooms", 10, 6, 0.5f, theme::accent);
        button(kPrivateToggle, privateRoom_ ? "Private room" : "Public room", theme::surface,
               privateRoom_ ? theme::meh : theme::textDim, 0.4f);
        if (rooms.empty())
            textCentered("No open rooms. Host one, or join by code.", 160, 100, 0.45f, theme::textDim);
        for (size_t i = 0; i < rooms.size(); ++i) {
            float y = kListTop + static_cast<float>(i) * kRowH;
            if (y + kRowH > kFooterY) break;
            bool sel = static_cast<int>(i) == cursor_;
            roundRect(6, y, 308, kRowH - 2, 6, sel ? theme::surfaceHigh : theme::surface);
            if (sel) rect(6, y + 5, 3, kRowH - 12, theme::accent);
            text(ellipsize(rooms[i].hostName + "'s room", 0.45f, 200), 16, y + 2, 0.45f, theme::text);
            text(ellipsize(rooms[i].title, 0.36f, 230), 16, y + 15, 0.36f, theme::textDim);
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d/%d", rooms[i].players, rooms[i].maxPlayers);
            text(buf, 306, y + 7, 0.45f, theme::textDim, Align::Right);
        }
        rect(0, kFooterY, kBottomWidth, kScreenHeight - kFooterY, Rgba(0, 0, 0, 0.75f));
        button(kLeftButton, "Host (X)", theme::accent, theme::background);
        button(kMidButton, "Code (Y)", theme::surfaceHigh, theme::text);
        button(kRightButton, "Back (B)", theme::surfaceHigh, theme::text);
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
