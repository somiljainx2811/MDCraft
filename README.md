<div align="center">

<img src="assets/banner.svg" alt="MDCraft: plain Markdown files, word-processor editing" width="100%">

<br>

<img src="https://img.shields.io/badge/C%2B%2B-17-5468F0?style=for-the-badge&logo=cplusplus&logoColor=white&labelColor=1A1C23" alt="C++17">
<img src="https://img.shields.io/badge/WebGPU-wgpu--native-5468F0?style=for-the-badge&logo=webgpu&logoColor=white&labelColor=1A1C23" alt="wgpu-native">
<img src="https://img.shields.io/badge/Storage-Plain_.md-9B6BFF?style=for-the-badge&logo=markdown&logoColor=white&labelColor=1A1C23" alt="Plain Markdown">
<img src="https://img.shields.io/badge/Tested_on-Linux-F5A525?style=for-the-badge&logo=linux&logoColor=white&labelColor=1A1C23" alt="Linux">
<img src="https://img.shields.io/badge/%C2%A9-All_rights_reserved-F5606B?style=for-the-badge&labelColor=1A1C23" alt="All rights reserved">

<br><br>

<b><a href="#why">Why</a> &nbsp;·&nbsp; <a href="#features">Features</a> &nbsp;·&nbsp; <a href="#screenshots">Screenshots</a> &nbsp;·&nbsp; <a href="#how-it-works">How it works</a> &nbsp;·&nbsp; <a href="#quick-start">Quick start</a> &nbsp;·&nbsp; <a href="#shortcuts">Shortcuts</a> &nbsp;·&nbsp; <a href="#privacy">Privacy</a> &nbsp;·&nbsp; <a href="#testing">Testing</a> &nbsp;·&nbsp; <a href="#faq">FAQ</a></b>

<br><br>

<img src="assets/divider.svg" alt="" width="80%">

<br><br>

<img src="assets/stats.svg" alt="0 databases, 5 sort orders, 6 accent colours, 2 themes, 4 test suites, 100% on-device" width="900">

</div>

**MDCraft** is a native Markdown notes app with the feel of Obsidian and the editing of Word or Google Docs.
Select text, press a button, and the Markdown is written for you.

> **Your notes are just files.** Each one is an ordinary `.md` file in a folder you choose. No database, no
> account, no lock-in. Open the same folder in Obsidian or VS Code, or sync it however you like.

<a id="why"></a>

## Why MDCraft?

Markdown is portable but makes you think about symbols. Word processors are comfortable but lock your writing
into their own formats. MDCraft gives you the comfort of the second with the files of the first.

<table>
<tr>
<td width="25%" valign="top">

### Portable
Plain text on disk, readable by any editor, today and years from now.

</td>
<td width="25%" valign="top">

### Visual
Toolbar, style menu and real editable tables. No syntax to memorise.

</td>
<td width="25%" valign="top">

### Native
C++17 drawing its own interface on the GPU. No browser engine inside.

</td>
<td width="25%" valign="top">

### Private
Everything happens on your computer. The app has no networking code.

</td>
</tr>
</table>

<a id="features"></a>

## Features

### Writing

| Feature | What you get |
| --- | --- |
| **Formatting** | Bold, italic, underline, strikethrough, highlight, code, links, text size, headings |
| **Blocks** | Bullet, numbered and task lists, quotes, code blocks, images, dividers |
| **Tables** | Click a cell and type. <kbd>Tab</kbd> moves on and adds rows, **+** adds rows or columns, per-column alignment |
| **Autoformat** | `# `, `- `, `1. `, `[] `, `> `, code fences and `---` convert as you type |
| **Images** | Paste from the clipboard or drag in; resize by the corner handle |
| **Share** | Copies the note's Markdown to the clipboard and confirms it |

### Finding and connecting

