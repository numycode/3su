#pragma once

// The easing curves storyboards use, numbered as in .osu/.osb files.
// Ported from osu-framework's DefaultEasingFunction (MIT, ppy Pty Ltd);
// see THIRD_PARTY_NOTICES.md.

namespace core {

// `easing` is the number from the file (0 = linear); t in 0..1.
double applyEasing(int easing, double t);

} // namespace core
