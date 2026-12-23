// panes_note.cpp - one note: formatting toolbar on top, the editor, a thin status line at the bottom.

#include <cmath>
#include <functional>

#include "notes/app.h"
#include "util/process.h"

namespace nt::notes {

namespace {
constexpr float kBarH = 48.0f;
constexpr float kStatusH = 26.0f;
constexpr float kBtn = 32.0f;

int CountWords(const Doc& d) {
    int words = 0;
    for (const Block& b : d.blocks) {
        if (b.IsAtomic()) continue;
        bool in_word = false;
        for (char32_t c : b.text) {
            const bool sp = c == U' ' || c == U'\n' || c == U'\t' || c == 0xA0;
            if (!sp && !in_word) ++words;
            in_word = !sp;
        }
    }
    return words;
}

const char* StyleName(const FormatState& s) {
    if (s.mixed_blocks) return "Mixed";
    switch (s.type) {
        case BlockType::Heading: {
            static const char* h[] = {"", "Heading 1", "Heading 2", "Heading 3", "Heading 4", "Heading 5", "Heading 6"};
            return h[std::clamp(s.level, 1, 6)];
        }
        case BlockType::Bullet: return "Bullet list";
        case BlockType::Numbered: return "Numbered list";
        case BlockType::Todo: return "To-do list";
        case BlockType::Quote: return "Quote";
        case BlockType::Code: return "Code block";
        default: return "Paragraph";
    }
}

struct BtnOpts {
    bool active = false;
    bool enabled = true;
    Face face = Face::Bold;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    float size = type::kSm;
};

// A flat toolbar button with a text glyph; returns true when clicked. Lifts on hover, sinks while pressed.
bool ToolBtn(const Frame& f, const ::nt::UiInput& in, int id, float x, float y, float w, float h, const std::string& label,
             const BtnOpts& o) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const bool over = Over(in, x, y, w, h);
    const bool hov = o.enabled && over;
    if (hov) RequestCursor(CursorKind::Hand);
    else if (over) RequestCursor(CursorKind::NotAllowed);
    const bool down = hov && in.mouse_down;
    const float t = f.hover->Track(id, hov, f.dt);
    const float ty0 = y + (down ? 0.5f : 0.0f);
    ::nt::UiColor fill = o.active ? pal.accent_soft : LerpColor(Alpha(pal.surface_hover, 0.0f), pal.surface_hover, t);
    if (down) fill = o.active ? Alpha(pal.accent, 0.28f) : pal.surface_alt;
    ui.DrawRoundedRect(x, ty0, w, h, 8.0f, fill);
    if (o.active) ui.DrawRoundedRectOutline(x, ty0, w, h, 8.0f, 1.0f, Alpha(pal.accent, 0.45f));
    ::nt::UiColor col = !o.enabled ? pal.text_faint : (o.active ? pal.accent_text : LerpColor(pal.text_muted, pal.text_primary, t));
    const float tw = ui.MeasureText(label, o.size, o.face);
    const float tx = x + (w - tw) * 0.5f, ty = ty0 + (h - o.size) * 0.5f;
    ui.DrawText(tx, ty, label, col, o.size, o.face, o.italic);
    if (o.underline) ui.DrawRect(tx, ty + o.size + 1.0f, tw, 1.4f, col);
    if (o.strike) ui.DrawRect(tx, ty + o.size * 0.55f, tw, 1.4f, col);
    return hov && in.clicked;
}

void Divider(const Frame& f, float x, float y) { f.ui->DrawRect(x, y + 12.0f, 1.0f, kBarH - 24.0f, f.pal->border_soft); }
}  // namespace

