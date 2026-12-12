#include "skin_config.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string_view>

#include "pcm.hpp"
#include "zip.hpp"

namespace core {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

std::string lowerCopy(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool parseColour(std::string_view v, Color& out) {
    int vals[3];
    for (int i = 0; i < 3; ++i) {
        v = trim(v);
        if (v.empty()) return false;
        size_t comma = v.find(',');
        std::string part(trim(v.substr(0, comma)));
        char* end = nullptr;
        long n = std::strtol(part.c_str(), &end, 10);
        if (end == part.c_str()) return false;
        vals[i] = static_cast<int>(std::clamp(n, 0L, 255L));
        if (comma == std::string_view::npos) {
            if (i < 2) return false;
            v = {};
        } else {
            v.remove_prefix(comma + 1);
        }
    }
    out.r = static_cast<uint8_t>(vals[0]);
    out.g = static_cast<uint8_t>(vals[1]);
    out.b = static_cast<uint8_t>(vals[2]);
    return true;
}

bool parseBool(std::string_view v) {
    std::string l = lowerCopy(trim(v));
    return l == "1" || l == "true" || l == "yes";
}

// A folder name the settings may point at: no path separators or "..".
bool safeFolder(const std::string& name) {
    return !name.empty() && name != "." && name != ".." && name.find('/') == std::string::npos &&
           name.find('\\') == std::string::npos && name.find(':') == std::string::npos;
}

} // namespace

SkinChoice parseSkinChoice(const std::string& value) {
    SkinChoice c;
    if (value == "argon-pro") c.kind = SkinKind::ArgonPro;
    else if (value == "triangles") c.kind = SkinKind::Triangles;
    else if (value == "classic") c.kind = SkinKind::Classic;
    else if (value.rfind("user:", 0) == 0 && safeFolder(value.substr(5))) {
        c.kind = SkinKind::User;
        c.userFolder = value.substr(5);
    }
    return c;
}

std::string skinChoiceValue(const SkinChoice& c) {
    switch (c.kind) {
    case SkinKind::ArgonPro: return "argon-pro";
    case SkinKind::Triangles: return "triangles";
    case SkinKind::Classic: return "classic";
    case SkinKind::User: return "user:" + c.userFolder;
    default: return "argon";
    }
}

std::string skinChoiceLabel(const SkinChoice& c) {
    switch (c.kind) {
    case SkinKind::ArgonPro: return "Argon Pro";
    case SkinKind::Triangles: return "Triangles";
    case SkinKind::Classic: return "Classic";
    case SkinKind::User: return c.userFolder;
    default: return "Argon";
    }
}

std::vector<SkinChoice> skinChoices(const std::vector<std::string>& userFolders) {
    std::vector<SkinChoice> out = {{SkinKind::Argon, {}}, {SkinKind::ArgonPro, {}}, {SkinKind::Triangles, {}},
                                   {SkinKind::Classic, {}}};
    std::vector<std::string> sorted;
    for (const std::string& f : userFolders)
        if (safeFolder(f)) sorted.push_back(f);
    std::sort(sorted.begin(), sorted.end(), [](const std::string& a, const std::string& b) {
        return lowerCopy(a) < lowerCopy(b);
    });
    for (const std::string& f : sorted) out.push_back({SkinKind::User, f});
    return out;
}

void parseSkinIni(const std::string& text, SkinIni& out) {
    out = SkinIni{};
    std::string section;
    size_t pos = 0;
    // Skip a UTF-8 byte order mark.
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        pos = 3;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string_view line(text.data() + pos, (nl == std::string::npos ? text.size() : nl) - pos);
        pos = nl == std::string::npos ? text.size() : nl + 1;
        size_t comment = line.find("//");
        if (comment != std::string_view::npos) line = line.substr(0, comment);
        line = trim(line);
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            section = lowerCopy(line.substr(1, line.size() - 2));
            continue;
        }
        size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        std::string key = lowerCopy(trim(line.substr(0, colon)));
        std::string_view value = trim(line.substr(colon + 1));
        if (section == "general") {
            if (key == "name") out.name = std::string(value);
            else if (key == "author") out.author = std::string(value);
            else if (key == "allowsliderballtint") out.allowSliderBallTint = parseBool(value);
            else if (key == "hitcircleoverlayabovenumber" || key == "hitcircleoverlayabovenumer")
                out.hitCircleOverlayAboveNumber = parseBool(value);
        } else if (section == "colours") {
            Color c;
            if (!parseColour(value, c)) continue;
            if (key.rfind("combo", 0) == 0 && key.size() > 5 && std::isdigit(static_cast<unsigned char>(key[5]))) {
                if (out.comboColours.size() < 8) out.comboColours.push_back(c);
            } else if (key == "sliderborder") {
                out.sliderBorder = {true, c};
            } else if (key == "slidertrackoverride") {
                out.sliderTrack = {true, c};
            } else if (key == "sliderball") {
                out.sliderBall = {true, c};
            }
        } else if (section == "fonts") {
            if (key == "hitcircleprefix") {
                std::string p(value);
                std::replace(p.begin(), p.end(), '\\', '/');
                if (!p.empty() && p.find("..") == std::string::npos && p.front() != '/' &&
                    p.find(':') == std::string::npos)
                    out.hitCirclePrefix = p;
            } else if (key == "hitcircleoverlap") {
                std::string v(value);
                out.hitCircleOverlap = std::clamp(std::atoi(v.c_str()), -64, 64);
            }
        }
    }
}

const std::vector<Color>& argonComboColours() {
    // ArgonSkin.SetDefaultConfiguration: orange, green, blue, red, yellow, purple.
    static const std::vector<Color> c = {{241, 116, 0}, {0, 241, 53}, {0, 82, 241},
                                         {241, 0, 0},   {232, 235, 0}, {92, 0, 241}};
    return c;
}

const std::vector<Color>& defaultSkinComboColours() {
    // SkinConfiguration.DEFAULT_COMBO_COLOURS.
    static const std::vector<Color> c = {{255, 192, 0}, {0, 202, 0}, {18, 124, 255}, {242, 24, 57}};
    return c;
}

std::vector<std::string> skinSoundPaths(SkinKind kind, const std::string& name) {
    std::vector<std::string> out;
    const std::string base = bundledSoundPath(name);
    // Only gameplay sounds differ between the built-in skins.
    const bool gameplay = base.rfind("Samples/Gameplay/", 0) == 0;
    if (gameplay) {
        switch (kind) {
        case SkinKind::ArgonPro:
            out.push_back("Samples/Gameplay/ArgonPro/" + name + ".wav");
            out.push_back("Samples/Gameplay/Argon/" + name + ".wav");
            break;
        case SkinKind::Argon: out.push_back("Samples/Gameplay/Argon/" + name + ".wav"); break;
        case SkinKind::Classic:
        case SkinKind::User:
            out.push_back("Skins/Legacy/" + name + ".wav");
            out.push_back("Skins/Legacy/" + name + ".mp3");
            break;
        case SkinKind::Triangles: break;
        }
    }
    if (!base.empty()) out.push_back(base);
    return out;
}

std::string skinFolderFromArchive(const std::string& archiveName) {
    std::string stem = archiveName;
    size_t dot = stem.rfind('.');
    if (dot != std::string::npos && dot > 0) stem = stem.substr(0, dot);
    std::string s = sanitizeFileName(stem);
    // Trailing dots and spaces are not allowed at the end of FAT names.
    while (!s.empty() && (s.back() == '.' || s.back() == ' ')) s.pop_back();
    if (s.empty() || s == "imported") s = "skin";
    return s;
}

} // namespace core
