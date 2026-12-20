// editor.cpp - see editor.h.

#include "notes/editor.h"

#include <algorithm>
#include <cctype>

#include "ui/typography.h"

namespace nt::notes {

namespace {

bool IsSpaceCh(char32_t c) { return c == U' ' || c == U'\t' || c == U'\n' || c == 0xA0; }
bool IsWordCh(char32_t c) {
    if (c >= 128) return !IsSpaceCh(c);
    return std::isalnum(static_cast<int>(c)) || c == U'_';
}
int ClassOf(char32_t c) { return IsSpaceCh(c) ? 0 : IsWordCh(c) ? 1 : 2; }

int WordLeft(const Block& b, int off) {
    int i = off;
    while (i > 0 && ClassOf(b.text[static_cast<size_t>(i - 1)]) == 0) --i;
    if (i > 0) {
        int cls = ClassOf(b.text[static_cast<size_t>(i - 1)]);
        while (i > 0 && ClassOf(b.text[static_cast<size_t>(i - 1)]) == cls) --i;
    }
    return i;
}

int WordRight(const Block& b, int off) {
    const int n = b.Size();
    int i = off;
    if (i < n) {
        int cls = ClassOf(b.text[static_cast<size_t>(i)]);
        if (cls != 0) while (i < n && ClassOf(b.text[static_cast<size_t>(i)]) == cls) ++i;
    }
    while (i < n && ClassOf(b.text[static_cast<size_t>(i)]) == 0) ++i;
    return i;
}

void EraseChars(Block& b, int from, int to) {
    from = std::clamp(from, 0, b.Size());
    to = std::clamp(to, from, b.Size());
    b.text.erase(static_cast<size_t>(from), static_cast<size_t>(to - from));
    b.fmt.erase(b.fmt.begin() + from, b.fmt.begin() + to);
}

}  // namespace

std::string Fragment::PlainText() const {
    std::string out;
    bool first = true;
    for (const Block& b : blocks) {
        if (b.IsAtomic()) continue;
        if (!first) out += '\n';
        first = false;
        out += ToUtf8(b.text);
    }
    return out;
}

Editor::Editor() {
    doc_.blocks.push_back(MakeParagraph());
}

void Editor::SetDoc(Doc doc) {
    doc_ = std::move(doc);
    undo_.clear();
    redo_.clear();
    caret_ = Pos{};
    has_anchor_ = false;
    ResetPending();
    last_kind_ = EditKind::Other;
    Normalize();
    ++rev_;
    saved_rev_ = rev_;
}

// ---------------------------------------------------------------------------------------------
// housekeeping
// ---------------------------------------------------------------------------------------------

void Editor::BeginEdit(EditKind kind) {
    const bool coalesce = (kind == EditKind::Typing || kind == EditKind::Delete) && kind == last_kind_ && !undo_.empty() &&
                          clock_ - last_edit_time_ < 1.2 && last_edit_block_ == caret_.block;
    if (!coalesce) {
        undo_.push_back(Snapshot{doc_, caret_, anchor_, has_anchor_});
        if (undo_.size() > 300) undo_.erase(undo_.begin());
    }
    redo_.clear();
    last_kind_ = kind;
    last_edit_time_ = clock_;
    last_edit_block_ = caret_.block;
    ++rev_;
}

Pos Editor::Clamp(Pos p) const {
    const int n = static_cast<int>(doc_.blocks.size());
    p.block = std::clamp(p.block, 0, std::max(0, n - 1));
    const Block& b = doc_.blocks[static_cast<size_t>(p.block)];
    p.off = b.IsAtomic() ? 0 : std::clamp(p.off, 0, b.Size());
    return p;
}

void Editor::Normalize() {
    if (doc_.blocks.empty()) doc_.blocks.push_back(MakeParagraph());
    for (Block& b : doc_.blocks) {
        if (b.fmt.size() != b.text.size()) b.fmt.resize(b.text.size());
        if (b.IsAtomic() && !b.text.empty()) { b.text.clear(); b.fmt.clear(); }
        if (b.IsTable()) {
            if (b.align.empty()) b.align.assign(1, 0);
            if (b.cells.empty()) b.cells.emplace_back();
            for (auto& row : b.cells) row.resize(b.align.size());
        }
    }
    const Block& last = doc_.blocks.back();
    if (last.IsAtomic() || last.type == BlockType::Code || last.type == BlockType::Raw) doc_.blocks.push_back(MakeParagraph());
    caret_ = Clamp(caret_);
    anchor_ = Clamp(anchor_);
}

void Editor::SetCaret(Pos p, bool extend) {
    p = Clamp(p);
    if (extend) {
        if (!has_anchor_) { anchor_ = caret_; has_anchor_ = true; }
    } else {
        has_anchor_ = false;
    }
    caret_ = p;
    ResetPending();
    last_kind_ = EditKind::Other;
}

void Editor::SelectAll() {
    if (InTable()) { TableClamp(); ta_ = 0; to_ = static_cast<int>(block(caret_.block).cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)].size()); return; }
    anchor_ = Pos{0, 0};
    has_anchor_ = true;
    const int last = block_count() - 1;
    caret_ = Pos{last, block(last).IsAtomic() ? 0 : block(last).Size()};
    ResetPending();
}

void Editor::SelectBlock(int i) {
    i = std::clamp(i, 0, block_count() - 1);
    anchor_ = Pos{i, 0};
    has_anchor_ = true;
    caret_ = Pos{i, block(i).IsAtomic() ? 0 : block(i).Size()};
    if (block(i).IsAtomic()) has_anchor_ = false;
    ResetPending();
}

void Editor::SelectWordAt(Pos p) {
    p = Clamp(p);
    const Block& b = block(p.block);
    if (b.IsAtomic() || b.text.empty()) { SetCaret(p); return; }
    int s = p.off, e = p.off;
    const int n = b.Size();
    if (s >= n) s = e = n - 1;
    const int cls = ClassOf(b.text[static_cast<size_t>(s)]);
    while (s > 0 && ClassOf(b.text[static_cast<size_t>(s - 1)]) == cls) --s;
    while (e < n && ClassOf(b.text[static_cast<size_t>(e)]) == cls) ++e;
    anchor_ = Pos{p.block, s};
    caret_ = Pos{p.block, e};
    has_anchor_ = true;
    ResetPending();
}

