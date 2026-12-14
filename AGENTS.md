# AGENTS.md: context for agents working on 3su

3su is a free, open-source circle-clicking rhythm game for the Nintendo 3DS
(homebrew, devkitPro/libctru, C++17). It plays standard-mode `.osu` beatmaps
and is meant for playing with friends. The UI and gameplay follow osu!lazer.

## Rules

- Written from scratch. Circl3DS is not a base: don't fork or copy it.
- Lazer behaviour may be ported, with MIT attribution. Add a row to
  `THIRD_PARTY_NOTICES.md` for each ported file, naming the upstream file and
  commit. Reference commits: osu `6de01889181489597befc0aa2e6b2477b8cfd571`,
  osu-framework `fe47c27`, osu-resources `d59e825`.
- osu-resources assets (CC BY-NC 4.0) live only in `resources/osu-resources/`,
  copied unmodified, with their licence, attribution and file table in that
  folder's README. Nothing from them anywhere else.
- No osu!/ppy name, logos, wordmark, mascot, fonts or branding in the app or
  the project. 3su is independent and says so in the README.
- Free forever. Repo licence is MIT, "Copyright (c) 2026 numycode".
- Never connect to official osu! servers. Online play only goes through the
  relay in `server/`, at an address the player enters. Beatmap downloads only
  go to Mino (`https://catboy.best` and `*.catboy.best`); `core::listing::
  allowedUrl` enforces it, redirects included. Mino answers 403 without an
  app User-Agent (`platform::userAgent()`).
- Don't deploy the relay or touch numycode's VPS. A deploy needs numycode's ok
  (see Relay below).
- Git: work on the assigned `claude/...` branch. No force-push, history
  rewrite or repo settings changes. No PRs unless asked. Keep GitHub
  AI/Copilot off.
- If something is blocked, skip it and say so.

## Layout

```
source/main.cpp       app loop, screen switching, AppContext
source/core/          platform-free logic, built for both the host and the 3DS
  beatmap, curve        .osu parsing, slider paths
  gameplay, score       hit windows, judgements, scoring, health (lazer rules)
  difficulty, mods      difficulty adjustments, mod set
  easing                lazer easing functions
  hitsounds, pcm        sample banks and lookup, WAV/PCM decoding
  timestretch           WSOLA tempo change that keeps pitch (DT/HT music)
  storyboard            .osb/.osu storyboard parsing and evaluation
  mp4                   MP4 demuxer for beatmap videos
  image, zip            image helpers, .osz/.osk archive reading
  triangles             Triangles-skin circle particles, clipping to a disc
  skin_config           skin kinds, skin.ini, combo colours, sound lookup order
  md5                   beatmap hashes (multiplayer map matching)
  records               local best scores and per-map offsets (records.tsv)
  json                  small JSON reader for web answers (limited, untrusted input)
  listing               Mino search/download URLs, search parsing, archive names
  netplay               core::net: wire format, Room, Session, Transport
  relay                 core::relay: relay frame protocol, Client (a Transport)
source/platform/      3DS-specific
  audio, sfx            NDSP streaming, hit sounds per skin
  storage               SD layout, .osz/.osk import, settings.ini (Settings)
  input, image_loader   input, PNG/JPEG decoding
  video                 New 3DS MVD (hardware H.264)
  uds_link              local wireless (UDS) Transport
  net                   soc start/stop, internet check, User-Agent
  relay_link            TCP socket (soc) to the relay, drives core::relay::Client
  http                  HTTPS GET on a worker thread (curl + mbedTLS, bundled CA list)
source/ui/            screens and drawing (citro2d)
  gfx, background       primitives, theme, backgrounds with dim/blur
  skin, skin_draw       sprites and per-skin drawing (Argon, Argon Pro, Triangles, Classic, user)
  storyboard_view, video_view
  song_select, play_screen, results_screen, settings_screen, mod_select
  lobby_screen, multiplayer   multiplayer lobby and Session glue
  browse_screen         beatmap listing (Get in song select)
server/               3su-relay (Linux), see server/README.md
tests/                test_main.cpp (core_tests), relay_test.cpp (relay_tests), data/
resources/osu-resources/   CC BY-NC assets, bundled into romfs
tools/build-3ds.sh    3DS build in the devkitpro/devkitarm Docker image
tools/build-cia-tools.sh   makerom + bannertool from pinned source (for `make cia`)
cia/                  .cia settings (3su.rsf), banner image and sound
RELEASING.md          release steps and what Universal Updater listing needs
```

