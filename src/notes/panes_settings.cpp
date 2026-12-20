// panes_settings.cpp - the settings page: accordion sections for appearance, fonts, files and sorting, the
// editor, shortcuts and data.

#include <algorithm>
#include <cmath>
#include <functional>

#include "app/paths.h"
#include "notes/app.h"

namespace nt::notes {

void AppCore::DrawSettings(const Frame& f, float x, float y, float w, float h, bool interact) {
    ::nt::UiRenderer& ui = *f.ui;
    const theme::Palette& pal = *f.pal;
    const ::nt::UiInput in = Masked(f.in, interact);
    ui.DrawRect(x, y, w, h, pal.bg);

    scroller_.Begin(ui, settings_scroll_, x, y, w, h, in, f.wheel);
    const float cw = std::min(w - 48.0f, 780.0f);
    const float cx = x + (w - cw) * 0.5f;
    float cy = y + 26.0f - settings_scroll_.offset.value;

    // ---- title row ----
    {
        widgets::ButtonSpec back = Btn(64001, cx, cy, 86.0f, 34.0f, "Back", widgets::ButtonStyle::Secondary);
        back.icon = icons::Icon::ChevronLeft;
        if (widgets::DrawButton(ui, *f.hover, pal, back, in, f.dt)) view_ = prev_view_ == Screen::Settings ? Screen::Home : prev_view_;
        ui.DrawText(cx + 104.0f, cy + 2.0f, "Settings", pal.text_primary, type::kXl, Face::Bold);
        cy += 62.0f;
    }

    const UiInput& rin = in;
    const float inner = cw - 36.0f;
    const float bx = cx;

    // section drawer: header + animated body; `body(bool draw, float top)` returns the body's natural height
    auto section = [&](int idx, const char* title, const char* sub, icons::Icon icon, const std::function<float(bool, float)>& body) {
        const bool open = (settings_open_ >> idx) & 1u;
        nexus::AccordionHeader hd = nexus::Accordion(ui, anim_, *f.hover, pal, 64100 + idx, cx, cy, cw, title, sub, icon, open, rin, f.dt);
        if (hd.clicked) settings_open_ ^= (1u << idx);
        const float top = cy + nexus::kAccordionHeaderH;
        float natural = 0;
        if (hd.k > 0.001f) natural = body(false, top);
        const float shown = natural * hd.k;
        if (shown > 0.5f) {
            ui.PushScissor(cx, top, cw, shown);
            body(true, top);
            ui.PopScissor();
        }
        cy += nexus::kAccordionHeaderH + shown + 12.0f;
    };
    auto label = [&](bool draw, float ty, const char* t, const char* d) {
        if (!draw) return;
        ui.DrawText(bx + 20.0f, ty, t, pal.text_primary, type::kSm, Face::Bold);
        if (d && *d) ui.DrawText(bx + 20.0f, ty + 20.0f, text::Ellipsize(ui, d, inner * 0.5f, type::kXs), pal.text_faint, type::kXs);
    };

    // ---- appearance ----
    section(0, "Appearance", "Theme and accent colour", icons::Icon::Palette, [&](bool draw, float top) {
        float ty = top + 16.0f;
        label(draw, ty + 4.0f, "Theme", "Dark is easier at night");
        if (draw) {
            const int sel = settings_.theme == "light" ? 1 : 0;
            const int c = nexus::Segmented(ui, anim_, pal, 64200, bx + cw - 20.0f - 200.0f, ty, 200.0f, 36.0f, {"Dark", "Light"}, sel, rin, f.dt);
            if (c >= 0 && c != sel) { settings_.theme = c == 1 ? "light" : "dark"; ApplySettings(false); SaveSettings(); }
        }
        ty += 56.0f;
        label(draw, ty + 4.0f, "Accent colour", "Buttons, links, selections");
        if (draw) {
            for (int i = 0; i < theme::kAccentCount; ++i) {
                const float sx = bx + cw - 20.0f - (theme::kAccentCount - i) * 34.0f + 6.0f, sy = ty + 2.0f;
                const bool hov = Over(rin, sx - 2.0f, sy - 2.0f, 32.0f, 32.0f);
                if (hov) RequestCursor(CursorKind::Hand);
                const float t = anim_.Go(64300 + i, settings_.accent == i ? 1.0f : 0.0f, f.dt, 14.0f);
                const float hv = f.hover->Track(64320 + i, hov, f.dt);
                ui.DrawCircle(sx + 14.0f, sy + 14.0f, 12.0f + hv * 2.0f, theme::AccentSwatch(i));
                if (t > 0.01f) {
                    ui.DrawRoundedRectOutline(sx - 2.0f, sy - 2.0f, 32.0f, 32.0f, 16.0f, 2.0f, Alpha(pal.text_primary, t));
                    icons::DrawIcon(ui, icons::Icon::Check, sx + 14.0f, sy + 14.0f, 13.0f * t, UiColor{1, 1, 1, 1});
                }
                if (hov && rin.clicked) { settings_.accent = i; ApplySettings(false); SaveSettings(); }
            }
        }
        ty += 52.0f;
        return ty - top + 4.0f;
    });

    // ---- fonts ----
    section(1, "Fonts", "Pick a text and a code font", icons::Icon::Type, [&](bool draw, float top) {
        float ty = top + 14.0f;
        auto chips = [&](const char* title, const char* desc, const std::string& current, const std::string& default_name, bool code_list) {
            label(draw, ty, title, desc);
            ty += 46.0f;
            float px = bx + 20.0f;
            auto chip = [&](const std::string& name, const std::string& value, int id) {
                const float cwid = ui.MeasureText(name, type::kSm, Face::Bold) + 30.0f;
                if (px + cwid > bx + cw - 20.0f) { px = bx + 20.0f; ty += 40.0f; }
                if (draw) {
                    const bool on = current == value;
                    const bool hov = Over(rin, px, ty, cwid, 32.0f);
                    if (hov) RequestCursor(CursorKind::Hand);
                    const float t = f.hover->Track(id, hov, f.dt);
                    ui.DrawRoundedRect(px, ty, cwid, 32.0f, 16.0f, on ? pal.accent_soft : LerpColor(pal.surface_alt, pal.surface_hover, t));
                    ui.DrawRoundedRectOutline(px, ty, cwid, 32.0f, 16.0f, 1.0f, on ? Alpha(pal.accent, 0.6f) : pal.border_soft);
                    ui.DrawText(px + 15.0f, ty + 8.0f, name, on ? pal.accent_text : pal.text_primary, type::kSm, Face::Bold);
                    if (hov && rin.clicked && !on) {
                        (code_list ? settings_.code_font : settings_.text_font) = value;
                        pending_fonts_ = true;
                        SaveSettings();
                    }
                }
                px += cwid + 8.0f;
            };
            chip(default_name, "", 64400 + (code_list ? 50 : 0));
            int i = 1;
            for (const FontFamily& fam : font_families_) chip(fam.name, fam.name, 64400 + (code_list ? 50 : 0) + i++);
            ty += 52.0f;
        };
        chips("Text font", "Used for notes and the interface", settings_.text_font, "Default", false);
        chips("Code font", "Used for code and inline code", settings_.code_font, "Default", true);
        if (draw) {
            ui.DrawRoundedRect(bx + 20.0f, ty, inner - 4.0f, 62.0f, 12.0f, pal.surface_alt);
            ui.DrawText(bx + 36.0f, ty + 11.0f, "The quick brown fox jumps over the lazy dog", pal.text_primary, type::kMd);
            ui.DrawText(bx + 36.0f, ty + 36.0f, "const answer = 42;  // 0123456789", pal.text_muted, type::kSm, Face::Mono);
        }
        ty += 78.0f;
        if (draw) {
            std::string where = app::FontDirs().empty() ? "" : app::FontDirs().front();
#ifdef MDCRAFT_FONT_DIR
            where = MDCRAFT_FONT_DIR;
#endif
            DrawWrapped(ui, bx + 20.0f, ty, inner - 130.0f, "Add .ttf or .otf files to " + where + " and press Rescan. Variable fonts are not supported; use static weights (Name-Regular, Name-Bold).", pal.text_faint, type::kXs);
            widgets::ButtonSpec rb = Btn(64490, bx + cw - 20.0f - 104.0f, ty - 4.0f, 104.0f, 32.0f, "Rescan", widgets::ButtonStyle::Secondary);
            rb.icon = icons::Icon::Download;
            if (widgets::DrawButton(ui, *f.hover, pal, rb, rin, f.dt)) {
                const size_t before = font_families_.size();
                RescanFonts();
                Toast(std::to_string(font_families_.size()) + (font_families_.size() == 1 ? " font family found" : " font families found") + (font_families_.size() > before ? " (new ones added)" : ""));
            }
        }
        ty += 54.0f;
        return ty - top;
    });

    // ---- files and sorting ----
    section(2, "Files and sorting", "How the file list is ordered", icons::Icon::Sort, [&](bool draw, float top) {
        float ty = top + 16.0f;
        label(draw, ty + 4.0f, "Sort files by", "Manual keeps the order you drag them into");
        if (draw) {
            const int sel = static_cast<int>(settings_.sort);
            const float sw = std::min(380.0f, inner * 0.62f);
            const int c = nexus::Segmented(ui, anim_, pal, 64500, bx + cw - 20.0f - sw, ty, sw, 36.0f, {"Name", "Modified", "Created", "Size", "Manual"}, sel, rin, f.dt);
            if (c >= 0 && c != sel) SetSort(static_cast<SortMode>(c));
        }
        ty += 56.0f;
        label(draw, ty + 4.0f, "Direction", settings_.sort == SortMode::Manual ? "Not used with manual order" : "Newest or A to Z first, or the reverse");
        if (draw && settings_.sort != SortMode::Manual) {
            const int sel = settings_.sort_descending ? 1 : 0;
            const bool by_name = settings_.sort == SortMode::Name;
            const int c = nexus::Segmented(ui, anim_, pal, 64501, bx + cw - 20.0f - 220.0f, ty, 220.0f, 36.0f, {by_name ? "A to Z" : "Oldest first", by_name ? "Z to A" : "Newest first"}, sel, rin, f.dt);
            if (c >= 0 && c != sel) { settings_.sort_descending = c == 1; ApplySettings(true); SaveSettings(); }
        }
        ty += 56.0f;
        label(draw, ty + 2.0f, "Folders first", "Keep folders above notes");
        if (draw && nexus::Switch(ui, anim_, pal, 64502, bx + cw - 20.0f - 42.0f, ty, settings_.folders_first, rin, f.dt)) {
            settings_.folders_first = !settings_.folders_first;
            ApplySettings(true);
            SaveSettings();
        }
        ty += 50.0f;
        return ty - top;
    });

    // ---- editor ----
    section(3, "Editor", "Text width and home page", icons::Icon::Pencil, [&](bool draw, float top) {
        float ty = top + 16.0f;
        label(draw, ty, "Text width", "How wide the writing column may get");
        if (draw) {
            const float sw = std::min(260.0f, inner * 0.4f);
            const int before = slider_drag_;
            float v = settings_.column_width;
            if (nexus::Slider(ui, pal, slider_drag_, 64600, bx + cw - 20.0f - sw - 60.0f, ty + 8.0f, sw, v, 560.0f, 1100.0f, rin)) {
                settings_.column_width = std::round(v / 10.0f) * 10.0f;
                for (auto& [rel, n] : notes_) n->view.column_max = settings_.column_width;
            }
            if (before == 64600 && slider_drag_ == 0) SaveSettings();
            const std::string val = std::to_string(static_cast<int>(settings_.column_width)) + " px";
            ui.DrawText(bx + cw - 20.0f - ui.MeasureText(val, type::kXs), ty + 8.0f, val, pal.text_muted, type::kXs);
        }
        ty += 52.0f;
        label(draw, ty + 2.0f, "Activity heatmap", "Show it on the home page");
        if (draw && nexus::Switch(ui, anim_, pal, 64601, bx + cw - 20.0f - 42.0f, ty, settings_.show_heatmap, rin, f.dt)) {
            settings_.show_heatmap = !settings_.show_heatmap;
            SaveSettings();
        }
        ty += 50.0f;
        return ty - top;
    });

    // ---- shortcuts ----
    section(4, "Shortcuts", "Keys worth learning", icons::Icon::Keyboard, [&](bool draw, float top) {
        const char* keys[][2] = {{"Ctrl+N", "New note"}, {"Ctrl+O", "Open a note by name"}, {"Ctrl+P", "Command palette"}, {"Ctrl+Shift+F", "Search all notes"},
                                 {"Ctrl+F", "Find in this note"}, {"Ctrl+B / I / U", "Bold, italic, underline"}, {"Ctrl+K", "Add a link"}, {"Ctrl+\\", "Show or hide the sidebar"},
                                 {"Ctrl+,", "Open settings"}, {"Ctrl+Z / Y", "Undo, redo"}, {"Tab", "Next table cell / indent"}, {"Right-click", "Quick formatting wheel"}};
        const int n = 12;
        if (draw) {
            for (int i = 0; i < n; ++i) {
                const float tx = bx + 20.0f + static_cast<float>(i % 2) * (inner * 0.5f), ty = top + 16.0f + static_cast<float>(i / 2) * 32.0f;
                const float kw = ui.MeasureText(keys[i][0], type::kXs, Face::Bold) + 16.0f;
                ui.DrawRoundedRect(tx, ty - 3.0f, kw, 22.0f, 7.0f, pal.surface_alt);
                ui.DrawText(tx + 8.0f, ty + 1.0f, keys[i][0], pal.text_primary, type::kXs, Face::Bold);
                ui.DrawText(tx + kw + 10.0f, ty + 1.0f, text::Ellipsize(ui, keys[i][1], inner * 0.5f - kw - 30.0f, type::kXs), pal.text_muted, type::kXs);
            }
        }
        return 16.0f + 6.0f * 32.0f + 6.0f;
    });

    // ---- data ----
    section(5, "Data and reset", "Where things live, and clean-up", icons::Icon::Database, [&](bool draw, float top) {
        float ty = top + 16.0f;
        if (draw) {
            ui.DrawText(bx + 20.0f, ty, "Notes folder", pal.text_primary, type::kSm, Face::Bold);
            ui.DrawText(bx + 20.0f, ty + 20.0f, text::Ellipsize(ui, vault_.root().u8string(), inner - 4.0f, type::kXs, Face::Mono), pal.text_muted, type::kXs, Face::Mono);
            ui.DrawText(bx + 20.0f, ty + 46.0f, "Settings file", pal.text_primary, type::kSm, Face::Bold);
            ui.DrawText(bx + 20.0f, ty + 66.0f, text::Ellipsize(ui, settings_path_.u8string(), inner - 4.0f, type::kXs, Face::Mono), pal.text_muted, type::kXs, Face::Mono);
        }
        ty += 100.0f;
        struct Hold { int id; const char* title; const char* desc; const char* label; std::function<void()> action; };
        const Hold holds[] = {
            {64701, "Reset layout", "Closes splits and shows the sidebar again", "Hold to reset", [this] { pending_reset_ = true; Toast("Layout reset"); }},
            {64702, "Reset settings", "Back to the default theme, fonts and sorting", "Hold to reset", [this] {
                 settings_ = Settings{};
                 vault_.manual_order.clear();
                 pending_fonts_ = true;
                 ApplySettings(true);
                 SaveSettings();
                 Toast("Settings reset"); }},
            {64703, "Empty trash", "Permanently removes deleted notes from .trash", "Hold to empty", [this] {
                 std::error_code ec;
                 const auto n = std::filesystem::remove_all(vault_.root() / ".trash", ec);
                 Toast(ec ? "Could not empty the trash" : (n ? "Trash emptied" : "The trash was already empty")); }},
        };
        for (const Hold& hd : holds) {
            label(draw, ty + 4.0f, hd.title, hd.desc);
            if (draw) {
                nexus::HoldState& st = holds_[hd.id];
                if (nexus::HoldConfirm(ui, pal, st, bx + cw - 20.0f - 150.0f, ty, 150.0f, 38.0f, hd.label, "Done", rin, f.dt)) hd.action();
            }
            ty += 56.0f;
        }
        return ty - top + 4.0f;
    });

    cy += 24.0f;
    scroller_.End(ui, pal, settings_scroll_, cy + settings_scroll_.offset.value - y, f.dt);
}

}  // namespace nt::notes