void Editor::MoveLeft(bool extend, bool by_word) {
    if (InTable()) { TableMoveH(-1, extend, by_word); return; }
    if (!extend && HasSelection()) { SetCaret(SelBegin()); return; }
    Pos p = caret_;
    const Block& b = block(p.block);
    if (p.off > 0 && !b.IsAtomic()) p.off = by_word ? WordLeft(b, p.off) : p.off - 1;
    else if (p.block > 0) { --p.block; p.off = block(p.block).IsAtomic() ? 0 : block(p.block).Size(); }
    SetCaret(p, extend);
}

void Editor::MoveRight(bool extend, bool by_word) {
    if (InTable()) { TableMoveH(1, extend, by_word); return; }
    if (!extend && HasSelection()) { SetCaret(SelEnd()); return; }
    Pos p = caret_;
    const Block& b = block(p.block);
    if (!b.IsAtomic() && p.off < b.Size()) p.off = by_word ? WordRight(b, p.off) : p.off + 1;
    else if (p.block + 1 < block_count()) { ++p.block; p.off = 0; }
    SetCaret(p, extend);
}

void Editor::MoveDocStart(bool extend) { SetCaret(Pos{0, 0}, extend); }
void Editor::MoveDocEnd(bool extend) {
    const int last = block_count() - 1;
    SetCaret(Pos{last, block(last).Size()}, extend);
}

// ---------------------------------------------------------------------------------------------
// block surgery
// ---------------------------------------------------------------------------------------------

Block Editor::SliceBlock(const Block& b, int from, int to) const {
    Block r = b;
    from = std::clamp(from, 0, b.Size());
    to = std::clamp(to, from, b.Size());
    r.text = b.text.substr(static_cast<size_t>(from), static_cast<size_t>(to - from));
    r.fmt.assign(b.fmt.begin() + from, b.fmt.begin() + to);
    return r;
}

void Editor::AppendBlockText(Block& dst, const Block& src, int from, int to) {
    from = std::clamp(from, 0, src.Size());
    to = std::clamp(to, from, src.Size());
    for (int i = from; i < to; ++i) {
        Fmt f = src.fmt[static_cast<size_t>(i)];
        if (dst.IsPlainText()) f = Fmt{};
        else if (f.link) f.link = LinkSlot(dst, src.links[static_cast<size_t>(f.link) - 1]);
        dst.text.push_back(src.text[static_cast<size_t>(i)]);
        dst.fmt.push_back(f);
    }
}

void Editor::InsertChars(Block& dst, int at, const std::u32string& text, const Fmt& fmt) {
    at = std::clamp(at, 0, dst.Size());
    Fmt f = dst.IsPlainText() ? Fmt{} : fmt;
    dst.text.insert(static_cast<size_t>(at), text);
    dst.fmt.insert(dst.fmt.begin() + at, text.size(), f);
}

void Editor::SplitBlock(int index, int off) {
    Block& b = B(index);
    Block tail = SliceBlock(b, off, b.Size());
    b.text.resize(static_cast<size_t>(off));
    b.fmt.resize(static_cast<size_t>(off));
    doc_.blocks.insert(doc_.blocks.begin() + index + 1, std::move(tail));
}

void Editor::InsertBlockAt(int index, Block b) {
    index = std::clamp(index, 0, block_count());
    doc_.blocks.insert(doc_.blocks.begin() + index, std::move(b));
}

void Editor::ConvertToParagraph(int index) {
    Block& b = B(index);
    b.type = BlockType::Paragraph;
    b.indent = 0;
    b.level = 1;
    b.checked = false;
    b.lang.clear();
}

void Editor::MergeWithNext(int index) {
    if (index + 1 >= block_count()) return;
    Block& a = B(index);
    Block next = B(index + 1);
    doc_.blocks.erase(doc_.blocks.begin() + index + 1);
    if (next.IsAtomic()) { doc_.blocks.insert(doc_.blocks.begin() + index + 1, next); doc_.blocks.erase(doc_.blocks.begin() + index + 1); return; }
    if (a.IsAtomic()) return;
    if (a.text.empty() && a.type == BlockType::Paragraph) {
        a.type = next.type; a.level = next.level; a.indent = next.indent; a.checked = next.checked; a.lang = next.lang;
    }
    AppendBlockText(a, next, 0, next.Size());
}

// Deletes the text between two positions (a < b) and leaves the caret at the join.
void Editor::DeleteRange(Pos a, Pos b) {
    if (!(a < b)) { caret_ = a; has_anchor_ = false; return; }
    Block& fa = B(a.block);
    if (a.block == b.block) {
        if (!fa.IsAtomic()) EraseChars(fa, a.off, b.off);
        caret_ = a;
        has_anchor_ = false;
        return;
    }
    const bool first_atomic = fa.IsAtomic();
    const bool last_atomic = B(b.block).IsAtomic();
    if (first_atomic) {
        // the atomic block goes; whatever follows the end of the range stays
        doc_.blocks.erase(doc_.blocks.begin() + a.block, doc_.blocks.begin() + b.block);
        if (!last_atomic) EraseChars(B(a.block), 0, b.off);
        caret_ = Pos{a.block, 0};
    } else {
        const bool was_empty_head = a.off == 0;
        EraseChars(fa, a.off, fa.Size());
        if (last_atomic) {
            doc_.blocks.erase(doc_.blocks.begin() + a.block + 1, doc_.blocks.begin() + b.block);
        } else {
            Block la = B(b.block);
            doc_.blocks.erase(doc_.blocks.begin() + a.block + 1, doc_.blocks.begin() + b.block + 1);
            Block& head = B(a.block);
            if (was_empty_head && head.type == BlockType::Paragraph) {
                head.type = la.type; head.level = la.level; head.indent = la.indent; head.checked = la.checked; head.lang = la.lang;
            }
            AppendBlockText(head, la, b.off, la.Size());
        }
        caret_ = a;
    }
    has_anchor_ = false;
}

void Editor::DeleteSelection() {
    if (InTable()) { if (TableHasSel()) TableType(U""); return; }
    if (!HasSelection()) return;
    BeginEdit(EditKind::Other);
    DeleteRange(SelBegin(), SelEnd());
    Normalize();
    ResetPending();
}

Fmt Editor::TypingFormat() const {
    if (pending_valid_) return pending_;
    const Block& b = block(caret_.block);
    Fmt f;
    if (!b.IsPlainText() && !b.IsAtomic()) {
        if (caret_.off > 0) f = b.fmt[static_cast<size_t>(caret_.off - 1)];
        else if (!b.text.empty()) f = b.fmt[0];
    }
    f.link = 0;
    return f;
}

// ---------------------------------------------------------------------------------------------
// typing
// ---------------------------------------------------------------------------------------------

