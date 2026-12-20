// app.h - the whole application: the vault, open notes, the docked window layout, dialogs.
//
// Screens: Home (landing page), Workspace (sidebar + docked notes) and Settings. A slim top bar is on all of them.
//
// Drawing is split over panes_chrome.cpp (top bar, sidebar, frame), panes_home.cpp, panes_settings.cpp,
// panes_dock.cpp (split layout, tabs, drag-to-dock), panes_note.cpp (one note: toolbar + editor + status line),
// panes_misc.cpp (menus, dialogs). app.cpp holds state and input.

#ifndef NOTES_NOTES_APP_H
#define NOTES_NOTES_APP_H

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "notes/dock.h"
#include "notes/fonts.h"
#include "notes/settings.h"
#include "ui/nexus.h"
#include "notes/editor_view.h"
#include "notes/image_cache.h"
#include "notes/ui_common.h"
#include "notes/vault.h"

namespace nt::notes {

struct MenuItem {
    std::string label, hint;
    bool enabled = true;
    bool separator = false;
    std::function<void()> action;
};
struct Menu {
    bool open = false;
    float x = 0, y = 0, w = 240;
    std::vector<MenuItem> items;
    bool just_opened = false;
};

enum class ModalKind { None, Rename, ConfirmDelete, QuickOpen, Link, NewFolder, List };

// The list dialogs share one look: a filter field and a column of results.
enum class ListMode { Search, Backlinks, Outline, Commands, Tags };
struct ListItem {
    std::string title, sub;
    int indent = 0;
    std::function<void()> action;
};

// One open note.
struct NoteView {
    std::string rel;
    EditorView view;
    std::string disk_md;      // what the file contained when we last read/wrote it
    long long disk_mtime = 0;
    double last_change = 0;   // app clock when the text last changed
    uint64_t seen_rev = 0;
    bool save_failed = false;
    // find & replace bar
    NoteView() { find_field.single_line = true; replace_field.single_line = true; }
    widgets::TextEditSession find_field, replace_field;
    bool find_open = false;
    std::string last_find;
    uint64_t find_rev = 0;
    int find_cur = -1;
    int backlinks = 0;
    // [[ autocomplete popup
    bool ac_active = false;
    std::vector<std::string> ac_items;   // note names
    int ac_sel = 0;
    int ac_start = 0;                    // offset of the "[[" in the caret's block
};

struct CachedText { long long mtime = -1; std::string text, lower; };

enum class Screen { Home, Workspace, Settings };

// What the home page shows about a note; filled a few notes per frame so a big vault never stalls the window.
struct NoteMeta {
    std::string rel, title, preview;
    int words = 0, tasks_open = 0, tasks_done = 0;
    long long mtime = 0, ctime = 0;
};

// Dragging a row of the file list to a new position among its siblings.
struct ReorderState {
    bool pending = false, active = false;
    std::string rel, dir;      // dragged entry and the folder it lives in
    float sx = 0, sy = 0;
    int target = -1;           // index among the siblings the row would land on
};

struct DragState {
    bool pending = false, active = false;
    int panel = 0;
    float sx = 0, sy = 0;
};

class AppCore {
public:
    AppCore();
    ~AppCore();

    // `vault_path`: the folder with the notes (created if missing). `config_dir`: where the app keeps
    // its own small settings (last vault).
    bool Init(const std::string& vault_path);
    void Shutdown();

    void RunFrame(::nt::UiRenderer& ui, const ::nt::UiInput& in, double wheel, float dt);

    // Input from the window layer.
    void OnKey(int key, int action, int mods);
    void OnChar(unsigned int codepoint);
    void OnDrop(const std::vector<std::string>& paths);
    widgets::TextEditSession* Focus() { return focus_; }

    theme::ThemeState& theme() { return theme_; }
    const Settings& settings() const { return settings_; }

    // Provided by main.cpp (GLFW owns the clipboard).
    std::function<std::string()> get_clipboard;
    std::function<void(const std::string&)> set_clipboard;
    std::function<void()> request_quit;

    bool wants_quit() const { return quit_; }

private:
    friend struct PaneDrawer;

