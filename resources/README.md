# Third-party resources

This folder is for assets (skins, sounds, fonts) that are not covered by the
project's code license. Each asset set goes in its own subfolder with its own
`LICENSE` file and a short note on where it came from.

Rules:

- No osu! or ppy names, logos or other branding, even if an asset pack includes them.
- Keep the asset license next to the assets, and list the set below.
- Non-commercial licenses (for example CC BY-NC 4.0) are fine here because 3su is
  never sold, but such assets cannot be relicensed under the code license.
  Builds that include them must keep the attribution and the license text.

3su's own fallback sounds are synthesized in code. The sets below are bundled
into the `.3dsx` (RomFS).

## Sounds from another set

With the Classic skin, 3su looks for sounds in `sdmc:/3ds/3su/skin/` before its built-in ones (an imported skin uses its own folder). You can copy
WAV/Ogg/MP3 files from a sound set whose licence allows it there yourself, for example
a CC BY-NC 4.0 set such as the lazer resources' gameplay samples, keeping that set's
licence and attribution with the files. File names follow the `.osu` sample names
(`normal-hitnormal`, `soft-hitclap`, `drum-slidertick`, `spinnerbonus`, `combobreak`, ...)
plus 3su's `menu-select`, `menu-hover`, `menu-confirm` and `menu-back`. If such a set is
bundled, it goes in its own subfolder here with its licence, and in the table below.

| Set | Source | License |
| --- | --- | --- |
| [osu-resources/](osu-resources/README.md): hit sounds, menu sounds, hit circle, slider and cursor textures | [ppy/osu-resources](https://github.com/ppy/osu-resources) at `d59e825`, © ppy Pty Ltd | CC BY-NC 4.0 ([LICENCE.md](osu-resources/LICENCE.md)) |
