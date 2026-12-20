// panes_home.cpp - the landing page: quick actions, recent notes (with skeleton placeholders while the index
// fills in), open tasks, the activity heatmap and a tips accordion.

#include <algorithm>
#include <cmath>
#include <ctime>

#include "notes/app.h"

namespace nt::notes {

namespace {

std::string RelTime(long long when) {
    const long long now = static_cast<long long>(std::time(nullptr));
    const long long d = std::max(0LL, now - when);
    if (d < 60) return "just now";
    if (d < 3600) return std::to_string(d / 60) + " min ago";
    if (d < 86400) return std::to_string(d / 3600) + (d / 3600 == 1 ? " hour ago" : " hours ago");
    if (d < 86400 * 14) return std::to_string(d / 86400) + (d / 86400 == 1 ? " day ago" : " days ago");
    return std::to_string(d / (86400 * 7)) + " weeks ago";
}

const char* Greeting() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    if (tm.tm_hour < 5) return "Working late";
    if (tm.tm_hour < 12) return "Good morning";
    if (tm.tm_hour < 18) return "Good afternoon";
    return "Good evening";
}

}  // namespace

void AppCore::DrawHome(const Frame& f, float x, float y, float w, float h, bool interact) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const ::nt::UiInput in = Masked(f.in, interact);
    ui.DrawRect(x, y, w, h, pal.bg);

    scroller_.Begin(ui, home_scroll_, x, y, w, h, in, f.wheel);
    const float cw = std::min(w - 56.0f, 1000.0f);
    const float cx = x + (w - cw) * 0.5f;
    float cy = y + 34.0f - home_scroll_.offset.value;
    bool over_widget = false;   // right-click on empty space opens the radial menu

    // ---- hero ----
    ui.DrawText(cx, cy, Greeting(), pal.accent_text, type::kBody, Face::Bold);
    cy += 24.0f;
    ui.DrawText(cx, cy, "What will you write today?", pal.text_primary, type::kXl + 4.0f, Face::Bold);
    cy += 52.0f;

    // ---- continue banner ----
    if (!notes_.empty()) {
        const float bh = 70.0f;
        ui.DrawRoundedRect(cx, cy, cw, bh, 16.0f, pal.surface);
        ui.DrawRoundedRectOutline(cx, cy, cw, bh, 16.0f, 1.0f, pal.border_soft);
        ui.DrawRoundedRect(cx + 14.0f, cy + 15.0f, 40.0f, 40.0f, 12.0f, pal.accent_soft);
        icons::DrawIcon(ui, icons::Icon::Book, cx + 34.0f, cy + 35.0f, 20.0f, pal.accent_text);
        ui.DrawText(cx + 68.0f, cy + 14.0f, "Continue where you left off", pal.text_primary, type::kBody, Face::Bold);
        std::string names;
        int count = 0;
        for (const auto& [rel, n] : notes_) {
            if (count++ >= 3) { names += "  +" + std::to_string(notes_.size() - 3) + " more"; break; }
            names += (names.empty() ? "" : "  -  ") + Vault::DisplayName(rel);
        }
        ui.DrawText(cx + 68.0f, cy + 39.0f, text::Ellipsize(ui, names, cw - 260.0f, type::kSm), pal.text_muted, type::kSm);
        widgets::ButtonSpec rb = Btn(63001, cx + cw - 140.0f, cy + 17.0f, 120.0f, 36.0f, "Resume", widgets::ButtonStyle::Primary);
        rb.icon = icons::Icon::ChevronRight;
        if (widgets::DrawButton(ui, *f.hover, pal, rb, in, f.dt)) GoWorkspace();
        over_widget |= Over(in, cx, cy, cw, bh);
        cy += bh + 20.0f;
    }

    // ---- action cards ----
    struct Act { const char* title; const char* desc; icons::Icon icon; int kind; };
    const Act acts[4] = {
        {"New note", "Start with a blank page", icons::Icon::FilePlus, 0},
        {"All files", "Browse every note and folder", icons::Icon::Folder, 1},
        {"Daily note", "Today's page, ready to fill", icons::Icon::Clock, 2},
        {"Settings", "Theme, fonts and sorting", icons::Icon::Gear, 3},
    };
    const bool two_cols = cw < 680.0f;
    const float gap = 14.0f;
    const int per_row = two_cols ? 2 : 4;
    const float card_w = (cw - gap * static_cast<float>(per_row - 1)) / static_cast<float>(per_row), card_h = 116.0f;
    for (int i = 0; i < 4; ++i) {
        const float px = cx + static_cast<float>(i % per_row) * (card_w + gap);
        const float py = cy + static_cast<float>(i / per_row) * (card_h + gap);
        const bool primary = acts[i].kind == 0;
        const bool hov = Over(in, px, py, card_w, card_h);
        if (hov) RequestCursor(CursorKind::Hand);
        const float t = f.hover->Track(63010 + i, hov, f.dt);
        const float ly = py - 3.0f * t;
        ui.DrawShadow(px, ly + 2.0f, card_w, card_h, 16.0f, 12.0f + 14.0f * t, 0.0f, 6.0f, Alpha(pal.shadow, 0.25f + 0.35f * t));
        ui.DrawRoundedRect(px, ly, card_w, card_h, 16.0f, primary ? LerpColor(pal.accent, pal.accent_hover, t) : LerpColor(pal.surface, pal.surface_hover, t));
        if (!primary) ui.DrawRoundedRectOutline(px, ly, card_w, card_h, 16.0f, 1.0f, LerpColor(pal.border_soft, pal.border, t));
        ui.DrawRoundedRect(px + 16.0f, ly + 16.0f, 40.0f, 40.0f, 12.0f, primary ? Alpha(pal.on_accent, 0.2f) : pal.accent_soft);
        icons::DrawIcon(ui, acts[i].icon, px + 36.0f, ly + 36.0f, 20.0f, primary ? pal.on_accent : pal.accent_text);
        ui.DrawText(px + 16.0f, ly + 66.0f, acts[i].title, primary ? pal.on_accent : pal.text_primary, type::kBody, Face::Bold);
        ui.DrawText(px + 16.0f, ly + 88.0f, text::Ellipsize(ui, acts[i].desc, card_w - 28.0f, type::kXs), primary ? Alpha(pal.on_accent, 0.85f) : pal.text_muted, type::kXs);
        over_widget |= hov;
        if (hov && in.clicked) {
            switch (acts[i].kind) {
                case 0: NewNoteIn(""); break;
                case 1: GoWorkspace(); side_open_ = true; break;
                case 2: OpenDaily(); break;
                default: GoSettings(); break;
            }
        }
    }
    cy += (two_cols ? 2.0f * (card_h + gap) : card_h + gap) + 14.0f;

    // ---- two columns: recent notes | activity + tasks ----
    const bool wide = cw >= 780.0f;
    const float side_w = wide ? 336.0f : cw;
    const float main_w = wide ? cw - side_w - 22.0f : cw;
    const float col_top = cy;

    // recent
    {
        ui.DrawText(cx, cy, "Recent notes", pal.text_primary, type::kMd, Face::Bold);
        std::vector<const TreeNode*> recent;
        for (const TreeNode& t : vault_.tree()) if (!t.is_dir) recent.push_back(&t);
        std::sort(recent.begin(), recent.end(), [](const TreeNode* a, const TreeNode* b) { return a->mtime > b->mtime; });
        if (recent.size() > 6) recent.resize(6);
        float ry = cy + 34.0f;
        int ri = 0;
        for (const TreeNode* t : recent) {
            const float rh = 64.0f;
            const bool hov = Over(in, cx, ry, main_w, rh);
            if (hov) RequestCursor(CursorKind::Hand);
            const float tt = f.hover->Track(63100 + ri, hov, f.dt);
            ui.DrawRoundedRect(cx, ry, main_w, rh, 14.0f, LerpColor(pal.surface, pal.surface_hover, tt));
            ui.DrawRoundedRectOutline(cx, ry, main_w, rh, 14.0f, 1.0f, LerpColor(pal.border_soft, pal.border, tt));
            ui.DrawRoundedRect(cx + 12.0f, ry + 12.0f, 40.0f, 40.0f, 12.0f, pal.surface_alt);
            icons::DrawIcon(ui, icons::Icon::File, cx + 32.0f, ry + 32.0f, 18.0f, pal.text_muted);
            auto it = meta_.find(t->rel);
            const float tx = cx + 66.0f;
            ui.DrawText(tx, ry + 11.0f, text::Ellipsize(ui, t->name, main_w - 220.0f, type::kBody, Face::Bold), pal.text_primary, type::kBody, Face::Bold);
            if (it != meta_.end()) {
                const NoteMeta& m = it->second;
                ui.DrawText(tx, ry + 36.0f, text::Ellipsize(ui, m.preview.empty() ? "Empty note" : m.preview, main_w - 220.0f, type::kSm), pal.text_muted, type::kSm);
                const std::string when = RelTime(t->mtime);
                ui.DrawText(cx + main_w - 16.0f - ui.MeasureText(when, type::kXs), ry + 14.0f, when, pal.text_faint, type::kXs);
                const std::string words = std::to_string(m.words) + (m.words == 1 ? " word" : " words");
                ui.DrawText(cx + main_w - 16.0f - ui.MeasureText(words, type::kXs), ry + 36.0f, words, pal.text_faint, type::kXs);
            } else {   // the index has not reached this note yet
                nexus::SkeletonBar(ui, pal, tx, ry + 38.0f, std::min(main_w - 240.0f, 300.0f), 10.0f, 5.0f, static_cast<float>(now_), ri * 0.15f);
                nexus::SkeletonBar(ui, pal, cx + main_w - 96.0f, ry + 16.0f, 70.0f, 9.0f, 4.0f, static_cast<float>(now_), ri * 0.15f + 0.1f);
            }
            over_widget |= hov;
            if (hov && in.clicked) OpenNote(t->rel);
            ry += rh + 10.0f;
            ++ri;
        }
        if (recent.empty()) {
            ui.DrawText(cx, ry + 6.0f, "No notes yet - create your first one above.", pal.text_faint, type::kSm);
            ry += 30.0f;
        }
        if (!index_ready_) {   // small "working" hint while previews load
            nexus::Spinner(ui, cx + main_w - 8.0f, cy + 11.0f, 7.0f, static_cast<float>(now_), pal.accent);
        }
        cy = ry;
    }

    // activity + tasks
    {
        float sx = wide ? cx + main_w + 22.0f : cx;
        float sy = wide ? col_top : cy + 8.0f;
        if (settings_.show_heatmap) {
            const float ch = 188.0f;
            ui.DrawRoundedRect(sx, sy, side_w, ch, 16.0f, pal.surface);
            ui.DrawRoundedRectOutline(sx, sy, side_w, ch, 16.0f, 1.0f, pal.border_soft);
            ui.DrawText(sx + 18.0f, sy + 14.0f, "Activity", pal.text_primary, type::kBody, Face::Bold);
            std::string summary;
            std::vector<std::string> labels;
            const int weeks = std::max(8, std::min(26, static_cast<int>((side_w - 36.0f) / 12.0f)));
            std::vector<int> cells = ActivityCells(weeks, &summary, &labels);
            ui.DrawText(sx + side_w - 18.0f - ui.MeasureText(summary, type::kXs), sy + 18.0f, summary, pal.text_faint, type::kXs);
            const float hx = sx + 18.0f, hy = sy + 46.0f;
            // future days are drawn as empty, then masked: copy with -1 -> 0 for drawing
            std::vector<int> draw_cells = cells;
            for (int& c : draw_cells) if (c < 0) c = 0;
            const int hover_i = nexus::Heatmap(ui, pal, hx, hy, 9.0f, 3.0f, weeks, draw_cells, heat_reveal_.value, in);
            std::string tip = "Hover a day";
            if (hover_i >= 0 && hover_i < static_cast<int>(cells.size()) && cells[static_cast<size_t>(hover_i)] >= 0) {
                const int n = cells[static_cast<size_t>(hover_i)];
                tip = labels[static_cast<size_t>(hover_i)] + "  -  " + (n == 0 ? "no activity" : std::to_string(n) + (n == 1 ? " save" : " saves"));
            }
            ui.DrawText(sx + 18.0f, hy + 7.0f * 12.0f + 12.0f, tip, hover_i >= 0 ? pal.text_primary : pal.text_faint, type::kXs);
            // legend
            const float lx = sx + side_w - 18.0f - 5 * 13.0f - 60.0f;
            ui.DrawText(lx, sy + ch - 26.0f, "Less", pal.text_faint, type::kXs);
            for (int k = 0; k < 5; ++k)
                ui.DrawRoundedRect(lx + 30.0f + k * 13.0f, sy + ch - 25.0f, 10.0f, 10.0f, 3.0f, k == 0 ? pal.surface_alt : LerpColor(pal.surface_alt, pal.success, 0.28f + 0.18f * k));
            ui.DrawText(lx + 30.0f + 5 * 13.0f + 4.0f, sy + ch - 26.0f, "More", pal.text_faint, type::kXs);
            over_widget |= Over(in, sx, sy, side_w, ch);
            sy += ch + 16.0f;
        }
        // tasks across all notes
        {
            int open = 0, done = 0;
            std::vector<const NoteMeta*> with_tasks;
            for (const auto& [rel, m] : meta_) {
                open += m.tasks_open; done += m.tasks_done;
                if (m.tasks_open > 0) with_tasks.push_back(&m);
            }
            std::sort(with_tasks.begin(), with_tasks.end(), [](const NoteMeta* a, const NoteMeta* b) { return a->tasks_open > b->tasks_open; });
            const int shown = static_cast<int>(std::min<size_t>(3, with_tasks.size()));
            const float th = 98.0f + (index_ready_ ? static_cast<float>(shown) * 30.0f : 30.0f);
            ui.DrawRoundedRect(sx, sy, side_w, th, 16.0f, pal.surface);
            ui.DrawRoundedRectOutline(sx, sy, side_w, th, 16.0f, 1.0f, pal.border_soft);
            ui.DrawText(sx + 18.0f, sy + 14.0f, "Tasks", pal.text_primary, type::kBody, Face::Bold);
            if (!index_ready_) {
                nexus::SkeletonBar(ui, pal, sx + 18.0f, sy + 46.0f, side_w - 36.0f, 12.0f, 6.0f, static_cast<float>(now_));
                nexus::SkeletonBar(ui, pal, sx + 18.0f, sy + 72.0f, side_w * 0.5f, 10.0f, 5.0f, static_cast<float>(now_), 0.2f);
            } else {
                const int total = open + done;
                const float frac = total > 0 ? static_cast<float>(done) / static_cast<float>(total) : 0.0f;
                const std::string txt = total == 0 ? "No checklists yet" : std::to_string(done) + " of " + std::to_string(total) + " done";
                ui.DrawText(sx + side_w - 18.0f - ui.MeasureText(txt, type::kXs), sy + 18.0f, txt, pal.text_faint, type::kXs);
                ui.DrawRoundedRect(sx + 18.0f, sy + 46.0f, side_w - 36.0f, 8.0f, 4.0f, pal.surface_alt);
                const float fill = anim_.Go(63500, frac, f.dt, 6.0f);
                if (fill > 0.005f) ui.DrawRoundedRect(sx + 18.0f, sy + 46.0f, std::max(8.0f, (side_w - 36.0f) * fill), 8.0f, 4.0f, pal.success);
                float ty = sy + 66.0f;
                for (int k = 0; k < shown; ++k) {
                    const NoteMeta& m = *with_tasks[static_cast<size_t>(k)];
                    const bool hov = Over(in, sx + 8.0f, ty, side_w - 16.0f, 28.0f);
                    if (hov) { RequestCursor(CursorKind::Hand); ui.DrawRoundedRect(sx + 8.0f, ty, side_w - 16.0f, 28.0f, 8.0f, pal.surface_hover); }
                    nexus::CheckMark(ui, pal, sx + 20.0f, ty + 7.0f, 14.0f, 0.0f);
                    ui.DrawText(sx + 44.0f, ty + 7.0f, text::Ellipsize(ui, m.title, side_w - 130.0f, type::kSm), pal.text_primary, type::kSm);
                    const std::string c = std::to_string(m.tasks_open) + " open";
                    ui.DrawText(sx + side_w - 18.0f - ui.MeasureText(c, type::kXs), ty + 9.0f, c, pal.text_faint, type::kXs);
                    if (hov && in.clicked) OpenNote(m.rel);
                    ty += 30.0f;
                }
                if (shown == 0) ui.DrawText(sx + 18.0f, sy + 70.0f, total == 0 ? "Start a to-do list in any note." : "Everything is done. Nice.", pal.text_muted, type::kSm);
            }
            over_widget |= Over(in, sx, sy, side_w, th);
            sy += th + 16.0f;
        }
        cy = std::max(cy, sy);
    }

    // ---- tips accordion ----
    cy += 8.0f;
    {
        nexus::AccordionHeader hd = nexus::Accordion(ui, anim_, *f.hover, pal, 63900, cx, cy, cw, "Tips and shortcuts", "A few things worth knowing", icons::Icon::Spark, home_tips_open_, in, f.dt);
        if (hd.clicked) home_tips_open_ = !home_tips_open_;
        const float body_h = 118.0f;
        const float shown_h = body_h * hd.k;
        if (shown_h > 1.0f) {
            ui.PushScissor(cx, cy + nexus::kAccordionHeaderH, cw, shown_h);
            const char* tips[6][2] = {{"Ctrl+P", "Command palette: every action by name"}, {"Ctrl+O", "Open any note by typing its name"}, {"Ctrl+Shift+F", "Search the text of all notes"},
                                      {"Right-click", "Radial menu with quick formatting"}, {"Ctrl+\\", "Show or hide the sidebar"}, {"Drag a tab", "To a window edge to split the screen"}};
            const float colw = cw / 2.0f;
            for (int i = 0; i < 6; ++i) {
                const float tx = cx + 18.0f + static_cast<float>(i % 2) * colw, ty = cy + nexus::kAccordionHeaderH + 16.0f + static_cast<float>(i / 2) * 32.0f;
                const float kw = ui.MeasureText(tips[i][0], type::kXs, Face::Bold) + 16.0f;
                ui.DrawRoundedRect(tx, ty - 3.0f, kw, 22.0f, 7.0f, pal.surface_alt);
                ui.DrawText(tx + 8.0f, ty + 1.0f, tips[i][0], pal.text_primary, type::kXs, Face::Bold);
                ui.DrawText(tx + kw + 10.0f, ty + 1.0f, text::Ellipsize(ui, tips[i][1], colw - kw - 40.0f, type::kXs), pal.text_muted, type::kXs);
            }
            ui.PopScissor();
        }
        over_widget |= Over(in, cx, cy, cw, nexus::kAccordionHeaderH + shown_h);
        cy += nexus::kAccordionHeaderH + shown_h;
    }
    cy += 40.0f;

    if (interact && in.right_clicked && !over_widget && Over(in, x, y, w, h)) OpenHomeRadial(in.mouse_x, in.mouse_y);
    scroller_.End(ui, pal, home_scroll_, cy + home_scroll_.offset.value - y, f.dt);
}

}  // namespace nt::notes
