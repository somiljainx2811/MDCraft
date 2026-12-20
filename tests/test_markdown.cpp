// Markdown <-> Doc: parsing, writing and round trips.
#include <cstdio>
#include <string>

#include "notes/markdown.h"

using namespace nt::notes;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
#define CHECK_EQ(a, b) do { std::string _a = (a), _b = (b); if (_a != _b) { std::printf("FAIL line %d:\n  got:  [%s]\n  want: [%s]\n", __LINE__, _a.c_str(), _b.c_str()); ++fails; } } while (0)

static Doc P(const char* s) { return ParseMarkdown(s); }
static std::string Rt(const char* s) { return WriteMarkdown(ParseMarkdown(s)); }
// formatting of the character at index i of block 0
static uint16_t F(const Doc& d, size_t i, size_t b = 0) { return d.blocks[b].fmt[i].flags; }

int main() {
    // ---- inline formatting is read as formatting, not as characters ----
    {
        Doc d = P("Hello **bold** and *italic* and ~~gone~~ and ==marked== and `code`.\n");
        CHECK(d.blocks.size() == 2 || d.blocks.size() == 1);
        CHECK(ToUtf8(d.blocks[0].text) == "Hello bold and italic and gone and marked and code.");
        CHECK(F(d, 6) & kBold);   CHECK(!(F(d, 5) & kBold));
        CHECK(F(d, 15) & kItalic);
        CHECK(F(d, 26) & kStrike);
        CHECK(F(d, 35) & kHighlight);
        CHECK(F(d, 46) & kCode);
    }
    { Doc d = P("***both*** x"); CHECK(F(d, 0) == (kBold | kItalic)); CHECK(ToUtf8(d.blocks[0].text) == "both x"); }
    { Doc d = P("**bold *and italic* still**"); CHECK(ToUtf8(d.blocks[0].text) == "bold and italic still"); CHECK(F(d, 0) == kBold); CHECK(F(d, 5) == (kBold | kItalic)); CHECK(F(d, 17) == kBold); }
    { Doc d = P("<u>under</u> <span style=\"font-size:24px\">big</span>"); CHECK(F(d, 0) & kUnderline); CHECK(d.blocks[0].fmt[6].size == 24); CHECK(ToUtf8(d.blocks[0].text) == "under big"); }
    { Doc d = P("snake_case_word and 2*3*4"); CHECK(ToUtf8(d.blocks[0].text) == "snake_case_word and 234"); CHECK(!(F(d, 5) & kItalic)); }
    { Doc d = P("a \\*star\\* b"); CHECK(ToUtf8(d.blocks[0].text) == "a *star* b"); CHECK(F(d, 3) == 0); }
    { Doc d = P("see [site](https://x.org/a_(b)) and [[Other Note]]"); CHECK(ToUtf8(d.blocks[0].text) == "see site and [[Other Note]]"); CHECK(d.blocks[0].fmt[4].link == 1); CHECK(d.blocks[0].links[0] == "https://x.org/a_(b)"); CHECK(d.blocks[0].fmt[12].link == 0); }

    // ---- blocks ----
    {
        Doc d = P("---\ntitle: T\ntags: [a]\n---\n\n# Head\n\ntext line one\ntext line two\n\n- a\n- [ ] todo\n- [x] done\n\t- nested\n1. one\n2. two\n\n> quote\n\n```cpp\nint x;\n\nreturn;\n```\n\n---\n\n![pic](img/a%20b.png)\n\n![[wiki.png|300]]\n\n| a | b |\n|---|---|\n| 1 | 2 |\n");
        CHECK(d.frontmatter == "---\ntitle: T\ntags: [a]\n---\n");
        size_t i = 0;
        CHECK(d.blocks[i].type == BlockType::Heading && d.blocks[i].level == 1); ++i;
        CHECK(d.blocks[i].type == BlockType::Paragraph && ToUtf8(d.blocks[i].text) == "text line one\ntext line two"); ++i;
        CHECK(d.blocks[i].type == BlockType::Bullet); ++i;
        CHECK(d.blocks[i].type == BlockType::Todo && !d.blocks[i].checked); ++i;
        CHECK(d.blocks[i].type == BlockType::Todo && d.blocks[i].checked); ++i;
        CHECK(d.blocks[i].type == BlockType::Bullet && d.blocks[i].indent == 1); ++i;
        CHECK(d.blocks[i].type == BlockType::Numbered && d.blocks[i].indent == 0 && d.blocks[i].level == 1); ++i;
        CHECK(d.blocks[i].type == BlockType::Numbered); ++i;
        CHECK(d.blocks[i].type == BlockType::Quote); ++i;
        CHECK(d.blocks[i].type == BlockType::Code && d.blocks[i].lang == "cpp" && ToUtf8(d.blocks[i].text) == "int x;\n\nreturn;"); ++i;
        CHECK(d.blocks[i].type == BlockType::Rule); ++i;
        CHECK(d.blocks[i].type == BlockType::Image && d.blocks[i].src == "img/a b.png" && d.blocks[i].alt == "pic"); ++i;
        CHECK(d.blocks[i].type == BlockType::Image && d.blocks[i].src == "wiki.png" && d.blocks[i].width == 300 && d.blocks[i].wiki_embed); ++i;
        CHECK(d.blocks[i].type == BlockType::Table && d.blocks[i].Rows() == 2 && d.blocks[i].Cols() == 2 && ToUtf8(d.blocks[i].cells[1][1]) == "2" && ToUtf8(d.blocks[i].cells[0][0]) == "a"); ++i;
        CHECK(i + 1 == d.blocks.size());  // trailing paragraph for the caret
    }

    // ---- round trips: the file is stable once it has been through the editor ----
    const char* stable[] = {
        "# Title\n\nHello **bold** and *italic* world.\n",
        "- one\n- two\n\t- nested\n- three\n\n1. a\n2. b\n3. c\n",
        "- [ ] open\n- [x] done\n",
        "> a quote\n\n---\n\ntext\n",
        "```py\nprint(1)\n```\n\nafter\n",
        "![shot](attachments/shot.png)\n\n![x|320](a%20b.png)\n",
        "Use ==highlight==, ~~strike~~, <u>underline</u> and <span style=\"font-size:28px\">large text</span>.\n",
        "***bold italic*** and **bold with `code`** here\n",
        "[link](https://example.com) and [[Wiki Note]]\n",
        "| a   | b   |\n| --- | --- |\n| 1   | 2   |\n",
        "| Name | Qty | Price |\n| :--- | :-: | ----: |\n| Pear |  3  |  1.50 |\n",
        "---\ntags: [x]\n---\n\n# After front matter\n",
        "a\n\n<br>\n\nb\n",
    };
    for (const char* s : stable) {
        std::string once = Rt(s);
        CHECK_EQ(once, s);
        CHECK_EQ(Rt(once.c_str()), once);
    }

    // ---- tables ----
    {
        Doc d = P("intro\n\nName | Qty\n:-- | --:\nPear | 3\nFig \\| fruit | 12\n\nafter\n");
        CHECK(d.blocks.size() == 3 && d.blocks[1].type == BlockType::Table);
        const Block& t = d.blocks[1];
        CHECK(t.Rows() == 3 && t.Cols() == 2 && t.align[0] == 1 && t.align[1] == 3);
        CHECK(ToUtf8(t.cells[2][0]) == "Fig | fruit");
        CHECK_EQ(WriteMarkdown(d), "intro\n\n| Name         | Qty |\n| :----------- | --: |\n| Pear         |   3 |\n| Fig \\| fruit |  12 |\n\nafter\n");
    }
    { // short rows are padded, a lone pipe line without a separator stays raw
        Doc d = P("| a | b | c |\n|---|---|---|\n| 1 |\n");
        CHECK(d.blocks[0].type == BlockType::Table && d.blocks[0].Cols() == 3 && d.blocks[0].cells[1].size() == 3);
        Doc r = P("| just | text |\n");
        CHECK(r.blocks[0].type == BlockType::Raw);
    }

    // ---- characters that look like syntax survive as plain text ----
    {
        Block b = MakeParagraph(U"2 * 3 = 6, snake_case, *not italic*, # not heading, `tick`, ~~x~~, <u>");
        Doc d; d.blocks.push_back(b);
        std::string md = WriteMarkdown(d);
        Doc back = ParseMarkdown(md);
        CHECK_EQ(ToUtf8(back.blocks[0].text), ToUtf8(b.text));
        CHECK(F(back, 4) == 0);
    }
    for (const char* line : {"# not a heading", "- not a bullet", "1. not a list", "> not a quote", "---", "```", "| not table", "+ plus"}) {
        Block b = MakeParagraph(nt::notes::ToU32(line));
        Doc d; d.blocks.push_back(b);
        Doc back = ParseMarkdown(WriteMarkdown(d));
        CHECK(back.blocks[0].type == BlockType::Paragraph);
        CHECK_EQ(ToUtf8(back.blocks[0].text), line);
    }
    // leading spaces are kept (written as no-break spaces)
    { Block b = MakeParagraph(U"   indented"); Doc d; d.blocks.push_back(b); Doc back = ParseMarkdown(WriteMarkdown(d)); CHECK(back.blocks[0].text.size() == b.text.size()); }

    // ---- formatting written by the editor reads back the same ----
    {
        Block b = MakeParagraph(U"plain bold italic both under big code end");
        auto set = [&](size_t from, size_t to, uint16_t fl, int size = 0) { for (size_t i = from; i < to; ++i) { b.fmt[i].flags |= fl; if (size) b.fmt[i].size = static_cast<uint8_t>(size); } };
        set(6, 10, kBold); set(11, 17, kItalic); set(18, 22, kBold | kItalic); set(23, 28, kUnderline); set(29, 32, 0, 24); set(33, 37, kCode);
        Doc d; d.blocks.push_back(b);
        std::string md = WriteMarkdown(d);
        Doc back = ParseMarkdown(md);
        CHECK(SameContent(d, [&] { Doc e = back; while (e.blocks.size() > 1) e.blocks.pop_back(); return e; }()));
    }
    // spaces at the edge of a bold run do not break the markers
    {
        Block b = MakeParagraph(U"a bold  b");
        for (size_t i = 1; i < 8; ++i) b.fmt[i].flags |= kBold;
        Doc d; d.blocks.push_back(b);
        std::string md = WriteMarkdown(d);
        CHECK_EQ(md, "a **bold**  b\n");
    }
    // overlapping formats do not produce ambiguous runs of asterisks
    {
        Block b = MakeParagraph(U"abcd");
        b.fmt[0].flags |= kBold; b.fmt[1].flags |= kBold | kItalic; b.fmt[2].flags |= kItalic; b.fmt[3].flags |= kItalic;
        Doc d; d.blocks.push_back(b);
        Doc back = ParseMarkdown(WriteMarkdown(d));
        for (size_t i = 0; i < 4; ++i) CHECK(back.blocks[0].fmt[i].flags == b.fmt[i].flags);
    }
    // soft line breaks, nested bullets and numbering
    CHECK_EQ(Rt("1. a\n1. b\n1. c\n"), "1. a\n2. b\n3. c\n");
    CHECK_EQ(Rt("3. x\n4. y\n"), "3. x\n4. y\n");
    CHECK_EQ(Rt("* a\n    * b\n        * c\n"), "- a\n\t- b\n\t\t- c\n");
    CHECK_EQ(Rt("line one\nline two\n"), "line one\nline two\n");
    // windows line endings, empty file, only front matter
    CHECK_EQ(Rt("a\r\n\r\nb\r\n"), "a\n\nb\n");
    CHECK(P("").blocks.size() == 1);
    CHECK_EQ(Rt(""), "");

    std::printf("%s\n", fails ? "FAILED" : "markdown: all passed");
    return fails ? 1 : 0;
}
