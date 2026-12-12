# Releasing 3su

Nothing here has been done yet. Publishing a release and listing 3su in
Universal Updater are numycode's decisions and numycode's steps.

## Builds

CI (`build-3ds` job) builds both files on every push and uploads them as
artifacts:

- `3su.3dsx` for the Homebrew Launcher.
- `3su.cia` for the HOME Menu (`make cia`, using `cia/3su.rsf`,
  `cia/banner.png`, `cia/banner.wav` and makerom/bannertool built by
  `tools/build-cia-tools.sh`). Title ID `000400000F351100`, unique ID
  `0xF3511` (996625).

The banner image and sound are made by `tools/make_cia_assets.py` from
`icon.png`. The text uses Pillow's built-in font (Aileron, SIL OFL).

## A release

1. Set `APP_VERSION` in the `Makefile` (it is also the `.cia` version).
2. Test the `.3dsx` and the `.cia` from that commit's CI artifacts on real
   hardware.
3. Create a GitHub release tagged `vX.Y.Z` and attach `3su.3dsx` and
   `3su.cia` with exactly those names. Universal-DB reads the latest GitHub
   release and offers the attached files as downloads.
4. Both builds include the CC BY-NC 4.0 osu-resources assets, so the release
   notes should keep the non-commercial notice from `resources/README.md`.

## Universal Updater (Universal-DB)

Universal Updater lists apps from Universal-DB
(https://db.universal-team.net). Apps are added with the form at
https://db.universal-team.net/app-request, which makes a JSON file for a pull
request or issue on Universal-Team/db. That form asks for:

- the GitHub repository (`numycode/3su`), system (3DS), category (games);
- an icon URL and a banner image URL (for example the raw `icon.png` and
  `cia/banner.png` on the default branch);
- the CIA unique ID (996625);
- how much of the app was made with LLMs.

Their rules (CONTRIBUTING.md in Universal-Team/db) that matter here:

- **LLM use must be declared.** This repository has commits co-authored by
  Claude, so it has to be declared as LLM-generated ("yes"); "minor" is only
  allowed without any LLM-attributed commits.
- **LLM-written pull request or issue text, and LLM-made files for
  Universal-DB itself, are not allowed.** The submission and its description
  have to be written by numycode.
- **Tested on original hardware**, not only an emulator.
- **No copyrighted content without the rights to it.** 3su ships the
  osu-resources samples and textures under their CC BY-NC 4.0 licence. Its
  beatmap listing downloads beatmaps (with their music) from Mino. Their
  maintainers may question either, so it is worth mentioning both openly.
- They recommend that online parts are open source with a changeable address
  (the relay server is; the beatmap mirror address is fixed).
