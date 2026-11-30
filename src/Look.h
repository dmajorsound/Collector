#pragma once
// Collector's look: the colors and fonts of the dmajorsound tools (Mulish + Red Hat Mono, built in), light and dark.
// Light is white with thin lines - no gray surfaces. The look follows the system unless the user picked one
// (a click on the Collector icon: System -> Dark -> Light).
#include <juce_gui_basics/juce_gui_basics.h>

namespace q {

struct Palette {
    juce::Colour bg, ink, sub, line, accent, red, redText, green, barBg;
};

class Look {
public:
    static Look& get();
    enum Mode { system = 0, dark = 1, light = 2 };
    Mode mode() const { return md; }
    void setMode(Mode m);                       // (kept in Collector's settings)
    bool isDark() const;
    const Palette& pal() const { return isDark() ? darkPal : lightPal; }
    juce::String modeName() const;

    juce::Font sans(float size, int weight = 400) const;   // weight: 400 regular, 600 semibold, 700 bold
    juce::Font mono(float size) const;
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

// small drawings for the marks the fonts don't have: a check mark, an arrow, the refresh arrow
void drawCheck(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness);
void drawArrowRight(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c);
void drawRefresh(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c);

} // namespace q
