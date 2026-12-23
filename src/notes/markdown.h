// markdown.h - reads and writes the .md files notes are stored in.
//
// The file on disk is ordinary Markdown (so it opens in Obsidian, VS Code, GitHub...), but the editor
// never shows the syntax: **bold** becomes bold text, "# Title" a heading, "- item" a bullet.
//
//   bold          **text**             underline  <u>text</u>
//   italic        *text*               highlight  ==text==
//   strike        ~~text~~             code       `text`
//   font size     <span style="font-size:20px">text</span>
//   link          [text](url)          wikilink   [[Note]]  (kept as text, clickable)
//   image         ![alt](path)  or  ![[file.png]]   (alt may end in |width, e.g. ![|300](a.png))
//
// Anything the editor does not understand (tables, html blocks, math) is kept verbatim in a Raw block,
// and YAML front matter is kept untouched, so opening and saving a note never destroys content.

#ifndef NOTES_NOTES_MARKDOWN_H
#define NOTES_NOTES_MARKDOWN_H

#include <string>

#include "notes/doc.h"

namespace nt::notes {

Doc ParseMarkdown(const std::string& source);
std::string WriteMarkdown(const Doc& doc);

}  // namespace nt::notes

#endif  // NOTES_NOTES_MARKDOWN_H