    // --- notes (app.cpp) ---
    NoteView* View(const std::string& rel);
    NoteView* ActiveNote();
    NoteView* OpenNote(const std::string& rel, DockNode* into = nullptr);
    void SaveNote(NoteView& n);
    void SaveAll();
    void CloseNote(const std::string& rel);
    void NewNoteIn(const std::string& dir_rel);
    void NewFolderIn(const std::string& dir_rel);
    void RenameEntry(const std::string& rel, const std::string& new_name);
    void DeleteEntry(const std::string& rel);
    void OpenQuickSwitcher();
    void OpenWikilink(const std::string& rel_from, const std::string& name);
    void PasteIntoActive(NoteView& n);
    void CopyActive(NoteView& n, bool cut);
    bool PasteImage(NoteView& n);
    void InsertImageFile(NoteView& n, const std::string& path);
    void Tick(float dt);
    void Toast(const std::string& text);
    void SaveLayout();
    void ResetLayout();
    void ShowMenu(float x, float y, std::vector<MenuItem> items, float w = 240);
    void Escape();
    void Submit();
    void ToggleTheme();
    void CloseActiveTab();
    void OpenStyleMenu(NoteView& n, float x, float y);
    void OpenSizeMenu(NoteView& n, float x, float y);
    void OpenLinkDialog(NoteView& n);
    std::string TabTitle(const Panel& p);
    DockNode* NoteTargetLeaf();
    std::vector<std::string> QuickMatches() const;

    // --- screens, settings, index (app.cpp) ---
    void GoHome();
    void GoWorkspace();
    void GoSettings();
    void ToggleSidebar();
    void SaveSettings();
    void ApplySettings(bool rescan);
    void RescanFonts();
    void ApplyFonts(::nt::UiRenderer& ui);
    void ShareNote(NoteView& n);
    void IndexStep(int budget);
    void BumpActivity();
    void LoadActivity();
    void SaveActivity();
    std::vector<int> ActivityCells(int weeks, std::string* summary, std::vector<std::string>* labels) const;
    void OpenRadial(NoteView& n, float x, float y);
    void OpenHomeRadial(float x, float y);
    void SetSort(SortMode mode);
    void CommitReorder(const std::string& dir, const std::vector<std::string>& names);

    // find / search / links / commands (app_extras.cpp)
    bool AppShortcut(int key, bool shift, bool alt);
    void OpenFind(NoteView& n);
    void CloseFind(NoteView& n);
    void UpdateFind(NoteView& n, bool jump);
    void FindStep(NoteView& n, int dir);
    void SelectMatch(NoteView& n, int index);
    void ReplaceCurrent(NoteView& n);
    void ReplaceAll(NoteView& n);
    void OpenList(ListMode mode);
    void RebuildList();
    void RefreshCache();
    std::vector<ListItem> CollectBacklinks(const std::string& rel);
    void RewriteWikilinks(const std::string& old_rel, const std::string& new_rel);
    void OpenDaily();
    void UpdateAutocomplete(NoteView& n);
    void AcceptAutocomplete(NoteView& n);

    // --- drawing ---
    void DrawAll(const Frame& f, float W, float H);
    void DrawTopBar(const Frame& f, float W);
    void DrawSidebar(const Frame& f, float x, float y, float w, float h, bool interact);
    void DrawHome(const Frame& f, float x, float y, float w, float h, bool interact);
    void DrawSettings(const Frame& f, float x, float y, float w, float h, bool interact);
    void DrawTableBar(const Frame& f, NoteView& v, float x, float y, float w, bool interact);
    void LayoutNode(DockNode* n, float x, float y, float w, float h);
    void DrawNode(const Frame& f, DockNode* n, bool interact);
    void DrawLeaf(const Frame& f, DockNode* leaf, bool interact);
    void DrawTabStrip(const Frame& f, DockNode* leaf, bool interact);
    void DrawPanel(const Frame& f, DockNode* leaf, int panel_id, bool interact);
    void DrawEmptyLeaf(const Frame& f, DockNode* leaf, bool interact);
    void DrawDividers(const Frame& f, DockNode* n, bool interact);
    void DrawDragOverlay(const Frame& f);
    void DrawNotePane(const Frame& f, NoteView& v, DockNode* leaf, float x, float y, float w, float h, bool interact);
    void DrawToolbar(const Frame& f, NoteView& v, float x, float y, float w, bool interact);
    void DrawModal(const Frame& f, float W, float H);
    void DrawMenu(const Frame& f, float W, float H);
    void DrawToast(const Frame& f, float W, float H);
    bool DrawField(const Frame& f, widgets::TextEditSession& s, float x, float y, float w, float h, const std::string& placeholder,
                   const ::nt::UiInput& in);

