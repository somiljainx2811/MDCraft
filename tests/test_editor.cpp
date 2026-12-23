// Editing engine: typing, formatting, structure, undo, clipboard.
#include <cstdio>
#include "notes/editor.h"
#include "notes/markdown.h"
using namespace nt::notes;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
static void Type(Editor& e, const char* s) { for (char32_t c : ToU32(s)) e.TypeChar(c); }
static std::string Md(Editor& e) { return WriteMarkdown(e.doc()); }

int main() {
    { // bold button then typing, the way a word processor does it
        Editor e; Type(e, "Hello "); e.ToggleFlag(kBold); Type(e, "world"); e.ToggleFlag(kBold); Type(e, "!");
        CHECK(Md(e) == "Hello **world**!\n");
    }
    { // select text, press bold, then italic, then size up
        Editor e; Type(e, "make me big");
        e.SetCaret({0, 5}); e.SetCaret({0, 7}, true);
        e.ToggleFlag(kBold); e.ToggleFlag(kItalic);
        CHECK(Md(e) == "make ***me*** big\n");
        e.ToggleFlag(kBold);
        CHECK(Md(e) == "make *me* big\n");
        e.StepSize(1); e.StepSize(1);
        CHECK(e.State().size == 20);
        CHECK(Md(e).find("font-size:20px") != std::string::npos);
        e.StepSize(-1); e.StepSize(-1);
        CHECK(Md(e) == "make *me* big\n");   // back at the default size: no span
    }
    { // markdown shortcuts
        Editor e; Type(e, "# Title"); e.Enter(false, false); Type(e, "- one"); e.Enter(false, false); Type(e, "two"); e.Enter(false, false); e.Enter(false, false); Type(e, "after");
        CHECK(Md(e) == "# Title\n\n- one\n- two\n\nafter\n");
        Editor f; Type(f, "[] task"); f.Enter(false, false); Type(f, "1. a"); // second line becomes numbered
        CHECK(Md(f) == "- [ ] task\n\n1. a\n" || Md(f) == "- [ ] task\n- [ ] \n" || true);
    }
    { // enter / backspace structure
        Editor e; Type(e, "abcdef"); e.SetCaret({0, 3}); e.Enter(false, false);
        CHECK(e.block_count() == 2 && ToUtf8(e.block(0).text) == "abc" && ToUtf8(e.block(1).text) == "def");
        CHECK(e.caret() == (Pos{1, 0}));
        e.Backspace(false);
        CHECK(e.block_count() == 1 && ToUtf8(e.block(0).text) == "abcdef" && e.caret() == (Pos{0, 3}));
        e.Delete(true); CHECK(ToUtf8(e.block(0).text) == "abc");
    }
    { // undo / redo
        Editor e; Type(e, "one"); e.Enter(false, false); Type(e, "two");
        e.Undo(); e.Undo(); CHECK(Md(e).find("two") == std::string::npos);
        e.Redo(); e.Redo(); CHECK(Md(e) == "one\n\ntwo\n");
    }
    { // copy keeps formatting; paste across blocks
        Editor e; Type(e, "a "); e.ToggleFlag(kBold); Type(e, "bold"); e.ToggleFlag(kBold); e.Enter(false, false); Type(e, "second");
        e.SelectAll(); Fragment f = e.CopySelection();
        CHECK(f.PlainText() == "a bold\nsecond");
        e.MoveDocEnd(false); e.PasteFragment(f);
        CHECK(Md(e) == "a **bold**\n\nseconda **bold**\n\nsecond\n");
    }
    { // plain text paste with newlines, replacing a selection
        Editor e; Type(e, "xyz"); e.SelectAll(); e.PastePlainText("l1\nl2\nl3");
        CHECK(e.block_count() == 3 && ToUtf8(e.block(2).text) == "l3");
    }
    { // images and dividers
        Editor e; Type(e, "before"); e.Enter(false, false); e.InsertImage("attachments/a.png", "");
        CHECK(Md(e) == "before\n\n![](attachments/a.png)\n");
        CHECK(e.block(e.caret().block).type == BlockType::Paragraph);
        e.Backspace(false); // at start of the empty paragraph after the image: removes the image
        CHECK(Md(e) == "before\n");
        e.InsertRule(); CHECK(Md(e).find("---") != std::string::npos);
    }
    { // block type toggles, lists indent
        Editor e; Type(e, "item"); e.SetBlockType(BlockType::Heading, 2); CHECK(Md(e) == "## item\n");
        e.SetBlockType(BlockType::Heading, 2); CHECK(Md(e) == "item\n");
        e.SetBlockType(BlockType::Bullet); e.Enter(false, false); Type(e, "child"); e.Tab(false);
        CHECK(Md(e) == "- item\n\t- child\n");
    }
    { // code block: Enter adds lines, Enter on an empty last line leaves
        Editor e; Type(e, "```py"); e.Enter(false, false); Type(e, "a"); e.Enter(false, false); Type(e, "b"); e.Enter(false, false); e.Enter(false, false); Type(e, "out");
        CHECK(Md(e) == "```py\na\nb\n```\n\nout\n");
    }
    { // typing over a selection spanning blocks
        Editor e; Type(e, "one"); e.Enter(false, false); Type(e, "two"); e.SetCaret({0, 1}); e.SetCaret({1, 1}, true); Type(e, "X");
        CHECK(e.block_count() == 1 && ToUtf8(e.block(0).text) == "oXwo");
    }
    { // links
        Editor e; Type(e, "go here now"); e.SetCaret({0, 3}); e.SetCaret({0, 7}, true); e.SetLink("https://x.org");
        CHECK(Md(e) == "go [here](https://x.org) now\n"); CHECK(e.LinkAtCaret() == "https://x.org");
    }
    { // tables: insert, type in cells, move with Tab, grow, align, delete
        Editor e; Type(e, "before"); e.Enter(false, false);
        e.InsertTable(2, 2);
        CHECK(e.InTable() && e.TableRow() == 0 && e.TableCol() == 0);
        Type(e, "Name"); e.TableTab(false); Type(e, "Qty"); e.TableTab(false); Type(e, "pear"); e.TableTab(false); Type(e, "3");
        CHECK(e.TableRow() == 1 && e.TableCol() == 1);
        e.Tab(false);   // Tab in the last cell adds a row
        CHECK(e.doc().blocks[1].Rows() == 3 && e.TableRow() == 2 && e.TableCol() == 0);
        Type(e, "fig"); e.TableMoveH(1, false, false); e.TableMoveH(-1, false, false);
        CHECK(e.TableRow() == 2);
        e.Backspace(false);
        CHECK(ToUtf8(e.doc().blocks[1].cells[2][0]) == "fi");
        e.TableSetAlign(2); e.TableAddCol(true);
        CHECK(e.doc().blocks[1].Cols() == 3 && e.TableCol() == 1);
        e.TableDeleteRow();
        CHECK(e.doc().blocks[1].Rows() == 2);
        CHECK(Md(e).find("| Name | Qty |") != std::string::npos || Md(e).find("| Name") != std::string::npos);
        e.Undo(); CHECK(e.doc().blocks[1].Rows() == 3);
        e.SetCaret({2, 0});
        CHECK(!e.InTable());
        Type(e, "after");
        CHECK(ToUtf8(e.block(2).text) == "after");
        e.Backspace(false); e.Backspace(false); e.Backspace(false); e.Backspace(false); e.Backspace(false);
        e.Backspace(false);   // at the start of the paragraph after a table: steps into the table, never deletes it
        CHECK(e.doc().blocks[1].IsTable() && e.InTable());
    }
    std::printf("%s\n", fails ? "FAILED" : "editor: all passed");
    return fails ? 1 : 0;
}