void AppCore::DrawToolbar(const Frame& f, NoteView& v, float x, float y, float w, bool interact) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const ::nt::UiInput in = Masked(f.in, interact);
    Editor& ed = v.view.ed;
    const FormatState st = ed.State();
    using icons::Icon;

    ui.DrawRect(x, y, w, kBarH, pal.sidebar);
    ui.DrawRect(x, y + kBarH - 1.0f, w, 1.0f, pal.border_soft);

    const float by = y + (kBarH - kBtn) * 0.5f;
    int id = 410000;
    NoteView* vp = &v;

    // One entry per control. `draw` paints it at x and says whether it was clicked; `act` is what a click does
    // (also used from the "more" menu when the window is too narrow for everything).
    struct Item {
        float w = kBtn;
        bool sep = false;
        std::string label;                       // menu text when it overflows
        std::function<bool(float)> draw;
        std::function<void(float)> act;
    };
    std::vector<Item> items;
    auto sep = [&] { Item it; it.sep = true; it.w = 9.0f; items.push_back(std::move(it)); };
    auto glyph = [&](const char* text_label, const std::string& menu, float bw, BtnOpts o, std::function<void(float)> act) {
        Item it; it.w = bw; it.label = menu; it.act = std::move(act);
        const int bid = id++;
        const std::string lbl = text_label;
        it.draw = [&, bid, lbl, bw, o](float bx) { return ToolBtn(f, in, bid, bx, by, bw, kBtn, lbl, o); };
        items.push_back(std::move(it));
    };
    auto icon = [&](Icon ic, const std::string& menu, bool active, bool enabled, std::function<void(float)> act) {
        Item it; it.w = kBtn; it.label = menu; it.act = std::move(act);
        const int bid = id++;
        it.draw = [&, bid, ic, active, enabled](float bx) { return widgets::DrawIconButton(ui, *f.hover, pal, bid, bx, by, kBtn, ic, in, f.dt, active, enabled); };
        items.push_back(std::move(it));
    };

    // paragraph style dropdown
    {
        Item it; it.w = 136.0f; it.label = "Paragraph style..."; const int bid = id++;
        const float menu_y = by + kBtn + 4.0f;
        it.act = [this, vp, menu_y](float bx) { OpenStyleMenu(*vp, bx, menu_y); };
        const std::string name = StyleName(st);
        it.draw = [&, bid, name](float bx) {
            const bool hov = Over(in, bx, by, 136.0f, kBtn);
            if (hov) RequestCursor(CursorKind::Hand);
            const float t = f.hover->Track(bid, hov, f.dt);
            ui.DrawRoundedRect(bx, by, 136.0f, kBtn, 8.0f, LerpColor(pal.surface, pal.surface_hover, t));
            ui.DrawRoundedRectOutline(bx, by, 136.0f, kBtn, 8.0f, 1.0f, LerpColor(pal.border_soft, pal.border, t));
            ui.DrawText(bx + 12.0f, by + (kBtn - type::kSm) * 0.5f, name, pal.text_primary, type::kSm, Face::Regular);
            icons::DrawIcon(ui, Icon::ChevronDown, bx + 136.0f - 16.0f, by + kBtn * 0.5f, 11.0f, pal.text_faint);
            return hov && in.clicked;
        };
        items.push_back(std::move(it));
    }
    sep();
    glyph("A-", "Smaller text", kBtn, {}, [&ed, vp](float) { ed.StepSize(-1); vp->view.Reveal(); });
    {
        BtnOpts o; o.face = Face::Regular;
        const float menu_y2 = by + kBtn + 4.0f;
        const std::string size_label = st.size > 0 ? std::to_string(st.size) : "-";
        glyph(size_label.c_str(), "Text size...", 44.0f, o, [this, vp, menu_y2](float bx) { OpenSizeMenu(*vp, bx, menu_y2); });
    }
    glyph("A+", "Larger text", kBtn, {}, [&ed, vp](float) { ed.StepSize(1); vp->view.Reveal(); });
    sep();
    auto flag = [&](const char* label, const char* menu, uint16_t fl, BtnOpts o) {
        o.active = (st.all & fl) == fl && fl != 0;
        glyph(label, menu, kBtn, o, [&ed, fl](float) { ed.ToggleFlag(fl); });
    };
    { BtnOpts o; flag("B", "Bold", kBold, o); }
    { BtnOpts o; o.italic = true; o.face = Face::Regular; flag("I", "Italic", kItalic, o); }
    { BtnOpts o; o.underline = true; flag("U", "Underline", kUnderline, o); }
    { BtnOpts o; o.strike = true; o.face = Face::Regular; flag("S", "Strikethrough", kStrike, o); }
    { BtnOpts o; flag("H", "Highlight", kHighlight, o); }
    { BtnOpts o; o.face = Face::Mono; flag("<>", "Inline code", kCode, o); }
    icon(Icon::Link, "Link...", st.in_link, true, [this, vp](float) { OpenLinkDialog(*vp); });
    sep();
    auto block = [&](Icon ic, const char* menu, BlockType t) {
        icon(ic, menu, !st.mixed_blocks && st.type == t, true, [&ed, t](float) { ed.SetBlockType(t); });
    };
    block(Icon::ListBullet, "Bullet list", BlockType::Bullet);
    { BtnOpts o; o.active = !st.mixed_blocks && st.type == BlockType::Numbered; glyph("1.", "Numbered list", kBtn, o, [&ed](float) { ed.SetBlockType(BlockType::Numbered); }); }
    block(Icon::Checklist, "Checklist", BlockType::Todo);
    block(Icon::Quote, "Quote", BlockType::Quote);
    block(Icon::CodeBlock, "Code block", BlockType::Code);
    sep();
    icon(Icon::Table, "Table", ed.InTable(), true, [&ed, vp](float) { ed.InsertTable(3, 3); vp->view.Reveal(); });
    icon(Icon::Image, "Image from clipboard", false, true, [this, vp](float) {
        if (!PasteImage(*vp)) Toast("Copy an image or take a screenshot first, then press Image (or Ctrl+V)");
    });
    icon(Icon::Divider, "Divider line", false, true, [&ed](float) { ed.InsertRule(); });
    sep();
    icon(Icon::Undo, "Undo", false, ed.CanUndo(), [&ed](float) { ed.Undo(); });
    icon(Icon::Redo, "Redo", false, ed.CanRedo(), [&ed](float) { ed.Redo(); });
    icon(Icon::Search, "Find in note", v.find_open, true, [this, vp](float) { OpenFind(*vp); });

    // ---- share: always visible at the right end ----
    const float share_w = w < 520.0f ? 34.0f : 96.0f;
    const float share_x = x + w - 10.0f - share_w;
    float avail = share_x - 12.0f - (x + 10.0f);

    // how many controls fit; the rest go behind a "more" button
    float total = 0;
    for (const Item& it : items) total += it.w + 2.0f;
    size_t fit = items.size();
    if (total > avail) {
        avail -= kBtn + 8.0f;
        float used = 0;
        fit = 0;
        for (size_t i = 0; i < items.size(); ++i) {
            if (used + items[i].w + 2.0f > avail) break;
            used += items[i].w + 2.0f;
            fit = i + 1;
        }
        while (fit > 0 && items[fit - 1].sep) --fit;
    }

    ui.PushScissor(x, y, w, kBarH);
    float cx = x + 10.0f;
    std::function<void(float)> pending;
    float pending_x = 0;
    for (size_t i = 0; i < fit; ++i) {
        Item& it = items[i];
        if (it.sep) {
            if (i > 0 && i + 1 < fit) Divider(f, cx + 3.0f, y);
            cx += it.w;
            continue;
        }
        if (it.draw(cx) && !pending) { pending = it.act; pending_x = cx; }
        cx += it.w + 2.0f;
    }
    if (fit < items.size()) {
        const float mx = cx + 4.0f;
        if (widgets::DrawIconButton(ui, *f.hover, pal, id++, mx, by, kBtn, Icon::More, in, f.dt)) {
            std::vector<MenuItem> rest;
            for (size_t i = fit; i < items.size(); ++i) {
                if (items[i].sep) { if (!rest.empty() && !rest.back().separator) rest.push_back({"", "", true, true, nullptr}); continue; }
                const auto act = items[i].act;
                rest.push_back({items[i].label, "", true, false, [act, mx] { act(mx); }});
            }
            while (!rest.empty() && rest.back().separator) rest.pop_back();
            ShowMenu(mx - 150.0f, by + kBtn + 6.0f, std::move(rest), 230.0f);
        }
    }
    {
        widgets::ButtonSpec sb = Btn(id++, share_x, by, share_w, kBtn, share_w > 40.0f ? "Share" : "", widgets::ButtonStyle::Secondary);
        sb.icon = Icon::Share;
        if (widgets::DrawButton(ui, *f.hover, pal, sb, in, f.dt)) ShareNote(v);
    }
    ui.PopScissor();
    if (pending) pending(pending_x);
}