void Editor::TypeChar(char32_t c) {
    if (c < 0x20 && c != U'\t') return;
    if (c == 0x7F) return;
    if (InTable()) { TableType(c == U'\t' ? std::u32string(U"    ") : std::u32string(1, c)); return; }
    if (c == U' ' && TryAutoformat(c)) return;
    if (c == U'\t') { InsertText(U"    "); return; }
    InsertText(std::u32string(1, c));
}

void Editor::InsertText(const std::u32string& text) {
    if (text.empty()) return;
    if (InTable()) { TableType(text); return; }
    if (text.find(U'\n') != std::u32string::npos) { PastePlainText(ToUtf8(text)); return; }
    BeginEdit(HasSelection() ? EditKind::Other : EditKind::Typing);
    if (HasSelection()) DeleteRange(SelBegin(), SelEnd());
    if (block(caret_.block).IsAtomic()) {
        InsertBlockAt(caret_.block + 1, MakeParagraph());
        caret_ = Pos{caret_.block + 1, 0};
    }
    const Fmt f = TypingFormat();
    Block& b = B(caret_.block);
    InsertChars(b, caret_.off, text, f);
    caret_.off += static_cast<int>(text.size());
    ResetPending();
    Normalize();
}

bool Editor::TryAutoformat(char32_t c) {
    (void)c;
    if (HasSelection()) return false;
    Block& b = B(caret_.block);
    if (b.type != BlockType::Paragraph && b.type != BlockType::Bullet) return false;
    const std::u32string pre = b.text.substr(0, static_cast<size_t>(caret_.off));
    if (pre.empty() || static_cast<int>(pre.size()) != caret_.off) return false;
    if (b.type == BlockType::Bullet) {
        if ((pre == U"[]" || pre == U"[ ]" || pre == U"[x]" || pre == U"[X]") && caret_.off == b.Size()) {
            BeginEdit(EditKind::Other);
            Block& t = B(caret_.block);
            t.type = BlockType::Todo;
            t.checked = pre.size() == 3 && pre[1] != U' ';
            EraseChars(t, 0, caret_.off);
            caret_.off = 0;
            return true;
        }
        return false;
    }
    BlockType type = BlockType::Paragraph;
    int level = 1;
    bool checked = false;
    if (pre.find_first_not_of(U'#') == std::u32string::npos && pre.size() <= 6) { type = BlockType::Heading; level = static_cast<int>(pre.size()); }
    else if (pre == U"-" || pre == U"*" || pre == U"+") type = BlockType::Bullet;
    else if (pre == U">") type = BlockType::Quote;
    else if (pre == U"[]" || pre == U"[ ]" || pre == U"[x]" || pre == U"[X]") { type = BlockType::Todo; checked = pre.size() == 3 && pre[1] != U' '; }
    else if (pre.size() >= 2 && pre.size() <= 4 && pre.back() == U'.' && pre.find_first_not_of(U"0123456789") == pre.size() - 1) {
        type = BlockType::Numbered;
        level = std::max(1, std::atoi(ToUtf8(pre).c_str()));
    }
    if (type == BlockType::Paragraph) return false;
    BeginEdit(EditKind::Other);
    Block& t = B(caret_.block);
    EraseChars(t, 0, caret_.off);
    t.type = type;
    t.level = level;
    t.checked = checked;
    caret_.off = 0;
    ResetPending();
    return true;
}

bool Editor::TryAutoformatOnEnter() {
    Block& b = B(caret_.block);
    if (b.type != BlockType::Paragraph || caret_.off != b.Size() || b.text.empty()) return false;
    const std::u32string& t = b.text;
    bool rule = t.size() >= 3 && (t.find_first_not_of(U'-') == std::u32string::npos || t.find_first_not_of(U'*') == std::u32string::npos ||
                                  t.find_first_not_of(U'_') == std::u32string::npos);
    if (rule) {
        BeginEdit(EditKind::Other);
        Block& r = B(caret_.block);
        r.type = BlockType::Rule;
        r.text.clear();
        r.fmt.clear();
        if (caret_.block + 1 >= block_count() || B(caret_.block + 1).IsAtomic()) InsertBlockAt(caret_.block + 1, MakeParagraph());
        caret_ = Pos{caret_.block + 1, 0};
        return true;
    }
    if (t.size() >= 3 && t.compare(0, 3, U"```") == 0 && t.find(U'`', 3) == std::u32string::npos) {
        BeginEdit(EditKind::Other);
        Block& c = B(caret_.block);
        c.lang = ToUtf8(t.substr(3));
        c.type = BlockType::Code;
        c.text.clear();
        c.fmt.clear();
        caret_.off = 0;
        return true;
    }
    return false;
}

void Editor::Enter(bool soft_break, bool force_exit) {
    if (InTable() && !force_exit) { if (soft_break) TableType(U"\n"); else TableEnter(); return; }
    if (HasSelection()) {
        BeginEdit(EditKind::Other);
        DeleteRange(SelBegin(), SelEnd());
    } else if (!(block(caret_.block).IsAtomic())) {
        // fallthrough: BeginEdit happens below per case
    }
    Block& cur = B(caret_.block);

    if (cur.IsAtomic()) {
        BeginEdit(EditKind::Other);
        InsertBlockAt(caret_.block + 1, MakeParagraph());
        caret_ = Pos{caret_.block + 1, 0};
        Normalize();
        return;
    }
    if (cur.IsPlainText()) {
        const bool at_end = caret_.off == cur.Size();
        const bool blank_tail = at_end && !cur.text.empty() && cur.text.back() == U'\n';
        if (!soft_break && (force_exit || blank_tail)) {
            BeginEdit(EditKind::Other);
            Block& c = B(caret_.block);
            if (blank_tail) EraseChars(c, c.Size() - 1, c.Size());
            if (caret_.block + 1 >= block_count() || B(caret_.block + 1).IsAtomic() || B(caret_.block + 1).IsPlainText())
                InsertBlockAt(caret_.block + 1, MakeParagraph());
            caret_ = Pos{caret_.block + 1, 0};
        } else {
            BeginEdit(EditKind::Typing);
            InsertChars(B(caret_.block), caret_.off, U"\n", Fmt{});
            ++caret_.off;
        }
        Normalize();
        return;
    }
    if (soft_break) {
        BeginEdit(EditKind::Other);
        const Fmt f = TypingFormat();
        InsertChars(B(caret_.block), caret_.off, U"\n", f);
        ++caret_.off;
        ResetPending();
        Normalize();
        return;
    }
    if (TryAutoformatOnEnter()) { Normalize(); return; }

    BeginEdit(EditKind::Other);
    Block& b = B(caret_.block);
    if (b.text.empty() && (b.IsList() || b.type == BlockType::Quote)) {  // Enter on an empty item ends the list
        if (b.IsList() && b.indent > 0) --b.indent;
        else ConvertToParagraph(caret_.block);
        Normalize();
        return;
    }
    const Fmt carry = TypingFormat();
    const bool at_end = caret_.off == b.Size();
    const BlockType old_type = b.type;
    const int old_indent = b.indent;
    SplitBlock(caret_.block, caret_.off);
    Block& tail = B(caret_.block + 1);
    if (at_end) {
        if (!(old_type == BlockType::Bullet || old_type == BlockType::Numbered || old_type == BlockType::Todo || old_type == BlockType::Quote)) {
            ConvertToParagraph(caret_.block + 1);
        } else {
            tail.type = old_type;
            tail.indent = old_indent;
        }
        tail.level = 1;
        tail.checked = false;
    } else {
        tail.checked = false;
        if (old_type == BlockType::Numbered) tail.level = 1;
    }
    caret_ = Pos{caret_.block + 1, 0};
    ResetPending();
    if (at_end && (carry.flags || carry.size)) { pending_ = carry; pending_valid_ = true; }
    Normalize();
}