    // --- members ---
    Screen view_ = Screen::Home;
    Screen prev_view_ = Screen::Home;
    Settings settings_;
    std::filesystem::path settings_path_;
    std::vector<FontFamily> font_families_;
    bool pending_fonts_ = false;
    bool pending_sort_scan_ = false;
    uint32_t layout_epoch_ = 0;

    // sidebar
    bool side_open_ = true;
    float side_w_ = 262.0f;
    bool side_resizing_ = false;
    widgets::TextEditSession side_filter_;
    ReorderState reorder_;

    // home page
    widgets::ScrollState home_scroll_;
    AnimFloat heat_reveal_{0.0f, 0.0f, 3.0f};
    bool home_tips_open_ = false;
    std::map<std::string, NoteMeta> meta_;
    std::vector<std::string> index_queue_;
    std::set<std::string> index_queued_;
    bool index_ready_ = false;
    std::map<std::string, int> activity_;      // "YYYY-MM-DD" -> notes saved that day
    bool activity_dirty_ = false;

    // settings page
    widgets::ScrollState settings_scroll_;
    unsigned settings_open_ = 1u | 2u;          // bit per accordion section
    int slider_drag_ = 0;
    std::map<int, nexus::HoldState> holds_;

    widgets::AnimBank anim_;
    nexus::RadialMenu radial_;
    bool radial_fresh_ = false;
    double now_ = 0.0;

    Vault vault_;
    std::string config_path_;
    theme::ThemeState theme_;
    Dock dock_;
    std::map<std::string, std::unique_ptr<NoteView>> notes_;
    ImageCache images_;
    ::nt::UiRenderer* ui_ = nullptr;
    widgets::HoverAnimator hover_;
    widgets::ScrollState files_scroll_;
    widgets::ScrollPanel scroller_;
    std::set<std::string> expanded_;   // folders open in the file list
    std::string selected_rel_;         // highlighted entry in the file list

    widgets::TextEditSession* focus_ = nullptr;        // a dialog text field, or null (the note has the keyboard)
    widgets::TextEditSession* press_focus_ = nullptr;
    widgets::TextEditSession modal_field_;

    Fragment clip_fragment_;           // formatting-preserving copy of the last Ctrl+C
    std::string clip_plain_;

    Menu menu_;
    ModalKind modal_ = ModalKind::None;
    ModalKind last_modal_ = ModalKind::None;
    std::string modal_target_;         // rename/delete: entry being changed; link: unused
    std::vector<std::string> quick_hits_;
    int quick_sel_ = 0;
    ListMode list_mode_ = ListMode::Search;
    std::vector<ListItem> list_items_;
    int list_sel_ = 0;
    std::string last_list_query_;
    std::map<std::string, CachedText> text_cache_;
    std::string last_quick_query_;

    std::string toast_;
    float toast_time_ = 0.0f;

    DragState drag_;
    DockNode* resizing_ = nullptr;
    bool dock_dirty_ = false;
    std::vector<int> pending_close_;
    bool pending_reset_ = false;
    std::vector<std::pair<int, Rect>> tab_rects_;
    std::vector<DockNode*> leaves_;
    ::nt::UiInput raw_in_;
    double wheel_ = 0.0;
    double clock_ = 0.0;
    double next_scan_ = 0.0;
    double next_poll_ = 0.0;
    double next_activity_save_ = 0.0;
    bool quit_ = false;
    bool image_warned_ = false;
    bool scan_done_once_ = false;
};

}  // namespace nt::notes

#endif  // NOTES_NOTES_APP_H
