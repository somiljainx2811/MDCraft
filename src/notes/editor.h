// editor.h - the editing engine of a note: caret, selection, typing, formatting, undo, clipboard
// fragments. It edits a Doc and knows nothing about pixels (line wrapping, drawing and the mouse live in
// editor_view.cpp), so it is unit-testable and the same code serves every note pane.

#ifndef NOTES_NOTES_EDITOR_H
#define NOTES_NOTES_EDITOR_H

#include <functional>
#include <string>
#include <vector>

#include "notes/doc.h"

namespace nt::notes {

struct Pos {
    int block = 0;
    int off = 0;
    bool operator==(const Pos& o) const { return block == o.block && off == o.off; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
    bool operator<(const Pos& o) const { return block != o.block ? block < o.block : off < o.off; }
    bool operator<=(const Pos& o) const { return !(o < *this); }
};

// What the toolbar shows for the selection (or for the caret when nothing is selected).
struct FormatState {
    uint16_t all = 0;   // flags set on every selected character
    uint16_t any = 0;   // flags set on at least one
    int size = 0;       // effective font size px, 0 when the selection mixes sizes
    BlockType type = BlockType::Paragraph;
    int level = 1;
    bool mixed_blocks = false;
    bool in_link = false;
};

// A piece of a document (what Ctrl+C takes): whole blocks, the first and last possibly partial.
struct Fragment {
    std::vector<Block> blocks;
    bool Empty() const { return blocks.empty(); }
    std::string PlainText() const;
};

class Editor {
public:
    Editor();

    void SetDoc(Doc doc);
    const Doc& doc() const { return doc_; }
    // For the view's read access to blocks.
    const Block& block(int i) const { return doc_.blocks[static_cast<size_t>(i)]; }
    int block_count() const { return static_cast<int>(doc_.blocks.size()); }

    uint64_t revision() const { return rev_; }
    bool Modified() const { return rev_ != saved_rev_; }
    void MarkSaved() { saved_rev_ = rev_; }
    void Tick(float dt) { clock_ += dt; }

    // ---- caret & selection ----
    Pos caret() const { return caret_; }
    Pos anchor() const { return anchor_; }
    bool HasSelection() const { return has_anchor_ && anchor_ != caret_; }
    Pos SelBegin() const { return HasSelection() ? std::min(anchor_, caret_) : caret_; }
    Pos SelEnd() const { return HasSelection() ? std::max(anchor_, caret_) : caret_; }
    void SetCaret(Pos p, bool extend = false);   // moves the caret (and keeps the anchor when `extend`)
    void SelectAll();
    void SelectWordAt(Pos p);
    void SelectBlock(int block);
    void ClearSelection() { has_anchor_ = false; }
    Pos Clamp(Pos p) const;

    // Keyboard movement that needs no layout (Up/Down/Home/End within a line are the view's job).
    void MoveLeft(bool extend, bool by_word);
    void MoveRight(bool extend, bool by_word);
    void MoveDocStart(bool extend);
    void MoveDocEnd(bool extend);

    // ---- typing ----
    void TypeChar(char32_t c);               // one typed character (with Markdown-style autoformat on ' ')
    void InsertText(const std::u32string& text);  // typed or pasted plain text (newlines split paragraphs)
    void Enter(bool soft_break, bool force_exit);
    void Backspace(bool by_word);
    void Delete(bool by_word);
    void Tab(bool outdent);
    void DeleteSelection();

    // ---- formatting ----
    FormatState State() const;
    void ToggleFlag(uint16_t flag);
    void StepSize(int direction);            // along the size ladder; works on the selection or the next typed text
    void SetSize(int px);                    // 0 = the block's default
    void SetBlockType(BlockType type, int level = 1);  // toggles back to a paragraph when already of that type
    void ToggleChecked(int block);
    void SetLink(const std::string& url);    // empty url removes links from the selection
    std::string LinkAtCaret() const;
    void InsertRule();
    void InsertImage(const std::string& src, const std::string& alt, bool wiki_embed = false);
    void SetImageWidth(int block, int width);
    void SetCodeLanguage(int block, const std::string& lang);

