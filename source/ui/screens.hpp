#pragma once

#include <3ds.h>

#include <string>
#include <vector>

#include "audio.hpp"
#include "beatmap.hpp"
#include "gameplay.hpp"
#include "http.hpp"
#include "input.hpp"
#include "listing.hpp"
#include "mod_select.hpp"
#include "multiplayer.hpp"
#include "skin_config.hpp"
#include "skin_draw.hpp"
#include "storage.hpp"
#include "storyboard_view.hpp"
#include "video_view.hpp"

namespace ui {

enum class ScreenId { SongSelect, Play, Results, Settings, Lobby, Browse, Quit };

struct Pointer {
    bool down = false;     // touched this frame (edge)
    bool held = false;
    bool released = false; // let go this frame (edge)
    float x = 0, y = 0;
};

struct FrameInput {
    u32 down = 0, held = 0, repeat = 0;
    Pointer touch;
};

struct PlayResult {
    core::ScoreState score;
    std::vector<double> hitOffsets;
    bool failed = false;
    bool autoplay = false;
    core::ModSet mods;
    int maxComboPossible = 0;
    double window300 = 0.0, window100 = 0.0, window50 = 0.0; // hit windows (ms) for the timing graph
};

struct AppContext {
    platform::Settings settings;
    core::Records records;      // best scores and per-map offsets (records.tsv)
    platform::ScanResult library;
    platform::AudioStream music;
    platform::InputSampler input;
    bool audioOk = false;
    int selected = 0;           // index into library.songs
    PlayResult lastResult;
    std::string message;        // one-line error shown on song select
    double clockDriftMs = 0.0;  // audio position minus game clock at the last sync (perf overlay)

    // Multiplayer.
    Multiplayer* multi = nullptr;
    bool multiPick = false;     // song select is choosing the room's map (host)
    struct {
        bool active = false;    // the current play is a multiplayer round
        u64 zeroTick = 0;       // when the round's time zero is (everyone's at once)
        uint32_t mods = 0;      // the room's mods
    } multiPlay;

    bool importPending = false; // beatmaps were downloaded: import and rescan before song select
};

// The system keyboard (blocks until the player is done). False on cancel.
bool askText(const char* hint, const std::string& initial, size_t maxLen, std::string& out, bool code);

// Multiplayer scoreboard rows (lobby, results, and the play screen's HUD).
void drawStandings(const core::net::RoomInfo& room, uint16_t selfId, float x, float y, float w, int maxRows,
                   float alpha);

class LobbyScreen {
public:
    void enter(AppContext& ctx);
    ScreenId update(AppContext& ctx, const FrameInput& in);
    void draw(AppContext& ctx);

private:
    enum class View { Menu, Searching, Rooms, Room, Connecting, Online, Waiting };
    View view_ = View::Menu;
    int cursor_ = 0;
    float scroll_ = 0.0f;
    std::string message_;
    std::string name_;
    bool privateRoom_ = false;   // online: host rooms off the public list
    double listAsked_ = 0.0;     // online: when the room list was last requested
};

// Beatmap listing: search Mino (catboy.best), preview and download sets
// into the songs folder (imported on the way back to song select).
class BrowseScreen {
public:
    void enter(AppContext& ctx);
    ScreenId update(AppContext& ctx, const FrameInput& in);
    void draw(AppContext& ctx);
    void leave(AppContext& ctx);

private:
    void search(const std::string& query, bool more);
    void select(AppContext& ctx, int index);
    bool inLibrary(const AppContext& ctx, int setId) const;
    void startMedia(AppContext& ctx);

    std::string query_;
    core::listing::StatusFilter status_ = core::listing::StatusFilter::Leaderboard;
    core::listing::SortOrder sort_ = core::listing::SortOrder::Plays;
    std::vector<core::listing::RemoteSet> sets_;
    bool endReached_ = false;
    int cursor_ = 0;
    float scroll_ = 0.0f;
    std::string message_;
    platform::HttpJob searchJob_, downloadJob_, mediaJob_;
    bool searchMore_ = false;
    int pagesAsked_ = 0;
    int downloading_ = -1;          // set id being downloaded
    std::vector<int> downloaded_;   // set ids downloaded this visit
    int mediaFor_ = -1;             // beatmap id whose preview is wanted
    enum class Media { None, Background, Audio } media_ = Media::None;
    bool previewOn_ = true;
    u64 selectTick_ = 0;
};

class SongSelectScreen {
public:
    void enter(AppContext& ctx);
    ScreenId update(AppContext& ctx, const FrameInput& in);
    void draw(AppContext& ctx);

private:
    void select(AppContext& ctx, int index);
    void updatePreview(AppContext& ctx);

