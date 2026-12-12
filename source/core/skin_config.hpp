#pragma once

// Skin choice, skin.ini parsing and the sound lookup order of the built-in
// skins. The built-in skins are rebuilt after lazer's Argon, Argon Pro,
// Triangles and Classic (osu.Game/Skinning, MIT, see THIRD_PARTY_NOTICES.md);
// a user skin is a legacy skin folder imported from an .osk archive.

#include <string>
#include <vector>

#include "beatmap.hpp"

namespace core {

enum class SkinKind { Argon, ArgonPro, Triangles, Classic, User };

struct SkinChoice {
    SkinKind kind = SkinKind::Argon; // lazer's default skin
    std::string userFolder;          // folder name under skins/ (User only)
    bool operator==(const SkinChoice& o) const { return kind == o.kind && userFolder == o.userFolder; }
};

// Settings value: "argon", "argon-pro", "triangles", "classic" or
// "user:<folder>". Anything else (or an unsafe folder name) is Argon.
SkinChoice parseSkinChoice(const std::string& value);
std::string skinChoiceValue(const SkinChoice& c);
// Name shown in the picker ("Argon", "Argon Pro", ..., or the folder name).
std::string skinChoiceLabel(const SkinChoice& c);
// Built-in choices in picker order, then one per user folder.
std::vector<SkinChoice> skinChoices(const std::vector<std::string>& userFolders);

// Optional colour in a skin.ini.
struct SkinColour {
    bool set = false;
    Color c;
};

// The parts of a legacy skin.ini that 3su uses.
struct SkinIni {
    std::string name, author;
    std::vector<Color> comboColours;     // [Colours] Combo1..Combo8, in order
    SkinColour sliderBorder, sliderTrack, sliderBall;
    bool allowSliderBallTint = false;
    bool hitCircleOverlayAboveNumber = true;
    std::string hitCirclePrefix = "default";
    int hitCircleOverlap = -2;
};

void parseSkinIni(const std::string& text, SkinIni& out);

// Combo colours the skin brings (used when the beatmap has none of its own).
const std::vector<Color>& argonComboColours();
const std::vector<Color>& defaultSkinComboColours(); // Triangles and Classic

// RomFS-relative paths to try, in order, for a named sound ("normal-hitclap",
// "combobreak", "menu-select", ...) in a built-in skin. User skins try their
// folder first and then Classic's list. Empty when nothing is bundled.
std::vector<std::string> skinSoundPaths(SkinKind kind, const std::string& name);

// A folder name for an imported .osk ("My Skin (v2).osk" -> "My Skin (v2)").
std::string skinFolderFromArchive(const std::string& archiveName);

} // namespace core