    // ---- clipboard ----
    Fragment CopySelection() const;
    std::string SelectedText() const { return CopySelection().PlainText(); }
    void PasteFragment(const Fragment& f);
    void PastePlainText(const std::string& utf8);

    // ---- tables ----
    // While the caret is on a table block the editor edits one cell: (row, col) and an offset inside its text.
    // Typing, Backspace, Delete, Enter, Tab and the arrow keys act on that cell automatically.
    bool InTable() const { return caret_.block < block_count() && block(caret_.block).IsTable(); }
    int TableRow() const { return tr_; }
    int TableCol() const { return tc_; }
    int TableOff() const { return to_; }
    bool TableHasSel() const { return InTable() && ta_ >= 0 && ta_ != to_; }
    int TableSelBegin() const { return TableHasSel() ? std::min(ta_, to_) : to_; }
    int TableSelEnd() const { return TableHasSel() ? std::max(ta_, to_) : to_; }
    std::string TableSelectedText() const;
    void TableSelectCell(int block, int row, int col, int off = -1, bool extend = false);  // off -1: end of the text
    bool TableMoveV(int direction);        // false when already at the first/last row (the caret does not move)
    void TableMoveH(int direction, bool extend, bool by_word);
    void TableHomeEnd(bool end, bool extend);
    void TableTab(bool back);               // next/previous cell; Tab in the very last cell adds a row
    void TableEnter();                      // same column, next row (adds a row after the last one)
    void InsertTable(int rows, int cols);
    void TableAddRow(bool below);
    void TableAddCol(bool right);
    void TableDeleteRow();
    void TableDeleteCol();
    void TableSetAlign(int align);          // for the caret's column
    void DeleteBlock(int index);

    // ---- undo ----
    bool CanUndo() const { return !undo_.empty(); }
    bool CanRedo() const { return !redo_.empty(); }
    void Undo();
    void Redo();

    // Format used for the next typed character.
    Fmt TypingFormat() const;

private:
    enum class EditKind { Typing, Delete, Other };
    struct Snapshot { Doc doc; Pos caret, anchor; bool has_anchor; };

    Block& B(int i) { return doc_.blocks[static_cast<size_t>(i)]; }
    void BeginEdit(EditKind kind);
    void Normalize();
    void ResetPending() { pending_valid_ = false; }
    void Collapse(Pos p) { caret_ = p; has_anchor_ = false; ResetPending(); }

    void DeleteRange(Pos a, Pos b);
    void InsertChars(Block& dst, int at, const std::u32string& text, const Fmt& fmt);
    void SplitBlock(int block, int off);      // after this, caret is at the start of the new tail block
    Block SliceBlock(const Block& b, int from, int to) const;
    void AppendBlockText(Block& dst, const Block& src, int from, int to);
    void MergeWithNext(int block);
    void ConvertToParagraph(int block);
    void InsertBlockAt(int index, Block b);
    bool TryAutoformat(char32_t c);
    bool TryAutoformatOnEnter();
    void ApplyToSelectedBlocks(const std::function<void(Block&, int, int)>& fn);  // (block, from, to)

    Doc doc_;
    Pos caret_, anchor_;
    bool has_anchor_ = false;
    Fmt pending_;
    bool pending_valid_ = false;

    std::vector<Snapshot> undo_, redo_;
    EditKind last_kind_ = EditKind::Other;
    double last_edit_time_ = -100.0;
    int last_edit_block_ = -1;
    double clock_ = 0.0;
    uint64_t rev_ = 1, saved_rev_ = 1;

    // table cell cursor (valid while InTable())
    int tr_ = 0, tc_ = 0, to_ = 0, ta_ = -1;
    void TableClamp();
    void TableType(const std::u32string& text);
    void TableErase(bool forward, bool by_word);
};

}  // namespace nt::notes

#endif  // NOTES_NOTES_EDITOR_H
