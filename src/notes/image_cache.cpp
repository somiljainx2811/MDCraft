#include "notes/image_cache.h"

#include <algorithm>
#include <filesystem>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_PSD
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_TGA
#include "stb_image.h"

namespace nt::notes {

namespace {
constexpr int kMaxDim = 2048;  // keeps big screenshots within every GPU's texture limit

// Halves the picture (2x2 box filter) until it fits.
void Shrink(std::vector<uint8_t>& px, int& w, int& h) {
    while (std::max(w, h) > kMaxDim) {
        const int nw = std::max(1, w / 2), nh = std::max(1, h / 2);
        std::vector<uint8_t> out(static_cast<size_t>(nw) * static_cast<size_t>(nh) * 4);
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x)
                for (int c = 0; c < 4; ++c) {
                    int sum = 0;
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx)
                            sum += px[(static_cast<size_t>(std::min(h - 1, y * 2 + dy)) * static_cast<size_t>(w) + static_cast<size_t>(std::min(w - 1, x * 2 + dx))) * 4 + static_cast<size_t>(c)];
                    out[(static_cast<size_t>(y) * static_cast<size_t>(nw) + static_cast<size_t>(x)) * 4 + static_cast<size_t>(c)] = static_cast<uint8_t>(sum / 4);
                }
        px.swap(out);
        w = nw;
        h = nh;
    }
}
}  // namespace

ImageInfo ImageCache::Get(UiRenderer& ui, const std::string& abs_path) {
    std::error_code ec;
    const long long stamp = static_cast<long long>(std::filesystem::last_write_time(std::filesystem::u8path(abs_path), ec).time_since_epoch().count());
    auto it = cache_.find(abs_path);
    if (it != cache_.end() && it->second.stamp == stamp) return it->second.info;
    if (it != cache_.end() && it->second.info.id >= 0) ui.DestroyImage(it->second.info.id);

    Entry e;
    e.stamp = stamp;
    int w = 0, h = 0, comp = 0;
    unsigned char* data = stbi_load(abs_path.c_str(), &w, &h, &comp, 4);
    if (!data) {
        e.info.failed = true;
    } else {
        // The displayed size is the file's real size; the texture may be smaller.
        std::vector<uint8_t> px(data, data + static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        stbi_image_free(data);
        const int real_w = w, real_h = h;
        Shrink(px, w, h);
        e.info.id = ui.CreateImage(px.data(), w, h);
        e.info.w = real_w;
        e.info.h = real_h;
        e.info.failed = e.info.id < 0;
    }
    cache_[abs_path] = e;
    return e.info;
}

void ImageCache::Clear(UiRenderer& ui) {
    for (auto& [k, e] : cache_) if (e.info.id >= 0) ui.DestroyImage(e.info.id);
    cache_.clear();
}

}  // namespace nt::notes
