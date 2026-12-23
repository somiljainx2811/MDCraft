#include "util/clipboard_image.h"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

#include "util/process.h"

namespace nt::util {

namespace {

struct Backend {
    std::vector<std::string> list_types;
    std::vector<std::string> (*get)(const std::string& mime);
};

std::vector<std::string> WlGet(const std::string& mime) { return {"wl-paste", "--no-newline", "--type", mime}; }
std::vector<std::string> XclipGet(const std::string& mime) { return {"xclip", "-selection", "clipboard", "-t", mime, "-o"}; }

const char* ExtFor(const std::string& mime) {
    if (mime == "image/png") return "png";
    if (mime == "image/jpeg") return "jpg";
    if (mime == "image/webp") return "webp";
    if (mime == "image/gif") return "gif";
    if (mime == "image/bmp") return "bmp";
    return nullptr;
}

std::string PercentDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            out.push_back(static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

bool HasImageExt(const std::string& path, std::string* ext) {
    size_t dot = path.rfind('.');
    if (dot == std::string::npos) return false;
    std::string e;
    for (char c : path.substr(dot + 1)) e.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (e == "jpeg") e = "jpg";
    if (e == "png" || e == "jpg" || e == "webp" || e == "gif" || e == "bmp") { *ext = e; return true; }
    return false;
}

}  // namespace

bool ReadClipboardImage(ClipImage* out, std::string* error) {
#if defined(_WIN32)
    if (error) *error = "pasting images is not supported on Windows yet (drag the image file into the window instead)";
    return false;
#else
    const bool wayland = std::getenv("WAYLAND_DISPLAY") != nullptr && ExecutableExists("wl-paste");
    const bool x11 = ExecutableExists("xclip");
    if (!wayland && !x11) {
        if (error) *error = "to paste images install wl-clipboard (Wayland) or xclip (X11): sudo dnf install wl-clipboard xclip";
        return false;
    }
    std::vector<std::string> list_cmd = wayland ? std::vector<std::string>{"wl-paste", "--list-types"}
                                                : std::vector<std::string>{"xclip", "-selection", "clipboard", "-t", "TARGETS", "-o"};
    auto get = wayland ? WlGet : XclipGet;

    std::string types_raw, err;
    if (!RunCapture(list_cmd, &types_raw, &err, 3.0)) {
        if (error) *error = "the clipboard has no image";
        return false;
    }
    std::vector<std::string> types;
    std::istringstream ss(types_raw);
    for (std::string line; std::getline(ss, line);) if (!line.empty()) types.push_back(line);
    auto has = [&](const std::string& t) { for (auto& x : types) if (x == t) return true; return false; };

    for (const char* mime : {"image/png", "image/jpeg", "image/webp", "image/gif", "image/bmp"}) {
        if (!has(mime)) continue;
        std::string data;
        if (!RunCapture(get(mime), &data, &err, 10.0) || data.empty()) continue;
        out->bytes = std::move(data);
        out->ext = ExtFor(mime);
        return true;
    }
    // An image file copied in a file manager arrives as a list of file:// URIs.
    if (has("text/uri-list")) {
        std::string uris;
        if (RunCapture(get("text/uri-list"), &uris, &err, 3.0)) {
            std::istringstream us(uris);
            for (std::string line; std::getline(us, line);) {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
                if (line.compare(0, 7, "file://") != 0) continue;
                std::string path = PercentDecode(line.substr(7));
                std::string ext;
                if (!HasImageExt(path, &ext)) continue;
                std::ifstream f(path, std::ios::binary);
                if (!f) continue;
                out->bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
                out->ext = ext;
                return !out->bytes.empty();
            }
        }
    }
    if (error) *error = "the clipboard has no image";
    return false;
#endif
}

}  // namespace nt::util
