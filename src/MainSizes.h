// =====================================================================================================================
//  MainSizes.h - the sizes and fixed places in Collector's window (logical pixels)
//
//  Shared by MainComponent.cpp (where things are) and MainPaint.cpp (how they look).
// =====================================================================================================================

#pragma once

#include "Look.h"

namespace q {

static constexpr int W = 620, // window width
    PAD = 20,                 // margin left and right
    HEADER = 74,              // the header with icon, name and logo
    SECTION = 32,             // a section title ("Tools", "Plug-in formats", "Extras")
    ROW = 62,                 // one tool (its tile is 56 high, with 3 px air above and below)
    CHIPS = 36,               // the line of format chips
    EXTRA = 30,               // one extra
    RUN_NOTE = 44,            // the line under the rows while installing and after
    ACTION = 64,              // the action bar with the Install button
    FOOTER = 34,              // the footer
    PROBLEM = 40,             // the note under the rows when GitHub doesn't answer
    CHECK_COL = 70,           // the right column of a row (checkbox or progress bar)
    UPDATE_BOX = 124;         // the big update message under the header

// the dmajorsound logo top right in the header (36 high, like in the installers), and the refresh arrow left of it
inline juce::Rectangle<float> headerLogoBox() {
    const auto logo = Look::get().logo();
    const float h = 36.0f;
    const float w = logo.isValid() ? h * (float)logo.getWidth() / (float)logo.getHeight() : 0.0f; // (keeps its shape)

    return { (float)(W - PAD) - w, (float)(HEADER - h) / 2.0f, w, h };
}

inline juce::Rectangle<int> refreshBox() {
    return { (int)headerLogoBox().getX() - 24 - 28, 23, 28, 28 };
}

// the right column of a tool's row: the checkbox or the progress bar. rowTop: where the row starts.
inline juce::Rectangle<int> checkColumn(int rowTop) {
    return { W - PAD - CHECK_COL, rowTop + 3, CHECK_COL, ROW - 6 };
}

// "Update now" in the big update message; while the update runs, the progress bar is there
inline juce::Rectangle<int> updateButtonBox(int bannerTop) {
    return { W - PAD - 16 - 132, bannerTop + 16 + 58, 132, 36 };
}

// the footer's text sizes
inline juce::Font footerFont() {
    return Look::get().sans(11.5f);
}
inline juce::Font footerLogFont() {
    return Look::get().sans(11.5f, 600);
}

} // namespace q
