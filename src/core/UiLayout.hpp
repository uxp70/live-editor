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
// nothing is free the widget stays in the middle of the screen.
Placement placeWidget(Screen screen, float w, float h, std::vector<Rect> const& obstacles,
                      float margin = 8.f);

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
