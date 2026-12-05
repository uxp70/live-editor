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

    for (int row = 0; row < kRows; ++row) {
        float y = bottom + (top - bottom) * static_cast<float>(row) / static_cast<float>(kRows - 1);

        for (int col = 0; col < kColumns; ++col) {
            float x = left + (right - left) * static_cast<float>(col) / static_cast<float>(kColumns - 1);
            auto rect = widgetAt(x, y, w, h);

            bool clear = true;
            for (auto const& obstacle : obstacles) {
                if (!obstacle.empty() && overlaps(rect, obstacle)) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;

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
    }

    result.x = clampCenterX(result.x, screen, w);
    result.y = clampCenterY(result.y, screen, h);
    return result;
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
