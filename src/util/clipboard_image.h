// clipboard_image.h - reading a picture from the system clipboard (screenshots, "Copy image" in a browser,
// files copied in a file manager). GLFW only handles text, so on Linux this asks wl-paste (Wayland) or
// xclip (X11) - launched without a shell. Install one of them: sudo dnf install wl-clipboard xclip

#ifndef NOTES_UTIL_CLIPBOARD_IMAGE_H
#define NOTES_UTIL_CLIPBOARD_IMAGE_H

#include <string>

namespace nt::util {

struct ClipImage {
    std::string bytes;  // the encoded file (PNG, JPEG...), ready to be written to disk
    std::string ext;    // "png", "jpg", "webp", "gif", "bmp"
};

// True and fills `out` when the clipboard holds an image (or a copied image file). `error` explains a
// missing helper program.
bool ReadClipboardImage(ClipImage* out, std::string* error);

}  // namespace nt::util

#endif  // NOTES_UTIL_CLIPBOARD_IMAGE_H
