#include "UiLayout.hpp"

#include <algorithm>
#include <cmath>

namespace liveedit::ui {

namespace {

float clampf(float value, float low, float high) {
    if (high < low) return low;
    return value < low ? low : (value > high ? high : value);
}

Rect widgetAt(float x, float y, float w, float h) {
    return Rect{x - w * 0.5f, y - h * 0.5f, w, h};
}

// Keeps a widget on screen. A widget larger than the screen is centred.
float clampCenterX(float x, Screen screen, float w) {
    if (w >= screen.width) return screen.width * 0.5f;
    return clampf(x, w * 0.5f, screen.width - w * 0.5f);
}

float clampCenterY(float y, Screen screen, float h) {
    if (h >= screen.height) return screen.height * 0.5f;
    return clampf(y, h * 0.5f, screen.height - h * 0.5f);
}

}  // namespace

bool overlaps(Rect a, Rect b) {
    if (a.empty() || b.empty()) return false;
    return a.x < b.right() && b.x < a.right() && a.y < b.top() && b.y < a.top();
}

namespace {

// How much area two rectangles share. Used to pick the least bad spot when the
// editor leaves nothing free.
float overlapArea(Rect a, Rect b) {
    if (!overlaps(a, b)) return 0.f;
    float w = std::min(a.right(), b.right()) - std::max(a.x, b.x);
    float h = std::min(a.top(), b.top()) - std::max(a.y, b.y);
    if (w <= 0.f || h <= 0.f) return 0.f;
    return w * h;
}

}  // namespace

Placement placeWidget(Screen screen, float w, float h, std::vector<Rect> const& obstacles,
                      float margin) {
    Placement result;
    result.x = screen.width * 0.5f;
    result.y = screen.height * 0.5f;

    if (w <= 0.f || h <= 0.f || screen.width <= 0.f || screen.height <= 0.f) {
        return result;
    }

    margin = std::max(0.f, margin);

    // Centre positions along each edge. When the widget (plus margins) is wider
    // than the screen both edges collapse to the middle, which the clamp below
    // turns into "centred".
    float left = margin + w * 0.5f;
    float right = screen.width - margin - w * 0.5f;
    if (right < left) {
        left = right = screen.width * 0.5f;
    }
    float bottom = margin + h * 0.5f;
    float top = screen.height - margin - h * 0.5f;
    if (top < bottom) {
        bottom = top = screen.height * 0.5f;
    }

    // Search the usable area on a grid instead of guessing a few corners.
    // Editor toolbars, the object-tab column and the playtest cluster can cover
    // most of a phone screen, and then every guessed corner is blocked even
    // though there is still room to sit somewhere.
    constexpr int kColumns = 17;
    constexpr int kRows = 13;

    float preferredX = right;
    float preferredY = (bottom + top) * 0.5f;

    bool found = false;
    float bestX = result.x;
    float bestY = result.y;
    float bestPreference = 0.f;

    // The spot that covers the least of the editor, used only when every
    // candidate covers something.
    bool fallbackFound = false;
    float fallbackX = result.x;
    float fallbackY = result.y;
    float fallbackArea = 0.f;
    float fallbackPreference = 0.f;

    for (int row = 0; row < kRows; ++row) {
        float y = bottom + (top - bottom) * static_cast<float>(row) / static_cast<float>(kRows - 1);

        for (int col = 0; col < kColumns; ++col) {
            float x = left + (right - left) * static_cast<float>(col) / static_cast<float>(kColumns - 1);
            auto rect = widgetAt(x, y, w, h);

            bool clear = true;
            float covered = 0.f;
            for (auto const& obstacle : obstacles) {
                if (obstacle.empty()) continue;
                if (overlaps(rect, obstacle)) clear = false;
                covered += overlapArea(rect, obstacle);
            }
            if (!clear) {
                // Least covered wins; between equals, keep the same preference
                // the clear case uses, so a uniformly busy editor still puts
                // the chip where players look for it instead of dead centre.
                float preference = -std::fabs(x - preferredX) - std::fabs(y - preferredY) * 0.35f;
                bool better = !fallbackFound || covered < fallbackArea - 0.5f ||
                              (std::fabs(covered - fallbackArea) <= 0.5f && preference > fallbackPreference);
                if (better) {
                    fallbackFound = true;
                    fallbackX = x;
                    fallbackY = y;
                    fallbackArea = covered;
                    fallbackPreference = preference;
                }
                continue;
            }

            // Of the spots that touch nothing, prefer the right edge, then the
            // vertical centre: that is where the chip has always lived.
            float preference = -std::fabs(x - preferredX) - std::fabs(y - preferredY) * 0.35f;
            if (!found || preference > bestPreference) {
                found = true;
                bestX = x;
                bestY = y;
                bestPreference = preference;
            }
        }
    }

    if (found) {
        result.x = bestX;
        result.y = bestY;
        result.clear = true;
    } else if (fallbackFound) {
        result.x = fallbackX;
        result.y = fallbackY;
        result.clear = false;
    }

    result.x = clampCenterX(result.x, screen, w);
    result.y = clampCenterY(result.y, screen, h);
    return result;
}

float fitScale(float contentW, float contentH, float boxW, float boxH, float minScale) {
    // The v1.4.11 crash course: a node with no size cannot be fitted by
    // dividing by it, and a clamp alone does not save you - clamp(inf, 0.1, 999)
    // is 999. Anything that cannot be measured keeps its own scale.
    if (!(contentW > 0.f) || !(contentH > 0.f)) return 1.f;
    if (!(boxW > 0.f) || !(boxH > 0.f)) return 1.f;
    if (!(minScale > 0.f)) minScale = 0.f;

    float scale = std::min(boxW / contentW, boxH / contentH);
    if (!(scale > 0.f)) return 1.f;
    scale = std::min(scale, 1.f);
    return std::max(scale, minScale);
}

OverlayFit fitOverlay(Screen screen, float rowW, float rowH, float hintW, float hintH,
                      std::vector<Rect> const& obstacles, float margin,
                      float maxWidthFraction, float maxHeightFraction) {
    OverlayFit fit;

    float rowWidth = std::max(0.f, rowW);
    float rowHeight = std::max(0.f, rowH);
    bool hasHint = hintW > 0.f && hintH > 0.f;

    if (rowWidth <= 0.f || rowHeight <= 0.f || screen.width <= 0.f || screen.height <= 0.f) {
        fit.spot = placeWidget(screen, rowWidth, rowHeight, obstacles, margin);
        fit.showHint = hasHint && fit.spot.clear;
        return fit;
    }

    // Even with room to spare, the block may not take over the display. The
    // status line is part of the height it is capped against.
    float cap = 1.f;
    if (maxWidthFraction > 0.f) cap = std::min(cap, screen.width * maxWidthFraction / rowWidth);
    if (maxHeightFraction > 0.f) {
        float fullHeight = rowHeight + (hasHint ? hintH + 4.f : 0.f);
        cap = std::min(cap, screen.height * maxHeightFraction / std::max(1.f, fullHeight));
    }
    cap = std::clamp(cap, 0.4f, 1.f);

    // Full size first, then the status line goes, then the row itself shrinks.
    // Each step is tried against the real obstacles before the next one is
    // considered, so the first shape that fits is the one used.
    struct Step {
        float scale;
        bool hint;
    };
    Step const steps[] = {
        {1.f, true},
        {1.f, false},
        {0.85f, false},
        {0.7f, false},
        {0.55f, false},
    };

    for (auto const& step : steps) {
        bool hint = step.hint && hasHint;
        float scale = std::max(0.3f, cap * step.scale);
        float w = rowWidth * scale;
        float h = rowHeight * scale;

        float boxWidth = std::max(w, hint ? hintW : 0.f);
        float boxHeight = h + (hint ? hintH + 4.f : 0.f);

        auto spot = placeWidget(screen, boxWidth, boxHeight, obstacles, margin);
        if (spot.clear) {
            fit.scale = scale;
            fit.showHint = hint;
            fit.spot = spot;
            return fit;
        }

        // Remember the smallest shape's placement: if nothing is free, the
        // smallest block covering the least area is the least intrusive one.
        fit.scale = scale;
        fit.showHint = hint;
        fit.spot = spot;
    }

    return fit;
}

PanelFit fitPanel(Screen screen, float w, float h, float keyboard, float border) {
    PanelFit fit;

    border = std::max(0.f, border);
    keyboard = std::max(0.f, keyboard);

    float usableWidth = std::max(1.f, screen.width - border * 2.f);

    // The bottom `keyboard` units are covered. Even a keyboard taller than the
    // space that is left must not push the panel anywhere but on screen, so the
    // free area is clamped before anything is measured against it.
    float freeBottom = std::min(keyboard + border, screen.height);
    float freeTop = std::max(freeBottom, screen.height - border);
    float usableHeight = std::max(1.f, freeTop - freeBottom);

    if (w > 0.f && h > 0.f) {
        fit.scale = std::min({1.f, usableWidth / w, usableHeight / h});
        // Below this the labels stop being readable; a panel that small means
        // the keyboard covers almost everything, which is not worth destroying
        // the layout for.
        fit.scale = std::max(fit.scale, 0.35f);
    }

    // Centre it in the free area, but never let the panel itself cross the top
    // or bottom edge of the screen.
    float half = h * fit.scale * 0.5f;
    float lowest = border + half;
    float highest = screen.height - border - half;
    if (highest <= lowest) {
        fit.centerY = screen.height * 0.5f;
    } else {
        fit.centerY = std::clamp(freeBottom + usableHeight * 0.5f, lowest, highest);
    }

    return fit;
}

}  // namespace liveedit::ui
