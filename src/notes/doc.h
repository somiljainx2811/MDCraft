// doc.h - the in-memory document: what you see in the editor.
//
// A note is a list of blocks (paragraph, heading, list item, quote, code block, divider, image...).
// Every character of a text block carries its own formatting (bold, italic, underline, strike,
// highlight, code, font size, link), exactly like a word processor - nobody types asterisks.
// markdown.cpp turns this into / from a plain .md file; editor.cpp edits it.
//
// Pure data and helpers: no GPU, no windowing, so it is unit-testable.

#ifndef NOTES_NOTES_DOC_H
#define NOTES_NOTES_DOC_H

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace nt::notes {

// ---- character formatting ----------------------------------------------------------------------
enum Flag : uint16_t {
    kBold = 1,
    kItalic = 2,
    kUnderline = 4,
    kStrike = 8,
    kHighlight = 16,
    kCode = 32,
};

struct Fmt {
    uint16_t flags = 0;
    uint8_t size = 0;   // font size in px; 0 = the block's default size
    uint16_t link = 0;  // 0 = no link, otherwise 1-based index into Block::links
    bool operator==(const Fmt& o) const { return flags == o.flags && size == o.size && link == o.link; }
    bool operator!=(const Fmt& o) const { return !(*this == o); }
};

// ---- blocks --------------------------------------------------------------------------------------
enum class BlockType {
    Paragraph,
    Heading,   // level 1..6
    Bullet,
    Numbered,  // `level` of the first item of a run is its start number
    Todo,      // `checked`
    Quote,
    Code,      // fenced code block, `lang`; text lines separated by '\n'
    Rule,      // horizontal divider
    Image,     // `src`, `alt`, `width`
    Raw,       // markdown the editor does not understand (html, math, malformed tables): kept verbatim, edited as text
    Table,     // GFM pipe table: `cells` (row 0 is the header) and one `align` entry per column
};

struct Block {
    BlockType type = BlockType::Paragraph;
    int level = 1;
    int indent = 0;        // nesting depth of list items
    bool checked = false;  // Todo
    std::u32string text;
    std::vector<Fmt> fmt;  // always text.size() entries
    std::vector<std::string> links;
    // Image
    std::string src, alt;
    int width = 0;          // 0 = natural size (capped to the column)
    bool wiki_embed = false;  // written as ![[file]] instead of ![](file)
    // Code
    std::string lang;
    // Table: cells[row][col] holds the cell's Markdown text; align: 0 default, 1 left, 2 centre, 3 right
    std::vector<std::vector<std::u32string>> cells;
    std::vector<uint8_t> align;

    bool IsList() const { return type == BlockType::Bullet || type == BlockType::Numbered || type == BlockType::Todo; }
    // Blocks whose content is plain text with no per-character formatting.
    bool IsPlainText() const { return type == BlockType::Code || type == BlockType::Raw; }
    // Blocks that have no text at all (the caret sits "on" them).
    bool IsAtomic() const { return type == BlockType::Rule || type == BlockType::Image || type == BlockType::Table; }
    bool IsTable() const { return type == BlockType::Table; }
    int Rows() const { return static_cast<int>(cells.size()); }
    int Cols() const { return static_cast<int>(align.size()); }
    int Size() const { return static_cast<int>(text.size()); }
};

struct Doc {
    std::string frontmatter;  // YAML header kept verbatim (including the --- lines), never shown
    std::vector<Block> blocks;
};

// ---- UTF-8 <-> UTF-32 ---------------------------------------------------------------------------
inline std::u32string ToU32(const std::string& s) {
    std::u32string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        char32_t cp = 0xFFFD;
        size_t n = 1;
        if (c < 0x80) cp = c;
        else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu); n = 2; }
        else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { cp = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[i + 2]) & 0x3Fu); n = 3; }
        else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { cp = ((c & 0x07u) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) | ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[i + 3]) & 0x3Fu); n = 4; }
        out.push_back(cp);
        i += n;
    }
    return out;
}

inline void AppendUtf8(char32_t cp, std::string& out) {
    if (cp < 0x80) out.push_back(static_cast<char>(cp));
    else if (cp < 0x800) { out.push_back(static_cast<char>(0xC0 | (cp >> 6))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { out.push_back(static_cast<char>(0xE0 | (cp >> 12))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
    else { out.push_back(static_cast<char>(0xF0 | (cp >> 18))); out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
}

inline std::string ToUtf8(const std::u32string& s, size_t from = 0, size_t to = std::u32string::npos) {
    std::string out;
    to = std::min(to, s.size());
    for (size_t i = from; i < to; ++i) AppendUtf8(s[i], out);
    return out;
}

// ---- block helpers --------------------------------------------------------------------------------
inline Block MakeParagraph(const std::u32string& text = U"") {
    Block b;
    b.text = text;
    b.fmt.assign(text.size(), Fmt{});
    return b;
}

// A rows x cols table; row 0 is the header.
inline Block MakeTable(int rows, int cols) {
    Block b;
    b.type = BlockType::Table;
    rows = std::clamp(rows, 1, 200);
    cols = std::clamp(cols, 1, 30);
    b.cells.assign(static_cast<size_t>(rows), std::vector<std::u32string>(static_cast<size_t>(cols)));
    b.align.assign(static_cast<size_t>(cols), 0);
    return b;
}

// Default font size (px) of a block's text.
inline int DefaultSize(const Block& b) {
    switch (b.type) {
        case BlockType::Heading: {
            static const int k[7] = {16, 32, 24, 20, 18, 16, 14};
            return k[std::clamp(b.level, 1, 6)];
        }
        case BlockType::Code:
        case BlockType::Raw: return 14;
        default: return 16;
    }
}

inline int EffectiveSize(const Block& b, const Fmt& f) { return f.size ? f.size : DefaultSize(b); }

// Plain text of the whole document (used by tests and word counts).
inline std::string PlainText(const Doc& d) {
    std::string out;
    for (size_t i = 0; i < d.blocks.size(); ++i) {
        if (i) out += '\n';
        out += ToUtf8(d.blocks[i].text);
    }
    return out;
}

// Returns the 1-based link slot for `url` in the block, adding it when new.
inline uint16_t LinkSlot(Block& b, const std::string& url) {
    for (size_t i = 0; i < b.links.size(); ++i) if (b.links[i] == url) return static_cast<uint16_t>(i + 1);
    b.links.push_back(url);
    return static_cast<uint16_t>(b.links.size());
}

// Number shown for each numbered list item (0 for every other block). The first item of a run takes the
// run's start number (Block::level); the following items of the same nesting depth count up from there.
inline std::vector<int> NumberingFor(const Doc& d) {
    std::vector<int> out(d.blocks.size(), 0);
    int counter[16] = {0};
    for (size_t i = 0; i < d.blocks.size(); ++i) {
        const Block& b = d.blocks[i];
        const int depth = std::clamp(b.indent, 0, 15);
        if (b.type == BlockType::Numbered) {
            counter[depth] = counter[depth] > 0 ? counter[depth] + 1 : std::max(1, b.level);
            out[i] = counter[depth];
            for (int k = depth + 1; k < 16; ++k) counter[k] = 0;
        } else if (b.IsList()) {
            for (int k = depth; k < 16; ++k) counter[k] = 0;
        } else {
            for (int& c : counter) c = 0;
        }
    }
    return out;
}

// The two documents hold the same text, formatting and structure (links compared by target).
bool SameContent(const Doc& a, const Doc& b);

}  // namespace nt::notes

#endif  // NOTES_NOTES_DOC_H