void Editor::Backspace(bool by_word) {
    if (InTable()) { TableErase(false, by_word); return; }
    if (HasSelection()) { DeleteSelection(); return; }
    Block& b = B(caret_.block);
    if (b.IsAtomic()) {
        BeginEdit(EditKind::Other);
        const int i = caret_.block;
        doc_.blocks.erase(doc_.blocks.begin() + i);
        if (doc_.blocks.empty()) doc_.blocks.push_back(MakeParagraph());
        if (i > 0) caret_ = Pos{i - 1, block(i - 1).IsAtomic() ? 0 : block(i - 1).Size()};
        else caret_ = Pos{0, 0};
        Normalize();
        ResetPending();
        return;
    }
    if (caret_.off > 0) {
        BeginEdit(EditKind::Delete);
        const int target = by_word ? WordLeft(b, caret_.off) : caret_.off - 1;
        EraseChars(b, target, caret_.off);
        caret_.off = target;
        ResetPending();
        return;
    }
    if (b.type != BlockType::Paragraph) {
        BeginEdit(EditKind::Other);
        ConvertToParagraph(caret_.block);
        return;
    }
    if (caret_.block == 0) return;
    BeginEdit(EditKind::Other);
    const int prev = caret_.block - 1;
    if (block(prev).IsTable()) {   // never delete a whole table by accident: step into it instead
        TableSelectCell(prev, block(prev).Rows() - 1, block(prev).Cols() - 1);
        return;
    }
    if (block(prev).IsAtomic()) {
        doc_.blocks.erase(doc_.blocks.begin() + prev);
        caret_ = Pos{prev, 0};
    } else {
        const int joint = block(prev).Size();
        MergeWithNext(prev);
        caret_ = Pos{prev, joint};
    }
    Normalize();
    ResetPending();
}

void Editor::Delete(bool by_word) {
    if (InTable()) { TableErase(true, by_word); return; }
    if (HasSelection()) { DeleteSelection(); return; }
    Block& b = B(caret_.block);
    if (b.IsAtomic()) {
        BeginEdit(EditKind::Other);
        doc_.blocks.erase(doc_.blocks.begin() + caret_.block);
        Normalize();
        return;
    }
    if (caret_.off < b.Size()) {
        BeginEdit(EditKind::Delete);
        const int target = by_word ? WordRight(b, caret_.off) : caret_.off + 1;
        EraseChars(b, caret_.off, target);
        return;
    }
    if (caret_.block + 1 >= block_count()) return;
    BeginEdit(EditKind::Other);
    MergeWithNext(caret_.block);
    Normalize();
}

void Editor::Tab(bool outdent) {
    if (InTable()) { TableTab(outdent); return; }
    const Pos a = SelBegin(), e = SelEnd();
    bool any_list = false;
    for (int i = a.block; i <= e.block; ++i) any_list |= block(i).IsList();
    if (any_list) {
        BeginEdit(EditKind::Other);
        for (int i = a.block; i <= e.block; ++i) {
            Block& b = B(i);
            if (b.IsList()) b.indent = std::clamp(b.indent + (outdent ? -1 : 1), 0, 8);
        }
        return;
    }
    if (outdent) {
        if (block(caret_.block).IsPlainText()) {  // remove up to 4 leading spaces of the line
            Block& b = B(caret_.block);
            int ls = caret_.off;
            while (ls > 0 && b.text[static_cast<size_t>(ls - 1)] != U'\n') --ls;
            int n = 0;
            while (n < 4 && ls + n < b.Size() && b.text[static_cast<size_t>(ls + n)] == U' ') ++n;
            if (n > 0) {
                BeginEdit(EditKind::Other);
                EraseChars(B(caret_.block), ls, ls + n);
                caret_.off = std::max(ls, caret_.off - n);
            }
        }
        return;
    }
    InsertText(U"    ");
}

// ---------------------------------------------------------------------------------------------
// formatting
// ---------------------------------------------------------------------------------------------

void Editor::ApplyToSelectedBlocks(const std::function<void(Block&, int, int)>& fn) {
    const Pos a = SelBegin(), e = SelEnd();
    for (int i = a.block; i <= e.block; ++i) {
        Block& b = B(i);
        fn(b, i == a.block ? a.off : 0, i == e.block ? e.off : b.Size());
    }
}

FormatState Editor::State() const {
    FormatState s;
    const Pos a = SelBegin(), e = SelEnd();
    s.type = block(a.block).type;
    s.level = block(a.block).level;
    for (int i = a.block; i <= e.block; ++i) {
        if (block(i).type != s.type || (s.type == BlockType::Heading && block(i).level != s.level)) s.mixed_blocks = true;
    }
    if (!HasSelection()) {
        const Fmt f = TypingFormat();
        s.all = s.any = f.flags;
        s.size = EffectiveSize(block(a.block), f);
        const Block& b = block(a.block);
        if (!b.IsAtomic()) {
            const int k = a.off > 0 ? a.off - 1 : 0;
            if (!b.text.empty() && b.fmt[static_cast<size_t>(std::min(k, b.Size() - 1))].link) s.in_link = true;
        }
        return s;
    }
    bool first = true;
    bool uniform = true;
    int size = 0;
    for (int i = a.block; i <= e.block; ++i) {
        const Block& b = block(i);
        if (b.IsAtomic() || b.IsPlainText()) continue;
        const int from = i == a.block ? a.off : 0;
        const int to = i == e.block ? e.off : b.Size();
        for (int k = from; k < to; ++k) {
            const Fmt& f = b.fmt[static_cast<size_t>(k)];
            if (b.text[static_cast<size_t>(k)] == U'\n') continue;
            if (first) { s.all = f.flags; s.any = f.flags; size = EffectiveSize(b, f); first = false; }
            else {
                s.all &= f.flags;
                s.any |= f.flags;
                if (EffectiveSize(b, f) != size) uniform = false;
            }
            if (f.link) s.in_link = true;
        }
    }
    s.size = (!first && uniform) ? size : 0;
    if (first) s.size = DefaultSize(block(a.block));
    return s;
}

