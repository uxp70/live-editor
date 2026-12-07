#pragma once

#include <vector>

namespace liveedit::ui {

// Screen-space geometry for the mod's own interface.
//
// Everything here is plain arithmetic so it can be unit tested outside of
// Geode. The editor passes in rectangles it measured from Geometry Dash's own
// buttons (in the same coordinate space), and gets back a position that does
// not cover any of them.
//
// Coordinates are GD's: origin bottom-left, y up.

struct Rect {
    float x = 0.f;  // left edge
    float y = 0.f;  // bottom edge
    float w = 0.f;
    float h = 0.f;

    float right() const { return x + w; }
    float top() const { return y + h; }
    bool empty() const { return w <= 0.f || h <= 0.f; }
};

// True when the two rectangles share any area. Touching edges do not count.
bool overlaps(Rect a, Rect b);

struct Screen {
    float width = 480.f;
    float height = 320.f;
};

struct Placement {
    // Centre of the widget.
    float x = 0.f;
    float y = 0.f;
    // False when no position is free and the widget is kept in the middle.
    bool clear = false;
};

// Picks a spot for a w x h widget (given by its centre) so that it covers none
// of `obstacles` and stays fully on screen. The right edge is preferred, since
// that is where the chip has always lived, then the vertical centre. When
// nothing is free the widget goes to the spot that covers the least of the
// editor's controls - the middle of a busy editor is the object tabs and the
// playtest cluster, which is the worst place to fall back to - and `clear`
// reports that no free spot existed.
Placement placeWidget(Screen screen, float w, float h, std::vector<Rect> const& obstacles,
                      float margin = 8.f);

// The scale that fits a content box inside the box a button gives it. This is
// the rule Geometry Dash's round buttons use to fit an icon: the smaller of the
// two ratios, clamped. A zero-sized node is a real case, not a theoretical
// one - a bare CCDrawNode has no size, and dividing by it produced a scale of
// 999, which drew this mod's update arrow thousands of pixels wide and covered
// the whole editor in gold (v1.4.11). Zero or negative content returns 1, which
// is "leave it alone", and the result never exceeds 1: a small icon is not
// blown up to fill a large button.
float fitScale(float contentW, float contentH, float boxW, float boxH, float minScale = 0.1f);

struct OverlayFit {
    // Scale for the whole chip row (the round button and the chip together).
    float scale = 1.f;
    // Whether the status line under the chip can be drawn. It is the first
    // thing dropped when room is short, because the chip alone is still usable.
    bool showHint = true;
    Placement spot{};
};

// Chooses how the editor chip adapts to the room the editor leaves it.
//
// The chip is not just placed, it changes shape: full size with its status
// line, then without the line, then smaller. On a phone in edit mode - the
// busiest screen Geometry Dash has - the full block is a sixth of the display,
// and a block that size either covers a control or hangs off the edge. The row
// is also capped to `maxWidthFraction` of the screen, so it cannot dominate
// even when a free corner technically exists.
OverlayFit fitOverlay(Screen screen, float rowW, float rowH, float hintW, float hintH,
                      std::vector<Rect> const& obstacles, float margin = 10.f,
                      float maxWidthFraction = 0.34f, float maxHeightFraction = 0.18f);

struct PanelFit {
    // Scale to apply to the panel (never above 1).
    float scale = 1.f;
    // Vertical centre for the panel, in screen coordinates.
    float centerY = 0.f;
};

// Fits a w x h panel into the part of the screen that is left above the
// on-screen keyboard (`keyboard` is how much of the bottom it covers). Without
// a keyboard this is simply "centred", and a panel that already fits keeps its
// full size. The result is always fully on screen, whatever it is given.
PanelFit fitPanel(Screen screen, float w, float h, float keyboard = 0.f, float border = 10.f);

}  // namespace liveedit::ui
