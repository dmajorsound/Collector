// =====================================================================================================================
//  MainPaint.cpp - draws Collector's window (see MainComponent.h)
//
//  Where things are is worked out in MainComponent::layout(); here they are only drawn. Colors and fonts come from
//  Look; arrows and check marks are drawn there too (the fonts have none).
//
//  The order in this file:
//    what a row says - the whole window - header - the big update message - tools - formats and extras - action bar -
//    footer
// =====================================================================================================================

#include "MainComponent.h"
#include "ErrorLog.h"
#include "Look.h"
#include "MainSizes.h"
#include "Util.h"

namespace q {

using Justify = juce::Justification;
using Box = juce::Rectangle<float>;

// "42%" for a progress of 0..1 (below 0: the size isn't known yet).
static juce::String percentText(double progress) {
    return juce::String(juce::roundToInt(juce::jmax(0.0, progress) * 100)) + "%";
}

// One line of text that starts at x, exactly as wide as it needs to be (width: from textWidth).
static void drawLine(juce::Graphics& g, const juce::String& text, float x, float y, float width, float height) {
    g.drawText(text, Box(x, y, width + 2, height), Justify::centredLeft, false);
}

// ---------------------------------------------------------------------------------------------------------------------
//  What a row says
//
//  While a run goes on: the run's status. Otherwise, from top to bottom, the first that applies: GitHub hasn't
//  answered yet - no release - no installer for this system - still looking at the computer - not installed -
//  installed without a known version - an update is out - up to date.
// ---------------------------------------------------------------------------------------------------------------------

const ItemStatus* MainComponent::runStatusOf(const ToolDef& t) const {
    const auto it = runStatus.find(t.id);
    return it == runStatus.end() ? nullptr : &it->second;
}

MainComponent::RowState MainComponent::runRowState(const ToolDef& t) const {
    const auto& p = Look::get().pal();
    RowState s;
    s.statusColour = p.sub;

    const auto* step = runStatusOf(t);
    if (step == nullptr) {
        s.status = "Not part of this run";
        return s;
    }

    switch (step->phase) {
        case ItemStatus::waiting:
            s.status = step->progress >= 1.0 ? "Downloaded, waiting" : "Waiting";
            break;
        case ItemStatus::downloading:
            s.status = utf8("Downloading \xe2\x80\xa6");
            if (step->progress >= 0)
                s.status << " " << percentText(step->progress);
            break;
        case ItemStatus::installing:
            s.status = utf8("Installing \xe2\x80\xa6");
            s.statusColour = p.accent;
            break;
        case ItemStatus::done:
            s.status = "Done";
            s.statusColour = p.green;
            s.check = true;
            break;
        case ItemStatus::failed:
            s.status = step->note.isNotEmpty() ? step->note : juce::String("Didn't work");
            s.statusColour = p.redText;
            break;
        case ItemStatus::cancelled:
            s.status = "Cancelled";
            break;
    }

    return s;
}

MainComponent::RowState MainComponent::rowState(const ToolDef& t) const {
    if (mode != picking)
        return runRowState(t);

    const auto& p = Look::get().pal();
    RowState s;
    s.statusColour = p.sub;

    // ---- the newest release ----
    const auto& releases = model.catalog().releases;
    const auto release = releases.find(t.id);

    if (release == releases.end() || release->second.state == Release::asking) {
        s.status = utf8("Asking GitHub \xe2\x80\xa6");
        return s;
    }
    if (!release->second.isFound()) {
        s.status = release->second.error == "no release" ? "No release yet" : "No answer from GitHub";
        return s;
    }
    if (release->second.asset.isEmpty()) {
        s.status = "No installer for this system";
        return s;
    }
    s.selectable = true;

    // ---- what is on this computer ----
    const auto* info = model.installedInfo(t.id);

    if (model.isDetecting() || info == nullptr) {
        s.status = utf8("Checking \xe2\x80\xa6");
    } else if (!info->present) {
        s.status = "Not installed";
        s.statusColour = p.accent;
    } else if (info->version.isEmpty()) {
        s.status = "Installed";
    } else if (newer(release->second.tag, info->version)) {
        s.status = "Update";
        s.statusColour = p.redText;
        s.from = versionText(info->version);
        s.to = versionText(release->second.tag);
    } else {
        s.status = "Up to date";
        s.statusColour = p.green;
        s.check = true;
    }

    return s;
}

// "Installed 1.3.5 · VST3, AU, CLAP" / "Not on this computer"
juce::String MainComponent::installedText(const ToolDef& t) const {
    const auto* info = model.installedInfo(t.id);

    if (model.isDetecting() || info == nullptr)
        return utf8("Looking for it on this computer \xe2\x80\xa6");
    if (!info->present)
        return "Not on this computer";

    juce::String text = "Installed ";
    text << (info->version.isNotEmpty() ? shownVersion(info->version) : juce::String("(version unknown)"));

    juce::StringArray labels;
    for (auto& f : info->formats)
        labels.add(formatLabel(f));
    if (!labels.isEmpty())
        text << utf8(" \xc2\xb7 ") << labels.joinIntoString(", ");

    return text;
}

// ---------------------------------------------------------------------------------------------------------------------
//  The whole window
// ---------------------------------------------------------------------------------------------------------------------

// Sections outside the part that has to be drawn again are skipped (see timerCallback).
void MainComponent::paint(juce::Graphics& g) {
    g.fillAll(Look::get().pal().bg);

    const auto needed = [&g](int y, int height) {
        return y >= 0 && g.clipRegionIntersects({ 0, y, W, height });
    };

    if (needed(0, HEADER))
        paintHeader(g);
    if (needed(places.banner, UPDATE_BOX))
        paintBanner(g, places.banner);

    if (needed(places.tools, SECTION)) {
        paintSectionTitle(g, "Tools", places.tools);
        if (mode == picking && !model.isDetecting())
            paintOverview(g, places.tools);
    }
    for (int i = 0; i < (int)model.tools().size(); i++)
        if (needed(places.rowTop(i), ROW))
            paintRow(g, i);

    if (needed(places.problem, PROBLEM))
        paintProblem(g, places.problem);
    if (needed(places.formats, SECTION + CHIPS))
        paintFormats(g, places.formats);
    if (needed(places.extras, places.action - places.extras))
        paintExtras(g, places.extras);
    if (needed(places.runNote, RUN_NOTE))
        paintRunNote(g, places.runNote);

    if (needed(places.action, ACTION))
        paintActionBar(g, places.action);
    if (needed(places.footer, FOOTER))
        paintFooter(g, places.footer);
}

// Header: Collector icon, name, what it does, the refresh arrow, the dmajorsound logo.
void MainComponent::paintHeader(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();

    if (auto* icon = L.qIcon())
        icon->drawWithin(g, { (float)PAD, 16, 42, 42 }, juce::RectanglePlacement::centred, 1.0f);

    g.setColour(p.ink);
    g.setFont(L.sans(21.0f, 700));
    g.drawText("Collector", PAD + 56, 15, 300, 26, Justify::centredLeft, false);
    g.setColour(p.sub);
    g.setFont(L.sans(12.5f));
    g.drawText("dmajor tools in one place.", PAD + 56, 40, 330, 18, Justify::centredLeft, false);

    if (const auto logo = L.logo(); logo.isValid())
        g.drawImage(logo, headerLogoBox(), juce::RectanglePlacement::centred);

    const bool canRefresh = mode != running && !offline;
    const auto arrow = isHovered(refresh) && canRefresh ? p.ink : p.sub;
    drawRefresh(g, refreshBox().toFloat(), arrow.withMultipliedAlpha(canRefresh ? 1.0f : 0.4f));

    g.setColour(p.line);
    g.fillRect(0, HEADER - 1, W, 1);
}

// A section's title ("Tools", "Plug-in formats", "Extras").
void MainComponent::paintSectionTitle(juce::Graphics& g, const juce::String& title, int y) {
    const auto& L = Look::get();
    g.setColour(L.pal().sub);
    g.setFont(L.sans(11.5f, 700));
    g.drawText(title, PAD, y + 12, 200, 16, Justify::centredLeft, false);
}

// ---------------------------------------------------------------------------------------------------------------------
//  The big update message (Collector itself has a newer version)
// ---------------------------------------------------------------------------------------------------------------------

void MainComponent::paintBanner(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const juce::Rectangle<int> r(PAD, y + 16, W - 2 * PAD, UPDATE_BOX - 16);
    const auto box = r.toFloat();

    // light: white with a blue frame (no tinted surfaces); dark: a little lighter than the window
    // (Bernd's look rule: light mode is white - never gray or beige surfaces.)
    if (L.isDark()) {
        g.setColour(p.accent.withAlpha(0.12f));
        g.fillRoundedRectangle(box, 12.0f);
    }
    g.setColour(p.accent);
    g.drawRoundedRectangle(box.reduced(0.75f), 12.0f, 1.5f);

    if (auto* icon = L.qIcon())
        icon->drawWithin(g, { box.getX() + 16, box.getY() + 18, 44, 44 }, juce::RectanglePlacement::centred, 1.0f);

    // ---- title and one line of text: what is going on ----
    const auto state = self->state();
    const juce::String version = shownVersion(self->tag());
    juce::String title, body;

    switch (state) {
        case SelfUpdate::downloading:
            title = "Updating Collector to " + version + utf8(" \xe2\x80\xa6");
            body =
                "Downloading " + percentText(self->progress()) + ". Collector starts again by itself when it's done.";
            break;
        case SelfUpdate::installing:
            title = "Updating Collector to " + version + utf8(" \xe2\x80\xa6");
            body = "Putting the new Collector in place. See you in a second.";
            break;
        case SelfUpdate::failed:
            title = "The update didn't work";
            body = "Reason: " + self->error() + ". Try again, or get it from the release page.";
            break;
        case SelfUpdate::newerOut:
        case SelfUpdate::asking:
        case SelfUpdate::upToDate: // (these two never get here, see showBanner)
            title = "Good news: Collector " + version + " is here!";
            body = "One click and Collector updates itself and starts again. Your tools stay as they are.";
            break;
    }

    const int textX = r.getX() + 16 + 56, textW = r.getWidth() - 16 - 56 - 16;
    g.setColour(p.ink);
    g.setFont(L.sans(18.0f, 700));
    g.drawText(title, textX, r.getY() + 12, textW, 24, Justify::centredLeft, true);
    g.setColour(p.ink.withAlpha(0.8f));
    g.setFont(L.sans(13.0f));
    g.drawFittedText(body, textX, r.getY() + 36, textW, 18, Justify::centredLeft, 1, 0.9f);

    // ---- What's new, Later, Update now - or a progress bar while it works ----
    if (const auto* h = findHit(bannerNotes)) {
        g.setColour(isHovered(bannerNotes) ? p.ink : p.accent);
        g.setFont(L.sans(13.0f, 600));
        g.drawText("What's new", h->r, Justify::centredLeft, false);
    }
    if (const auto* h = findHit(bannerLater)) {
        g.setColour(isHovered(bannerLater) ? p.ink : p.sub);
        g.setFont(L.sans(14.0f, 600));
        g.drawText("Later", h->r, Justify::centred, false);
    }

    const auto place = updateButtonBox(y);
    if (self->isWorking())
        drawProgressBar(g, place.toFloat().withSizeKeepingCentre((float)place.getWidth(), 6),
                        state == SelfUpdate::installing ? 1.0 : self->progress(), p.accent);
    else
        drawButton(g, place, state == SelfUpdate::failed ? "Try again" : "Update now",
                   { true, isHovered(bannerUpdate) });
}

// ---------------------------------------------------------------------------------------------------------------------
//  The tools
// ---------------------------------------------------------------------------------------------------------------------

// "2 installed · 1 up to date · 1 update" at the right, above the rows. Without any answer from GitHub, only what is
// installed can be told.
// (2026-12-08, bug "No answer from GitHub", Collector 1.3: no "up to date" claims and no update counts without an
// answer from GitHub.)
void MainComponent::paintOverview(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto o = model.overview();

    struct Part {
        juce::String text;
        juce::Colour colour;
        bool dot = false; // the red dot before it
    };
    const Part separator{ utf8("   \xc2\xb7   "), p.sub };
    std::vector<Part> parts{ { juce::String(o.installed) + " installed", p.ink } };

    if (o.anyReleaseKnown) {
        parts.push_back(separator);
        parts.push_back({ juce::String(o.upToDate) + " up to date", o.upToDate > 0 ? p.green : p.sub });
        parts.push_back(separator);
        parts.push_back({ juce::String(o.updates) + (o.updates == 1 ? " update" : " updates"),
                          o.updates > 0 ? p.redText : p.sub, o.updates > 0 });
    }

    // drawn from the right edge to the left
    const auto font = L.sans(11.5f, 700);
    const float textY = (float)y + 12;
    float x = (float)(W - PAD);
    g.setFont(font);

    for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
        const float width = textWidth(font, part->text);
        x -= width;
        g.setColour(part->colour);
        drawLine(g, part->text, x, textY, width, 16);

        if (part->dot) {
            drawDot(g, x - 11, textY + 4.5f);
            x -= 12;
        }
    }
}