| Feature | What you get |
| --- | --- |
| **Home page** | New note, all files, daily note, recent notes, open tasks and an activity heatmap |
| **Links** | `[[wikilinks]]` with autocomplete, backlinks, `#tags` |
| **Search** | Find and replace, search all notes, quick switcher, command palette |
| **Outline rail** | Thin marks at the right edge expand into clickable headings |

### Organising your workspace

- A file sidebar with live filtering, sorting by name, modified, created, size or manual order, and drag to reorder.
- Tabs that dock into split panes when dragged to an edge.
- A radial quick menu on right-click.
- Dark and light themes, six accent colours, your own text and code fonts, adjustable text width.

<a id="screenshots"></a>

## Screenshots

<div align="center">
<img src="docs/screenshots/editor.png" alt="Editor with sidebar, toolbar, table and outline rail" width="100%">
<br><sub><b>Editor.</b> Sidebar, toolbar, live table and outline rail.</sub>
</div>

<br>

<table>
<tr>
<td width="33%"><img src="docs/screenshots/home.png" alt="Home page"><br><sub><b>Home.</b> Recent notes, tasks and activity.</sub></td>
<td width="33%"><img src="docs/screenshots/settings.png" alt="Settings page"><br><sub><b>Settings.</b> Theme, accent and fonts.</sub></td>
<td width="33%"><img src="docs/screenshots/palette.png" alt="Command palette"><br><sub><b>Command palette.</b> Every action, searchable.</sub></td>
</tr>
</table>

<a id="how-it-works"></a>

## How it works

<div align="center">
<img src="assets/flow.svg" alt="Markdown files are parsed into a document model, edited, drawn and written back" width="100%">
</div>

A note is parsed into a document of blocks, tables and per-character formatting. You edit that document, not
the raw text, and it is written back as Markdown. Saves go to a temporary file which then replaces the
original, so an interrupted save does not leave a half-written note. YAML front matter is preserved, and HTML
and math are kept untouched as editable raw blocks.

```mermaid
flowchart LR
  U([You]) --> UI["UI and renderer<br/>GLFW + wgpu-native"]
  UI <--> ED["Editing engine"]
  ED <--> DOC["Document model"]
  DOC <-->|markdown.cpp| FILES[("Vault<br/>.md files")]
```

<a id="quick-start"></a>

## Quick start

**Requirements:** Linux with a Vulkan driver (the setup script targets Fedora), CMake 3.20+, a C++17 compiler
and an internet connection for the first build.

```bash
./scripts/fedora-setup.sh            # packages, dependencies and build
./build/mdcraft                      # opens ~/Notes
./build/mdcraft ~/Documents/MyVault  # or any folder, including an Obsidian vault
```

Already have the packages? Add `--no-dnf`.

<details>
<summary><b>Manual build</b></summary>
<br>

```bash
cmake -B build -DPROJECT_DEPS_DIR=/path/to/deps
cmake --build build
```

The dependency folder holds `wgpu-linux-x86_64-release/` (v25.0.2.2), `nlohmann/json.hpp`,
`stb/stb_truetype.h`, `stb/stb_image.h` and `fonts/`. The default location is `../../Project_Dependency`.
CMake fetches GLFW 3.4 itself.

</details>

<details>
<summary><b>Adding fonts</b></summary>
<br>

Put static `.ttf` or `.otf` files in the dependency folder's `fonts/`, then press **Rescan** under
Settings → Fonts. Name them `Family-Regular` and `Family-Bold` for a true bold. Variable and italic files are
ignored. `~/.config/mdcraft/fonts` and `MDCRAFT_FONTS` are searched too.

</details>

Image pasting needs `wl-clipboard` (Wayland) or `xclip` (X11).

<a id="shortcuts"></a>