void Editor::ToggleFlag(uint16_t flag) {
    if (block(caret_.block).IsPlainText() && !HasSelection()) return;
    if (!HasSelection()) {
        pending_ = TypingFormat();
        pending_.flags ^= flag;
        pending_valid_ = true;
        return;
    }
    const bool set = !(State().all & flag) || State().all == 0;
    const FormatState st = State();
    const bool turn_on = !(st.all & flag);
    (void)set;
    BeginEdit(EditKind::Other);
    ApplyToSelectedBlocks([&](Block& b, int from, int to) {
        if (b.IsPlainText() || b.IsAtomic()) return;
        for (int i = from; i < to; ++i) {
            if (b.text[static_cast<size_t>(i)] == U'\n') continue;
            Fmt& f = b.fmt[static_cast<size_t>(i)];
            if (turn_on) f.flags = static_cast<uint16_t>(f.flags | flag);
            else f.flags = static_cast<uint16_t>(f.flags & ~flag);
        }
    });
}

void Editor::SetSize(int px) {
    px = std::clamp(px, 0, 200);
    if (!HasSelection()) {
        pending_ = TypingFormat();
        pending_.size = static_cast<uint8_t>(px == DefaultSize(block(caret_.block)) ? 0 : px);
        pending_valid_ = true;
        return;
    }
    BeginEdit(EditKind::Other);
    ApplyToSelectedBlocks([&](Block& b, int from, int to) {
        if (b.IsPlainText() || b.IsAtomic()) return;
        for (int i = from; i < to; ++i) b.fmt[static_cast<size_t>(i)].size = static_cast<uint8_t>(px == DefaultSize(b) ? 0 : px);
    });
}

void Editor::StepSize(int direction) {
    const std::vector<float>& ladder = nt::type::EditorLadder();
    int cur = State().size;
    if (cur == 0) {  // mixed: continue from the size at the start of the selection
        const Block& b = block(SelBegin().block);
        cur = b.Size() > 0 ? EffectiveSize(b, b.fmt[static_cast<size_t>(std::min(SelBegin().off, b.Size() - 1))]) : DefaultSize(b);
    }
    int next = cur;
    if (direction > 0) {
        for (float s : ladder) if (static_cast<int>(s) > cur) { next = static_cast<int>(s); break; }
    } else {
        for (auto it = ladder.rbegin(); it != ladder.rend(); ++it) if (static_cast<int>(*it) < cur) { next = static_cast<int>(*it); break; }
    }
    if (next != cur) SetSize(next);
}

void Editor::SetBlockType(BlockType type, int level) {
    const Pos a = SelBegin(), e = SelEnd();
    bool all_same = true, any = false;
    for (int i = a.block; i <= e.block; ++i) {
        const Block& b = block(i);
        if (b.IsAtomic()) continue;
        any = true;
        if (b.type != type || (type == BlockType::Heading && b.level != level)) all_same = false;
    }
    if (!any) return;
    BeginEdit(EditKind::Other);
    for (int i = a.block; i <= e.block; ++i) {
        Block& b = B(i);
        if (b.IsAtomic()) continue;
        if (all_same) { ConvertToParagraph(i); continue; }
        const bool was_list = b.IsList();
        b.type = type;
        b.level = type == BlockType::Heading ? std::clamp(level, 1, 6) : 1;
        b.checked = false;
        if (!(type == BlockType::Bullet || type == BlockType::Numbered || type == BlockType::Todo) || !was_list) {
            if (!(type == BlockType::Bullet || type == BlockType::Numbered || type == BlockType::Todo)) b.indent = 0;
        }
        if (type == BlockType::Code || type == BlockType::Raw) {
            std::fill(b.fmt.begin(), b.fmt.end(), Fmt{});
            b.links.clear();
        }
    }
    Normalize();
}

void Editor::ToggleChecked(int i) {
    if (i < 0 || i >= block_count() || block(i).type != BlockType::Todo) return;
    BeginEdit(EditKind::Other);
    B(i).checked = !block(i).checked;
}

void Editor::SetLink(const std::string& url) {
    if (!HasSelection()) return;
    BeginEdit(EditKind::Other);
    ApplyToSelectedBlocks([&](Block& b, int from, int to) {
        if (b.IsPlainText() || b.IsAtomic()) return;
        const uint16_t slot = url.empty() ? 0 : LinkSlot(b, url);
        for (int i = from; i < to; ++i) b.fmt[static_cast<size_t>(i)].link = slot;
    });
}

std::string Editor::LinkAtCaret() const {
    const Block& b = block(caret_.block);
    if (b.IsAtomic() || b.IsPlainText() || b.text.empty()) return "";
    for (int k : {caret_.off - 1, caret_.off}) {
        if (k < 0 || k >= b.Size()) continue;
        const uint16_t l = b.fmt[static_cast<size_t>(k)].link;
        if (l) return b.links[static_cast<size_t>(l) - 1];
    }
    return "";
}

void Editor::SetImageWidth(int i, int width) {
    if (i < 0 || i >= block_count() || block(i).type != BlockType::Image) return;
    if (block(i).width == width) return;
    BeginEdit(EditKind::Other);
    B(i).width = std::max(0, width);
}

void Editor::SetCodeLanguage(int i, const std::string& lang) {
    if (i < 0 || i >= block_count() || block(i).type != BlockType::Code) return;
    BeginEdit(EditKind::Other);
    B(i).lang = lang;
}