// One tool's tile: icon, name and what it does, what is installed here, newest version and status, checkbox or bar.
void MainComponent::paintRow(juce::Graphics& g, int i) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto& t = model.tools()[(size_t)i];
    const auto s = rowState(t);

    // The tile: a rounded frame 10 px outside the content, 3 px air above and below. Its color tells the state at a
    // glance: green = installed and up to date, red = an update is out, a thin gray line = not on this computer.
    const int y = places.rowTop(i) + 3;
    const auto mark = model.markOf(t);
    const auto markColour = mark == Model::Mark::installed ? p.green : mark == Model::Mark::update ? p.redText : p.line;
    const Box tile((float)(PAD - 10), (float)y, (float)(W - 2 * PAD + 20), (float)(ROW - 6));

    // a light highlight under the mouse (inside the tile)
    if (isHovered(row, i) && s.selectable) {
        g.setColour(p.accent.withAlpha(L.isDark() ? 0.08f : 0.05f));
        g.fillRoundedRectangle(tile, 8.0f);
    }
    g.setColour(markColour);
    g.drawRoundedRectangle(tile.reduced(0.75f), 8.0f, mark == Model::Mark::plain ? 1.0f : 1.5f);

    // ---- the icon (a gray square until a new tool's icon has come in) ----
    const Box iconBox((float)PAD, (float)y + 11.0f, 34.0f, 34.0f);
    const auto& icons = model.catalog().icons;
    if (const auto icon = icons.find(t.id); icon != icons.end() && icon->second.isValid()) {
        g.drawImage(icon->second, iconBox, juce::RectanglePlacement::centred);
    } else {
        g.setColour(p.line);
        g.fillRoundedRectangle(iconBox, 8.0f);
    }

    // ---- line 1: the name - and right after it, in gray, what the tool does ----
    const int textX = PAD + 34 + 12;
    const int right = W - PAD - CHECK_COL - 12;       // the version column ends here
    const float textW = (float)(right - 125 - textX); // (line 1 right: only "newest x.y")

    const auto nameFont = L.sans(15.0f, 700);
    const float nameW = juce::jmin(textW, textWidth(nameFont, t.name) + 2);
    g.setColour(p.ink);
    g.setFont(nameFont);
    g.drawText(t.name, Box((float)textX, (float)y + 9, nameW, 20), Justify::centredLeft, true);
    g.setColour(p.sub);
    g.setFont(L.sans(12.5f));
    g.drawText(t.what, Box((float)textX + nameW + 8, (float)y + 10, textW - nameW - 8, 20), Justify::centredLeft, true);

    // ---- line 2: what is installed on this computer, in the color of the frame ----
    const auto* info = model.installedInfo(t.id);
    const bool present = !model.isDetecting() && info != nullptr && info->present;
    g.setColour(present ? markColour : p.sub);
    g.drawText(installedText(t), textX, y + 29, (int)textW + 40, 17, Justify::centredLeft, true);

    // ---- right: the newest version, below it the status ----
    const auto* release = model.catalog().foundRelease(t.id);
    const juce::String newest = versionText(release != nullptr ? release->tag : juce::String());
    const auto newestFont = L.mono(13.0f);
    const float newestW = textWidth(newestFont, newest) + 2;
    g.setColour(p.ink);
    g.setFont(newestFont);
    g.drawText(newest, Box((float)right - newestW, (float)y + 10, newestW, 18), Justify::centredRight, false);

    if (mode == picking && release != nullptr) {
        g.setColour(p.sub);
        g.setFont(L.sans(11.5f));
        g.drawText("newest", Box((float)right - newestW - 60, (float)y + 10, 54, 18), Justify::centredRight, false);
    }

    paintRowStatus(g, s, y + 29);

    // ---- the right column: checkbox while picking, progress bar while running ----
    const auto column = checkColumn(places.rowTop(i)).toFloat();
    if (mode == picking)
        drawCheckbox(g, { column.getRight() - 19, column.getCentreY() - 9.5f, 19, 19 },
                     model.isPicked(t) && s.selectable, s.selectable);
    else if (const auto* status = runStatusOf(t))
        paintRowBar(g, *status, column);
}

