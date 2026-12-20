// editor_view.h - draws a note and turns mouse input into editing: line wrapping with mixed font
// sizes, selection, caret, images, list markers. One EditorView per open note; it owns the Editor.

#ifndef NOTES_NOTES_EDITOR_VIEW_H
#define NOTES_NOTES_EDITOR_VIEW_H

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "notes/editor.h"
#include "ui/anim.h"
#include "ui/cursor.h"
#include "ui/nexus.h"
#include "ui/theme.h"
#include "ui/ui_renderer.h"

namespace nt::notes {

struct ImageInfo {
    UiRenderer::ImageId id = -1;
    int w = 0, h = 0;
    bool failed = false;
};
using ImageProvider = std::function<ImageInfo(const std::string& src)>;

class EditorView {
public:
    Editor ed;
    ImageProvider images;

    // Search hits to highlight (sorted); the app fills these in.
    std::vector<std::pair<Pos, Pos>> find_matches;
    int find_current = -1;

    // Widest the text column may get (px); the settings page changes it.
    float column_max = 780.0f;
    // Bump to make every block lay itself out again (after the fonts changed).
    uint32_t layout_epoch = 0;

    // Set by Draw when the user right-clicks inside the note (screen coordinates): the app opens its radial menu.
    bool right_click = false;
    float right_x = 0, right_y = 0;

    // Set by Draw when the user ctrl-clicks a link: the app opens it.
    std::string open_link;       // URL
    std::string open_wikilink;   // note name

    void Draw(UiRenderer& ui, const theme::Palette& pal, float x, float y, float w, float h, const UiInput& in,
              double wheel, float dt, bool focused, bool interactive);

    // Layout-dependent keyboard navigation.
    void MoveVertical(int direction, bool extend);
    void MoveLine(bool end, bool extend);
    void MovePage(int direction, bool extend);
    void Reveal() { reveal_ = true; }   // scroll so the caret is visible on the next frame
    void ResetBlink() { blink_ = 0.0f; }
    // Where the caret is on screen (valid after Draw), for popups next to the text.
    bool CaretScreen(float* x, float* y, float* h) const {
        if (layout_.empty() || ed.caret().block >= static_cast<int>(layout_.size())) return false;
        float cx, cy, ch;
        CaretXY(ed.caret(), &cx, &cy, &ch);
        *x = col_x_ + cx; *y = col_y_ - scroll_.value + cy; *h = ch;
        return true;
    }

    // Scrolls so block `index` is near the top and puts the caret at its start (used by the outline).
    void JumpToBlock(int index);

    // Total height of the document column (for status displays).
    float content_height() const { return content_h_; }

private:
    struct Line {
        int start = 0, end = 0;
        float y = 0, h = 0, base = 0;  // top, height, baseline offset from the top (within the block's content)
    };
    struct BlockLayout {
        uint64_t hash = 0;
        float y = 0, h = 0;      // position/height in the column
        float inset = 0;         // left inset of the text
        float top = 0;           // space above the first line inside the block (padding)
        float text_w = 0;
        std::vector<float> adv;
        std::vector<Line> lines;
        float img_w = 0, img_h = 0;
        bool img_missing = false;
        // tables
        std::vector<float> col_w, col_x;   // column widths and left edges inside the table
        float row_h = 0;
    };

    void LayoutAll(UiRenderer& ui, float col_w);
    void LayoutBlock(UiRenderer& ui, BlockLayout& L, const Block& b, float col_w);
    struct Hit {
        Pos pos;
        bool checkbox = false, on_image = false, on_handle = false;
        bool on_table = false, on_add_row = false, on_add_col = false;
        int row = 0, col = 0, cell_off = 0;
    };
    void DrawTable(UiRenderer& ui, const theme::Palette& pal, int bi, float bx, float by, bool focused, const UiInput& in);
    int CellOffsetAt(const Block& b, int row, int col, float x_in_cell) const;
    Hit HitTest(float px, float py) const;      // in column coordinates (origin = top-left of the column)
    int LineOf(const BlockLayout& L, int off) const;
    float XOf(const BlockLayout& L, int line, int off) const;
    int OffsetAtX(const BlockLayout& L, int line, float x) const;
    void CaretXY(Pos p, float* x, float* y, float* h) const;
    bool WikiAt(const Block& b, int off, std::string* name) const;

    std::vector<BlockLayout> layout_;
    float col_x_ = 0, col_y_ = 0, col_w_ = 0, view_h_ = 0, content_h_ = 0;
    AnimFloat scroll_{0, 0, 22.0f};
    float blink_ = 0.0f;
    bool reveal_ = false;
    bool dragging_ = false;
    bool resizing_image_ = false;
    int resize_block_ = -1;
    float resize_left_ = 0;
    int resize_width_ = 0;
    // outline rail (thin heading marks on the right that open into a clickable table of contents on hover)
    struct TocEntry { int block = 0; int level = 1; std::string title; };
    std::vector<TocEntry> toc_;
    float toc_k_ = 0.0f;        // 0 = only the thin marks, 1 = the list is open
    float toc_scroll_ = 0.0f;
    widgets::AnimBank anims_;
    std::vector<char> last_checked_;
    int last_block_count_ = -1;
    bool tbl_drag_ = false;
    float goal_x_ = 0;
    bool goal_valid_ = false;
    Pos goal_caret_;
    Pos last_caret_;
    uint64_t last_rev_ = 0;
    UiRenderer* ui_ = nullptr;
};

}  // namespace nt::notes

#endif  // NOTES_NOTES_EDITOR_VIEW_H
