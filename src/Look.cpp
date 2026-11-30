// See Look.h.
#include "Look.h"
#include "Util.h"
#include "QData.h"

namespace q {

static juce::Typeface::Ptr face(const char* data, int size) { return juce::Typeface::createSystemTypefaceFor(data, (size_t)size); }

Look& Look::get() { static Look l; return l; }

Look::Look() {
    regular  = face(QData::MulishRegular_ttf, QData::MulishRegular_ttfSize);
    semibold = face(QData::MulishSemiBold_ttf, QData::MulishSemiBold_ttfSize);
    bold     = face(QData::MulishBold_ttf, QData::MulishBold_ttfSize);
    monoFace = face(QData::RedHatMonoMedium_ttf, QData::RedHatMonoMedium_ttfSize);
    qIconDrawable = juce::Drawable::createFromImageData(QData::Collector_icon_svg, (size_t)QData::Collector_icon_svgSize);
    logoLight = juce::ImageFileFormat::loadFrom(QData::logo_png, (size_t)QData::logo_pngSize);
    logoDark  = juce::ImageFileFormat::loadFrom(QData::logodark_png, (size_t)QData::logodark_pngSize);

    // the colors of the tools (OLAAF, Ahh!, Alfred, Binocular): white and near-black, dmajorsound blue,
    // the light red of the update note
    lightPal = { juce::Colour(0xffffffff), juce::Colour(0xff1b1c1f), juce::Colour(0xff767881), juce::Colour(0xffe4e5e8),
                 juce::Colour(0xff4a90d9), juce::Colour(0xfff06e6e), juce::Colour(0xffd9534f), juce::Colour(0xff2f9a62),
                 juce::Colour(0xffe9eaed) };
    darkPal  = { juce::Colour(0xff1c1d21), juce::Colour(0xffececee), juce::Colour(0xff9496a0), juce::Colour(0xff33353b),
                 juce::Colour(0xff5a9fe6), juce::Colour(0xfff06e6e), juce::Colour(0xffef7a74), juce::Colour(0xff4cc48a),
                 juce::Colour(0xff33353b) };
    md = (Mode)juce::jlimit(0, 2, settings().getIntValue("look", 0));
}

void Look::setMode(Mode m) { md = m; settings().setValue("look", (int)m); settings().saveIfNeeded(); }

bool Look::isDark() const {
    if (md == dark) return true;
    if (md == light) return false;
    return juce::Desktop::getInstance().isDarkModeActive();
}

juce::String Look::modeName() const { return md == dark ? "Dark" : md == light ? "Light" : "System"; }

juce::Font Look::sans(float size, int weight) const {
    auto tf = weight >= 700 ? bold : weight >= 600 ? semibold : regular;
    return juce::Font(juce::FontOptions().withTypeface(tf).withHeight(size));
}

juce::Font Look::mono(float size) const { return juce::Font(juce::FontOptions().withTypeface(monoFace).withHeight(size)); }

void drawCheck(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness) {
    juce::Path p;
    p.startNewSubPath(r.getX() + r.getWidth() * 0.12f, r.getY() + r.getHeight() * 0.52f);
    p.lineTo(r.getX() + r.getWidth() * 0.40f, r.getY() + r.getHeight() * 0.80f);
    p.lineTo(r.getX() + r.getWidth() * 0.90f, r.getY() + r.getHeight() * 0.22f);
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawArrowRight(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float y = r.getCentreY(), x0 = r.getX() + 1, x1 = r.getRight() - 1, h = r.getHeight() * 0.28f;
    juce::Path p;
    p.startNewSubPath(x0, y); p.lineTo(x1, y);
    p.startNewSubPath(x1 - h, y - h); p.lineTo(x1, y); p.lineTo(x1 - h, y + h);
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawRefresh(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const auto b = r.reduced(r.getWidth() * 0.18f);
    const float cx = b.getCentreX(), cy = b.getCentreY(), rad = b.getWidth() * 0.5f;
    juce::Path p;
    p.addCentredArc(cx, cy, rad, rad, 0.0f, juce::MathConstants<float>::pi * 0.25f, juce::MathConstants<float>::pi * 1.85f, true);
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // the arrow head at the open end (top right)
    const float a = juce::MathConstants<float>::pi * 0.25f;
    const juce::Point<float> tip(cx + rad * std::sin(a), cy - rad * std::cos(a));
    juce::Path head;
    head.addTriangle(tip.x + 3.6f, tip.y - 3.2f, tip.x + 2.6f, tip.y + 3.4f, tip.x - 3.4f, tip.y + 0.2f);
    g.fillPath(head);
}

} // namespace q
