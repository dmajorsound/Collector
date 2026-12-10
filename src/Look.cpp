// =====================================================================================================================
//  Look.cpp - colors, fonts and small drawings (see Look.h)
// =====================================================================================================================

#include "Look.h"
#include "Util.h"
#include "QData.h" // the fonts, icon and logo built into the app (see CMakeLists.txt)

namespace q {

// A typeface from font data built into the app.
static juce::Typeface::Ptr face(const char* data, int size) {
    return juce::Typeface::createSystemTypefaceFor(data, (size_t)size);
}

Look& Look::get() {
    static Look look;
    return look;
}

Look::Look() {
    // fonts: Mulish for text, Red Hat Mono for version numbers (both under the SIL Open Font License)
    regular = face(QData::MulishRegular_ttf, QData::MulishRegular_ttfSize);
    semibold = face(QData::MulishSemiBold_ttf, QData::MulishSemiBold_ttfSize);
    bold = face(QData::MulishBold_ttf, QData::MulishBold_ttfSize);
    monoFace = face(QData::RedHatMonoMedium_ttf, QData::RedHatMonoMedium_ttfSize);

    // pictures
    qIconDrawable =
        juce::Drawable::createFromImageData(QData::Collector_icon_svg, (size_t)QData::Collector_icon_svgSize);
    logoLight = juce::ImageFileFormat::loadFrom(QData::logo_png, (size_t)QData::logo_pngSize);
    logoDark = juce::ImageFileFormat::loadFrom(QData::logodark_png, (size_t)QData::logodark_pngSize);

    // The colors of the tools (OLAAF, Ahh!, Alfred, Binocular): white and near-black, dmajorsound blue, the light red
    // of the update note. Order as in Palette: bg, ink, sub, line, accent, red, redText, green, barBg.
    lightPal = {
        juce::Colour(0xffffffff), juce::Colour(0xff1b1c1f), juce::Colour(0xff767881),
        juce::Colour(0xffe4e5e8), juce::Colour(0xff4a90d9), juce::Colour(0xfff06e6e),
        juce::Colour(0xffd9534f), juce::Colour(0xff2f9a62), juce::Colour(0xffe9eaed),
    };
    darkPal = {
        juce::Colour(0xff1c1d21), juce::Colour(0xffececee), juce::Colour(0xff9496a0),
        juce::Colour(0xff33353b), juce::Colour(0xff5a9fe6), juce::Colour(0xfff06e6e),
        juce::Colour(0xffef7a74), juce::Colour(0xff4cc48a), juce::Colour(0xff33353b),
    };

    // the look the user picked last time (0 = follow the system)
    md = (Mode)juce::jlimit(0, 2, settings().getIntValue("look", 0));
}

void Look::setMode(Mode m) {
    md = m;
    settings().setValue("look", (int)m);
    settings().saveIfNeeded();
}

bool Look::isDark() const {
    if (md == dark)
        return true;

    if (md == light)
        return false;

    return juce::Desktop::getInstance().isDarkModeActive();
}

juce::String Look::modeName() const {
    if (md == dark)
        return "Dark";

    if (md == light)
        return "Light";

    return "System";
}

juce::Font Look::sans(float size, int weight) const {
    auto typeface = weight >= 700 ? bold : (weight >= 600 ? semibold : regular);
    return juce::Font(juce::FontOptions().withTypeface(typeface).withHeight(size));
}

juce::Font Look::mono(float size) const {
    return juce::Font(juce::FontOptions().withTypeface(monoFace).withHeight(size));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Small drawings
// ---------------------------------------------------------------------------------------------------------------------

// A check mark inside r: a short stroke down, a long one up.
void drawCheck(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness) {
    juce::Path p;
    p.startNewSubPath(r.getX() + r.getWidth() * 0.12f, r.getY() + r.getHeight() * 0.52f);
    p.lineTo(r.getX() + r.getWidth() * 0.40f, r.getY() + r.getHeight() * 0.80f);
    p.lineTo(r.getX() + r.getWidth() * 0.90f, r.getY() + r.getHeight() * 0.22f);

    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// An arrow to the right inside r (as in "Update 1.3.5 -> 1.4.0").
void drawArrowRight(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float y = r.getCentreY();
    const float x0 = r.getX() + 1;
    const float x1 = r.getRight() - 1;
    const float head = r.getHeight() * 0.28f;

    juce::Path p;
    p.startNewSubPath(x0, y); // the shaft
    p.lineTo(x1, y);
    p.startNewSubPath(x1 - head, y - head); // the head
    p.lineTo(x1, y);
    p.lineTo(x1 - head, y + head);

    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// The round refresh arrow: an open circle with an arrow head at its open end (top right).
void drawRefresh(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const auto box = r.reduced(r.getWidth() * 0.18f);
    const float cx = box.getCentreX();
    const float cy = box.getCentreY();
    const float radius = box.getWidth() * 0.5f;
    const float pi = juce::MathConstants<float>::pi;

    juce::Path arc;
    arc.addCentredArc(cx, cy, radius, radius, 0.0f, pi * 0.25f, pi * 1.85f, true);

    g.setColour(c);
    g.strokePath(arc, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // the arrow head at the open end
    const float angle = pi * 0.25f;
    const juce::Point<float> tip(cx + radius * std::sin(angle), cy - radius * std::cos(angle));

    juce::Path head;
    head.addTriangle(tip.x + 3.6f, tip.y - 3.2f, tip.x + 2.6f, tip.y + 3.4f, tip.x - 3.4f, tip.y + 0.2f);
    g.fillPath(head);
}

} // namespace q
