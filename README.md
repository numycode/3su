# 3su

A free and open-source circle-clicking rhythm game for the Nintendo 3DS family
(homebrew, devkitPro/libctru). It plays standard-mode `.osu` beatmaps that you
copy to the SD card. You tap circles on the bottom screen with the stylus;
the top screen shows the HUD. Play with friends nearby over local wireless, or online
through a small relay server you run yourselves.

3su is an independent project. It is not affiliated with or endorsed by ppy or
osu!. It ships no beatmaps or music. The default gameplay sounds and hit circle
textures are an unmodified subset of a CC BY-NC 4.0 resource set, kept in
[resources/osu-resources/](resources/osu-resources/README.md) with its licence and
attribution, and no logos or other branding.

## Status

Early. Today it has:

- A `.osu` parser for standard mode: metadata, difficulty, timing points, combo colours,
  circles, sliders (linear, bezier, perfect circle, catmull, repeats, ticks) and spinners,
  plus stacking.
- Gameplay rules ported from osu!lazer's standard ruleset (MIT): hit windows, approach and
  fade-in, circle size, stacking, note lock, slider ticks/repeats/tail with lazer's tracking
  and tail leniency, spinners with spin history and bonus ticks, standardised score
  (1,000,000 plus bonus), accuracy, rank, and draining HP with lazer's health values.
  See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- An input thread that polls the touch screen and buttons about every millisecond and
  timestamps them, so judgement does not depend on the 60 fps frame rate.
- Music streaming through NDSP (MP3 via mpg123, Ogg Vorbis via Tremor). The game clock
  comes from the DSP sample position, smoothed with the system tick.
- A dark UI with a lazer-like feel: song select with the beatmap's info wedges over its
  background on the top screen and a touch carousel with a Mods/Random/Options/Play
  footer below; screens fade into each other; a beatmap card while gameplay starts;
  gameplay HUD (score, accuracy, combo, HP, hit-error meter, progress); lazer-style pause
  and fail menus; results with an accuracy ring that fills over the rank ranges, a rolling
  score and a hit timing distribution graph. The music keeps playing from the end of a song
  into results and song select.
- Hit sounds and menu sounds. A beatmap's own samples are used first (custom sample
  sets, per-object and per-slider-edge banks, volumes and file names, as lazer reads
  them), then the skin's sounds, then the bundled CC BY-NC set (see Legal), then 3su's
  own synthesized sounds.
- Local multiplayer over the 3DS's own wireless (no internet or access point): host a
  room or join one nearby from song select (B). The host picks the map and mods; each
  console finds the same beatmap by its MD5 hash, players get ready, and the round
  starts on every console at the same moment. Live scores show during play, and
  everyone's results show afterwards. Up to 8 players.
- Online rooms through your own relay server (`server/`, see `server/README.md`): host a
  public or private room, join from the room list or by its six-character code, then
  play the same way as nearby. Set the server's address the first time you choose
  Online. 3su never connects to any other online service.