// Puts an atomic block (divider, image) at the caret and leaves the caret in the text after it.
static void PlaceAtomic(Editor& ed, Doc& doc, Pos& caret, Block atom, const std::function<void(int, int)>& split) {
    (void)ed;
    const int bi = caret.block;
    Block& cur = doc.blocks[static_cast<size_t>(bi)];
    int idx;
    if (cur.IsAtomic()) {
        idx = bi + 1;
        doc.blocks.insert(doc.blocks.begin() + idx, std::move(atom));
    } else if (cur.text.empty() && cur.type == BlockType::Paragraph) {
        idx = bi;
        cur = std::move(atom);
    } else if (caret.off == 0) {
        idx = bi;
        doc.blocks.insert(doc.blocks.begin() + idx, std::move(atom));
    } else if (caret.off >= cur.Size()) {
        idx = bi + 1;
        doc.blocks.insert(doc.blocks.begin() + idx, std::move(atom));
    } else {
        split(bi, caret.off);
        idx = bi + 1;
        doc.blocks.insert(doc.blocks.begin() + idx, std::move(atom));
    }
    if (idx + 1 >= static_cast<int>(doc.blocks.size()) || doc.blocks[static_cast<size_t>(idx) + 1].IsAtomic())
        doc.blocks.insert(doc.blocks.begin() + idx + 1, MakeParagraph());
    caret = Pos{idx + 1, 0};
}

void Editor::InsertRule() {
    BeginEdit(EditKind::Other);
    if (HasSelection()) DeleteRange(SelBegin(), SelEnd());
    Block r;
    r.type = BlockType::Rule;
    PlaceAtomic(*this, doc_, caret_, std::move(r), [this](int i, int off) { SplitBlock(i, off); });
    has_anchor_ = false;
    Normalize();
    ResetPending();
}

void Editor::InsertImage(const std::string& src, const std::string& alt, bool wiki_embed) {
    BeginEdit(EditKind::Other);
    if (HasSelection()) DeleteRange(SelBegin(), SelEnd());
    Block img;
    img.type = BlockType::Image;
    img.src = src;
    img.alt = alt;
    img.wiki_embed = wiki_embed;
    PlaceAtomic(*this, doc_, caret_, std::move(img), [this](int i, int off) { SplitBlock(i, off); });
    has_anchor_ = false;
    Normalize();
    ResetPending();
}

// ---------------------------------------------------------------------------------------------
// clipboard
// ---------------------------------------------------------------------------------------------

Fragment Editor::CopySelection() const {
    Fragment f;
    if (InTable()) {
        if (TableHasSel()) {
            const std::u32string& cell = block(caret_.block).cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)];
            f.blocks.push_back(MakeParagraph(cell.substr(static_cast<size_t>(TableSelBegin()), static_cast<size_t>(TableSelEnd() - TableSelBegin()))));
        }
        return f;
    }
    if (!HasSelection()) return f;
    const Pos a = SelBegin(), e = SelEnd();
    if (a.block == e.block) {
        if (!block(a.block).IsAtomic()) f.blocks.push_back(SliceBlock(block(a.block), a.off, e.off));
        return f;
    }
    for (int i = a.block; i <= e.block; ++i) {
        const Block& b = block(i);
        if (b.IsAtomic()) { if (i < e.block) f.blocks.push_back(b); continue; }
        f.blocks.push_back(SliceBlock(b, i == a.block ? a.off : 0, i == e.block ? e.off : b.Size()));
    }
    return f;
}

void Editor::PasteFragment(const Fragment& f) {
    if (f.Empty()) return;
    if (InTable()) { TableType(ToU32(f.PlainText())); return; }
    BeginEdit(EditKind::Other);
    if (HasSelection()) DeleteRange(SelBegin(), SelEnd());
    Block& cur = B(caret_.block);

    if (cur.IsPlainText()) {
        std::u32string s;
        for (size_t i = 0; i < f.blocks.size(); ++i) { if (f.blocks[i].IsAtomic()) continue; if (!s.empty()) s += U'\n'; s += f.blocks[i].text; }
        InsertChars(cur, caret_.off, s, Fmt{});
        caret_.off += static_cast<int>(s.size());
        Normalize();
        return;
    }
    if (cur.IsAtomic()) {
        InsertBlockAt(caret_.block + 1, MakeParagraph());
        caret_ = Pos{caret_.block + 1, 0};
    }
    if (f.blocks.size() == 1 && !f.blocks[0].IsAtomic()) {
        Block& b = B(caret_.block);
        const bool was_empty = b.text.empty();
        const int n = f.blocks[0].Size();
        Block tmp = SliceBlock(b, 0, 0);
        std::vector<Fmt> fm;
        // insert with each character's own formatting
        std::u32string tail_text = b.text.substr(static_cast<size_t>(caret_.off));
        std::vector<Fmt> tail_fmt(b.fmt.begin() + caret_.off, b.fmt.end());
        b.text.resize(static_cast<size_t>(caret_.off));
        b.fmt.resize(static_cast<size_t>(caret_.off));
        AppendBlockText(b, f.blocks[0], 0, n);
        b.text += tail_text;
        b.fmt.insert(b.fmt.end(), tail_fmt.begin(), tail_fmt.end());
        (void)was_empty; (void)tmp; (void)fm;
        caret_.off += n;
        Normalize();
        ResetPending();
        return;
    }

    // several blocks: split the current one, then weave the fragment in
    const int head = caret_.block;
    SplitBlock(head, caret_.off);
    int pos = head + 1;
    const Block& f0 = f.blocks[0];
    if (f0.IsAtomic()) {
        InsertBlockAt(pos++, f0);
    } else {
        Block& h = B(head);
        if (h.text.empty() && h.type == BlockType::Paragraph) {
            h.type = f0.type; h.level = f0.level; h.indent = f0.indent; h.checked = f0.checked; h.lang = f0.lang;
        }
        AppendBlockText(h, f0, 0, f0.Size());
    }
    for (size_t k = 1; k + 1 < f.blocks.size(); ++k) InsertBlockAt(pos++, f.blocks[k]);
    const Block& fl = f.blocks.back();
    Pos end_caret;
    if (f.blocks.size() >= 2) {
        if (fl.IsAtomic()) {
            InsertBlockAt(pos, fl);
            end_caret = Pos{pos + 1, 0};
        } else {
            InsertBlockAt(pos, fl);
            const int joint = fl.Size();
            MergeWithNext(pos);
            end_caret = Pos{pos, joint};
        }
    } else {
        end_caret = Pos{pos, 0};
    }
    caret_ = end_caret;
    has_anchor_ = false;
    Normalize();
    ResetPending();
}

