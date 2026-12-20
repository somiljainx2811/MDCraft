// image_cache.h - decodes picture files (PNG, JPEG, GIF, BMP, WebP-less) once and keeps them as GPU textures.

#ifndef NOTES_NOTES_IMAGE_CACHE_H
#define NOTES_NOTES_IMAGE_CACHE_H

#include <map>
#include <string>

#include "notes/editor_view.h"

namespace nt::notes {

class ImageCache {
public:
    // Loads on first use; later calls return the cached texture. Files are re-read when they change.
    ImageInfo Get(UiRenderer& ui, const std::string& abs_path);
    void Clear(UiRenderer& ui);

private:
    struct Entry { ImageInfo info; long long stamp = 0; };
    std::map<std::string, Entry> cache_;
};

}  // namespace nt::notes

#endif  // NOTES_NOTES_IMAGE_CACHE_H
