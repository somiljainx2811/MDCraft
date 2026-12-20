// paths.h - where MDCraft keeps things.
//
//   notes (the vault):  ~/Notes   (Windows: %USERPROFILE%\Notes)
//                       override: command line (mdcraft /path/to/folder) or the MDCRAFT_VAULT variable
//   settings:           ~/.config/mdcraft/settings.json   (XDG_CONFIG_HOME respected; %APPDATA%\MDCraft on Windows)
//   extra fonts:        <Project_Dependency>/fonts, ~/.config/mdcraft/fonts, or the folders in MDCRAFT_FONTS

#ifndef MDCRAFT_APP_PATHS_H
#define MDCRAFT_APP_PATHS_H

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace nt::app {

inline std::string HomeDir() {
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    return home && *home ? home : "";
}

inline std::string DefaultVault() {
    namespace fs = std::filesystem;
    for (const char* var : {"MDCRAFT_VAULT", "NOTES_VAULT"})
        if (const char* v = std::getenv(var); v && *v) return v;
    const std::string home = HomeDir();
    if (home.empty()) return "Notes";
    return (fs::path(home) / "Notes").string();
}

// Folder for the app's own settings (not the notes).
inline std::filesystem::path ConfigDir() {
    namespace fs = std::filesystem;
    if (const char* v = std::getenv("MDCRAFT_CONFIG"); v && *v) return fs::path(v);
#if defined(_WIN32)
    if (const char* a = std::getenv("APPDATA"); a && *a) return fs::path(a) / "MDCraft";
#elif defined(__APPLE__)
    if (!HomeDir().empty()) return fs::path(HomeDir()) / "Library" / "Application Support" / "MDCraft";
#else
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) return fs::path(x) / "mdcraft";
    if (!HomeDir().empty()) return fs::path(HomeDir()) / ".config" / "mdcraft";
#endif
    return fs::path(".mdcraft-config");
}

// Every folder that is searched for .ttf / .otf font files, most specific first.
inline std::vector<std::string> FontDirs() {
    namespace fs = std::filesystem;
    std::vector<std::string> dirs;
    if (const char* v = std::getenv("MDCRAFT_FONTS"); v && *v) {
        std::string list = v;
#if defined(_WIN32)
        const char sep = ';';
#else
        const char sep = ':';
#endif
        size_t start = 0;
        while (start <= list.size()) {
            const size_t end = list.find(sep, start);
            const std::string part = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!part.empty()) dirs.push_back(part);
            if (end == std::string::npos) break;
            start = end + 1;
        }
    }
#ifdef MDCRAFT_FONT_DIR
    dirs.push_back(MDCRAFT_FONT_DIR);   // <Project_Dependency>/fonts, baked in at build time: drop new fonts here
#endif
    dirs.push_back((ConfigDir() / "fonts").string());
    dirs.push_back("src/assets/fonts");  // copied next to the executable by the build (cwd = executable folder)
    return dirs;
}

}  // namespace nt::app

#endif  // MDCRAFT_APP_PATHS_H
