#!/usr/bin/env bash
# fedora-setup.sh - one-shot Fedora setup + build for MDCraft.
#
#   ./scripts/fedora-setup.sh              # install packages, fetch deps, build
#   ./scripts/fedora-setup.sh --no-dnf     # skip the sudo dnf step
#
# Dependencies go in $PROJECT_DEPS_DIR (default: ../../Project_Dependency
# relative to this project, same default CMakeLists.txt uses). 
set -euo pipefail

WGPU_VERSION="v25.0.2.2"   # must match the version the headers/code were written for
JSON_VERSION="v3.11.3"

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PROJECT_DEPS_DIR="${PROJECT_DEPS_DIR:-$(cd "$PROJECT_DIR/../.." && pwd)/Project_Dependency}"
DO_DNF=1
[[ "${1:-}" == "--no-dnf" ]] && DO_DNF=0

case "$(uname -m)" in
    x86_64)  WGPU_NAME="wgpu-linux-x86_64-release" ;;
    aarch64) WGPU_NAME="wgpu-linux-aarch64-release" ;;
    *) echo "Unsupported architecture: $(uname -m)" >&2; exit 1 ;;
esac

if [[ $DO_DNF -eq 1 ]]; then
    echo "==> Installing build + runtime packages (needs sudo)"
    sudo dnf install -y \
        gcc-c++ cmake ninja-build git curl unzip \
        libX11-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel \
        wayland-devel wayland-protocols-devel libxkbcommon-devel libdecor-devel \
        wl-clipboard xclip xdg-utils \
        vulkan-loader mesa-vulkan-drivers \
        dejavu-sans-fonts dejavu-sans-mono-fonts
fi

mkdir -p "$PROJECT_DEPS_DIR"/{nlohmann,stb,fonts}

if [[ ! -f "$PROJECT_DEPS_DIR/$WGPU_NAME/include/webgpu/wgpu.h" ]]; then
    echo "==> Downloading wgpu-native $WGPU_VERSION"
    tmp="$(mktemp -d)"
    curl -fL -o "$tmp/wgpu.zip" \
        "https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_VERSION/$WGPU_NAME.zip"
    mkdir -p "$PROJECT_DEPS_DIR/$WGPU_NAME"
    unzip -q -o "$tmp/wgpu.zip" -d "$PROJECT_DEPS_DIR/$WGPU_NAME"
    rm -rf "$tmp"
fi

if [[ ! -f "$PROJECT_DEPS_DIR/nlohmann/json.hpp" ]]; then
    echo "==> Downloading nlohmann/json $JSON_VERSION"
    curl -fL -o "$PROJECT_DEPS_DIR/nlohmann/json.hpp" \
        "https://raw.githubusercontent.com/nlohmann/json/$JSON_VERSION/single_include/nlohmann/json.hpp"
fi

if [[ ! -f "$PROJECT_DEPS_DIR/stb/stb_truetype.h" ]]; then
    echo "==> Downloading stb_truetype.h"
    curl -fL -o "$PROJECT_DEPS_DIR/stb/stb_truetype.h" \
        "https://raw.githubusercontent.com/nothings/stb/master/stb_truetype.h"
fi

# UI fonts: Inter (Regular + SemiBold) and JetBrains Mono (Regular), as
# *static* TTF files (the app can't use variable fonts). Skipped for
# any file you already placed in $PROJECT_DEPS_DIR/fonts.
FONT_DIR="$PROJECT_DEPS_DIR/fonts"
if [[ ! -f "$FONT_DIR/Inter-Regular.ttf" || ! -f "$FONT_DIR/Inter-SemiBold.ttf" ]]; then
    echo "==> Downloading Inter 4.0 (Regular, SemiBold)"
    tmp="$(mktemp -d)"
    if curl -fL -o "$tmp/inter.zip" "https://github.com/rsms/inter/releases/download/v4.0/Inter-4.0.zip"; then
        unzip -q -o -j "$tmp/inter.zip" "extras/ttf/Inter-Regular.ttf" "extras/ttf/Inter-SemiBold.ttf" -d "$FONT_DIR" \
            || echo "    (couldn't unpack Inter - download it manually, see README)"
    else
        echo "    (couldn't download Inter - see README for the manual steps)"
    fi
    rm -rf "$tmp"
fi
if [[ ! -f "$FONT_DIR/JetBrainsMono-Regular.ttf" ]]; then
    echo "==> Downloading JetBrains Mono 2.304 (Regular)"
    tmp="$(mktemp -d)"
    if curl -fL -o "$tmp/jb.zip" "https://github.com/JetBrains/JetBrainsMono/releases/download/v2.304/JetBrainsMono-2.304.zip"; then
        unzip -q -o -j "$tmp/jb.zip" "fonts/ttf/JetBrainsMono-Regular.ttf" -d "$FONT_DIR" \
            || echo "    (couldn't unpack JetBrains Mono - see README)"
    else
        echo "    (couldn't download JetBrains Mono - see README for the manual steps)"
    fi
    rm -rf "$tmp"
fi

# Japanese + Chinese: *static* Noto Sans CJK subset OTFs (~4.5 MB and ~8 MB).
# Do not use the variable "NotoSansJP[wght].ttf" from Google Fonts - it
# renders as the thinnest weight in this app.
if [[ ! -f "$FONT_DIR/NotoSansJP-Regular.otf" ]]; then
    echo "==> Downloading Noto Sans JP (static, Regular)"
    curl -fL -o "$FONT_DIR/NotoSansJP-Regular.otf" \
        "https://github.com/notofonts/noto-cjk/raw/main/Sans/SubsetOTF/JP/NotoSansJP-Regular.otf" \
        || echo "    (couldn't download Noto Sans JP - see README)"
fi
if [[ ! -f "$FONT_DIR/NotoSansSC-Regular.otf" ]]; then
    echo "==> Downloading Noto Sans SC (static, Regular)"
    curl -fL -o "$FONT_DIR/NotoSansSC-Regular.otf" \
        "https://github.com/notofonts/noto-cjk/raw/main/Sans/SubsetOTF/SC/NotoSansSC-Regular.otf" \
        || echo "    (couldn't download Noto Sans SC - see README)"
fi

# stb_image.h: decodes the pictures shown in notes.
if [[ ! -f "$PROJECT_DEPS_DIR/stb/stb_image.h" ]]; then
    echo "==> Downloading stb_image.h"
    curl -fL -o "$PROJECT_DEPS_DIR/stb/stb_image.h"         "https://raw.githubusercontent.com/nothings/stb/master/stb_image.h"
fi

echo "==> Building"
cmake -S "$PROJECT_DIR" -B "$PROJECT_DIR/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DPROJECT_DEPS_DIR="$PROJECT_DEPS_DIR"
cmake --build "$PROJECT_DIR/build"

cat <<MSG

Built: $PROJECT_DIR/build/mdcraft
Run:   $PROJECT_DIR/build/mdcraft              (notes live in ~/Notes)
       $PROJECT_DIR/build/mdcraft ~/some/folder (or any other folder / existing Obsidian vault)
MSG