The 3DS Makefile builds `source source/core source/platform source/ui`;
`server/` is host-only. CMake builds `3su_core` plus the tests and, on Unix,
`3su-relay`.

SD paths (shown on the empty song select and in the Settings header):
`sdmc:/3ds/3su/` holds `songs/` (drop `.osz` here), `skins/`
(`.osk` here; imported to `skins/imported`), `skin/` (Classic override
sprites), `settings.ini` and `records.tsv` (best score and offset per map,
keyed by the `.osu` path inside `songs/`; renaming a folder loses them).

## Build and test

```sh
# host tests (CI runs these with ASan/UBSan)
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined"
cmake --build build-host -j && ctest --test-dir build-host --output-on-failure
./build-host/core_tests tests/data   # or run directly

# 3DS build (needs Docker; start dockerd if it isn't running)
tools/build-3ds.sh -j8               # -> 3su.3dsx
```

CI (`.github/workflows/build.yml`) has two jobs: `core-tests` (the sanitizer
ctest run above) and `build-3ds` (`make`, then `make cia` with makerom/bannertool built from
pinned source; uploads `3su.3dsx` and `3su.cia`). Every step lands green. Running the 3DS emulator in the cloud
container was blocked, so hardware testing is done by numycode on a New 2DS XL.

## Done

- Gameplay with lazer rules: circles, sliders, spinners, judgements, score,
  health, mods, results, song select with previews, settings.
- Backgrounds with dim and blur; storyboards (toggle); beatmap video (toggle;
  New 3DS only, Old 3DS falls back to the still background).
- Storyboard memory: each image is decoded 3 s before its first use, shrunk
  to its largest drawn size (cap 512), stored as RGB565/RGBA4444, and freed
  200 ms after its last use, within 12 MB (New) / 6 MB (Old); a seek back
  rescans. Drawing visits only active sprites (`core::SbActiveSet`). When
  frames average over 20 ms in play, the video is dropped, then the
  storyboard stops drawing (samples go on) for the rest of the map.
- Skins: Argon (default), Argon Pro, Triangles, Classic, and user skins from
  `.osk`. Skin picker with a live preview, per-skin hit sounds.
- Local multiplayer over UDS: host, scan and join, synchronised start, live
  standings, shared results. Up to 8 players.
- Online rooms via the relay: public or private rooms, room list, join by a
  6-character code. Server address in Settings key `relay_server` (empty by
  default; prompted on first use; START in the online lobby changes it).
- Beatmap listing (Get in song select): search Mino, background and audio
  preview, download the no-video `.osz` to `songs/`; going back imports it
  and rescans. L cycles the status filter (default leaderboard: status
  1,2,3,4), R the sort (default `play_count:desc`); rows show status, plays
  and a star-coloured dot per difficulty, as lazer's cards. Endpoints:
  `/api/v2/search?query=&limit=&offset=&mode=0&sort=&status=`,
  `/d/{setId}n`, `/preview/audio/{beatmapId}`,
  `/preview/background/{beatmapId}`. The CA list is `data/cacert.pem`
  (certifi, MPL-2.0), embedded with bin2o. App version: `APP_VERSION` in the
  Makefile.

## Multiplayer design

- `core::net::Session` is host-authoritative over an abstract `Transport`
  (UDS or relay). The host sends the room state; clients send hello, ready and
  scores. The Start message carries a delay, and each console stretches its
  lead-in so time zero is the same everywhere. In a round the music never
  starts in `PlayScreen::restart`; it starts when the clock reaches that zero.
- Consoles match the room's map by metadata first, then MD5 of the `.osu`.
- Chat (lobby, Y): players send a line to the host, which cleans it, drops
  lines faster than one a second per player, and sends it to everyone.
- Relay frames are `[u16 LE length][type][fields]`, max 4096 bytes; game
  packets max 1400. The relay is a plain forwarder. Node 1 is the host, and
  the room closes when the host leaves.

## Input limits

