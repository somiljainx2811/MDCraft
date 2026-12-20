// settings.h - the user's preferences (theme, accent, fonts, sort order, text width). Saved as JSON in the
// app's config folder, separate from the notes, so they follow the person rather than the vault.

#ifndef MDCRAFT_NOTES_SETTINGS_H
#define MDCRAFT_NOTES_SETTINGS_H

#include <filesystem>
#include <fstream>
#include <string>

#include "json.hpp"

namespace nt::notes {

// How the file list is ordered.
enum class SortMode { Name = 0, Modified = 1, Created = 2, Size = 3, Manual = 4 };

struct Settings {
    std::string theme = "dark";      // "dark" | "light"
    int accent = 0;                  // index into theme::AccentSwatch
    std::string text_font;           // family name from the fonts folder; empty = the bundled font
    std::string code_font;           // same, for code
    SortMode sort = SortMode::Name;
    bool sort_descending = false;
    bool folders_first = true;
    float column_width = 780.0f;     // widest the text column may get (px)
    bool show_heatmap = true;

    nlohmann::json ToJson() const {
        nlohmann::json j;
        j["theme"] = theme;
        j["accent"] = accent;
        j["text_font"] = text_font;
        j["code_font"] = code_font;
        j["sort"] = static_cast<int>(sort);
        j["sort_descending"] = sort_descending;
        j["folders_first"] = folders_first;
        j["column_width"] = column_width;
        j["show_heatmap"] = show_heatmap;
        return j;
    }

    void FromJson(const nlohmann::json& j) {
        auto str = [&](const char* k, std::string* out) { if (j.contains(k) && j[k].is_string()) *out = j[k].get<std::string>(); };
        str("theme", &theme);
        str("text_font", &text_font);
        str("code_font", &code_font);
        if (j.contains("accent") && j["accent"].is_number_integer()) accent = j["accent"].get<int>();
        if (j.contains("sort") && j["sort"].is_number_integer()) { const int v = j["sort"].get<int>(); if (v >= 0 && v <= 4) sort = static_cast<SortMode>(v); }
        if (j.contains("sort_descending") && j["sort_descending"].is_boolean()) sort_descending = j["sort_descending"].get<bool>();
        if (j.contains("folders_first") && j["folders_first"].is_boolean()) folders_first = j["folders_first"].get<bool>();
        if (j.contains("column_width") && j["column_width"].is_number()) column_width = std::clamp(j["column_width"].get<float>(), 560.0f, 1100.0f);
        if (j.contains("show_heatmap") && j["show_heatmap"].is_boolean()) show_heatmap = j["show_heatmap"].get<bool>();
    }

    bool Load(const std::filesystem::path& file) {
        std::ifstream f(file);
        if (!f) return false;
        try { FromJson(nlohmann::json::parse(f)); } catch (...) { return false; }
        return true;
    }

    bool Save(const std::filesystem::path& file) const {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        std::ofstream f(file, std::ios::trunc);
        if (!f) return false;
        f << ToJson().dump(1);
        return true;
    }
};

inline const char* SortName(SortMode m) {
    switch (m) {
        case SortMode::Name: return "Name";
        case SortMode::Modified: return "Modified";
        case SortMode::Created: return "Created";
        case SortMode::Size: return "Size";
        case SortMode::Manual: return "Manual";
    }
    return "Name";
}

}  // namespace nt::notes

#endif  // MDCRAFT_NOTES_SETTINGS_H
