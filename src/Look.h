// =====================================================================================================================
//  Look.h - Collector's look
//
//  The colors and fonts of the dmajorsound tools (Mulish + Red Hat Mono, built into the app), in light and dark.
//  Light is white with thin lines - no gray surfaces. The look follows the system unless the user picked one with a
//  click on the Collector icon: System -> Dark -> Light.
//
//  Why (2026-11-29, Q 1.0 concept and Bernd's look rules): Collector looks like the tools themselves - same fonts,
//  white light mode (never gray, never beige surfaces), a dark mode, nothing that looks "AI-made".
// =====================================================================================================================

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace q {

// The colors of one look (light or dark).
struct Palette {
    juce::Colour bg;      // window background
    juce::Colour ink;     // main text
    juce::Colour sub;     // quieter text: hints, labels, versions
    juce::Colour line;    // thin dividing lines, unchecked boxes
    juce::Colour accent;  // dmajorsound blue: buttons, ticked boxes, progress
    juce::Colour red;     // the light red dot of the update note
    juce::Colour redText; // red text: updates, errors
    juce::Colour green;   // "Up to date", "Done"
    juce::Colour barBg;   // the empty part of a progress bar
};

class Look {
public:
    // There is one Look for the whole app.
    static Look& get();

    enum Mode { system = 0, dark = 1, light = 2 };

    Mode mode() const { return md; }
    void setMode(Mode m);          // (kept in Collector's settings)
    bool isDark() const;           // the look in use right now (system mode asks the operating system)
    juce::String modeName() const; // "System", "Dark" or "Light", for the hint line
    const Palette& pal() const { return isDark() ? darkPal : lightPal; }

    // Fonts. weight: 400 regular, 600 semibold, 700 bold.
    juce::Font sans(float size, int weight = 400) const;
    juce::Font mono(float size) const;

    // Pictures: the Collector icon (vector) and the dmajorsound logo for the current look.
    juce::Drawable* qIcon() const { return qIconDrawable.get(); }
    juce::Image logo() const { return isDark() ? logoDark : logoLight; }

private:
    Look();

    Mode md = system;
    Palette lightPal, darkPal;
    juce::Typeface::Ptr regular, semibold, bold, monoFace;
    std::unique_ptr<juce::Drawable> qIconDrawable;
    juce::Image logoLight, logoDark;
};

// The width of a text on one line, in pixels.
float textWidth(const juce::Font& font, const juce::String& text);

// The things every window of Collector draws the same way, in the colors of the current look.
void drawCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled);
void drawProgressBar(juce::Graphics& g, juce::Rectangle<float> r, double amount, juce::Colour c); // amount: 0..1
void drawDot(juce::Graphics& g, float x, float y); // the light red dot (update note, log), top left corner

// A button: filled blue, or only an outline (for what isn't the main thing to do).
struct ButtonStyle {
    bool filled = true;
    bool hover = false;
    bool enabled = true;
    float fontSize = 14.0f;
};
void drawButton(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label, const ButtonStyle& style);

// Small drawings for marks the fonts don't have (drawn, so they look the same on every computer).
void drawCheck(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness); // a check mark
void drawArrowRight(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c);             // ->
void drawRefresh(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c);                // the round refresh arrow

} // namespace q