// The strip that appears under the toolbar while the caret is inside a table.
void AppCore::DrawTableBar(const Frame& f, NoteView& v, float x, float y, float w, bool interact) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const ::nt::UiInput in = Masked(f.in, interact);
    Editor& ed = v.view.ed;
    using icons::Icon;
    const float bh = 42.0f;
    ui.DrawRect(x, y, w, bh, pal.surface);
    ui.DrawRect(x, y + bh - 1.0f, w, 1.0f, pal.border_soft);
    ui.PushScissor(x, y, w, bh);
    float cx = x + 12.0f;
    ui.DrawRoundedRect(cx, y + 11.0f, 20.0f, 20.0f, 6.0f, pal.accent_soft);
    icons::DrawIcon(ui, Icon::Table, cx + 10.0f, y + 21.0f, 13.0f, pal.accent_text);
    ui.DrawText(cx + 28.0f, y + (bh - type::kSm) * 0.5f, "Table", pal.text_primary, type::kSm, Face::Bold);
    cx += 86.0f;
    int id = 430000;
    auto btn = [&](const char* label, Icon ic, widgets::ButtonStyle style, bool active, bool enabled) {
        const float bw = label[0] ? ui.MeasureText(label, type::kXs, Face::Bold) + 40.0f : 32.0f;
        widgets::ButtonSpec b = Btn(id++, cx, y + 6.0f, bw, 30.0f, label, style);
        b.icon = ic; b.size = type::kXs; b.icon_size = 14.0f; b.active = active; b.enabled = enabled; b.radius = 8.0f;
        cx += bw + 4.0f;
        return widgets::DrawButton(ui, *f.hover, pal, b, in, f.dt);
    };
    const bool can_row = ed.InTable() && ed.block(ed.caret().block).Rows() > 1;
    const bool can_col = ed.InTable() && ed.block(ed.caret().block).Cols() > 1;
    if (btn("Row", Icon::Plus, widgets::ButtonStyle::Ghost, false, true)) ed.TableAddRow(true);
    if (btn("Column", Icon::Plus, widgets::ButtonStyle::Ghost, false, true)) ed.TableAddCol(true);
    if (btn("Row", Icon::Trash, widgets::ButtonStyle::Ghost, false, can_row)) ed.TableDeleteRow();
    if (btn("Column", Icon::Trash, widgets::ButtonStyle::Ghost, false, can_col)) ed.TableDeleteCol();
    cx += 8.0f;
    ui.DrawRect(cx, y + 11.0f, 1.0f, 20.0f, pal.border_soft);
    cx += 12.0f;
    const int align = ed.InTable() ? ed.block(ed.caret().block).align[static_cast<size_t>(std::clamp(ed.TableCol(), 0, ed.block(ed.caret().block).Cols() - 1))] : 0;
    if (btn("", Icon::AlignLeft, widgets::ButtonStyle::Ghost, align == 0 || align == 1, true)) ed.TableSetAlign(1);
    if (btn("", Icon::AlignCenter, widgets::ButtonStyle::Ghost, align == 2, true)) ed.TableSetAlign(2);
    if (btn("", Icon::AlignRight, widgets::ButtonStyle::Ghost, align == 3, true)) ed.TableSetAlign(3);
    cx += 8.0f;
    ui.DrawRect(cx, y + 11.0f, 1.0f, 20.0f, pal.border_soft);
    cx += 12.0f;
    if (btn("Delete table", Icon::Trash, widgets::ButtonStyle::Danger, false, true)) { ed.DeleteBlock(ed.caret().block); v.view.Reveal(); }
    ui.PopScissor();
}

