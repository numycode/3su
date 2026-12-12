# Sounds and textures from osu-resources (CC BY-NC 4.0)

This folder holds a selection of unmodified files from the **osu-resources**
repository, <https://github.com/ppy/osu-resources>, at commit
`d59e825576c8458869f6d936f488916006f4cce8` (2026-12-04).

- **Licensor and copyright:** ppy Pty Ltd
- **Licence:** Creative Commons Attribution-NonCommercial 4.0 International
  (CC BY-NC 4.0). The full licence text is in [LICENCE.md](LICENCE.md) and at
  <https://creativecommons.org/licenses/by-nc/4.0/legalcode>.
- **Changes:** none. The files are copied as they are. 3su decodes them and
  scales them down at run time to fit the 3DS screen and memory.
- **Non-commercial:** these files, and any 3su build that includes them, may
  only be used and shared non-commercially. 3su is free and is never sold.
- **Not covered:** this folder is not covered by 3su's code licence (MIT, see
  the top-level `LICENSE`). The licence of these files does not cover any
  trademarks. 3su uses no osu! or ppy names, logos or other branding, and
  none of the files here contain any. Fonts from osu-resources are licensed
  separately and are not included.
- **No endorsement:** 3su is an independent project. Neither ppy Pty Ltd nor
  osu! endorse it.

The build packs this folder, this notice and the licence included, into the
`.3dsx` as its RomFS. A skin the player imports, and for the Classic skin
files in `sdmc:/3ds/3su/skin/`, take precedence over these. Sounds that are not here
fall back to 3su's own synthesized sounds.

## Files

| Path | Used for |
| --- | --- |
| `Samples/Gameplay/{normal,soft,drum}-{hitnormal,hitwhistle,hitfinish,hitclap,slidertick}.wav` | Default hit sounds |
| `Samples/Gameplay/spinnerbonus.wav`, `combobreak.mp3`, `failsound.wav` | Spinner bonus, combo break, fail |
| `Samples/Gameplay/Argon/{normal,soft,drum}-{hitnormal,hitwhistle,hitfinish,hitclap,slidertick}.wav`, `combobreak.wav`, `spinnerbonus.wav` | Argon skin hit sounds |
| `Samples/Gameplay/ArgonPro/{normal,soft,drum}-{hitnormal,hitwhistle,hitfinish,hitclap,slidertick}.wav` | Argon Pro skin hit sounds |
| `Skins/Legacy/{normal,soft,drum}-{hitnormal,hitwhistle,hitfinish,hitclap,slidertick}.wav`, `spinnerbonus.wav`, `failsound.mp3` | Classic skin hit sounds |
| `Textures/Gameplay/osu/approachcircle.png`, `disc.png`, `repeat-edge-piece.png` | Approach circle (Argon, Triangles), Triangles circle, Argon repeat arrow |
| `Samples/UI/default-hover.wav`, `default-select.wav`, `screen-back.wav` | Menu hover, select, back |
| `Samples/SongSelect/confirm-selection.wav` | Starting a song |
| `Samples/Results/rank-impact-pass.wav`, `rank-impact-fail.wav` | Rank appearing on the results screen |
| `Skins/Legacy/hitcircle@2x.png`, `hitcircleoverlay@2x.png`, `approachcircle@2x.png` | Hit circles and approach circles |
| `Skins/Legacy/default-0@2x.png` … `default-9@2x.png` | Combo numbers |
| `Skins/Legacy/sliderb0@2x.png` … `sliderb9@2x.png`, `sliderb-nd@2x.png`, `sliderb-spec@2x.png` | Slider ball (animation frames, base, shine) |
| `Skins/Legacy/sliderfollowcircle@2x.png`, `sliderscorepoint@2x.png`, `reversearrow@2x.png` | Follow circle, ticks, repeat arrows |
| `Skins/Legacy/cursor@2x.png` | Cursor |