void Editor::PastePlainText(const std::string& utf8) {
    if (InTable()) { TableType(ToU32(utf8)); return; }
    std::u32string s = ToU32(utf8);
    std::u32string clean;
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c == U'\r') { clean.push_back(U'\n'); if (i + 1 < s.size() && s[i + 1] == U'\n') ++i; }
        else if (c == U'\t') clean += U"    ";
        else if (c < 0x20 && c != U'\n') continue;
        else if (c == 0x7F) continue;
        else clean.push_back(c);
    }
    if (clean.empty()) return;
    if (clean.find(U'\n') == std::u32string::npos) { InsertText(clean); return; }
    const Fmt f = TypingFormat();
    Fragment frag;
    size_t start = 0;
    while (true) {
        size_t nl = clean.find(U'\n', start);
        Block b = MakeParagraph(clean.substr(start, nl == std::u32string::npos ? std::u32string::npos : nl - start));
        std::fill(b.fmt.begin(), b.fmt.end(), f);
        frag.blocks.push_back(std::move(b));
        if (nl == std::u32string::npos) break;
        start = nl + 1;
    }
    PasteFragment(frag);
}

// ---------------------------------------------------------------------------------------------
// undo
// ---------------------------------------------------------------------------------------------

void Editor::Undo() {
    if (undo_.empty()) return;
    redo_.push_back(Snapshot{doc_, caret_, anchor_, has_anchor_});
    Snapshot s = std::move(undo_.back());
    undo_.pop_back();
    doc_ = std::move(s.doc);
    caret_ = s.caret;
    anchor_ = s.anchor;
    has_anchor_ = s.has_anchor;
    last_kind_ = EditKind::Other;
    ++rev_;
    Normalize();
    ResetPending();
}

void Editor::Redo() {
    if (redo_.empty()) return;
    undo_.push_back(Snapshot{doc_, caret_, anchor_, has_anchor_});
    Snapshot s = std::move(redo_.back());
    redo_.pop_back();
    doc_ = std::move(s.doc);
    caret_ = s.caret;
    anchor_ = s.anchor;
    has_anchor_ = s.has_anchor;
    last_kind_ = EditKind::Other;
    ++rev_;
    Normalize();
    ResetPending();
}

// ---------------------------------------------------------------------------------------------
// tables
// ---------------------------------------------------------------------------------------------

void Editor::TableClamp() {
    if (!InTable()) return;
    const Block& b = block(caret_.block);
    tr_ = std::clamp(tr_, 0, std::max(0, b.Rows() - 1));
    tc_ = std::clamp(tc_, 0, std::max(0, b.Cols() - 1));
    const int len = static_cast<int>(b.cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)].size());
    to_ = std::clamp(to_, 0, len);
    if (ta_ > len) ta_ = len;
}

std::string Editor::TableSelectedText() const {
    if (!TableHasSel()) return "";
    const std::u32string& cell = block(caret_.block).cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)];
    return ToUtf8(cell, static_cast<size_t>(TableSelBegin()), static_cast<size_t>(TableSelEnd()));
}

void Editor::TableSelectCell(int bi, int row, int col, int off, bool extend) {
    bi = std::clamp(bi, 0, block_count() - 1);
    if (!block(bi).IsTable()) return;
    const bool same = caret_.block == bi && tr_ == row && tc_ == col;
    caret_ = Pos{bi, 0};
    has_anchor_ = false;
    const Block& b = block(bi);
    tr_ = std::clamp(row, 0, b.Rows() - 1);
    tc_ = std::clamp(col, 0, b.Cols() - 1);
    const int len = static_cast<int>(b.cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)].size());
    const int target = off < 0 ? len : std::min(off, len);
    if (extend && same) { if (ta_ < 0) ta_ = to_; }
    else ta_ = -1;
    to_ = target;
    ResetPending();
    last_kind_ = EditKind::Other;
}

void Editor::TableType(const std::u32string& raw) {
    if (!InTable()) return;
    TableClamp();
    std::u32string text;
    for (char32_t c : raw) { if (c == U'\n' || c == U'\r') text.push_back(U' '); else if (c >= 0x20 && c != 0x7F) text.push_back(c); }
    if (text.empty() && !TableHasSel()) return;
    BeginEdit(TableHasSel() || text.empty() ? EditKind::Other : EditKind::Typing);
    std::u32string& cell = B(caret_.block).cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)];
    if (TableHasSel()) {
        const int a = TableSelBegin(), e = TableSelEnd();
        cell.erase(static_cast<size_t>(a), static_cast<size_t>(e - a));
        to_ = a;
        ta_ = -1;
    }
    cell.insert(static_cast<size_t>(to_), text);
    to_ += static_cast<int>(text.size());
}

void Editor::TableErase(bool forward, bool by_word) {
    TableClamp();
    if (TableHasSel()) { TableType(U""); return; }
    std::u32string& cell = B(caret_.block).cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)];
    int from = to_, to = to_;
    if (!forward) {
        if (to_ == 0) return;
        from = to_ - 1;
        if (by_word) { from = to_; while (from > 0 && ClassOf(cell[static_cast<size_t>(from - 1)]) == 0) --from; if (from > 0) { const int cls = ClassOf(cell[static_cast<size_t>(from - 1)]); while (from > 0 && ClassOf(cell[static_cast<size_t>(from - 1)]) == cls) --from; } }
    } else {
        if (to_ >= static_cast<int>(cell.size())) return;
        to = to_ + 1;
        if (by_word) { to = to_; const int n = static_cast<int>(cell.size()); if (to < n) { const int cls = ClassOf(cell[static_cast<size_t>(to)]); if (cls != 0) while (to < n && ClassOf(cell[static_cast<size_t>(to)]) == cls) ++to; } while (to < n && ClassOf(cell[static_cast<size_t>(to)]) == 0) ++to; }
    }
    BeginEdit(EditKind::Delete);
    B(caret_.block).cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)].erase(static_cast<size_t>(from), static_cast<size_t>(to - from));
    to_ = from;
}

