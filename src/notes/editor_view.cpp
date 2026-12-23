// editor_view.cpp - see editor_view.h.

#include "notes/editor_view.h"

#include <algorithm>
#include <cmath>

#include "ui/geom.h"
#include "ui/text_layout.h"
#include "ui/typography.h"

namespace nt::notes {

namespace {

constexpr float kRowH = 36.0f;
constexpr float kCellPad = 12.0f;
constexpr float kCellSize = 15.0f;
constexpr float kTableTail = 8.0f;   // room under a table for the "add row" button
constexpr float kSideGap = 28.0f;
constexpr float kTopPad = 22.0f;
constexpr float kBottomPad = 220.0f;
constexpr float kBaseline = 0.80f;  // matches UiRenderer's baseline ratio

bool IsCjk(char32_t c) { return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xFF00 && c <= 0xFFEF); }

Face FaceOf(const Block& b, const Fmt& f) {
    if (b.IsPlainText() || (f.flags & kCode)) return Face::Mono;
    if (b.type == BlockType::Heading || (f.flags & kBold)) return Face::Bold;
    return Face::Regular;
}

float InsetOf(const Block& b) {
    switch (b.type) {
        case BlockType::Quote: return 18.0f;
        case BlockType::Bullet:
        case BlockType::Todo: return 26.0f + static_cast<float>(b.indent) * 26.0f;
        case BlockType::Numbered: return 32.0f + static_cast<float>(b.indent) * 26.0f;
        case BlockType::Code:
        case BlockType::Raw: return 14.0f;
        default: return 0.0f;
    }
}
float RightPad(const Block& b) { return b.IsPlainText() ? 14.0f : 0.0f; }
float VPad(const Block& b) { return b.IsPlainText() ? 10.0f : 0.0f; }
float LineMul(const Block& b) {
    if (b.type == BlockType::Heading) return 1.3f;
    if (b.IsPlainText()) return 1.45f;
    return 1.55f;
}

float GapBefore(const Block* prev, const Block& cur) {
    if (!prev) return 0.0f;
    if (prev->IsList() && cur.IsList()) return 3.0f;
    if (prev->type == BlockType::Quote && cur.type == BlockType::Quote) return 0.0f;
    float after = prev->IsList() ? 10.0f : (prev->IsPlainText() || prev->IsAtomic()) ? 10.0f : prev->type == BlockType::Heading ? 6.0f : 8.0f;
    float before = 0.0f;
    if (cur.type == BlockType::Heading) before = cur.level <= 1 ? 22.0f : cur.level == 2 ? 18.0f : cur.level == 3 ? 14.0f : 10.0f;
    else if (cur.IsPlainText() || cur.IsAtomic()) before = 6.0f;
    else if (cur.IsList()) before = 4.0f;
    return std::max(after, before);
}

uint64_t Mix(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }

uint64_t HashBlock(const Block& b, float col_w, float scale) {
    uint64_t h = 1469598103934665603ull;
    h = Mix(h, static_cast<uint64_t>(b.type));
    h = Mix(h, static_cast<uint64_t>(b.level) * 31 + static_cast<uint64_t>(b.indent));
    h = Mix(h, static_cast<uint64_t>(col_w * 4.0f));
    h = Mix(h, static_cast<uint64_t>(scale * 100.0f));
    for (size_t r = 0; r < b.cells.size(); ++r)
        for (size_t c = 0; c < b.cells[r].size(); ++c) {
            h = Mix(h, r * 131 + c);
            for (char32_t ch : b.cells[r][c]) h = Mix(h, ch);
        }
    for (uint8_t a : b.align) h = Mix(h, a);
    for (size_t i = 0; i < b.text.size(); ++i) {
        h = Mix(h, b.text[i]);
        h = Mix(h, static_cast<uint64_t>(b.fmt[i].flags) | (static_cast<uint64_t>(b.fmt[i].size) << 16));
    }
    return h;
}

UiColor Alpha(UiColor c, float a) { return {c.r, c.g, c.b, a}; }

// ---- table cells: a light inline renderer (bold, italic, code, strike, highlight) for cells that are not being edited ----
struct CellRun {
    std::string text;
    bool bold = false, italic = false, code = false, strike = false, hl = false;
};

std::vector<CellRun> ParseCell(const std::u32string& s) {
    std::vector<CellRun> runs;
    CellRun cur;
    bool bold = false, italic = false, code = false, strike = false, hl = false;
    auto flush = [&] { if (!cur.text.empty()) { runs.push_back(cur); cur.text.clear(); } };
    auto style = [&] { cur.bold = bold; cur.italic = italic; cur.code = code; cur.strike = strike; cur.hl = hl; };
    style();
    for (size_t i = 0; i < s.size(); ++i) {
        const char32_t c = s[i], n = i + 1 < s.size() ? s[i + 1] : 0;
        if (c == U'\\' && n) { AppendUtf8(n, cur.text); ++i; continue; }
        if (c == U'`') { flush(); code = !code; style(); continue; }
        if (!code) {
            if (c == U'*' && n == U'*') { flush(); bold = !bold; style(); ++i; continue; }
            if (c == U'~' && n == U'~') { flush(); strike = !strike; style(); ++i; continue; }
            if (c == U'=' && n == U'=') { flush(); hl = !hl; style(); ++i; continue; }
            if (c == U'*') { flush(); italic = !italic; style(); continue; }
            if (c == U'<' && s.compare(i, 4, U"<br>") == 0) { AppendUtf8(U' ', cur.text); i += 3; continue; }
        }
        AppendUtf8(c, cur.text);
    }
    flush();
    return runs;
}

float CellRunsWidth(UiRenderer& ui, const std::vector<CellRun>& runs, float size, bool header) {
    float w = 0;
    for (const CellRun& r : runs) w += ui.MeasureText(r.text, size, r.code ? Face::Mono : (r.bold || header) ? Face::Bold : Face::Regular);
    return w;
}

void DrawCellRuns(UiRenderer& ui, const theme::Palette& pal, float x, float y, float w, float h, const std::vector<CellRun>& runs, float size, bool header, int align, UiColor color) {
    const float tw = CellRunsWidth(ui, runs, size, header);
    const float room = w - 2 * kCellPad;
    float cx = x + kCellPad;
    if (tw < room) { if (align == 2) cx += (room - tw) * 0.5f; else if (align == 3) cx += room - tw; }
    ui.PushScissor(x + 2, y, w - 4, h);
    const float ty = y + (h - size) * 0.5f;
    for (const CellRun& r : runs) {
        const Face face = r.code ? Face::Mono : (r.bold || header) ? Face::Bold : Face::Regular;
        const float rw = ui.MeasureText(r.text, size, face);
        if (r.hl) ui.DrawRect(cx, ty - 1, rw, size * 1.25f, Alpha(pal.warning, 0.38f));
        if (r.code) ui.DrawRoundedRect(cx - 2, ty - 1, rw + 4, size * 1.3f, 4.0f, pal.surface_alt);
        ui.DrawText(cx, ty, r.text, color, size, face, r.italic);
        if (r.strike) ui.DrawRect(cx, ty + size * 0.55f, rw, 1.0f, color);
        cx += rw;
    }
    ui.PopScissor();
}

float PrefixWidth(UiRenderer& ui, const std::u32string& s, int count, float size, Face face) {
    float w = 0;
    for (int i = 0; i < count && i < static_cast<int>(s.size()); ++i) w += ui.GlyphAdvance(s[static_cast<size_t>(i)], size, face);
    return w;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// layout
// ---------------------------------------------------------------------------------------------

void EditorView::LayoutBlock(UiRenderer& ui, BlockLayout& L, const Block& b, float col_w) {
    L.inset = InsetOf(b);
    L.top = VPad(b);
    L.text_w = std::max(60.0f, col_w - L.inset - RightPad(b));
    L.lines.clear();
    L.adv.clear();
    L.img_missing = false;

    if (b.type == BlockType::Rule) { L.h = 20.0f; return; }
    if (b.type == BlockType::Table) {
        const int cols = b.Cols(), rows = b.Rows();
        L.row_h = kRowH;
        L.col_w.assign(static_cast<size_t>(cols), 0.0f);
        for (int c = 0; c < cols; ++c) {
            float natural = 0;
            for (int r = 0; r < rows; ++r) {
                const std::vector<CellRun> runs = ParseCell(b.cells[static_cast<size_t>(r)][static_cast<size_t>(c)]);
                natural = std::max(natural, CellRunsWidth(ui, runs, kCellSize, r == 0));
            }
            L.col_w[static_cast<size_t>(c)] = std::max(96.0f, natural + 2 * kCellPad + 8.0f);
        }
        float total = 0;
        for (float w : L.col_w) total += w;
        const float target = col_w;
        if (total > 0) {
            const float k = target / total;   // stretch short tables to the column, squeeze wide ones (never below 60px)
            for (float& w : L.col_w) w = std::max(60.0f, w * k);
        }
        L.col_x.assign(static_cast<size_t>(cols) + 1, 0.0f);
        for (int c = 0; c < cols; ++c) L.col_x[static_cast<size_t>(c) + 1] = L.col_x[static_cast<size_t>(c)] + L.col_w[static_cast<size_t>(c)];
        L.h = rows * kRowH + kTableTail;
        return;
    }
    if (b.type == BlockType::Image) {
        ImageInfo info = images ? images(b.src) : ImageInfo{};
        const float avail = std::max(60.0f, col_w);
        if (info.id >= 0 && info.w > 0) {
            float w = b.width > 0 ? static_cast<float>(b.width) : static_cast<float>(info.w);
            if (resizing_image_ && resize_block_ >= 0 && &b == &ed.block(resize_block_)) w = static_cast<float>(resize_width_);
            w = std::clamp(w, 24.0f, avail);
            L.img_w = w;
            L.img_h = w * static_cast<float>(info.h) / static_cast<float>(info.w);
        } else {
            L.img_missing = true;
            L.img_w = std::min(avail, 360.0f);
            L.img_h = 56.0f;
        }
        L.h = L.img_h + 6.0f;
        return;
    }

    const int n = b.Size();
    L.adv.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const Fmt& f = b.fmt[static_cast<size_t>(i)];
        const char32_t c = b.text[static_cast<size_t>(i)];
        L.adv[static_cast<size_t>(i)] = c == U'\n' ? 0.0f : ui.GlyphAdvance(c, static_cast<float>(EffectiveSize(b, f)), FaceOf(b, f));
    }
    const float mul = LineMul(b);
    const int def = DefaultSize(b);
    float y = 0;
    auto push = [&](int s, int e) {
        int maxsize = 0;
        for (int i = s; i < e; ++i) if (b.text[static_cast<size_t>(i)] != U'\n') maxsize = std::max(maxsize, EffectiveSize(b, b.fmt[static_cast<size_t>(i)]));
        if (maxsize == 0) maxsize = def;
        Line ln;
        ln.start = s;
        ln.end = e;
        ln.y = y;
        ln.h = std::round(static_cast<float>(maxsize) * mul);
        ln.base = (ln.h - static_cast<float>(maxsize)) * 0.5f + static_cast<float>(maxsize) * kBaseline;
        y += ln.h;
        L.lines.push_back(ln);
    };
    int ls = 0, last_break = -1;
    float x = 0;
    for (int i = 0; i < n; ++i) {
        const char32_t c = b.text[static_cast<size_t>(i)];
        if (c == U'\n') { push(ls, i + 1); ls = i + 1; x = 0; last_break = -1; continue; }
        const float a = L.adv[static_cast<size_t>(i)];
        if (x + a > L.text_w && i > ls && c != U' ') {
            int brk = last_break > ls ? last_break : i;
            push(ls, brk);
            ls = brk;
            x = 0;
            for (int k = ls; k < i; ++k) x += L.adv[static_cast<size_t>(k)];
            last_break = -1;
        }
        x += a;
        if (c == U' ' || c == U'-' || IsCjk(c)) last_break = i + 1;
    }
    push(ls, n);
    L.h = L.top + y + VPad(b);
}

void EditorView::LayoutAll(UiRenderer& ui, float col_w) {
    const int n = ed.block_count();
    layout_.resize(static_cast<size_t>(n));
    float y = kTopPad;
    for (int i = 0; i < n; ++i) {
        const Block& b = ed.block(i);
        BlockLayout& L = layout_[static_cast<size_t>(i)];
        const uint64_t h = Mix(HashBlock(b, col_w, ui.scale()), layout_epoch);
        if (b.type == BlockType::Image || L.hash != h || (L.lines.empty() && !b.IsAtomic())) {
            LayoutBlock(ui, L, b, col_w);
            L.hash = h;
        }
        y += GapBefore(i > 0 ? &ed.block(i - 1) : nullptr, b);
        L.y = y;
        y += L.h;
    }
    content_h_ = y + kBottomPad;
}

int EditorView::LineOf(const BlockLayout& L, int off) const {
    for (size_t i = 0; i < L.lines.size(); ++i)
        if (off < L.lines[i].end) return static_cast<int>(i);
    return std::max(0, static_cast<int>(L.lines.size()) - 1);
}

float EditorView::XOf(const BlockLayout& L, int line, int off) const {
    if (L.lines.empty()) return L.inset;
    const Line& ln = L.lines[static_cast<size_t>(line)];
    float x = L.inset;
    for (int i = ln.start; i < off && i < static_cast<int>(L.adv.size()); ++i) x += L.adv[static_cast<size_t>(i)];
    return x;
}

int EditorView::OffsetAtX(const BlockLayout& L, int line, float x) const {
    const Line& ln = L.lines[static_cast<size_t>(line)];
    x -= L.inset;
    int best = ln.start;
    float cum = 0, best_d = std::fabs(x);
    for (int i = ln.start; i < ln.end; ++i) {
        cum += L.adv[static_cast<size_t>(i)];
        const float d = std::fabs(x - cum);
        if (d < best_d) { best_d = d; best = i + 1; }
    }
    return best;
}

void EditorView::CaretXY(Pos p, float* x, float* y, float* h) const {
    const BlockLayout& L = layout_[static_cast<size_t>(p.block)];
    const Block& b = ed.block(p.block);
    if (b.IsAtomic() || L.lines.empty()) { *x = L.inset; *y = L.y; *h = L.h; return; }
    const int li = LineOf(L, p.off);
    const Line& ln = L.lines[static_cast<size_t>(li)];
    *x = XOf(L, li, p.off);
    int size = DefaultSize(b);
    if (p.off > 0) size = EffectiveSize(b, b.fmt[static_cast<size_t>(p.off - 1)]);
    else if (!b.text.empty()) size = EffectiveSize(b, b.fmt[0]);
    const Fmt pf = ed.TypingFormat();
    if (b.text.empty() || p.off == 0 || b.text[static_cast<size_t>(p.off - 1)] == U'\n') size = EffectiveSize(b, pf);
    const float ch = static_cast<float>(size) * 1.25f;
    *h = ch;
    *y = L.y + L.top + ln.y + ln.base - static_cast<float>(size) * kBaseline - (ch - static_cast<float>(size)) * 0.35f;
}

int EditorView::CellOffsetAt(const Block& b, int row, int col, float x_in_cell) const {
    const std::u32string& cell = b.cells[static_cast<size_t>(row)][static_cast<size_t>(col)];
    const Face face = row == 0 ? Face::Bold : Face::Regular;
    float cum = 0, best_d = std::fabs(x_in_cell - kCellPad);
    int best = 0;
    for (int i = 0; i < static_cast<int>(cell.size()); ++i) {
        cum += ui_ ? ui_->GlyphAdvance(cell[static_cast<size_t>(i)], kCellSize, face) : 8.0f;
        const float d = std::fabs(x_in_cell - kCellPad - cum);
        if (d < best_d) { best_d = d; best = i + 1; }
    }
    return best;
}

EditorView::Hit EditorView::HitTest(float px, float py) const {
    Hit hit;
    const int n = ed.block_count();
    int bi = 0;
    for (int i = 0; i < n; ++i) {
        if (layout_[static_cast<size_t>(i)].y <= py) bi = i;
    }
    const BlockLayout& L = layout_[static_cast<size_t>(bi)];
    const Block& b = ed.block(bi);
    hit.pos.block = bi;
    if (b.IsTable()) {
        hit.pos.off = 0;
        const float rows_h = b.Rows() * L.row_h;
        const bool active = ed.InTable() && ed.caret().block == bi;
        if (active) {
            if (std::hypot(px - col_w_ * 0.5f, py - (L.y + rows_h + 2.0f)) <= 11.0f) { hit.on_add_row = true; return hit; }
            if (std::hypot(px - (col_w_ + 18.0f), py - (L.y + L.row_h * 0.5f)) <= 12.0f) { hit.on_add_col = true; return hit; }
        }
        if (px >= 0 && px <= L.col_x.back() + 0.5f && py >= L.y && py < L.y + rows_h) {
            hit.on_table = true;
            hit.row = std::clamp(static_cast<int>((py - L.y) / L.row_h), 0, b.Rows() - 1);
            hit.col = 0;
            for (int c = 0; c < b.Cols(); ++c) if (px >= L.col_x[static_cast<size_t>(c)]) hit.col = c;
            hit.cell_off = CellOffsetAt(b, hit.row, hit.col, px - L.col_x[static_cast<size_t>(hit.col)]);
        }
        return hit;
    }
    if (b.IsAtomic()) {
        hit.pos.off = 0;
        if (b.type == BlockType::Image) {
            hit.on_image = px >= 0 && px <= L.img_w && py <= L.y + L.img_h + 6.0f;
            hit.on_handle = hit.on_image && px >= L.img_w - 18.0f && py >= L.y + L.img_h - 18.0f;
        }
        return hit;
    }
    if (py > L.y + L.h && bi == n - 1) { hit.pos.off = b.Size(); return hit; }
    int li = 0;
    const float ry = py - L.y - L.top;
    for (size_t i = 0; i < L.lines.size(); ++i) if (L.lines[i].y <= ry) li = static_cast<int>(i);
    int off = OffsetAtX(L, li, px);
    const Line& ln = L.lines[static_cast<size_t>(li)];
    if (li + 1 < static_cast<int>(L.lines.size()) && off >= ln.end && ln.end > ln.start) {
        const char32_t last = b.text[static_cast<size_t>(ln.end - 1)];
        if (last == U'\n' || last == U' ') off = ln.end - 1;
    }
    hit.pos.off = off;
    if (b.type == BlockType::Todo && px >= L.inset - 26.0f && px <= L.inset - 4.0f && li == 0) hit.checkbox = true;
    return hit;
}

bool EditorView::WikiAt(const Block& b, int idx, std::string* name) const {
    if (idx < 0 || idx >= b.Size()) return false;
    int s = idx;
    while (s > 0 && !(b.text[static_cast<size_t>(s)] == U'[' && b.text[static_cast<size_t>(s - 1)] == U'[') && b.text[static_cast<size_t>(s)] != U'\n') --s;
    if (s <= 0 || b.text[static_cast<size_t>(s)] != U'[') return false;
    const int open = s + 1;
    int e = open;
    while (e + 1 < b.Size() && !(b.text[static_cast<size_t>(e)] == U']' && b.text[static_cast<size_t>(e + 1)] == U']') && b.text[static_cast<size_t>(e)] != U'\n') ++e;
    if (e + 1 >= b.Size() || b.text[static_cast<size_t>(e)] != U']') return false;
    if (idx > e + 1) return false;
    std::string inner = ToUtf8(b.text, static_cast<size_t>(open), static_cast<size_t>(e));
    const size_t bar = inner.find('|');
    if (bar != std::string::npos) inner = inner.substr(0, bar);
    const size_t hash = inner.find('#');
    if (hash != std::string::npos) inner = inner.substr(0, hash);
    if (inner.empty()) return false;
    *name = inner;
    return true;
}

// ---------------------------------------------------------------------------------------------
// keyboard navigation that needs the layout
// ---------------------------------------------------------------------------------------------

void EditorView::MoveVertical(int dir, bool extend) {
    if (layout_.empty()) return;
    if (ed.InTable()) {
        if (ed.TableMoveV(dir)) { reveal_ = true; return; }
        // leaving the table: continue into the neighbouring block
        const int nb = ed.caret().block + dir;
        if (nb < 0 || nb >= ed.block_count()) return;
        if (ed.block(nb).IsTable()) { ed.TableSelectCell(nb, dir > 0 ? 0 : ed.block(nb).Rows() - 1, ed.TableCol()); reveal_ = true; return; }
        const BlockLayout& N = layout_[static_cast<size_t>(nb)];
        Pos target{nb, 0};
        if (!ed.block(nb).IsAtomic() && !N.lines.empty()) target.off = OffsetAtX(N, dir > 0 ? 0 : static_cast<int>(N.lines.size()) - 1, goal_valid_ ? goal_x_ : N.inset);
        ed.SetCaret(target, false);
        reveal_ = true;
        return;
    }
    Pos c = ed.caret();
    if (c.block >= static_cast<int>(layout_.size())) return;
    float x, y, h;
    CaretXY(c, &x, &y, &h);
    if (!goal_valid_ || !(goal_caret_ == c)) goal_x_ = x;
    const BlockLayout& L = layout_[static_cast<size_t>(c.block)];
    const Block& b = ed.block(c.block);
    Pos target = c;
    const int li = b.IsAtomic() ? 0 : LineOf(L, c.off);
    const int nl = static_cast<int>(L.lines.size());
    if (!b.IsAtomic() && li + dir >= 0 && li + dir < nl) {
        target.off = OffsetAtX(L, li + dir, goal_x_);
    } else {
        const int nb = c.block + dir;
        if (nb < 0) target = Pos{0, 0};
        else if (nb >= ed.block_count()) target = Pos{ed.block_count() - 1, ed.block(ed.block_count() - 1).Size()};
        else {
            const BlockLayout& N = layout_[static_cast<size_t>(nb)];
            target.block = nb;
            if (ed.block(nb).IsTable()) {
                ed.TableSelectCell(nb, dir > 0 ? 0 : ed.block(nb).Rows() - 1, 0, 0);
                goal_valid_ = false;
                reveal_ = true;
                return;
            }
            if (ed.block(nb).IsAtomic()) target.off = 0;
            else target.off = OffsetAtX(N, dir > 0 ? 0 : std::max(0, static_cast<int>(N.lines.size()) - 1), goal_x_);
        }
    }
    ed.SetCaret(target, extend);
    goal_valid_ = true;
    goal_caret_ = ed.caret();
    reveal_ = true;
}

void EditorView::MoveLine(bool end, bool extend) {
    if (ed.InTable()) { ed.TableHomeEnd(end, extend); return; }
    Pos c = ed.caret();
    if (c.block >= static_cast<int>(layout_.size()) || ed.block(c.block).IsAtomic()) return;
    const BlockLayout& L = layout_[static_cast<size_t>(c.block)];
    const Line& ln = L.lines[static_cast<size_t>(LineOf(L, c.off))];
    int off = ln.start;
    if (end) {
        off = ln.end;
        const bool last = &ln == &L.lines.back();
        if (!last && off > ln.start) {
            const char32_t ch = ed.block(c.block).text[static_cast<size_t>(off - 1)];
            if (ch == U'\n' || ch == U' ') --off;
        } else if (last == false) {
            // forced break: stay on this line
        }
        if (!last && ed.block(c.block).text[static_cast<size_t>(ln.end - 1)] == U'\n') off = ln.end - 1;
    }
    ed.SetCaret(Pos{c.block, off}, extend);
    goal_valid_ = false;
    reveal_ = true;
}

void EditorView::MovePage(int dir, bool extend) {
    const int lines = std::max(1, static_cast<int>(view_h_ / 26.0f) - 2);
    for (int i = 0; i < lines; ++i) MoveVertical(dir, extend);
}

// ---------------------------------------------------------------------------------------------
// drawing + mouse
// ---------------------------------------------------------------------------------------------

void EditorView::JumpToBlock(int index) {
    if (index < 0 || index >= ed.block_count() || index >= static_cast<int>(layout_.size())) return;
    scroll_.target = std::max(0.0f, layout_[static_cast<size_t>(index)].y - 24.0f);
    ed.SetCaret(Pos{index, 0}, false);
    goal_valid_ = false;
}

void EditorView::Draw(UiRenderer& ui, const theme::Palette& pal, float x, float y, float w, float h, const UiInput& in,
                      double wheel, float dt, bool focused, bool interactive) {
    ui_ = &ui;
    open_link.clear();
    open_wikilink.clear();
    right_click = false;
    ed.Tick(dt);
    view_h_ = h;
    col_w_ = std::min(w - kSideGap * 2.0f, column_max);
    col_x_ = x + (w - col_w_) * 0.5f;
    col_y_ = y;
    LayoutAll(ui, col_w_);

    const bool inside = widgets::PointInRect(in.mouse_x, in.mouse_y, x, y, w, h);
    const float max_scroll = std::max(0.0f, content_h_ - h);

    // ---- outline rail: the headings of this note ----
    toc_.clear();
    for (int bi = 0; bi < ed.block_count(); ++bi) {
        const Block& hb = ed.block(bi);
        if (hb.type != BlockType::Heading) continue;
        std::string title = ToUtf8(hb.text);
        for (char& c : title) if (c == '\n') c = ' ';
        if (title.empty()) continue;
        toc_.push_back({bi, std::clamp(hb.level, 1, 4), title});
    }
    const bool toc_on = toc_.size() >= 2 && w > 560.0f;
    const float kRowTocH = 28.0f;
    const float rail_w = 26.0f;
    const float rail_h = std::min(h - 80.0f, static_cast<float>(toc_.size()) * 11.0f + 20.0f);
    const float rail_x = x + w - rail_w - 14.0f, rail_y = y + (h - rail_h) * 0.5f;
    const float pw = std::min(300.0f, w * 0.5f);
    const float ph = std::min(h - 40.0f, static_cast<float>(toc_.size()) * kRowTocH + 52.0f);
    const float px = x + w - pw - 24.0f, py = y + (h - ph) * 0.5f;
    const bool over_rail = toc_on && interactive && widgets::PointInRect(in.mouse_x, in.mouse_y, rail_x - 6.0f, rail_y, rail_w + 12.0f, rail_h);
    const bool over_panel = toc_on && interactive && toc_k_ > 0.3f && widgets::PointInRect(in.mouse_x, in.mouse_y, px - 8.0f, py, pw + 24.0f, ph);
    const bool over_toc = over_rail || over_panel;
    toc_k_ += ((toc_on && over_toc ? 1.0f : 0.0f) - toc_k_) * (1.0f - std::exp(-16.0f * dt));
    if (toc_k_ < 0.002f) toc_k_ = 0.0f;
    if (over_panel && wheel != 0.0) {
        const float max_s = std::max(0.0f, static_cast<float>(toc_.size()) * kRowTocH + 16.0f - (ph - 36.0f));
        toc_scroll_ = std::clamp(toc_scroll_ - static_cast<float>(wheel) * 40.0f, 0.0f, max_s);
    }

    // ---- wheel ----
    if (inside && interactive && wheel != 0.0 && !over_panel) scroll_.target -= static_cast<float>(wheel) * 70.0f;

    // ---- mouse ----
    const float doc_my = in.mouse_y - col_y_ + scroll_.value;
    const float doc_mx = in.mouse_x - col_x_;
    if (interactive && in.pressed && inside && !over_toc) {
        Hit hit = HitTest(doc_mx, doc_my);
        const Block& hb = ed.block(hit.pos.block);
        bool handled = false;
        if (in.ctrl && !hb.IsAtomic()) {
            std::string name;
            for (int idx : {hit.pos.off, hit.pos.off - 1}) {
                if (WikiAt(hb, idx, &name)) { open_wikilink = name; handled = true; break; }
                if (idx >= 0 && idx < hb.Size() && hb.fmt[static_cast<size_t>(idx)].link) {
                    open_link = hb.links[static_cast<size_t>(hb.fmt[static_cast<size_t>(idx)].link) - 1];
                    handled = true;
                    break;
                }
            }
        }
        if (!handled) {
            if (hit.checkbox) {
                ed.ToggleChecked(hit.pos.block);
            } else if (hit.on_add_row) {
                const int tb = hit.pos.block;
                ed.TableSelectCell(tb, ed.block(tb).Rows() - 1, ed.TableCol(), 0);
                ed.TableAddRow(true);
            } else if (hit.on_add_col) {
                const int tb = hit.pos.block;
                ed.TableSelectCell(tb, ed.TableRow(), ed.block(tb).Cols() - 1, 0);
                ed.TableAddCol(true);
            } else if (hit.on_table) {
                ed.TableSelectCell(hit.pos.block, hit.row, hit.col, hit.cell_off, in.shift && ed.InTable() && ed.caret().block == hit.pos.block && ed.TableRow() == hit.row && ed.TableCol() == hit.col);
                if (in.click_count >= 2) ed.SelectAll();
                tbl_drag_ = in.click_count < 2;
            } else if (hit.on_handle && ed.caret().block == hit.pos.block) {
                resizing_image_ = true;
                resize_block_ = hit.pos.block;
                resize_left_ = col_x_;
                resize_width_ = static_cast<int>(layout_[static_cast<size_t>(hit.pos.block)].img_w);
            } else if (in.click_count >= 3) {
                ed.SelectBlock(hit.pos.block);
                dragging_ = false;
            } else if (in.click_count == 2) {
                ed.SelectWordAt(hit.pos);
                dragging_ = false;
            } else {
                ed.SetCaret(hit.pos, in.shift);
                dragging_ = true;
            }
            goal_valid_ = false;
        }
    }
    if (tbl_drag_) {
        if (in.mouse_down && ed.InTable()) {
            const Hit hit = HitTest(doc_mx, doc_my);
            if (hit.on_table && hit.pos.block == ed.caret().block && hit.row == ed.TableRow() && hit.col == ed.TableCol())
                ed.TableSelectCell(hit.pos.block, hit.row, hit.col, hit.cell_off, true);
        } else {
            tbl_drag_ = false;
        }
    }
    if (resizing_image_) {
        if (in.mouse_down) {
            resize_width_ = std::clamp(static_cast<int>(in.mouse_x - resize_left_), 40, static_cast<int>(col_w_));
            LayoutAll(ui, col_w_);
        } else {
            resizing_image_ = false;
            ed.SetImageWidth(resize_block_, resize_width_);
            resize_block_ = -1;
        }
    } else if (dragging_) {
        if (in.mouse_down) {
            Hit hit = HitTest(doc_mx, doc_my);
            if (hit.pos != ed.caret()) ed.SetCaret(hit.pos, true);
            if (in.mouse_y < y + 24.0f) scroll_.target -= 700.0f * dt;
            else if (in.mouse_y > y + h - 24.0f) scroll_.target += 700.0f * dt;
        } else {
            dragging_ = false;
        }
    }
    // The click that ended an empty drag is just a caret placement.
    if (ed.HasSelection() == false) dragging_ = dragging_ && in.mouse_down;

    // ---- right click: remember where, so the app can pop up its radial menu ----
    if (interactive && inside && !over_toc && in.right_clicked) {
        right_click = true;
        right_x = in.mouse_x;
        right_y = in.mouse_y;
        const Hit hit = HitTest(doc_mx, doc_my);
        if (!ed.HasSelection() && !ed.InTable()) { if (!hit.on_table) ed.SetCaret(hit.pos, false); }
        if (hit.on_table && !(ed.InTable() && ed.caret().block == hit.pos.block)) ed.TableSelectCell(hit.pos.block, hit.row, hit.col, hit.cell_off);
    }

    // ---- which cursor to show ----
    if (over_toc) {
        RequestCursor(CursorKind::Hand);
    } else if (interactive && inside) {
        const Hit hit = HitTest(doc_mx, doc_my);
        if (resizing_image_) RequestCursor(CursorKind::ResizeNWSE);
        else if (hit.on_handle && ed.caret().block == hit.pos.block) RequestCursor(CursorKind::ResizeNWSE);
        else if (hit.checkbox || hit.on_add_row || hit.on_add_col) RequestCursor(CursorKind::Hand);
        else if (hit.on_image) RequestCursor(CursorKind::Arrow);
        else {
            bool link = false;
            if (in.ctrl && !ed.block(hit.pos.block).IsAtomic()) {
                const Block& hb = ed.block(hit.pos.block);
                std::string name;
                for (int idx : {hit.pos.off, hit.pos.off - 1})
                    if (WikiAt(hb, idx, &name) || (idx >= 0 && idx < hb.Size() && hb.fmt[static_cast<size_t>(idx)].link)) link = true;
            }
            RequestCursor(link ? CursorKind::Hand : CursorKind::IBeam);
        }
    }

    // ---- keep the caret in view ----
    if (reveal_) {
        reveal_ = false;
        float cx, cy, ch;
        CaretXY(ed.caret(), &cx, &cy, &ch);
        const float margin = 40.0f;
        if (cy - margin < scroll_.target) scroll_.target = cy - margin;
        else if (cy + ch + margin > scroll_.target + h) scroll_.target = cy + ch + margin - h;
    }
    scroll_.target = std::clamp(scroll_.target, 0.0f, max_scroll);
    scroll_.value = std::clamp(scroll_.value, 0.0f, max_scroll);
    scroll_.Update(dt);
    const float off_y = col_y_ - scroll_.value;

    // ---- caret blink: restart whenever the caret moves or the text changes ----
    if (!(last_caret_ == ed.caret()) || last_rev_ != ed.revision()) { blink_ = 0.0f; last_caret_ = ed.caret(); last_rev_ = ed.revision(); }
    blink_ += dt;

    ui.PushScissor(x, y, w, h);
    const std::vector<int> numbers = NumberingFor(ed.doc());
    const Pos sb = ed.SelBegin(), se = ed.SelEnd();
    const bool has_sel = ed.HasSelection();
    const UiColor sel_color = Alpha(pal.accent, 0.32f);

    {   // check marks animate only when a box is toggled, not when blocks shift position
        const int count = ed.block_count();
        const bool count_changed = count != last_block_count_;
        std::vector<char> now(static_cast<size_t>(count), 0);
        for (int bi = 0; bi < count; ++bi) {
            now[static_cast<size_t>(bi)] = ed.block(bi).type == BlockType::Todo && ed.block(bi).checked ? 1 : 0;
            if (count_changed || last_checked_.size() != now.size() || last_checked_[static_cast<size_t>(bi)] == now[static_cast<size_t>(bi)])
                anims_.Snap(bi * 8 + 1, now[static_cast<size_t>(bi)] ? 1.0f : 0.0f);
        }
        last_checked_ = std::move(now);
        last_block_count_ = count;
    }

    for (int bi = 0; bi < ed.block_count(); ++bi) {
        const Block& b = ed.block(bi);
        const BlockLayout& L = layout_[static_cast<size_t>(bi)];
        const float by = off_y + L.y;
        if (by > y + h || by + L.h < y) continue;
        const float bx = col_x_;

        // block backgrounds / decorations
        if (b.IsPlainText()) {
            ui.DrawRoundedRect(bx, by, col_w_, L.h, 8.0f, pal.surface_alt);
            ui.DrawRoundedRectOutline(bx, by, col_w_, L.h, 8.0f, 1.0f, pal.border_soft);
            if (b.type == BlockType::Code && !b.lang.empty())
                ui.DrawText(bx + col_w_ - 12.0f - ui.MeasureText(b.lang, type::kXs), by + 4.0f, b.lang, pal.text_faint, type::kXs);
        } else if (b.type == BlockType::Quote) {
            ui.DrawRoundedRect(bx + 2.0f, by, 3.0f, L.h, 1.5f, pal.accent);
        } else if (b.type == BlockType::Rule) {
            ui.DrawRect(bx, by + L.h * 0.5f, col_w_, 2.0f, pal.border);
        }

        if (b.IsTable()) { DrawTable(ui, pal, bi, bx, by, focused, in); continue; }

        if (b.type == BlockType::Image) {
            const bool selected = (!has_sel && ed.caret().block == bi) || (has_sel && sb.block <= bi && bi < se.block);
            ImageInfo info = images ? images(b.src) : ImageInfo{};
            if (info.id >= 0 && !L.img_missing) {
                ui.DrawImage(info.id, bx, by, L.img_w, L.img_h);
            } else {
                ui.DrawRoundedRect(bx, by, L.img_w, L.img_h, 8.0f, pal.surface_alt);
                ui.DrawRoundedRectOutline(bx, by, L.img_w, L.img_h, 8.0f, 1.0f, pal.border);
                ui.DrawText(bx + 14.0f, by + L.img_h * 0.5f - 8.0f, ui.MeasureText(b.src, type::kSm) > L.img_w - 28.0f ? text::Ellipsize(ui, b.src, L.img_w - 28.0f, type::kSm) : (info.failed ? "Can't show: " + b.src : "Missing: " + b.src), pal.text_muted, type::kSm);
            }
            if (selected) {
                ui.DrawRoundedRectOutline(bx - 2.0f, by - 2.0f, L.img_w + 4.0f, L.img_h + 4.0f, 4.0f, 2.0f, pal.accent);
                if (!L.img_missing) ui.DrawRoundedRect(bx + L.img_w - 12.0f, by + L.img_h - 12.0f, 14.0f, 14.0f, 4.0f, pal.accent);
            }
            continue;
        }
        if (b.type == BlockType::Rule) {
            if ((!has_sel && ed.caret().block == bi) || (has_sel && sb.block <= bi && bi < se.block))
                ui.DrawRoundedRect(bx, by + 2.0f, col_w_, L.h - 4.0f, 4.0f, sel_color);
            continue;
        }

        // list markers
        if (!L.lines.empty()) {
            const Line& l0 = L.lines[0];
            const float my = by + L.top + l0.y + l0.h * 0.5f;
            if (b.type == BlockType::Bullet) {
                ui.DrawCircle(bx + L.inset - 14.0f, my, 3.0f, pal.text_muted);
            } else if (b.type == BlockType::Numbered) {
                const std::string num = std::to_string(numbers[static_cast<size_t>(bi)]) + ".";
                ui.DrawText(bx + L.inset - 8.0f - ui.MeasureText(num, 15.0f), my - 7.5f, num, pal.text_muted, 15.0f);
            } else if (b.type == BlockType::Todo) {
                const float bs = 17.0f, tx = bx + L.inset - 25.0f, ty = my - bs * 0.5f;
                nexus::CheckMark(ui, pal, tx, ty, bs, anims_.Go(bi * 8 + 1, b.checked ? 1.0f : 0.0f, dt, 11.0f));
            }
        }

        // text lines
        UiColor base = b.type == BlockType::Quote ? pal.text_muted : pal.text_primary;
        const float chk = b.type == BlockType::Todo ? anims_.Peek(bi * 8 + 1, b.checked ? 1.0f : 0.0f) : 0.0f;
        if (b.type == BlockType::Todo) base = LerpColor(pal.text_primary, pal.text_faint, chk);
        for (size_t li = 0; li < L.lines.size(); ++li) {
            const Line& ln = L.lines[li];
            const float ly = by + L.top + ln.y;
            if (ly > y + h || ly + ln.h < y) continue;
            const float lx = bx + L.inset;

            if (has_sel && sb.block <= bi && bi <= se.block) {
                const int from = bi == sb.block ? sb.off : 0;
                const int to = bi == se.block ? se.off : b.Size() + 1;
                const int s = std::max(from, ln.start), e = std::min(to, ln.end);
                if (s < e || (to > ln.end && from <= ln.end && (bi < se.block || e > s))) {
                    float x0 = lx, x1 = lx;
                    for (int i = ln.start; i < s; ++i) x0 += L.adv[static_cast<size_t>(i)];
                    x1 = x0;
                    for (int i = s; i < std::min(e, b.Size()); ++i) x1 += L.adv[static_cast<size_t>(i)];
                    if (to > b.Size() && e >= ln.end && li + 1 == L.lines.size()) x1 += 6.0f;
                    ui.DrawRect(x0, ly, std::max(2.0f, x1 - x0), ln.h, sel_color);
                }
            }

            for (size_t mi = 0; mi < find_matches.size(); ++mi) {
                const auto& m = find_matches[mi];
                if (m.first.block > bi) break;
                if (m.first.block != bi) continue;
                const int s = std::max(m.first.off, ln.start), e = std::min(m.second.off, ln.end);
                if (s >= e) continue;
                float x0 = lx;
                for (int i = ln.start; i < s; ++i) x0 += L.adv[static_cast<size_t>(i)];
                float x1 = x0;
                for (int i = s; i < e; ++i) x1 += L.adv[static_cast<size_t>(i)];
                ui.DrawRect(x0, ly, x1 - x0, ln.h, Alpha(pal.warning, static_cast<int>(mi) == find_current ? 0.55f : 0.30f));
            }

            // runs of identical formatting
            float cx = lx;
            int i = ln.start;
            while (i < ln.end) {
                const Fmt f = b.fmt[static_cast<size_t>(i)];
                const Face face = FaceOf(b, f);
                std::string wiki;
                const bool is_wiki = !b.IsPlainText() && WikiAt(b, i, &wiki);
                int j = i;
                float rw = 0;
                std::string text;
                while (j < ln.end) {
                    const Fmt g = b.fmt[static_cast<size_t>(j)];
                    if (g != f || FaceOf(b, g) != face) break;
                    if (!b.IsPlainText() && WikiAt(b, j, &wiki) != is_wiki) break;
                    if (b.text[static_cast<size_t>(j)] != U'\n') AppendUtf8(b.text[static_cast<size_t>(j)], text);
                    rw += L.adv[static_cast<size_t>(j)];
                    ++j;
                }
                const float size = static_cast<float>(EffectiveSize(b, f));
                const float ty = ly + ln.base - size * kBaseline;
                if (f.flags & kHighlight) ui.DrawRect(cx, ly + (ln.h - size * 1.2f) * 0.5f, rw, size * 1.2f, Alpha(pal.warning, 0.38f));
                if ((f.flags & kCode) && !b.IsPlainText()) ui.DrawRoundedRect(cx - 1.0f, ly + (ln.h - size * 1.3f) * 0.5f, rw + 2.0f, size * 1.3f, 4.0f, pal.surface_alt);
                UiColor col = base;
                const bool link = f.link != 0 || is_wiki;
                if (link) col = pal.accent_text;
                ui.DrawText(cx, ty, text, col, size, face, (f.flags & kItalic) != 0);
                if ((f.flags & kUnderline) || link) ui.DrawRect(cx, ty + size * 0.80f + 2.0f, rw, 1.0f, col);
                if (f.flags & kStrike) ui.DrawRect(cx, ty + size * 0.52f, rw, 1.0f, col);
                else if (b.type == BlockType::Todo && chk > 0.02f) ui.DrawRect(cx, ty + size * 0.52f, rw * chk, 1.0f, col);
                cx += rw;
                i = j;
            }
        }
    }

    // ---- caret ----
    if (focused && !resizing_image_) {
        const Pos c = ed.caret();
        if (c.block < static_cast<int>(layout_.size()) && !ed.block(c.block).IsAtomic()) {
            float cx, cy, ch;
            CaretXY(c, &cx, &cy, &ch);
            if (std::fmod(blink_, 1.1f) < 0.65f) ui.DrawRect(col_x_ + cx, off_y + cy, 1.6f, ch, pal.accent_text);
        }
    }
    ui.PopScissor();

    // scrollbar
    if (content_h_ > h + 0.5f) {
        const float thumb = std::max(30.0f, h * h / content_h_);
        const float t = max_scroll > 0 ? scroll_.value / max_scroll : 0.0f;
        UiColor c = pal.text_faint;
        c.a = 0.4f;
        ui.DrawRoundedRect(x + w - 8.0f, y + t * (h - thumb), 4.0f, thumb, 2.0f, c);
    }

    // ---- outline rail + panel (drawn last, above the text) ----
    if (toc_on) {
        int current = 0;
        for (size_t i = 0; i < toc_.size(); ++i)
            if (layout_[static_cast<size_t>(toc_[i].block)].y <= scroll_.value + 60.0f) current = static_cast<int>(i);
        const float fade = 1.0f - toc_k_;
        // thin marks: longer for higher-level headings, the current one in the accent colour
        const float step = rail_h / static_cast<float>(toc_.size());
        for (size_t i = 0; i < toc_.size(); ++i) {
            const float len = toc_[i].level == 1 ? 18.0f : toc_[i].level == 2 ? 13.0f : 9.0f;
            const bool cur = static_cast<int>(i) == current;
            const UiColor c = cur ? pal.accent : Alpha(pal.text_faint, 0.55f);
            ui.DrawRoundedRect(rail_x + rail_w - len - 2.0f, rail_y + step * (static_cast<float>(i) + 0.5f) - 1.0f, len, 2.0f, 1.0f, Alpha(c, c.a * fade));
        }
        if (toc_k_ > 0.01f) {
            const float k = toc_k_;
            auto Fk = [k](UiColor c) { c.a *= k; return c; };
            const float slide = (1.0f - k) * 24.0f;
            const float ax = px + slide;
            ui.DrawShadow(ax, py, pw, ph, 14.0f, 28.0f, 0.0f, 10.0f, Fk(pal.shadow));
            ui.DrawRoundedRect(ax, py, pw, ph, 14.0f, Fk(pal.surface));
            ui.DrawRoundedRectOutline(ax, py, pw, ph, 14.0f, 1.0f, Fk(pal.border));
            ui.DrawText(ax + 16.0f, py + 14.0f, "OUTLINE", Fk(pal.text_faint), type::kXs, Face::Bold);
            ui.PushScissor(ax, py + 36.0f, pw, ph - 42.0f);
            for (size_t i = 0; i < toc_.size(); ++i) {
                const float ry = py + 38.0f + static_cast<float>(i) * kRowTocH - toc_scroll_;
                if (ry + kRowTocH < py + 36.0f || ry > py + ph) continue;
                const bool hov = k > 0.6f && widgets::PointInRect(in.mouse_x, in.mouse_y, ax + 6.0f, ry, pw - 12.0f, kRowTocH) && in.mouse_y >= py + 36.0f && in.mouse_y <= py + ph - 6.0f;
                const bool cur = static_cast<int>(i) == current;
                if (cur) ui.DrawRoundedRect(ax + 6.0f, ry, pw - 12.0f, kRowTocH, 7.0f, Fk(pal.accent_soft));
                else if (hov) ui.DrawRoundedRect(ax + 6.0f, ry, pw - 12.0f, kRowTocH, 7.0f, Fk(pal.surface_hover));
                const float indent = static_cast<float>(toc_[i].level - 1) * 14.0f;
                const bool top = toc_[i].level == 1;
                ui.DrawText(ax + 16.0f + indent, ry + (kRowTocH - type::kSm) * 0.5f,
                            text::Ellipsize(ui, toc_[i].title, pw - 36.0f - indent, type::kSm, top ? Face::Bold : Face::Regular),
                            Fk(cur ? pal.accent_text : (top ? pal.text_primary : pal.text_muted)), type::kSm, top ? Face::Bold : Face::Regular);
                if (hov && in.clicked) JumpToBlock(toc_[i].block);
            }
            ui.PopScissor();
        }
    }
}

// ---------------------------------------------------------------------------------------------
// tables
// ---------------------------------------------------------------------------------------------

void EditorView::DrawTable(UiRenderer& ui, const theme::Palette& pal, int bi, float bx, float by, bool focused, const UiInput& in) {
    const Block& b = ed.block(bi);
    const BlockLayout& L = layout_[static_cast<size_t>(bi)];
    const int rows = b.Rows(), cols = b.Cols();
    const float tw = L.col_x.back(), th = rows * L.row_h;
    const bool active = ed.InTable() && ed.caret().block == bi;
    const float R = 10.0f;

    ui.DrawRoundedRect(bx, by, tw, th, R, pal.surface);
    // header band
    ui.PushScissor(bx, by, tw, L.row_h);
    ui.DrawRoundedRect(bx, by, tw, L.row_h + R, R, pal.surface_alt);
    ui.PopScissor();
    // zebra + grid
    for (int r = 1; r < rows; ++r) {
        const float ry = by + r * L.row_h;
        if (r % 2 == 0) ui.DrawRect(bx + 1, ry, tw - 2, L.row_h, Alpha(pal.surface_alt, 0.35f));
        ui.DrawRect(bx, ry, tw, 1.0f, pal.border_soft);
    }
    ui.DrawRect(bx, by + L.row_h - 1.0f, tw, 2.0f, pal.border);
    for (int c = 1; c < cols; ++c) ui.DrawRect(bx + L.col_x[static_cast<size_t>(c)], by, 1.0f, th, pal.border_soft);

    const bool find_sel = active;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const float cx = bx + L.col_x[static_cast<size_t>(c)], cy = by + r * L.row_h, cw = L.col_w[static_cast<size_t>(c)];
            const std::u32string& cell = b.cells[static_cast<size_t>(r)][static_cast<size_t>(c)];
            const int align = b.align[static_cast<size_t>(c)];
            const bool is_active = find_sel && ed.TableRow() == r && ed.TableCol() == c;
            const bool hovered = !is_active && widgets::PointInRect(in.mouse_x, in.mouse_y, cx, cy, cw, L.row_h);
            if (hovered) ui.DrawRect(cx + 1, cy + 1, cw - 1, L.row_h - 1, Alpha(pal.accent, 0.06f));
            if (!is_active) {
                DrawCellRuns(ui, pal, cx, cy, cw, L.row_h, ParseCell(cell), kCellSize, r == 0, align, r == 0 ? pal.text_primary : pal.text_primary);
                continue;
            }
            // the cell being edited: raw text, selection and caret
            ui.DrawRect(cx + 1, cy + 1, cw - 1, L.row_h - 1, Alpha(pal.accent, 0.10f));
            const Face face = r == 0 ? Face::Bold : Face::Regular;
            const float room = cw - 2 * kCellPad;
            const float caret_w = PrefixWidth(ui, cell, ed.TableOff(), kCellSize, face);
            const float full_w = PrefixWidth(ui, cell, static_cast<int>(cell.size()), kCellSize, face);
            float shift = 0;
            if (caret_w > room) shift = caret_w - room + 2.0f;
            float ox = cx + kCellPad;
            if (full_w < room) { if (align == 2) ox += (room - full_w) * 0.5f; else if (align == 3) ox += room - full_w; }
            ui.PushScissor(cx + 2, cy + 1, cw - 3, L.row_h - 2);
            if (ed.TableHasSel()) {
                const float s0 = PrefixWidth(ui, cell, ed.TableSelBegin(), kCellSize, face), s1 = PrefixWidth(ui, cell, ed.TableSelEnd(), kCellSize, face);
                ui.DrawRect(ox + s0 - shift, cy + 7.0f, std::max(2.0f, s1 - s0), L.row_h - 14.0f, Alpha(pal.accent, 0.35f));
            }
            ui.DrawText(ox - shift, cy + (L.row_h - kCellSize) * 0.5f, ToUtf8(cell), pal.text_primary, kCellSize, face);
            if (focused && std::fmod(blink_, 1.1f) < 0.65f) ui.DrawRect(ox + caret_w - shift, cy + 8.0f, 1.6f, L.row_h - 16.0f, pal.accent_text);
            ui.PopScissor();
        }
    }
    ui.DrawRoundedRectOutline(bx, by, tw, th, R, 1.0f, active ? Alpha(pal.accent, 0.55f) : pal.border);
    if (active) {
        const float cx = bx + L.col_x[static_cast<size_t>(ed.TableCol())], cy = by + ed.TableRow() * L.row_h, cw = L.col_w[static_cast<size_t>(ed.TableCol())];
        ui.DrawRoundedRectOutline(cx + 1, cy + 1, cw - 1, L.row_h - 1, 4.0f, 2.0f, pal.accent);

        // "add row" under the table and "add column" to its right
        auto plus = [&](float px, float py, float r) {
            const bool hov = std::hypot(in.mouse_x - px, in.mouse_y - py) <= r + 2;
            ui.DrawShadow(px - r, py - r, r * 2, r * 2, r, 6, 0, 2, Alpha(pal.shadow, 0.5f));
            ui.DrawCircle(px, py, r, hov ? pal.accent_hover : pal.accent);
            icons::DrawIcon(ui, icons::Icon::Plus, px, py, r * 1.1f, pal.on_accent);
        };
        plus(bx + tw * 0.5f, by + th + 2.0f, 9.0f);
        plus(bx + tw + 18.0f, by + L.row_h * 0.5f, 10.0f);
    }
}

}  // namespace nt::notes