Beatmaps, archives and packets come from other people, so parsers refuse or
clamp instead of trusting them:
- `.osu`: a slider with over 9000 repeats refuses the whole map (lazer's
  rule); a slider keeps at most 8192 ticks (our 3DS memory guard, marked
  `shortcut:`). Numbers that are not finite fall back to defaults, and
  integer casts are clamped so UBSan stays quiet.
- Relay: a dropped connection gets `Limits::closeGraceMs` (5 s) to take its
  last bytes, then is closed anyway.
- Room codes use one alphabet, `core::relay::kCodeAlphabet`, for relay and
  console.

## Relay status

Written and tested (`relay_tests`, including a real localhost server). Not
deployed. A deploy needs numycode's ok plus a free TCP port next to Velocity
on the VPS (default 27461, set with `--port`), the firewall opened for it,
the binary and a systemd unit (example in `server/README.md`).

## Untested on hardware

- Slider ball look and rotation.
- Storyboards: placement, performance (H!GH D!VE lagged before the just-in-time loading; untested since), RGBA4 banding, the frame-time fallback, additive blending, trigger groups. Blur look. The
  4:3 clip of non-widescreen storyboards (GPU scissor, x 40..360).
- Video: MVD access from the Homebrew Launcher, colour/byte order, scaling
  above 512 px, B-frame order, sync and seeking.
- All skin visuals (Argon judgements with ring bursts, Argon reverse-arrow pulse, kiai flash, follow-circle animations, circle triangles, Argon spinner), `.osk` import on SD, skin preview performance.
- UDS: host/scan/join, chat, beacon data, peers, timeouts, start sync (also on a
  map with no lead-in, where the music now waits for the shared zero),
  8 players.
- Online: soc init, DNS and connect on Wi-Fi, room list, code entry with the
  system keyboard, a round between two consoles, Wi-Fi dropping mid-round and the rejoin after it.
- Beatmap listing: TLS handshake with mbedTLS on the console, search answers,
  the preview endpoints (only the background one is confirmed by another
  client), download speed and the 400 MB cap, import on return, memory use.

## Known gaps

- Storyboard triggers: no trigger lives past the sprite's own lifetime,
  and only the 8 latest firings per sprite are kept (`shortcut:`).
- Skin extras: Triangles and legacy spinners (Argon has its own; no
  damping, per-spin flash, bonus or SPM counter yet), the legacy skins' kiai flash (Argon and
  Triangles have theirs), triangles in the Triangles hit explosion. Legacy follow-circle
  press animation isn't shortened near the slider end (`shortcut:`).
- Multiplayer: no spectating. Reconnect is online-only: a player whose
  connection drops reconnects and rejoins the same code (3 tries, as a new
  player; mid-round it waits for the next round); local wireless has none.
  No host handover: a UDS network belongs to the host console, and the
  relay closes a room when node 1 leaves, so it needs a relay protocol
  change (numycode's call). Chat lines are sent once (a lost UDS frame
  loses the line).
- Beatmap listing: no star-range filter, no fallback mirror (osu.direct,
  Sayobot) yet.
- Release and Universal Updater listing: prepared, not done (RELEASING.md).
  Publishing a release or submitting to Universal-DB needs numycode's own
  yes, and Universal-DB forbids LLM-written submissions, so numycode writes
  those.
- Local scores: the best non-failed, non-autoplay play per map shows in
  song select ("your best") and as NEW BEST on results. L/R in song select
  now change the map's own offset; the global one is in Settings.
- Calibration is lazer's "use last play": Y on Settings > Audio offset sets
  the global offset from the last play's mean hit error (10+ hits, not
  autoplay). There is no separate tap-along screen.
- DT/HT music goes through `core::TimeStretch` (NC still changes the DSP
  rate). Untested on hardware: CPU cost on an Old 3DS, sound quality, and
  sync (the stretched position is the nominal one, off by up to ~10 ms).
- Song select search (Y or the top bar; a filter, so navigation skips
  hidden maps; B or the "B: clear" chip clears it before B leaves) and sort (tap "sort"; `song_sort` in settings.ini, re-applied
  on every enter). Y no longer picks a random set; the Random button does.
- Not done: star rating (a port of lazer's difficulty calculator needs
  reference values to check against), touch alignment, the PC packer tool.
- Roadmap in `README.md`.