void AppCore::DrawNotePane(const Frame& f, NoteView& v, DockNode* leaf, float x, float y, float w, float h, bool interact) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;

    // A click anywhere in the pane gives it the keyboard (a text field drawn below may then claim it).
    if (interact && f.in.pressed && Over(f.in, x, y, w, h)) { dock_.Focus(leaf); press_focus_ = nullptr; }
    const bool focused = dock_.focused() == leaf;

    ui.DrawRect(x, y, w, h, pal.bg);
    DrawToolbar(f, v, x, y, w, interact);

    // ---- find & replace bar ----
    float ey = y + kBarH;
    if (v.find_open) {
        const ::nt::UiInput in = Masked(f.in, interact);
        const float bh = 40.0f;
        ui.DrawRect(x, ey, w, bh, pal.sidebar);
        ui.DrawRect(x, ey + bh - 1.0f, w, 1.0f, pal.border_soft);
        ui.PushScissor(x, ey, w, bh);
        v.find_field.active = focus_ == &v.find_field;
        v.replace_field.active = focus_ == &v.replace_field;
        if (v.last_find != v.find_field.buffer) UpdateFind(v, true);
        else if (v.find_rev != v.view.ed.revision()) UpdateFind(v, false);
        float cx = x + 10.0f;
        DrawField(f, v.find_field, cx, ey + 6.0f, 190.0f, 28.0f, "Find", in);
        cx += 196.0f;
        const int total = static_cast<int>(v.view.find_matches.size());
        std::string count = v.find_field.buffer.empty() ? "" : (total == 0 ? "No results" : std::to_string(v.find_cur + 1) + " of " + std::to_string(total));
        ui.DrawText(cx, ey + (bh - type::kXs) * 0.5f, count, total == 0 && !v.find_field.buffer.empty() ? pal.danger : pal.text_faint, type::kXs);
        cx += 66.0f;
        if (widgets::DrawIconButton(ui, *f.hover, pal, 420001, cx, ey + 5.0f, 30.0f, icons::Icon::ChevronUp, in, f.dt)) FindStep(v, -1);
        cx += 32.0f;
        if (widgets::DrawIconButton(ui, *f.hover, pal, 420002, cx, ey + 5.0f, 30.0f, icons::Icon::ChevronDown, in, f.dt)) FindStep(v, 1);
        cx += 44.0f;
        DrawField(f, v.replace_field, cx, ey + 6.0f, 170.0f, 28.0f, "Replace with", in);
        cx += 178.0f;
        if (widgets::DrawButton(ui, *f.hover, pal, Btn(420003, cx, ey + 5.0f, 78.0f, 30.0f, "Replace", widgets::ButtonStyle::Secondary), in, f.dt)) ReplaceCurrent(v);
        cx += 84.0f;
        if (widgets::DrawButton(ui, *f.hover, pal, Btn(420004, cx, ey + 5.0f, 52.0f, 30.0f, "All", widgets::ButtonStyle::Secondary), in, f.dt)) ReplaceAll(v);
        if (widgets::DrawIconButton(ui, *f.hover, pal, 420005, x + w - 40.0f, ey + 5.0f, 30.0f, icons::Icon::Close, in, f.dt)) CloseFind(v);
        ui.PopScissor();
        ey += bh;
    }
    if (v.view.ed.InTable()) { DrawTableBar(f, v, x, ey, w, interact); ey += 42.0f; }
    const float eh = std::max(20.0f, h - (ey - y) - kStatusH);
    ui.PushScissor(x, ey, w, eh);
    v.view.Draw(ui, pal, x, ey, w, eh, Masked(f.in, interact), f.wheel, f.dt, focused && focus_ == nullptr, interact);
    ui.PopScissor();
    if (v.view.right_click && interact) OpenRadial(v, v.view.right_x, v.view.right_y);

    // [[ autocomplete popup next to the caret
    if (focused && focus_ == nullptr) UpdateAutocomplete(v); else v.ac_active = false;
    if (v.ac_active) {
        float cx, cy, ch;
        if (v.view.CaretScreen(&cx, &cy, &ch)) {
            const float rh = 28.0f, pw = 260.0f;
            const float ph = static_cast<float>(v.ac_items.size()) * rh + 8.0f;
            float px = std::clamp(cx, x + 8.0f, std::max(x + 8.0f, x + w - pw - 8.0f));
            float py = cy + ch + 4.0f;
            if (py + ph > y + h) py = cy - ph - 4.0f;
            ui.DrawShadow(px, py, pw, ph, 8.0f, 16.0f, 0.0f, 6.0f, pal.shadow);
            ui.DrawRoundedRect(px, py, pw, ph, 8.0f, pal.surface);
            ui.DrawRoundedRectOutline(px, py, pw, ph, 8.0f, 1.0f, pal.border);
            for (size_t i = 0; i < v.ac_items.size(); ++i) {
                const float ry = py + 4.0f + static_cast<float>(i) * rh;
                const bool hov = interact && Over(f.in, px + 4.0f, ry, pw - 8.0f, rh);
                if (hov && f.in.clicked) { v.ac_sel = static_cast<int>(i); AcceptAutocomplete(v); break; }
                if (static_cast<int>(i) == v.ac_sel) ui.DrawRoundedRect(px + 4.0f, ry, pw - 8.0f, rh, 6.0f, pal.accent_soft);
                ui.DrawText(px + 12.0f, ry + (rh - type::kSm) * 0.5f, text::Ellipsize(ui, v.ac_items[i], pw - 24.0f, type::kSm), pal.text_primary, type::kSm);
            }
        }
    }

    if (!v.view.open_wikilink.empty()) OpenWikilink(v.rel, v.view.open_wikilink);
    if (!v.view.open_link.empty()) {
        const std::string url = v.view.open_link;
        if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("mailto:", 0) == 0) {
            if (util::ExecutableExists("xdg-open")) util::Spawn({"xdg-open", url});
            else Toast("Cannot open links: xdg-open is not installed");
        } else {
            const std::string rel = vault_.FindNote(url);
            if (!rel.empty()) OpenNote(rel, leaf);
            else Toast("Link: " + url);
        }
    }

    // status line
    const float sy = y + h - kStatusH;
    ui.DrawRect(x, sy, w, kStatusH, pal.sidebar);
    ui.DrawRect(x, sy, w, 1.0f, pal.border_soft);
    const int words = CountWords(v.view.ed.doc());
    const std::string left = std::to_string(words) + (words == 1 ? " word" : " words");
    ui.DrawText(x + 14.0f, sy + (kStatusH - type::kXs) * 0.5f, left, pal.text_faint, type::kXs);
    const bool dirty = v.view.ed.Modified();
    const std::string right = v.save_failed ? "Not saved!" : (dirty ? "Editing..." : "Saved");
    const ::nt::UiColor rc = v.save_failed ? pal.danger : (dirty ? pal.warning : pal.text_faint);
    const float rw = ui.MeasureText(right, type::kXs);
    ui.DrawText(x + w - 14.0f - rw, sy + (kStatusH - type::kXs) * 0.5f, right, rc, type::kXs);
    float tail = rw + 14.0f;
    if (dirty && !v.save_failed) { nexus::Spinner(ui, x + w - 14.0f - rw - 11.0f, sy + kStatusH * 0.5f, 4.5f, static_cast<float>(now_), pal.warning, 7); tail += 18.0f; }
    else if (!dirty && !v.save_failed) { icons::DrawIcon(ui, icons::Icon::Check, x + w - 14.0f - rw - 10.0f, sy + kStatusH * 0.5f, 10.0f, pal.success); tail += 16.0f; }
    // checklist progress for this note
    {
        int todo = 0, done = 0;
        for (const Block& b : v.view.ed.doc().blocks) if (b.type == BlockType::Todo) { ++todo; if (b.checked) ++done; }
        if (todo > 0) {
            const float pw = 54.0f, px = x + w - tail - 18.0f - pw;
            const std::string txt = std::to_string(done) + "/" + std::to_string(todo);
            const float tw = ui.MeasureText(txt, type::kXs);
            ui.DrawText(px - tw - 8.0f, sy + (kStatusH - type::kXs) * 0.5f, txt, pal.text_muted, type::kXs);
            ui.DrawRoundedRect(px, sy + kStatusH * 0.5f - 3.0f, pw, 6.0f, 3.0f, pal.surface_alt);
            const float fill = anim_.Go(65000 + leaf->id, static_cast<float>(done) / static_cast<float>(todo), f.dt, 8.0f);
            if (fill > 0.01f) ui.DrawRoundedRect(px, sy + kStatusH * 0.5f - 3.0f, std::max(6.0f, pw * fill), 6.0f, 3.0f, pal.success);
            tail += pw + tw + 30.0f;
        }
    }
    if (v.backlinks > 0) {
        const std::string bl = std::to_string(v.backlinks) + (v.backlinks == 1 ? " backlink" : " backlinks");
        const float bw = ui.MeasureText(bl, type::kXs);
        const float bx = x + w - tail - 22.0f - bw;
        const bool hov = interact && Over(f.in, bx - 4.0f, sy, bw + 8.0f, kStatusH);
        ui.DrawText(bx, sy + (kStatusH - type::kXs) * 0.5f, bl, hov ? pal.accent_text : pal.text_muted, type::kXs);
        if (hov && f.in.clicked) { dock_.Focus(leaf); OpenList(ListMode::Backlinks); }
    }
}

}  // namespace nt::notes