void Editor::TableMoveH(int dir, bool extend, bool by_word) {
    if (!InTable()) return;
    TableClamp();
    const Block& b = block(caret_.block);
    const std::u32string& cell = b.cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)];
    const int len = static_cast<int>(cell.size());
    if (!extend && TableHasSel()) { to_ = dir < 0 ? TableSelBegin() : TableSelEnd(); ta_ = -1; last_kind_ = EditKind::Other; return; }
    int target = to_;
    if (dir < 0) {
        if (to_ > 0) {
            target = to_ - 1;
            if (by_word) { target = to_; while (target > 0 && ClassOf(cell[static_cast<size_t>(target - 1)]) == 0) --target; if (target > 0) { const int cls = ClassOf(cell[static_cast<size_t>(target - 1)]); while (target > 0 && ClassOf(cell[static_cast<size_t>(target - 1)]) == cls) --target; } }
        } else if (!extend) {
            if (tc_ > 0) TableSelectCell(caret_.block, tr_, tc_ - 1, -1);
            else if (tr_ > 0) TableSelectCell(caret_.block, tr_ - 1, b.Cols() - 1, -1);
            else if (caret_.block > 0) { const int pb = caret_.block - 1; caret_ = Pos{pb, block(pb).IsAtomic() ? 0 : block(pb).Size()}; if (block(pb).IsTable()) TableSelectCell(pb, block(pb).Rows() - 1, block(pb).Cols() - 1, -1); ta_ = -1; ResetPending(); }
            return;
        }
    } else {
        if (to_ < len) {
            target = to_ + 1;
            if (by_word) { target = to_; if (target < len) { const int cls = ClassOf(cell[static_cast<size_t>(target)]); if (cls != 0) while (target < len && ClassOf(cell[static_cast<size_t>(target)]) == cls) ++target; } while (target < len && ClassOf(cell[static_cast<size_t>(target)]) == 0) ++target; }
        } else if (!extend) {
            if (tc_ + 1 < b.Cols()) TableSelectCell(caret_.block, tr_, tc_ + 1, 0);
            else if (tr_ + 1 < b.Rows()) TableSelectCell(caret_.block, tr_ + 1, 0, 0);
            else if (caret_.block + 1 < block_count()) { caret_ = Pos{caret_.block + 1, 0}; ta_ = -1; ResetPending(); if (block(caret_.block).IsTable()) TableSelectCell(caret_.block, 0, 0, 0); }
            return;
        }
    }
    if (extend && ta_ < 0) ta_ = to_;
    if (!extend) ta_ = -1;
    to_ = target;
    last_kind_ = EditKind::Other;
}

bool Editor::TableMoveV(int dir) {
    if (!InTable()) return false;
    TableClamp();
    const Block& b = block(caret_.block);
    const int nr = tr_ + dir;
    if (nr < 0 || nr >= b.Rows()) return false;
    TableSelectCell(caret_.block, nr, tc_, std::min(to_, static_cast<int>(b.cells[static_cast<size_t>(nr)][static_cast<size_t>(tc_)].size())));
    return true;
}

void Editor::TableHomeEnd(bool end, bool extend) {
    if (!InTable()) return;
    TableClamp();
    const int len = static_cast<int>(block(caret_.block).cells[static_cast<size_t>(tr_)][static_cast<size_t>(tc_)].size());
    if (extend && ta_ < 0) ta_ = to_;
    if (!extend) ta_ = -1;
    to_ = end ? len : 0;
}

void Editor::TableTab(bool back) {
    if (!InTable()) return;
    TableClamp();
    const Block& b = block(caret_.block);
    if (back) {
        if (tc_ > 0) TableSelectCell(caret_.block, tr_, tc_ - 1, -1);
        else if (tr_ > 0) TableSelectCell(caret_.block, tr_ - 1, b.Cols() - 1, -1);
        return;
    }
    if (tc_ + 1 < b.Cols()) TableSelectCell(caret_.block, tr_, tc_ + 1, -1);
    else if (tr_ + 1 < b.Rows()) TableSelectCell(caret_.block, tr_ + 1, 0, -1);
    else { TableAddRow(true); tc_ = 0; return; }
    if (to_ > 0) ta_ = 0;   // like a spreadsheet: Tab selects the cell's text, so typing replaces it
}

void Editor::TableEnter() {
    if (!InTable()) return;
    TableClamp();
    if (tr_ + 1 < block(caret_.block).Rows()) TableSelectCell(caret_.block, tr_ + 1, tc_, -1);
    else TableAddRow(true);
}

void Editor::InsertTable(int rows, int cols) {
    BeginEdit(EditKind::Other);
    if (HasSelection()) DeleteRange(SelBegin(), SelEnd());
    PlaceAtomic(*this, doc_, caret_, MakeTable(rows, cols), [this](int i, int off) { SplitBlock(i, off); });
    has_anchor_ = false;
    Normalize();
    ResetPending();
    const int idx = caret_.block - 1;
    if (idx >= 0 && block(idx).IsTable()) TableSelectCell(idx, 0, 0, 0);
}

void Editor::TableAddRow(bool below) {
    if (!InTable()) return;
    TableClamp();
    BeginEdit(EditKind::Other);
    Block& b = B(caret_.block);
    const int at = tr_ + (below ? 1 : 0);
    b.cells.insert(b.cells.begin() + at, std::vector<std::u32string>(b.align.size()));
    tr_ = at;
    to_ = 0;
    ta_ = -1;
}

void Editor::TableAddCol(bool right) {
    if (!InTable()) return;
    TableClamp();
    if (block(caret_.block).Cols() >= 30) return;
    BeginEdit(EditKind::Other);
    Block& b = B(caret_.block);
    const int at = tc_ + (right ? 1 : 0);
    b.align.insert(b.align.begin() + at, 0);
    for (auto& row : b.cells) row.insert(row.begin() + at, std::u32string());
    tc_ = at;
    to_ = 0;
    ta_ = -1;
}

void Editor::TableDeleteRow() {
    if (!InTable()) return;
    TableClamp();
    if (block(caret_.block).Rows() <= 1) return;   // a table keeps its header row
    BeginEdit(EditKind::Other);
    Block& b = B(caret_.block);
    b.cells.erase(b.cells.begin() + tr_);
    tr_ = std::min(tr_, b.Rows() - 1);
    to_ = 0;
    ta_ = -1;
}

void Editor::TableDeleteCol() {
    if (!InTable()) return;
    TableClamp();
    if (block(caret_.block).Cols() <= 1) return;
    BeginEdit(EditKind::Other);
    Block& b = B(caret_.block);
    b.align.erase(b.align.begin() + tc_);
    for (auto& row : b.cells) row.erase(row.begin() + tc_);
    tc_ = std::min(tc_, b.Cols() - 1);
    to_ = 0;
    ta_ = -1;
}

void Editor::TableSetAlign(int align) {
    if (!InTable()) return;
    TableClamp();
    BeginEdit(EditKind::Other);
    B(caret_.block).align[static_cast<size_t>(tc_)] = static_cast<uint8_t>(std::clamp(align, 0, 3));
}

void Editor::DeleteBlock(int i) {
    if (i < 0 || i >= block_count()) return;
    BeginEdit(EditKind::Other);
    doc_.blocks.erase(doc_.blocks.begin() + i);
    if (doc_.blocks.empty()) doc_.blocks.push_back(MakeParagraph());
    const int at = std::min(i, block_count() - 1);
    caret_ = Pos{at, block(at).IsAtomic() ? 0 : 0};
    has_anchor_ = false;
    Normalize();
    ResetPending();
}

}  // namespace nt::notes
