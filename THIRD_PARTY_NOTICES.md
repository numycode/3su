# Third-party notices

## osu!lazer gameplay rules (ppy/osu)

Parts of `source/core/` are C++ ports of the standard-mode ruleset logic in
[ppy/osu](https://github.com/ppy/osu) at commit
`5d35787b50fe8fecbb66defc4b0eaa7d696dcad2`, which is under the MIT licence below.
Only code was ported. No assets, names or branding from that project are used.

| 3su file | Ported from |
| --- | --- |
| `source/core/difficulty.*` | `osu.Game/Beatmaps/IBeatmapDifficultyInfo.cs`, `osu.Game.Rulesets.Osu/Objects/OsuHitObject.cs`, `osu.Game.Rulesets.Osu/Scoring/OsuHitWindows.cs`, `osu.Game/Rulesets/Objects/Legacy/LegacyRulesetExtensions.cs`, `osu.Game.Rulesets.Osu/Objects/Spinner.cs` |
| `source/core/beatmap.*` (post-processing) | `osu.Game.Rulesets.Osu/Objects/OsuHitObject.cs`, `osu.Game.Rulesets.Osu/Objects/Slider.cs`, `osu.Game/Rulesets/Objects/SliderEventGenerator.cs`, `osu.Game.Rulesets.Osu/Beatmaps/OsuBeatmapProcessor.cs` |
| `source/core/score.*` | `osu.Game/Rulesets/Scoring/HitResult.cs`, `ScoreProcessor.cs`, `HealthProcessor.cs`, `DrainingHealthProcessor.cs`, `osu.Game.Rulesets.Osu/Scoring/OsuScoreProcessor.cs`, `OsuHealthProcessor.cs` |
| `source/core/mods.*` | `osu.Game/Rulesets/Mods/ModEasy.cs`, `ModEasyWithExtraLives.cs`, `ModHardRock.cs`, `ModNoFail.cs`, `ModSuddenDeath.cs`, `ModPerfect.cs`, `ModFailCondition.cs`, `ModDoubleTime.cs`, `ModHalfTime.cs`, `ModNightcore.cs`, `ModRateAdjust.cs`, `ModRelax.cs`, `osu.Game.Rulesets.Osu/Mods/OsuModEasy.cs`, `OsuModHardRock.cs`, `OsuModHidden.cs`, `OsuModRelax.cs`, `osu.Game.Rulesets.Osu/Scoring/OsuScoreMultiplierCalculatorV2.cs` |
| `source/core/hitsounds.*`, `source/core/beatmap.*` (hit samples, slider repeat limit) | `osu.Game/Rulesets/Objects/Legacy/ConvertHitObjectParser.cs`, `osu.Game/Beatmaps/Formats/LegacyBeatmapDecoder.cs` |
| `source/core/gameplay.*` | `osu.Game.Rulesets.Osu/UI/StartTimeOrderedHitPolicy.cs`, `Objects/Drawables/DrawableHitCircle.cs`, `SliderInputManager.cs`, `DrawableSpinner.cs`, `SpinnerSpinHistory.cs`, `Skinning/Default/SpinnerRotationTracker.cs` |
| `source/core/storyboard.*` (ported from commit `6de01889181489597befc0aa2e6b2477b8cfd571`) | `osu.Game/Beatmaps/Formats/LegacyStoryboardDecoder.cs`, `osu.Game/Storyboards/StoryboardSprite.cs`, `StoryboardAnimation.cs`, `Commands/StoryboardCommand.cs`, `StoryboardCommandGroup.cs`, `StoryboardLoopingGroup.cs`, `StoryboardTriggerGroup.cs`, `osu.Game/Storyboards/StoryboardTriggerController.cs`, `StoryboardFlipHCommand.cs`, `StoryboardBlendingParametersCommand.cs`, `Storyboard.cs`, `Drawables/DrawableStoryboard.cs`, `osu.Game/Beatmaps/Legacy/LegacyOrigins.cs`, `LegacyStoryLayer.cs`, `LegacyEventType.cs` |
| `source/ui/skin_draw.*` (Argon, Argon Pro, Triangles and legacy skin pieces, from commit `6de0188`) | `osu.Game.Rulesets.Osu/Skinning/Argon/ArgonMainCirclePiece.cs`, `ArgonSliderBall.cs`, `ArgonSliderBody.cs`, `ArgonFollowCircle.cs`, `ArgonReverseArrow.cs`, `ArgonJudgementPiece.cs`, `ArgonSliderScorePoint.cs`, `ArgonCursor.cs`, `ArgonSpinner.cs`, `ArgonSpinnerDisc.cs`, `ArgonSpinnerRingArc.cs`, `ArgonSpinnerProgressArc.cs`, `ArgonSpinnerTicks.cs`, `Skinning/Default/MainCirclePiece.cs`, `RingPiece.cs`, `FlashPiece.cs`, `KiaiFlash.cs`, `CirclePiece.cs`, `osu.Game/Graphics/Containers/BeatSyncedContainer.cs` (beat timing, in `core::Beatmap::kiaiFlash`), `ExplodePiece.cs`, `DefaultApproachCircle.cs`, `DefaultSliderBall.cs`, `DefaultFollowCircle.cs`, `Skinning/FollowCircle.cs`, `Skinning/Legacy/LegacyFollowCircle.cs`, `DefaultReverseArrow.cs`, `DrawableSliderPath.cs`, `Skinning/SliderBody.cs`, `Skinning/Legacy/LegacySliderBall.cs`, `LegacySliderBody.cs`, `LegacyMainCirclePiece.cs`, `osu.Game.Rulesets.Osu/Objects/Drawables/DrawableSliderBall.cs` |
| `source/ui/browse_screen.cpp` (star rating and status colours, from commit `6de0188`) | `osu.Game/Graphics/OsuColour.cs` |
| `source/core/triangles.*` (from commit `6de0188`) | `osu.Game/Graphics/Backgrounds/Triangles.cs`, `osu.Game.Rulesets.Osu/Skinning/Default/TrianglesPiece.cs`, `CirclePiece.cs` |
| `source/core/skin_config.*`, `source/ui/skin.*` (from commit `6de0188`) | `osu.Game/Skinning/ArgonSkin.cs`, `ArgonProSkin.cs`, `TrianglesSkin.cs`, `DefaultLegacySkin.cs`, `SkinConfiguration.cs`, `LegacySkinDecoder.cs`, `LegacySkinExtensions.cs` |

Changes for the 3DS (touch input, fixed-step simulation) are marked `3su:` in the code.

```
Copyright (c) 2025 ppy Pty Ltd <contact@ppy.sh>.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## Bundled resources (ppy/osu-resources)

`resources/osu-resources/` holds an unmodified subset of
[ppy/osu-resources](https://github.com/ppy/osu-resources) (commit
`d59e825576c8458869f6d936f488916006f4cce8`): gameplay and menu samples and
legacy skin textures. They are © ppy Pty Ltd and licensed under
[CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/), not under the
code licence. The licence text is in
[resources/osu-resources/LICENCE.md](resources/osu-resources/LICENCE.md) and the
file list in [resources/osu-resources/README.md](resources/osu-resources/README.md).
They are packed into the `.3dsx` RomFS, together with that licence and notice.

## osu-framework easing curves (ppy/osu-framework)

`source/core/easing.cpp` is a C++ port of `osu.Framework/Graphics/Transforms/DefaultEasingFunction.cs`
and the numbering of `osu.Framework/Graphics/Easing.cs` from
[ppy/osu-framework](https://github.com/ppy/osu-framework) at commit
`fe47c276c0e980b9e5eee2ac27bcf2a33ee281b3`, under the MIT licence below.

```
Copyright (c) 2024 ppy Pty Ltd <contact@ppy.sh>.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## Beatmap listing: CA certificates, curl and Mbed TLS

- `data/cacert.pem` is the Mozilla CA certificate list as packaged by
  [certifi](https://github.com/certifi/python-certifi) 2026.11.20, used
  unmodified to check the beatmap mirror's HTTPS certificate. It is under the
  [Mozilla Public License 2.0](https://www.mozilla.org/MPL/2.0/); certifi's
  notice is in [third_party/certifi/LICENSE](third_party/certifi/LICENSE).
- The 3DS build links devkitPro's ports of
  [curl](https://curl.se/docs/copyright.html) (curl licence, MIT-style) and
  [Mbed TLS](https://github.com/Mbed-TLS/mbedtls/blob/development/LICENSE)
  (Apache-2.0) for HTTPS.

Beatmaps are searched and downloaded from [Mino](https://catboy.best), a
community mirror run by its own maintainers; 3su is not affiliated with it.
