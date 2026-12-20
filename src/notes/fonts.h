// fonts.h - finds the font families the user dropped into the fonts folder(s).
//
// Files are grouped by name: "Lora-Regular.ttf" + "Lora-Bold.ttf" -> family "Lora"; a lone "Lobster.ttf" is a
// family with a regular weight only (bold text is then drawn by thickening it). Italic files and variable fonts
// ("[wght]") are skipped: the renderer bakes static outlines only.

#ifndef MDCRAFT_NOTES_FONTS_H
#define MDCRAFT_NOTES_FONTS_H

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace nt::notes {

struct FontFamily {
    std::string name;      // shown in the settings page
    std::string regular;   // path
    std::string bold;      // path, empty when the family has no bold file
    bool monospace_hint = false;
};

namespace fontdetail {
inline std::string Lower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }
inline bool Contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
}  // namespace fontdetail

inline std::vector<FontFamily> DiscoverFonts(const std::vector<std::string>& dirs) {
    namespace fs = std::filesystem;
    using namespace fontdetail;
    std::map<std::string, FontFamily> by_key;   // lower-case family name -> family
    for (const std::string& dir : dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) continue;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            const std::string ext = Lower(it->path().extension().string());
            if (ext != ".ttf" && ext != ".otf") continue;
            std::string stem = it->path().stem().string();
            const std::string low = Lower(stem);
            if (Contains(low, "italic") || Contains(low, "oblique") || Contains(low, "[") ) continue;
            if (Contains(low, "notosansjp") || Contains(low, "notosanssc") || Contains(low, "notosanscjk")) continue;   // CJK fallbacks, not choices

            // split "Family-Style" / "Family_Style" at the last separator when the tail looks like a weight
            std::string family = stem, style;
            const size_t cut = stem.find_last_of("-_");
            if (cut != std::string::npos && cut > 0) {
                const std::string tail = Lower(stem.substr(cut + 1));
                static const char* styles[] = {"regular", "book", "normal", "medium", "light", "thin", "bold", "semibold", "demibold", "extrabold", "black", "heavy", "roman"};
                for (const char* sname : styles) if (tail == sname) { family = stem.substr(0, cut); style = tail; }
            }
            for (char& c : family) if (c == '_') c = ' ';
            const std::string key = Lower(family);
            FontFamily& fam = by_key[key];
            if (fam.name.empty()) fam.name = family;
            const bool bold = style == "bold" || style == "semibold" || style == "demibold" || style == "extrabold";
            const std::string path = it->path().string();
            if (bold) { if (fam.bold.empty() || style == "semibold" || style == "bold") fam.bold = path; }
            else if (style == "regular" || style == "roman" || style == "book" || style == "normal" || style.empty()) fam.regular = path;
            else if (fam.regular.empty()) fam.regular = path;   // light/medium/...: better than nothing
            if (Contains(key, "mono") || Contains(key, "code") || Contains(key, "courier") || Contains(key, "consol")) fam.monospace_hint = true;
        }
    }
    std::vector<FontFamily> out;
    for (auto& [key, fam] : by_key) if (!fam.regular.empty()) out.push_back(fam);
    std::sort(out.begin(), out.end(), [](const FontFamily& a, const FontFamily& b) { return Lower(a.name) < Lower(b.name); });
    // the same family found in several folders was merged above; the first folder listed won for each file
    return out;
}

}  // namespace nt::notes

#endif  // MDCRAFT_NOTES_FONTS_H