    void selectSet(AppContext& ctx, int firstIndex);
    void randomSet(AppContext& ctx);
    // Search and sort (Y, and the bar over the carousel).
    int step(const AppContext& ctx, int from, int dir) const; // next shown song, -1 at the end
    void applySearch(AppContext& ctx);
    void askSearch(AppContext& ctx);
    void clearSearch();
    void sortLibrary(AppContext& ctx);
    std::string search_;
    std::vector<uint8_t> shown_; // per song: passes the search (empty: no search)

    float scroll_ = 0.0f;       // carousel scroll: content y at the top of the carousel
    float targetScroll_ = 0.0f;
    bool freeScroll_ = false;   // dragged or flung by touch: don't snap back to the selection
    float fling_ = 0.0f;        // px per frame after a touch fling
    bool dragging_ = false;
    float dragStartX_ = 0, dragStartY_ = 0, dragLastY_ = 0, dragScroll0_ = 0, dragMoved_ = 0;
    u64 enterTick_ = 0;
    u64 offsetTick_ = 0;        // last L/R offset change, for the toast
    bool recordsDirty_ = false; // a map offset changed since records.tsv was saved
    u32 random_ = 0x3517u;
    u64 selectTick_ = 0;
    bool previewPending_ = false;
    std::vector<std::string> titleCache_;
    std::vector<std::string> subCache_;
    ModSelectOverlay modSelect_;
};

class PlayScreen {
public:
    bool load(AppContext& ctx, const platform::SongEntry& song, std::string* error);
    ScreenId update(AppContext& ctx, const FrameInput& in);
    void draw(AppContext& ctx);
    void leave(AppContext& ctx, bool keepMusic = false);

private:
    enum class State { Playing, Paused, Failed, Finished };

    double gameTimeAt(u64 tick, const AppContext& ctx) const;
    void feedInputs(AppContext& ctx);
    void togglePause(AppContext& ctx, bool pause);
    void restart(AppContext& ctx);
    void finish(AppContext& ctx);
    void skipIntro(AppContext& ctx);
    bool canSkip() const;
    void playHitSounds();

    void drawPlayfield(AppContext& ctx);
    void drawHud(AppContext& ctx);
    void drawPauseMenu();
    void drawLoaderCard(AppContext& ctx);

    const platform::SongEntry* song_ = nullptr;
    core::Beatmap map_;
    core::Gameplay game_;
    platform::GameClock clock_;
    std::vector<core::GameInput> autoInputs_;
    size_t autoIndex_ = 0;
    std::vector<platform::RawInput> raw_;
    State state_ = State::Playing;
    bool musicStarted_ = false;
    bool autoplay_ = false;
    core::ModSet mods_;
    double now_ = 0.0;
    double startTime_ = 0.0;
    double endTime_ = 0.0;
    u64 stateTick_ = 0;
    int pauseChoice_ = 0;
    size_t drawStart_ = 0;
    core::Vec2 cursor_;
    bool cursorVisible_ = false;
    float shownHealth_ = 1.0f;
    int lastCombo_ = 0;
    double comboPulse_ = -1e9;
    float bgDim_ = 0.7f;
    StoryboardView storyboard_;
    VideoView video_;
    bool storyboardOn_ = false;
    int lighten_ = 0;            // 1: video dropped, 2: storyboard not drawn either (frames ran long)
    double frameMs_ = 16.7;      // smoothed frame time
    u64 lastFrameTick_ = 0, lightenTick_ = 0;
    bool passing() const;
    u64 loadTick_ = 0;
    int retries_ = 0;
    core::Vec2 padCursor_;   // circle pad cursor, osu!px
    int padHeld_ = 0;        // click buttons held in circle pad cursor mode
    u64 padTick_ = 0;
    bool multi_ = false;      // a multiplayer round: no pause, retry or skip
    u64 quitAskTick_ = 0;     // START once asks, twice within 2 s leaves the round
    bool stylusDown_ = false;
    size_t soundedResults_ = 0; // results already given their hit sounds
    int soundCombo_ = 0;
    int mapOffsetMs_ = 0; // this map's own offset, on top of the global one
    std::vector<look::FollowAnim> follow_; // per object (sliders use theirs)
    std::vector<bool> followTracking_;
};

class SettingsScreen {
public:
    void enter(AppContext& ctx);
    ScreenId update(AppContext& ctx, const FrameInput& in);
    void draw(AppContext& ctx);

private:
    void stepSkin(AppContext& ctx, int dir);

    int cursor_ = 0;
    int dragging_ = -1;
    float scroll_ = 0.0f; // list scroll in pixels, follows the cursor
    std::vector<core::SkinChoice> skins_;
    int skinIndex_ = 0;
};

class ResultsScreen {
public:
    void enter(AppContext& ctx);
    ScreenId update(AppContext& ctx, const FrameInput& in);
    void draw(AppContext& ctx);

private:
    u64 enterTick_ = 0;
    bool rankSound_ = false;
    bool newBest_ = false; // this play is the map's new best (records)
};

} // namespace ui