// A row's status, right-aligned under the newest version.
void MainComponent::paintRowStatus(juce::Graphics& g, const RowState& s, int y) {
    const float right = (float)(W - PAD - CHECK_COL - 12);
    const float top = (float)y;
    const auto font = Look::get().sans(12.0f, 600);
    g.setFont(font);
    g.setColour(s.statusColour);

    if (s.to.isNotEmpty()) {
        // red dot, "Update 1.3.5 -> 1.4.0" with a drawn arrow (the fonts have none)
        const juce::String before = s.status + " " + s.from;
        const float toW = textWidth(font, s.to);
        const float beforeW = textWidth(font, before);

        float x = right - toW;
        drawLine(g, s.to, x, top, toW, 17);
        x -= 18;
        drawArrowRight(g, { x + 3, top + 3, 12, 11 }, s.statusColour);
        x -= beforeW + 2;
        drawLine(g, before, x, top, beforeW, 17);
        drawDot(g, x - 12, top + 5.5f);
        return;
    }

    // any other status, with a check mark when it says done / up to date
    const float textX = (float)(PAD + 34 + 12);
    const float width = textWidth(font, s.status);
    const float shownW = juce::jmin(width + 2, right - textX - 120); // (a long error is cut off)
    g.drawText(s.status, Box(right - shownW, top, shownW, 17), Justify::centredRight, true);
    if (s.check)
        drawCheck(g, { right - width - 18, top + 3, 12, 11 }, s.statusColour, 1.6f);
}