- Beatmap downloads in the game: Get in song select searches
  [Mino](https://catboy.best), a community beatmap mirror, plays a short preview, and
  downloads a set (without video) into the songs folder; it is imported when you go back.
  Needs Wi-Fi. 3su never contacts official osu! servers.
- Skins, picked in Settings: Argon (the default, as in lazer), Argon Pro and Triangles,
  rebuilt in code after lazer's, and Classic (the legacy sprite skin). Each has its own
  hit circles and hit animation, approach circle, slider body, ball, follow circle, ticks,
  repeat arrows, cursor, combo colours and hit sounds. Skins you import from `.osk`
  files are listed there too; anything they lack falls back to Classic. Beatmap combo
  colours win over the skin's.
- Beatmap background images (JPEG or PNG) behind song select, gameplay and results,
  decoded on a worker thread and cross-faded. Background dim and blur are settings (dim
  is lighter in breaks).
- Storyboards on the top screen (the map's [Events] and the folder's `.osb`): sprites and
  animations on all layers, every command type and easing, loops, variables, additive
  blending, flips and storyboard samples, with lazer's pass/fail layer rule. Images are
  decoded on a worker thread within a texture budget. Trigger groups are not played yet.
  On/off in Settings.
- Background videos on New 3DS models (MP4/MOV with H.264), decoded by the console's
  hardware decoder on a worker thread and kept in step with the song, including after an
  intro skip. Videos up to 1024 pixels a side are tried; ones bigger than 512 are scaled
  down by the decoder. Old 3DS models, other formats and any decoder failure keep the
  still background. On/off in Settings; `.osz` imports keep MP4/MOV videos only on a
  New 3DS with video on.
- Mods with lazer's rules and score multipliers: Easy (with two extra lives), No Fail,
  Half Time, Hard Rock (with the vertical flip), Sudden Death, Perfect, Double Time,
  Nightcore, Hidden, Relax and Autoplay, picked in a mod select overlay. DT and HT
  currently shift pitch like NC/DC: keeping the pitch needs time stretching, still to do.
- `.osz` import on startup (streaming zip extraction with zlib, CRC checks, safe paths).
- A global audio offset (calibrated from your last play), per-map offsets, local
  best scores, and intro skip.

It builds, and the core passes its host tests. It has not been run on hardware or in an
emulator yet, so expect rough edges.

## Playing

1. Copy `3su.3dsx` to `sdmc:/3ds/`.
2. Make sure `sdmc:/3ds/dspfirm.cdc` exists (dump it with DSP1). Without it there is no sound.
3. Put `.osz` files in `sdmc:/3ds/3su/songs/`. 3su imports them when it starts: each one
   is extracted into its own folder (videos are skipped), and the archive is then moved
   to `sdmc:/3ds/3su/imported/`, which you can empty yourself. The progress bar follows
   the bytes written, so it moves inside big files too; B stops, and an interrupted
   archive picks up again on the next start. Already-extracted folders with `.osu` files
   and audio work too. Or tap Get in song select to download beatmaps over Wi-Fi.
4. Launch 3su from the Homebrew Launcher.

Audio must be MP3 or Ogg Vorbis. Settings are stored in `sdmc:/3ds/3su/settings.ini`.

To import a skin, put its `.osk` file in `sdmc:/3ds/3su/skins/` (or the songs folder);
it is unpacked at the next start and shows up in Settings → Skin. The archive is then
moved to `sdmc:/3ds/3su/skins/imported/`. Its `skin.ini` combo colours, slider colours,
`AllowSliderBallTint`, `HitCircleOverlayAboveNumber`, `HitCirclePrefix` and
`HitCircleOverlap` are used.

To change single files of the Classic skin, put them in `sdmc:/3ds/3su/skin/` named like
`normal-hitnormal.wav`, `soft-hitwhistle.wav`, `drum-hitclap.ogg`, `normal-slidertick.wav`,
`spinnerbonus.wav`, `combobreak.wav` or `menu-confirm.wav` (WAV, Ogg or MP3), and textures
named like `hitcircle@2x.png`, `hitcircleoverlay@2x.png`, `approachcircle@2x.png`,
`sliderb0@2x.png`, `sliderfollowcircle@2x.png`, `sliderscorepoint@2x.png`,
`reversearrow@2x.png`, `cursor@2x.png` and `default-0@2x.png` to `default-9@2x.png`.
Anything missing there falls back to the bundled one. See [resources/README.md](resources/README.md)
for sound sets with their own licences.

### Controls

| Where | Input | Action |
| --- | --- | --- |
| Song select | D-pad, circle pad or C-stick up/down | Previous/next difficulty |
| Song select | D-pad, circle pad or C-stick left/right | Previous/next song set |
| Song select | Drag / tap the list | Scroll; tap a set to open it, a difficulty to pick it, the picked one to play |
| Song select | A or touch Play | Play |
| Song select | X or touch Mods | Mod select (A/touch toggles, Y resets, B closes); Autoplay is in there |
| Song select | Touch Random | Random song set |
| Song select | Y or tap the bar on top | Search (every word must match title, artist, mapper, difficulty or tags; empty clears) |
| Song select | Tap "sort" on the bar | Sort sets by folder, title, artist, mapper, BPM or length |
| Song select | SELECT or touch Options | Settings |
| Song select | L / R | This map's offset -5 / +5 ms (the global one is in Settings; Y there calibrates from the last play) |
| Song select | START | Exit |
| Playing | Stylus | Tap circles, follow sliders, spin spinners |
| Playing | Any face button, D-pad, L or R while the stylus touches | Extra click at the stylus position (for streams) |
| Playing (Circle pad cursor on) | Circle pad / C-stick | Move the cursor |
| Playing (Circle pad cursor on) | A, B, X, Y, L, R, D-pad | Click; hold through sliders |
| Playing | SELECT | Skip the intro |
| Playing | START | Pause (Continue, Retry, Quit) |
| Failed | A on Retry / Quit | Retry or go back to song select |
| Results | X / B | Retry / Back (the first press skips the animation) |

## Testing on hardware

None of this has run on a console or an emulator yet. Turn on Settings → Debug →
Performance overlay: it shows CPU and GPU time per frame (red above 16 ms), how many
vertices the frame drew, audio underruns and the drift between the audio position and
the game clock. Things to check, ideally on an Old 3DS:

- Frame time on dense maps and long sliders (slider bodies are stamped circles; the
  stamp count is capped and spread out so the citro2d vertex buffer cannot overflow).
- Audio underruns with MP3 and Ogg, especially with DT/NC (the decoder has to run 1.5x
  faster). If they happen, larger buffers or a decode thread on the system core are the
  next things to try.
- Clock drift should stay within a few ms; hits should feel on time with offset 0.
- Touch accuracy at each playfield size, and button clicks while touching.
- `.osz` import speed and the library cache (`sdmc:/3ds/3su/library.cache`): the second
  launch should skip parsing unchanged maps.
- Whether `stat` reports modification times on the SD card (the cache also keys on size).

## Building

### 3DS build

With devkitPro installed (`3ds-dev` group, plus `3ds-mpg123` and `3ds-libvorbisidec`):

```sh
make
```

Or with Docker and no local install:

```sh
tools/build-3ds.sh -j4
```

Both produce `3su.3dsx`.

### Core tests (host)

The gameplay core in `source/core/` has no 3DS dependencies and is tested on the host:

```sh
cmake -S . -B build-host
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

CI runs both builds on every push (`.github/workflows/build.yml`).

## Layout

```
source/
  core/       portable: .osu parser, slider curves, difficulty, gameplay rules, scoring,
              hit sample rules, WAV parsing and default sounds, image scaling
  platform/   3DS: audio streaming and game clock, sound effects, image decoding,
              input sampler thread, SD storage, settings
  ui/         citro2d drawing helpers, theme, song select, gameplay, results
  main.cpp    screen loop
tests/        host tests and a hand-written test map
tools/        build helpers
resources/    third-party assets with their own licenses; osu-resources/ is packed
              into the .3dsx RomFS
```

## Roadmap

1. Toolchain and clock: verify audio sync on an old 3DS.
2. Circles: measure frame time on an old 3DS with dense maps.
3. Full standard mode polish: slider render-to-texture for speed, kiai effects.
4. Song select: star ratings.
5. Calibration: touch alignment.
6. Skins: Triangles and legacy spinners, legacy kiai flash.
7. Multiplayer: spectating, host handover.
8. PC packer tool: `.osz` to a console-friendly pack (DSP-ADPCM audio, scaled images).
9. Release builds: `.3dsx` and `.cia` (both built in CI), a first release, and a
   Universal Updater listing (see [RELEASING.md](RELEASING.md)).
10. Beatmap listing: filters (status, stars), fallback mirrors.

## Legal

- Beatmaps belong to their mappers and the music to its rights holders. Players supply
  their own; 3su ships none.
- 3su reads the documented `.osu` file format. Its gameplay rules are ported from the
  MIT-licensed osu!lazer source; attribution and the licence text are in
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). It uses no osu! names, logos or
  branding in the app itself.
- Third-party assets live in `resources/` under their own licenses, not the code license.
  The bundled sounds and textures in `resources/osu-resources/` are © ppy Pty Ltd under
  [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/), unmodified (scaled at
  run time). Because they are packed into the `.3dsx`, builds as a whole may only be
  shared non-commercially, with that attribution and licence kept. 3su is never sold.
  See [resources/README.md](resources/README.md).

## License

The code is under the license in [LICENSE](LICENSE). Bundled assets keep their own
licences (see Legal).