## Shortcuts

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| <kbd>Ctrl</kbd>+<kbd>N</kbd> | New note | <kbd>Ctrl</kbd>+<kbd>B</kbd> / <kbd>I</kbd> / <kbd>U</kbd> | Bold / italic / underline |
| <kbd>Ctrl</kbd>+<kbd>O</kbd> | Quick open | <kbd>Ctrl</kbd>+<kbd>K</kbd> | Link |
| <kbd>Ctrl</kbd>+<kbd>P</kbd> | Command palette | <kbd>Ctrl</kbd>+<kbd>E</kbd> | Inline code |
| <kbd>Ctrl</kbd>+<kbd>T</kbd> | Daily note | <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>0</kbd>–<kbd>4</kbd> | Paragraph / heading |
| <kbd>Ctrl</kbd>+<kbd>F</kbd> | Find and replace | <kbd>Ctrl</kbd>+<kbd>Z</kbd> / <kbd>Y</kbd> | Undo / redo |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F</kbd> | Search all notes | <kbd>F2</kbd> | Rename note |
| <kbd>Ctrl</kbd>+<kbd>\</kbd> | Toggle sidebar | <kbd>Ctrl</kbd>+<kbd>,</kbd> | Settings |
| <kbd>Ctrl</kbd>+<kbd>D</kbd> | Dark / light | <kbd>Ctrl</kbd>+<kbd>Q</kbd> | Quit |

<a id="privacy"></a>

## Privacy and your data

| What | Where |
| --- | --- |
| Notes | your vault (default `~/Notes`, or `MDCRAFT_VAULT`) |
| Deleted notes | `<vault>/.trash` |
| Pasted images | `<vault>/attachments` |
| Layout and activity | `<vault>/.mdcraft/` |
| Preferences | `~/.config/mdcraft/settings.json` |

No telemetry and no account. **Copying the vault folder backs up your notes.**

<a id="testing"></a>

## Testing

```bash
cmake -B build -DMDCRAFT_BUILD_TESTS=ON && cmake --build build && ctest --test-dir build
```

Four suites cover Markdown parsing and writing, the editing engine, the dock layout and the vault.

<details>
<summary><b>Code map</b></summary>
<br>

| Path | What |
| --- | --- |
| `src/notes/doc.h`, `markdown.cpp` | document model and `.md` conversion |
| `src/notes/editor*.cpp` | editing engine, layout and drawing |
| `src/notes/vault.cpp` | files, attachments, trash, sort orders |
| `src/notes/app*.cpp`, `panes_*.cpp` | app state and screens |
| `src/ui/`, `src/gpu/`, `src/window/` | widgets, renderer and window |
| `src/util/` | clipboard images and helper processes |

</details>

## Known limits

- Table cells are single-line.
- No IME composition.
- The vault is chosen on the command line or with `MDCRAFT_VAULT`.
- Image pasting is not implemented on Windows.

<a id="faq"></a>

## FAQ

<details>
<summary><b>Can I use my existing Obsidian vault?</b></summary>
<br>
Yes. Pass its folder on the command line. MDCraft keeps its own data in <code>.mdcraft</code>.
</details>

<details>
<summary><b>Does it work offline?</b></summary>
<br>
Yes. The network is only needed to fetch dependencies for the first build.
</details>

<details>
<summary><b>Where do deleted notes go?</b></summary>
<br>
Into the <code>.trash</code> folder inside your vault, so you can move them back.
</details>

## Built with

[GLFW](https://www.glfw.org) · [wgpu-native](https://github.com/gfx-rs/wgpu-native) ·
[nlohmann/json](https://github.com/nlohmann/json) · [stb](https://github.com/nothings/stb) ·
[Inter](https://github.com/rsms/inter) · [JetBrains Mono](https://www.jetbrains.com/lp/mono/) ·
[Noto CJK](https://github.com/notofonts/noto-cjk). Each remains under its own license.

<div align="center">

<img src="assets/divider.svg" alt="" width="80%">

## © Copyright

**Copyright © 2026 Somil Jain. All rights reserved.**

No license is granted. You may not copy, modify, distribute, sell or create derivative works from this
software or its materials without prior written permission. Third-party components remain the property of
their owners.

<sub>For permissions and enquiries: jainsomil2006@gmail.com</sub>

</div>