// The progress bar of a tool in a run.
void MainComponent::paintRowBar(juce::Graphics& g, const ItemStatus& status, juce::Rectangle<float> column) {
    const auto& p = Look::get().pal();

    // how full it is: the download's progress, full from then on, empty when it failed
    double amount = 0.0;
    switch (status.phase) {
        case ItemStatus::waiting: // (1 = downloaded, waiting for the installers)
        case ItemStatus::downloading:
            amount = status.progress;
            break;
        case ItemStatus::installing:
        case ItemStatus::done:
            amount = 1.0;
            break;
        case ItemStatus::failed:
        case ItemStatus::cancelled:
            break;
    }

    const Box bar(column.getX(), column.getCentreY() - 3, column.getWidth(), 6);
    drawProgressBar(g, bar, amount, status.phase == ItemStatus::done ? p.green : p.accent);

    // a moving highlight: the installer is busy
    if (status.phase == ItemStatus::installing) {
        const float position = (float)((juce::Time::getMillisecondCounter() % 1200) / 1200.0);
        g.setColour(juce::Colours::white.withAlpha(0.45f));
        g.fillRoundedRectangle(bar.withWidth(16).withX(bar.getX() + (bar.getWidth() - 16) * position), 3);
    }
}

// The note when GitHub doesn't answer (gray when the versions from last time are shown, red when there are none).
void MainComponent::paintProblem(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    const bool soft = model.catalog().problemSoft;
    g.setColour(soft ? L.pal().sub : L.pal().redText);
    g.setFont(L.sans(12.5f, soft ? 400 : 600));
    g.drawFittedText(model.catalog().problem, PAD, y + 4, W - 2 * PAD, PROBLEM - 8, Justify::centredLeft, 2);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Formats and extras
// ---------------------------------------------------------------------------------------------------------------------

// Plug-in formats: one choice for all plug-ins.
void MainComponent::paintFormats(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    paintSectionTitle(g, "Plug-in formats", y);

    const auto formats = Model::formatsHere();
    int textX = PAD;

    for (int i = 0; i < formats.size(); i++) {
        const auto chipBox = findHit(chip, i)->r;
        const bool on = model.isFormatOn(formats[i]);

        // on: blue outline and a light blue fill; off: a gray outline
        g.setColour(on ? p.accent : p.line);
        g.drawRoundedRectangle(chipBox.toFloat().reduced(0.6f), 7.0f, 1.2f);
        if (on) {
            g.setColour(p.accent.withAlpha(L.isDark() ? 0.14f : 0.07f));
            g.fillRoundedRectangle(chipBox.toFloat().reduced(1.0f), 6.5f);
        }
        g.setColour(on ? p.accent : p.sub);
        g.setFont(L.sans(12.5f, 700));
        g.drawText(formatLabel(formats[i]), chipBox, Justify::centred, false);
        textX = chipBox.getRight() + 12;
    }

    // right of the chips: which tools are plug-ins ("for Ahh!, Alfred, Binocular")
    juce::StringArray plugins;
    for (auto& t : model.tools())
        if (t.isPlugin())
            plugins.add(t.name);
    g.setColour(p.sub);
    g.setFont(L.sans(12.0f));
    g.drawText("for " + plugins.joinIntoString(", "), textX, y + SECTION + 4, W - PAD - textX, 26, Justify::centredLeft,
               true);
}

// An extra's title; for the old Roomservice with the formats that were found ("found: VST3, AU").
juce::String MainComponent::extraTitle(const ExtraDef& x) const {
    if (x.id != "roomservice")
        return x.title;

    juce::StringArray kinds;
    for (auto& f : model.oldRoomservice())
        kinds.addIfNotAlreadyThere(f.hasFileExtension("component") ? juce::String("AU")
                                                                   : f.getFileExtension().substring(1).toUpperCase());
    return x.title + "  (found: " + kinds.joinIntoString(", ") + ")";
}

// Extras: a checkbox, the title, the download size on the right.
void MainComponent::paintExtras(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    paintSectionTitle(g, "Extras", y);
    y += SECTION;

    for (auto* x : model.shownExtras()) {
        drawCheckbox(g, { (float)PAD, (float)y + 6.0f, 18, 18 }, model.isExtraOn(x->id), true);

        g.setColour(p.ink);
        g.setFont(L.sans(13.5f));
        g.drawText(extraTitle(*x), PAD + 30, y, W - 2 * PAD - 30 - 110, EXTRA, Justify::centredLeft, true);

        g.setColour(p.sub);
        g.setFont(L.mono(12.0f));
        g.drawText(x->size, W - PAD - 110, y, 110, EXTRA, Justify::centredRight, false);
        y += EXTRA;
    }
}

// While installing and after: one line under the rows.
void MainComponent::paintRunNote(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    g.setColour(L.pal().sub);
    g.setFont(L.sans(13.0f));
    g.drawText(mode == running ? "Quit your DAW first. Collector installs one tool after the other." : doneLine, PAD,
               y + 6, W - 2 * PAD, 30, Justify::centredLeft, true);
}

// ---------------------------------------------------------------------------------------------------------------------
//  The action bar: the hint on the left, the button on the right
// ---------------------------------------------------------------------------------------------------------------------

// The text left of the button: what the mouse points at - otherwise the run's line, the download size, or what could
// be done.
juce::String MainComponent::actionText() const {
    if (const auto* h = findHit(hoverKind, hoverIndex))
        if (const auto hint = hintFor(*h); hint.isNotEmpty())
            return hint;

    if (mode == running)
        return runLine;
    if (mode == finished)
        return {};

    if (model.pickedCount() > 0) {
        const double mb = (double)model.pickedBytes() / (1024.0 * 1024.0);
        return "Download about " + juce::String(juce::jmax(1, juce::roundToInt(mb))) +
               utf8(" MB \xc2\xb7 needs internet");
    }
    if (model.isDetecting() || model.catalog().loading)
        return {};

    // Nothing is ticked (as when Collector opens): say what could be done. "Up to date" only when GitHub told us the
    // newest versions.
    const auto o = model.overview();
    if (o.updates > 0)
        return (o.updates == 1 ? juce::String("1 update is out") : juce::String(o.updates) + " updates are out") +
               ". Tick what you want to install.";
    if (o.missing > 0)
        return "Tick the tools you want to install.";
    if (o.allReleasesKnown)
        return "Everything is up to date.";

    return {};
}

void MainComponent::paintActionBar(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    const auto& p = L.pal();

    g.setColour(p.line);
    g.fillRect(0, y, W, 1);

    g.setColour(p.sub);
    g.setFont(L.sans(12.0f));
    g.drawFittedText(actionText(), PAD, y + 8, W - 2 * PAD - 186, ACTION - 16, Justify::centredLeft, 3, 1.0f);

    // the button: Install (blue) / Cancel (outline) / Done
    const auto box = findHit(button)->r;
    if (mode == running) {
        drawButton(g, box, "Cancel", { false });
    } else if (mode == finished) {
        drawButton(g, box, "Done", { true, isHovered(button) });
    } else {
        const int n = model.pickedCount();
        const juce::String label = n == 1                       ? juce::String("Install 1 item")
                                   : n > 1                      ? "Install " + juce::String(n) + " items"
                                   : model.removesRoomservice() ? juce::String("Remove Roomservice")
                                                                : juce::String("Nothing to install");
        drawButton(g, box, label, { true, isHovered(button), n > 0 || model.removesRoomservice() });
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The footer every dmajorsound tool has: "Log", version and "developed with AI assistance" on the left, Collector's
//  own update note and dmajorsound.com on the right
// ---------------------------------------------------------------------------------------------------------------------

// Collector's own update note, exactly like in the tools.
juce::String MainComponent::selfNoteText() const {
    if (!self)
        return {};

    const juce::String version = shownVersion(self->tag());
    switch (self->state()) {
        case SelfUpdate::newerOut:
            return version + " is out";
        case SelfUpdate::downloading:
            return "Downloading " + version + utf8(" \xe2\x80\xa6 ") + percentText(self->progress());
        case SelfUpdate::installing:
            return "Installing " + version + utf8(" \xe2\x80\xa6");
        case SelfUpdate::failed:
            return "Update failed";
        case SelfUpdate::asking:
        case SelfUpdate::upToDate:
            break;
    }

    return {};
}

void MainComponent::paintFooter(juce::Graphics& g, int y) {
    const auto& p = Look::get().pal();
    const auto font = footerFont();
    const float top = (float)y;
    const float textY = top + 1, textH = (float)FOOTER - 1;
    const float dotY = (float)(y + FOOTER / 2) - 3.5f;

    g.setColour(p.line);
    g.fillRect(0, y, W, 1);

    // "Log" at the very left, only when the log has something in it. After a serious problem the user hasn't looked
    // at: a red dot and red text (the dot blinks for a few seconds, then stays still). Otherwise quiet gray text.
    // Why here (2026-12-14, Bernd's wish, Collector 1.6): he asked for a log that blinks "bottom left next to the
    // logo". The dmajorsound logo sits top right in Collector, so it went to the very left of the footer, before the
    // version - agreed with Bernd before it was built.
    if (findHit(logNote) != nullptr) {
        const bool alert = ErrorLog::get().hasUnseen();
        if (alert && (blinkOn || !logBlinking()))
            drawDot(g, (float)PAD, dotY);

        g.setFont(footerLogFont());
        g.setColour(alert ? p.redText : isHovered(logNote) ? p.ink : p.sub);
        drawLine(g, "Log", (float)PAD + (alert ? 12.0f : 0.0f), textY, textWidth(footerLogFont(), "Log"), textH);

        // a thin line between "Log" and the version
        g.setColour(p.line);
        g.fillRect(places.version - 11, top + 11, 1.0f, (float)FOOTER - 21);
    }

    g.setFont(font);
    g.setColour(p.sub);
    g.drawText("V " Q_VERSION_SHOWN " - developed with AI assistance", Box(places.version, textY, 300, textH),
               Justify::centredLeft, false);

    // dmajorsound.com at the right edge (the logo sits in the header, top right - only once)
    // (2026-11-30, commit a95837d: logo only in the header, not in the footer; "Dedicated to sound." moved from here to
    // the window's title bar, 05cc7a1.)
    g.setColour(isHovered(site) ? p.ink : p.sub);
    drawLine(g, "dmajorsound.com", places.siteText, textY, textWidth(font, "dmajorsound.com"), textH);

    // Collector's own update note, left of it. The dot: a ring while it works, filled and blinking while it waits for a
    // click, still when it failed.
    if (findHit(updateNote) != nullptr) {
        const juce::String note = selfNoteText();
        g.setColour(p.redText);
        drawLine(g, note, places.selfNote, textY, textWidth(font, note), textH);

        const Box dot(places.selfNote - 12, dotY, 7, 7);
        if (self->isWorking()) {
            g.setColour(p.red);
            g.drawEllipse(dot.expanded(0.5f), 1.4f);
        } else if (blinkOn || self->state() == SelfUpdate::failed) {
            drawDot(g, dot.getX(), dot.getY());
        }
    }
}

} // namespace q
