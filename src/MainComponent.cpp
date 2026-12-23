// =====================================================================================================================
//  MainComponent.cpp - Collector's one window (see MainComponent.h)
//
//  Layout and colors follow the approved mockup (Collector app mockup, 2026-11-29). Colors and fonts come from Look;
//  arrows and check marks are drawn there too (the fonts have none).
//
//  The order in this file:
//    sizes and small helpers - the detector thread - setup - layout - what a row says - painting - hints - mouse -
//    menus - starting a run - the big update message - the timer
// =====================================================================================================================

#include "MainComponent.h"
#include "Look.h"
#include "Util.h"
#include "Net.h"
#include "ErrorLog.h"
#include "LogView.h"

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Sizes (logical pixels) and small helpers
// ---------------------------------------------------------------------------------------------------------------------

static constexpr int W = 620, // window width
    PAD = 20,                 // margin left and right
    HEADER = 74,              // the header with icon, name and logo
    SECTION = 32,             // a section title ("Tools", "Plug-in formats", "Extras")
    ROW = 62,                 // one tool (its tile is 56 high, with 3 px air above and below)
    CHIPS = 36,               // the line of format chips
    EXTRA = 30,               // one extra
    ACTION = 64,              // the action bar with the Install button
    FOOTER = 34,              // the footer
    BANNER = 40,              // the note under the rows when GitHub doesn't answer
    CHECK_COL = 70,           // the right column of a row (checkbox or progress bar)
    UPDATE_BOX = 124;         // the big update message under the header

// the dmajorsound logo top right in the header (36 high, like in the installers), and the refresh arrow left of it
static juce::Rectangle<float> headerLogoBox() {
    const auto logo = Look::get().logo();
    const float h = 36.0f;
    const float w = logo.isValid() ? h * (float)logo.getWidth() / (float)logo.getHeight() : 0.0f; // (keeps its shape)

    return { (float)(W - PAD) - w, (float)(HEADER - h) / 2.0f, w, h };
}

static juce::Rectangle<int> refreshBox() {
    return { (int)headerLogoBox().getX() - 24 - 28, 23, 28, 28 };
}

// A tool's version as shown: "1.4.0", "0.52 beta" - or a dash when there is none.
static juce::String verText(const juce::String& v) {
    return v.isEmpty() ? juce::String(juce::String(juce::CharPointer_UTF8("\xe2\x80\x93"))) : shownVersion(v);
}

// A format's name on its chip: "vst3" -> "VST3".
static juce::String formatLabel(const juce::String& f) {
    return f == "vst3" ? "VST3" : f == "au" ? "AU" : f == "clap" ? "CLAP" : f.toUpperCase();
}

// What the hint line says when the mouse points at a format chip.
static juce::String formatHint(const juce::String& f) {
    if (f == "vst3")
        return "VST3: for Nuendo, Cubase, REAPER and most other DAWs.";
    if (f == "au")
        return "Audio Unit: for Logic Pro, GarageBand and other hosts that use Audio Units.";
    return "CLAP: for REAPER, Bitwig Studio and other DAWs that support CLAP.";
}

// ---------------------------------------------------------------------------------------------------------------------
//  The detector: a small thread that looks which tools are installed (reading receipts and the registry takes a
//  moment, so it doesn't happen on the message thread). It calls back with the result and ends.
// ---------------------------------------------------------------------------------------------------------------------

namespace {
struct Detector final : juce::Thread {
    Detector(std::vector<ToolDef> t,
             std::function<void(std::map<juce::String, InstalledInfo>, juce::Array<juce::File>)> done)
        : juce::Thread("Collector detect"), tools(std::move(t)), cb(std::move(done)) {
        startThread(juce::Thread::Priority::normal);
    }
    ~Detector() override { stopThread(20000); }
    void run() override {
        std::map<juce::String, InstalledInfo> r;
        for (auto& t : tools) {
            if (threadShouldExit())
                return;
            r[t.id] = detectInstalled(t);
        }

        auto old = findOldRoomservice();

        if (!threadShouldExit())
            cb(r, old);
    }

    std::vector<ToolDef> tools;
    std::function<void(std::map<juce::String, InstalledInfo>, juce::Array<juce::File>)> cb;
};
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
//  Setup
// ---------------------------------------------------------------------------------------------------------------------

MainComponent::MainComponent(bool off) : offline(off) {
    setOpaque(true);

    // picked formats and extras from last time (first start: all formats)
    // (2026-11-29, Q 1.0 concept: the formats are picked once for all plug-ins, not per tool.)
    const juce::String f = settings().getValue("formats", "vst3,au,clap");
    for (auto& x : juce::StringArray::fromTokens(f, ",", ""))
        if (x.isNotEmpty())
            formats.insert(x);

    // the workers: tool list and versions, Collector's own update, what is installed
    if (!offline) {
        catalog = std::make_unique<Catalog>();
        catalog->onChange = [this] {
            catalogChanged();
        };
        snap = catalog->snapshot();
        self = std::make_unique<SelfUpdate>();
        self->onChange = [this] {
            // a failed own update goes into the log once (until it is tried again)
            if (self->state() == SelfUpdate::failed && !selfFailLogged) {
                ErrorLog::get().add(ErrorLog::serious, "Collector's update to " + shownVersion(self->tag()) +
                                                           " didn't work: " + self->error());
                selfFailLogged = true;
            } else if (self->state() != SelfUpdate::failed) {
                selfFailLogged = false;
            }
            relayout();
        };
        self->onQuitForUpdate = [this] {
            if (onQuitForUpdate)
                onQuitForUpdate();
        };
        detect();
    }

    // the extras: their default, or what was picked last time
    for (auto& x : snap.extras)
        extrasOn[x.id] = x.byDefault;

    // (a saved choice wins over the default)
    for (auto& x : snap.extras)
        if (settings().containsKey("extra." + x.id))
            extrasOn[x.id] = settings().getBoolValue("extra." + x.id);

    // the Runner reports while it works ...
    runner.onChange = [this] {
        runStatus = runner.status();
        runLine = runner.current();
        repaint();
    };

    // ... and once at the end: count what worked, look at the computer again
    runner.onFinished = [this] {
        if (mode != running)
            return;

        mode = finished;
        runStatus = runner.status();

        int ok = 0, bad = 0;
        for (auto& [id, s] : runStatus) {
            if (s.phase == ItemStatus::done)
                ok++;
            else if (s.phase == ItemStatus::failed)
                bad++;
        }

        // every step that didn't work goes into the log as a serious problem: "Ahh! 1.5.5: download failed: ..."
        // (2026-12-14, Bernd's wish, Collector 1.6: app errors should light up a log that can be sent to support.)
        for (auto& [id, s] : runStatus) {
            if (s.phase != ItemStatus::failed)
                continue;
            juce::String name = id;
            for (auto& t : snap.tools)
                if (t.id == id)
                    name = t.name + " " + verText(snap.releases[t.id].tag);
            ErrorLog::get().add(ErrorLog::serious, name + ": " + (s.note.isNotEmpty() ? s.note : "didn't work"));
        }
        doneLine = bad == 0 ? (ok > 0 ? "All done. Rescan your plug-ins in your DAW." : "Nothing was changed.")
                            : juce::String(bad) + (bad == 1 ? " step didn't work." : " steps didn't work.") +
                                  " Details: click Log at the bottom left.";

        detect();

        // (a Windows uninstaller may still be finishing: look once more a little later)
        juce::WeakReference<MainComponent> weak(this);
        juce::Timer::callAfterDelay(6000, [weak] {
            if (weak != nullptr && !weak->runner.isRunning())
                weak->detect();
        });

        relayout();
    };

    // the log's dot in the footer follows the log
    ErrorLog::get().onChange = [this] {
        repaint();
    };

    // dark mode follows the system (unless the user picked a look); the timer moves blinking and progress
    juce::Desktop::getInstance().addDarkModeSettingListener(this);
    relayout();
    startTimer(100);
}

MainComponent::~MainComponent() {
    ErrorLog::get().onChange = nullptr;
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    stopTimer();
    detector.reset();
}

// (the Linux snapshot test only)
void MainComponent::setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, int m,
                                 const std::map<juce::String, ItemStatus>& run, const juce::String& line) {
    testMode = true;
#if JUCE_LINUX
    if (std::getenv("Q_TEST_UPDATE") != nullptr && !self)
        self = std::make_unique<SelfUpdate>();
#endif
    snap = s;
    installed = inst;
    detecting = false;
    for (auto& x : snap.extras)
        extrasOn[x.id] = x.byDefault;
    mode = (Mode)m;
    runStatus = run;
    runLine = line;
    if (mode == finished)
        doneLine = "1 step didn't work. Details: click Log at the bottom left.";
    runOrder.clear();
    for (auto& t : snap.tools)
        if (run.count(t.id))
            runOrder.push_back(t.id);
    recomputeDefaults();
    relayout();
}

// New tool list or versions from GitHub: new extras get their default, the rows their ticks.
void MainComponent::catalogChanged() {
    snap = catalog->snapshot();

    // GitHub doesn't answer: a quiet note in the log (it fixes itself, so no dot)
    // (2026-12-14, Bernd, Collector 1.6: small things like no connection or GitHub's limit go into the log quietly.)
    if (snap.problem.isNotEmpty() && snap.problem != lastProblem)
        ErrorLog::get().add(ErrorLog::note, snap.problem);
    lastProblem = snap.problem;

    for (auto& x : snap.extras)
        if (!extrasOn.count(x.id))
            extrasOn[x.id] = x.byDefault;
    recomputeDefaults();
    relayout();
}

// Looks (again) which tools are installed - in the background; the window updates when the answer is in.
void MainComponent::detect() {
    if (offline)
        return;

    detecting = installed.empty(); // ("Checking ..." only the first time - later the old state stays until then)
    detector.reset();              // (a detector that still runs is stopped first)

    detector = std::make_unique<Detector>(
        snap.tools, [w = juce::WeakReference<MainComponent>(this)](std::map<juce::String, InstalledInfo> r,
                                                                   juce::Array<juce::File> old) {
            juce::MessageManager::callAsync([w, r, old] {
                if (w == nullptr)
                    return;
                w->installed = r;
                w->oldRoomservice = old;
                w->detecting = false;
                w->recomputeDefaults();
                w->relayout();
            });
        });
}

// Nothing is ticked by itself: when Collector opens, no tool is picked. The colors of the tiles (green = installed,
// red = update) show what could be done; the user ticks what they want. A ticked row stays ticked through a refresh.
// Why (2026-12-14, Bernd's wish, Collector 1.7, PR #2): "nothing should be selected when the app opens". Until 1.6
// every tool that was missing or had an update was ticked by itself.
void MainComponent::recomputeDefaults() {
    for (auto& t : snap.tools)
        if (!touched.count(t.id))
            ticked[t.id] = false;
}

// Green, red or plain (see the header). "Installed" without a known version counts as installed: nothing to compare.
MainComponent::Mark MainComponent::markOf(const ToolDef& t) const {
    if (detecting)
        return Mark::plain;
    const auto it = installed.find(t.id);
    if (it == installed.end() || !it->second.present)
        return Mark::plain;
    const auto rit = snap.releases.find(t.id);
    if (rit != snap.releases.end() && rit->second.state == 1 && it->second.version.isNotEmpty() &&
        newer(rit->second.tag, it->second.version))
        return Mark::update;
    return Mark::installed;
}

// A tool can be installed when GitHub told its newest release and that release has an installer for this system.
bool MainComponent::actionable(const ToolDef& t) const {
    const auto it = snap.releases.find(t.id);
    return it != snap.releases.end() && it->second.state == 1 && it->second.asset.isNotEmpty();
}

// Windows has no Audio Units.
juce::StringArray MainComponent::formatsHere() const {
#if JUCE_WINDOWS
    return { "vst3", "clap" };
#else
    return { "vst3", "au", "clap" };
#endif
}

// The extras worth showing: "remove the old Roomservice" only when one is there, a tool's extra only when the tool is.
// (2026-11-29, Q 1.0 concept: the Roomservice line is shown only when an old Roomservice is found. Roomservice is
// the old name of Ahh!.)
std::vector<const ExtraDef*> MainComponent::shownExtras() const {
    std::vector<const ExtraDef*> r;
    for (auto& x : snap.extras) {
        if (x.id == "roomservice" && oldRoomservice.isEmpty())
            continue; // only when there is an old Roomservice
        if (x.tool.isNotEmpty()) {
            bool known = false;
            for (auto& t : snap.tools)
                known = known || t.id == x.tool;
            if (!known)
                continue;
        }
        r.push_back(&x);
    }
    return r;
}

// How many tools are ticked (and can be installed) ...
int MainComponent::pickedCount() const {
    int n = 0;
    for (auto& t : snap.tools)
        if (ticked.count(t.id) && ticked.at(t.id) && actionable(t))
            n++;
    return n;
}

// ... and how much they are to download.
juce::int64 MainComponent::pickedBytes() const {
    juce::int64 b = 0;
    for (auto& t : snap.tools)
        if (ticked.count(t.id) && ticked.at(t.id) && actionable(t))
            b += snap.releases.at(t.id).size;
    return b;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Layout: where every clickable thing is. Goes down the window in the same steps as paint(), so the two always
//  agree, and returns the height the window needs.
// ---------------------------------------------------------------------------------------------------------------------

int MainComponent::layout() {
    hits.clear();

    // ---- header ----
    hits.push_back({ { PAD, 16, 42, 42 }, qicon, 0 });
    hits.push_back({ refreshBox(), refresh, 0 });
    int y = HEADER;

    // ---- the big update message ----
    if (showBanner()) {
        // buttons of the big update message: Update now, Later, What's new
        const int by = y + 16 + 58; // (the row under the title and the text)
        hits.push_back({ { W - PAD - 16 - 132, by, 132, 36 }, bannerUpdate, 0 });
        hits.push_back({ { W - PAD - 16 - 132 - 10 - 86, by, 86, 36 }, bannerLater, 0 });
        hits.push_back({ { PAD + 16 + 56, by + 8, 90, 22 }, bannerNotes, 0 });
        y += UPDATE_BOX;
    }

    // ---- the tools ----
    y += SECTION;
    for (int i = 0; i < (int)snap.tools.size(); i++) {
        hits.push_back({ { 0, y, W, ROW }, row, i });
        y += ROW;
    }

    // (the note when GitHub doesn't answer)
    if (snap.problem.isNotEmpty() && mode == picking)
        y += BANNER;

    if (mode == picking) {
        // ---- the format chips (each as wide as its name) ----
        y += SECTION;
        int x = PAD;
        const auto fh = formatsHere();
        for (int i = 0; i < fh.size(); i++) {
            const int w =
                (int)juce::GlyphArrangement::getStringWidth(Look::get().sans(12.5f, 700), formatLabel(fh[i])) + 26;
            hits.push_back({ { x, y + 4, w, 26 }, chip, i });
            x += w + 8;
        }
        y += CHIPS;

        // ---- the extras ----
        const auto ex = shownExtras();
        if (!ex.empty()) {
            y += SECTION;
            for (int i = 0; i < (int)ex.size(); i++) {
                hits.push_back({ { PAD - 6, y, W - 2 * PAD + 12, EXTRA }, extra, i });
                y += EXTRA;
            }
        }
        y += 8;
    } else {
        y += 44; // the note under the rows while installing
    }

    // ---- the button ----
    hits.push_back({ { W - PAD - 170, y + 14, 170, 36 }, button, 0 });
    y += ACTION;

    // ---- the footer (paintFooter() fits these to the text it draws) ----
    hits.push_back({ { W - PAD - 150, y + 6, 150, 22 }, site, 0 });
    hits.push_back({ { W - PAD - 150 - 150, y + 6, 146, 22 }, updateNote, 0 });
    hits.push_back({ { 0, 0, 0, 0 }, logNote, 0 }); // (only clickable while "Log" is shown)
    y += FOOTER;
    return y;
}

// Layout, window size, repaint - after anything that changes what the window shows.
void MainComponent::relayout() {
    const int h = layout();
    if (getHeight() != h || getWidth() != W)
        setSize(W, h);
    repaint();
}

// The clickable thing under the mouse (the last one wins: the footer notes lie on top of the footer).
const MainComponent::Hit* MainComponent::hitAt(juce::Point<int> p) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)
        if (it->r.contains(p))
            return &*it;
    return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
//  What a row says
//
//  While a run goes on: the run's status. Otherwise, from top to bottom, the first that applies: GitHub hasn't
//  answered yet - no release - no installer for this system - still looking at the computer - not installed -
//  installed without a known version - an update is out - up to date.
// ---------------------------------------------------------------------------------------------------------------------

MainComponent::RowState MainComponent::rowState(int i) const {
    const auto& t = snap.tools[(size_t)i];
    const auto& p = Look::get().pal();

    RowState s;
    s.statusColour = p.sub;

    // the newest release (top line, right)
    const auto rit = snap.releases.find(t.id);
    const Release* rel = rit == snap.releases.end() ? nullptr : &rit->second;
    s.top =
        rel && rel->state == 1 ? verText(rel->tag) : juce::String(juce::String(juce::CharPointer_UTF8("\xe2\x80\x93")));

    // what is on this computer
    const auto iit = installed.find(t.id);
    const InstalledInfo* in = iit == installed.end() ? nullptr : &iit->second;

    // ---- during and after a run ----
    if (mode != picking && runStatus.count(t.id)) {
        const auto& r = runStatus.at(t.id);
        switch (r.phase) {
            case ItemStatus::waiting:
                s.status = r.progress >= 1.0 ? "Downloaded, waiting" : "Waiting";
                break;
            case ItemStatus::downloading:
                s.status = r.progress >= 0 ? juce::String(juce::CharPointer_UTF8("Downloading \xe2\x80\xa6 ")) +
                                                 juce::String(juce::roundToInt(r.progress * 100)) + "%"
                                           : juce::String(juce::CharPointer_UTF8("Downloading \xe2\x80\xa6"));
                break;
            case ItemStatus::installing:
                s.status = juce::String(juce::CharPointer_UTF8("Installing \xe2\x80\xa6"));
                s.statusColour = p.accent;
                break;
            case ItemStatus::done:
                s.status = "Done";
                s.statusColour = p.green;
                s.check = true;
                break;
            case ItemStatus::failed:
                s.status = r.note.isNotEmpty() ? r.note : "Didn't work";
                s.statusColour = p.redText;
                break;
            case ItemStatus::cancelled:
                s.status = "Cancelled";
                break;
        }
        return s;
    }
    if (mode != picking) {
        s.status = "Not part of this run";
        return s;
    }

    // ---- while picking ----
    if (!rel || rel->state == 0) {
        s.status = juce::String(juce::CharPointer_UTF8("Asking GitHub \xe2\x80\xa6"));
        return s;
    }
    if (rel->state == 2) {
        s.status = rel->error == "no release" ? "No release yet" : "No answer from GitHub";
        return s;
    }
    if (rel->asset.isEmpty()) {
        s.status = "No installer for this system";
        return s;
    }
    s.selectable = true;
    if (detecting || in == nullptr) {
        s.status = juce::String(juce::CharPointer_UTF8("Checking \xe2\x80\xa6"));
        return s;
    }
    if (!in->present) {
        s.status = "Not installed";
        s.statusColour = p.accent;
        return s;
    }
    if (in->version.isEmpty()) {
        s.status = "Installed";
        return s;
    }
    if (newer(rel->tag, in->version)) {
        s.dot = true;
        s.arrow = true;
        s.statusColour = p.redText;
        s.status = "Update";
        s.from = verText(in->version);
        s.to = verText(rel->tag);
        return s;
    }
    s.status = "Up to date";
    s.statusColour = p.green;
    s.check = true;
    return s;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Painting
// ---------------------------------------------------------------------------------------------------------------------

// A checkbox: filled blue with a white check when on, an outline when off; faded when it can't be used.
void MainComponent::paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled) {
    const auto& p = Look::get().pal();
    const float a = enabled ? 1.0f : 0.35f;
    if (on) {
        g.setColour(p.accent.withMultipliedAlpha(a));
        g.fillRoundedRectangle(r, 4.5f);
        drawCheck(g, r.reduced(3.5f), juce::Colours::white.withMultipliedAlpha(a), 2.0f);
    } else {
        g.setColour(p.sub.withMultipliedAlpha(a));
        g.drawRoundedRectangle(r.reduced(0.75f), 4.5f, 1.5f);
    }
}

// One tool's tile: icon, name and what it does, what is installed here, newest version and status, checkbox or bar.
void MainComponent::paintRow(juce::Graphics& g, int i, juce::Rectangle<int> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto& t = snap.tools[(size_t)i];
    const auto s = rowState(i);

    // The tile: a rounded frame 10 px outside the content, 3 px air above and below. Its color tells the state at a
    // glance: green = installed and up to date, red = an update is out, a thin gray line = not on this computer.
    const auto mark = markOf(t);
    const juce::Colour markColour = mark == Mark::installed ? p.green : mark == Mark::update ? p.redText : p.line;
    const auto tile = juce::Rectangle<float>((float)(PAD - 10), (float)r.getY() + 3.0f, (float)(W - 2 * PAD + 20),
                                             (float)ROW - 6.0f);

    // a light highlight under the mouse (inside the tile)
    if (hoverKind == row && hoverIndex == i && mode == picking && s.selectable) {
        g.setColour(p.accent.withAlpha(L.isDark() ? 0.08f : 0.05f));
        g.fillRoundedRectangle(tile, 8.0f);
    }
    g.setColour(markColour);
    g.drawRoundedRectangle(tile.reduced(0.75f), 8.0f, mark == Mark::plain ? 1.0f : 1.5f);

    // the content sits 3 px down, inside the tile (everything below counts from here)
    r = r.withTrimmedTop(3).withHeight(ROW - 6);

    // icon (a gray square until a new tool's icon has come in)
    const auto iconR = juce::Rectangle<float>((float)PAD, (float)r.getY() + 11.0f, 34.0f, 34.0f);
    const auto icon = snap.icons.count(t.id) ? snap.icons.at(t.id) : juce::Image();
    if (icon.isValid())
        g.drawImage(icon, iconR, juce::RectanglePlacement::centred);
    else {
        g.setColour(p.line);
        g.fillRoundedRectangle(iconR, 8.0f);
    }

    // line 1: name and what it does; line 2: what is installed on this computer
    const int textX = PAD + 34 + 12;
    const int right = W - PAD - CHECK_COL - 12; // the version column ends here
    const int nameW = right - 125 - textX;      // (line 1 right: only "newest x.y")

    // the name - and right after it, in gray, what the tool does
    const auto nameFont = L.sans(15.0f, 700);
    const float nw = juce::jmin((float)nameW, juce::GlyphArrangement::getStringWidth(nameFont, t.name) + 2);
    g.setColour(p.ink);
    g.setFont(nameFont);
    g.drawText(t.name, juce::Rectangle<float>((float)textX, (float)r.getY() + 9, nw, 20),
               juce::Justification::centredLeft, true);
    g.setColour(p.sub);
    g.setFont(L.sans(12.5f));
    g.drawText(t.what, juce::Rectangle<float>((float)textX + nw + 8, (float)r.getY() + 10, (float)nameW - nw - 8, 20),
               juce::Justification::centredLeft, true);

    // line 2: "Installed 1.3.5 · VST3, AU, CLAP" / "Not on this computer"
    {
        const auto iit = installed.find(t.id);
        juce::String here;
        juce::Colour hc = p.sub;
        if (detecting || iit == installed.end())
            here = juce::String(juce::CharPointer_UTF8("Looking for it on this computer \xe2\x80\xa6"));
        else if (!iit->second.present)
            here = "Not on this computer";
        else {
            juce::StringArray f;
            for (auto& x : iit->second.formats)
                f.add(formatLabel(x));
            here = "Installed " +
                   (iit->second.version.isNotEmpty() ? shownVersion(iit->second.version)
                                                     : juce::String("(version unknown)")) +
                   (f.isEmpty() ? juce::String()
                                : juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + f.joinIntoString(", "));
            // the same color as the frame: green when up to date, red when an update is out
            hc = mark == Mark::plain ? p.ink.withAlpha(0.75f) : markColour;
        }
        g.setColour(hc);
        g.setFont(L.sans(12.5f));
        g.drawText(here, textX, r.getY() + 29, nameW + 40, 17, juce::Justification::centredLeft, true);
    }

    // newest version (top) and status (below), right-aligned
    {
        const auto mf = L.mono(13.0f);
        const float vw = juce::GlyphArrangement::getStringWidth(mf, s.top);
        g.setColour(p.ink);
        g.setFont(mf);
        g.drawText(s.top, juce::Rectangle<float>((float)right - vw - 2, (float)r.getY() + 10, vw + 2, 18),
                   juce::Justification::centredRight, false);
        if (mode == picking && s.top.length() > 1) {
            g.setColour(p.sub);
            g.setFont(L.sans(11.5f));
            g.drawText("newest", juce::Rectangle<float>((float)right - vw - 2 - 60, (float)r.getY() + 10, 54, 18),
                       juce::Justification::centredRight, false);
        }
    }

    const auto font = L.sans(12.0f, 600);
    g.setFont(font);
    const int sy = r.getY() + 29;

    if (s.arrow) {
        // "Update 1.3.5 -> 1.4.0" with a drawn arrow (the fonts have none)
        const juce::String a = s.status + " " + s.from, b = s.to;
        const float wa = juce::GlyphArrangement::getStringWidth(font, a),
                    wb = juce::GlyphArrangement::getStringWidth(font, b);
        float x = (float)right - wb;
        g.setColour(s.statusColour);
        g.drawText(b, juce::Rectangle<float>(x, (float)sy, wb + 2, 17), juce::Justification::centredLeft, false);

        x -= 18;
        drawArrowRight(g, { x + 3, (float)sy + 3, 12, 11 }, s.statusColour);

        x -= wa + 2;
        g.drawText(a, juce::Rectangle<float>(x, (float)sy, wa + 2, 17), juce::Justification::centredLeft, false);

        if (s.dot) {
            g.setColour(p.red);
            g.fillEllipse(x - 12, (float)sy + 5.5f, 7, 7);
        }
    } else {
        // any other status, with a check mark when it says done / up to date
        const float ws = juce::GlyphArrangement::getStringWidth(font, s.status);
        const float maxW = (float)(right - textX - 120);
        g.setColour(s.statusColour);
        g.drawText(
            s.status,
            juce::Rectangle<float>((float)right - juce::jmin(ws + 2, maxW), (float)sy, juce::jmin(ws + 2, maxW), 17),
            juce::Justification::centredRight, true);
        if (s.check)
            drawCheck(g, { (float)right - ws - 18, (float)sy + 3, 12, 11 }, s.statusColour, 1.6f);
    }

    // the right column: checkbox while picking, progress bar while running
    const auto col =
        juce::Rectangle<float>((float)(W - PAD - CHECK_COL), (float)r.getY(), (float)CHECK_COL, (float)r.getHeight());

    if (mode == picking) {
        const bool on = ticked.count(t.id) && ticked.at(t.id);
        paintCheckbox(g, { col.getRight() - 19, col.getCentreY() - 9.5f, 19, 19 }, on && s.selectable, s.selectable);
    } else if (runStatus.count(t.id)) {
        const auto& rs = runStatus.at(t.id);

        // how full the bar is: the download's progress, full while installing and when done, empty when it failed
        double v = rs.phase == ItemStatus::downloading ? juce::jmax(0.0, rs.progress)
                   : (rs.phase == ItemStatus::done || rs.phase == ItemStatus::installing || rs.progress >= 1.0) ? 1.0
                                                                                                                : 0.0;
        if (rs.phase == ItemStatus::failed || rs.phase == ItemStatus::cancelled)
            v = 0.0;

        const auto bar = juce::Rectangle<float>(col.getX(), col.getCentreY() - 3, col.getWidth(), 6);
        g.setColour(p.barBg);
        g.fillRoundedRectangle(bar, 3);
        g.setColour(rs.phase == ItemStatus::done ? p.green : p.accent);
        if (v > 0)
            g.fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * v)), 3);
        if (rs.phase == ItemStatus::installing) { // a moving highlight: the installer is busy
            const float ph = (float)((juce::Time::getMillisecondCounter() % 1200) / 1200.0);
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.fillRoundedRectangle(bar.withWidth(16).withX(bar.getX() + (bar.getWidth() - 16) * ph), 3);
        }
    }
}

// The footer every dmajorsound tool has: version and "developed with AI assistance" on the left, Collector's own update
// note and dmajorsound.com on the right.
void MainComponent::paintFooter(juce::Graphics& g, juce::Rectangle<int> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();

    g.setColour(p.line);
    g.fillRect(r.getX(), r.getY(), r.getWidth(), 1);

    g.setFont(L.sans(11.5f));

    // "Log" at the very left, only when the log has something in it. After a serious problem the user hasn't looked
    // at: a red dot and red text (the dot blinks for a few seconds, then stays still). Otherwise quiet gray text.
    // Why here (2026-12-14, Bernd's wish, Collector 1.6): he asked for a log that blinks "bottom left next to the
    // logo". The dmajorsound logo sits top right in Collector, so it went to the very left of the footer, before the
    // version - agreed with Bernd before it was built.
    float vx = (float)PAD; // where the version text starts
    juce::Rectangle<int> logHit;
    const auto& elog = ErrorLog::get();

    if (!elog.entries().empty()) {
        const bool alert = elog.hasUnseen();
        float x = (float)PAD;

        if (alert) {
            if (!logBlinking() || blinkOn) {
                g.setColour(p.red);
                g.fillEllipse(x, (float)r.getCentreY() - 3.5f, 7, 7);
            }
            x += 12;
        }

        const float lw = juce::GlyphArrangement::getStringWidth(L.sans(11.5f, 600), "Log");
        g.setFont(L.sans(11.5f, 600));
        g.setColour(alert ? p.redText : (hoverKind == logNote ? p.ink : p.sub));
        g.drawText("Log", juce::Rectangle<float>(x, (float)r.getY() + 1, lw + 2, (float)r.getHeight() - 1),
                   juce::Justification::centredLeft, false);

        // a thin line between "Log" and the version
        const float sepX = x + lw + 10;
        g.setColour(p.line);
        g.fillRect(sepX, (float)r.getY() + 11, 1.0f, (float)r.getHeight() - 21);

        logHit = juce::Rectangle<int>(PAD - 4, r.getY() + 6, (int)(sepX - PAD + 2), 22);
        vx = sepX + 11;
        g.setFont(L.sans(11.5f));
    }

    for (auto& h : hits)
        if (h.kind == logNote)
            h.r = logHit;

    g.setColour(p.sub);
    g.drawText("V " Q_VERSION_SHOWN " - developed with AI assistance",
               juce::Rectangle<float>(vx, (float)r.getY() + 1, 300, (float)r.getHeight() - 1),
               juce::Justification::centredLeft, false);

    // dmajorsound.com at the right edge (the logo sits in the header, top right - only once)
    // (2026-11-30, commit a95837d: logo only in the header, not in the footer.)
    const float lx = (float)(W - PAD) + 10.0f;
    g.setColour(hoverKind == site ? p.ink : p.sub);
    const float sw = juce::GlyphArrangement::getStringWidth(L.sans(11.5f), "dmajorsound.com");
    const float sx = lx - 10 - sw;
    g.drawText("dmajorsound.com", juce::Rectangle<float>(sx, (float)r.getY() + 1, sw + 2, (float)r.getHeight() - 1),
               juce::Justification::centredLeft, false);

    // (the click area follows the text)
    for (auto& h : hits)
        if (h.kind == site)
            h.r = juce::Rectangle<int>((int)sx, r.getY() + 6, (int)(W - PAD - sx), 22);

    // Collector's own update note, exactly like in the tools: light red dot, blinking, left of dmajorsound.com
    float rightGroup = sx; // where the right-hand part of the footer starts
    juce::String txt;
    SelfUpdate::State st = SelfUpdate::upToDate;

    if (self) {
        st = self->state();
        const juce::String v = shownVersion(self->tag());
        switch (st) {
            case SelfUpdate::newerOut:
                txt = v + " is out";
                break;
            case SelfUpdate::downloading:
                txt = "Downloading " + v + juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6 ")) +
                      juce::String(juce::roundToInt(juce::jmax(0.0, self->progress()) * 100)) + "%";
                break;
            case SelfUpdate::installing:
                txt = "Installing " + v + juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6"));
                break;
            case SelfUpdate::failed:
                txt = "Update failed";
                break;
            default:
                break;
        }
    }

    if (txt.isNotEmpty()) {
        const float tw = juce::GlyphArrangement::getStringWidth(L.sans(11.5f), txt);
        const float tx = sx - 18 - tw;
        g.setColour(p.redText);
        g.drawText(txt, juce::Rectangle<float>(tx, (float)r.getY() + 1, tw + 2, (float)r.getHeight() - 1),
                   juce::Justification::centredLeft, false);

        // the dot: a ring while it works, filled and blinking while it waits for a click
        const juce::Rectangle<float> dot(tx - 12, (float)r.getCentreY() - 3.5f, 7, 7);
        if (st == SelfUpdate::downloading || st == SelfUpdate::installing) {
            g.setColour(p.red);
            g.drawEllipse(dot.expanded(0.5f), 1.4f);
        } else if (blinkOn || st == SelfUpdate::failed) {
            g.setColour(p.red);
            g.fillEllipse(dot);
        }

        for (auto& h : hits)
            if (h.kind == updateNote)
                h.r = juce::Rectangle<int>((int)dot.getX() - 4, r.getY() + 6, (int)(tw + 20), 22);
        rightGroup = dot.getX();
    }

    juce::ignoreUnused(rightGroup); // ("Dedicated to sound." moved to the window's title bar, 2026-11-30, 05cc7a1)
}

// The whole window, top to bottom - in the same steps as layout().
void MainComponent::paint(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    g.fillAll(p.bg);

    // ---- header: Collector icon, name, subtitle, the refresh arrow, the dmajorsound logo ----

    if (auto* d = L.qIcon())
        d->drawWithin(g, { (float)PAD, 16, 42, 42 }, juce::RectanglePlacement::centred, 1.0f);

    // the name, and below it what Collector does
    g.setColour(p.ink);
    g.setFont(L.sans(21.0f, 700));
    g.drawText("Collector", PAD + 56, 15, 300, 26, juce::Justification::centredLeft, false);
    g.setColour(p.sub);
    g.setFont(L.sans(12.5f));
    g.drawText("dmajor tools in one place.", PAD + 56, 40, 330, 18, juce::Justification::centredLeft, false);

    const bool canRefresh = mode != running && !offline;
    {
        const auto logo = L.logo();
        if (logo.isValid())
            g.drawImage(logo, headerLogoBox(), juce::RectanglePlacement::centred);
    }

    drawRefresh(g, refreshBox().toFloat(),
                (hoverKind == refresh && canRefresh ? p.ink : p.sub).withMultipliedAlpha(canRefresh ? 1.0f : 0.4f));
    g.setColour(p.line);
    g.fillRect(0, HEADER - 1, W, 1);

    // ---- the big update message (Collector itself has a newer version) ----

    int y = HEADER;
    if (showBanner()) {
        paintBanner(g, { PAD, y + 16, W - 2 * PAD, UPDATE_BOX - 16 });
        y += UPDATE_BOX;
    }

    // ---- the tools: section title, the overview on the right, the rows ----

    g.setColour(p.sub);
    g.setFont(L.sans(11.5f, 700));
    g.drawText("Tools", PAD, y + 12, 200, 16, juce::Justification::centredLeft, false);

    if (mode == picking && !detecting) {
        // the overview: how many are installed, how many have an update, how many are up to date
        int inst = 0, upd = 0, ok = 0;
        for (auto& t : snap.tools) {
            const auto it = installed.find(t.id);
            if (it == installed.end() || !it->second.present)
                continue;
            inst++;
            const auto rel = snap.releases.find(t.id);
            if (rel == snap.releases.end() || rel->second.state != 1 || it->second.version.isEmpty())
                continue;
            if (newer(rel->second.tag, it->second.version))
                upd++;
            else
                ok++;
        }

        const auto f = L.sans(11.5f, 700);
        // (without any answer from GitHub, only what is installed can be told)
        // (2026-12-08, bug "No answer from GitHub", Collector 1.3: no "up to date" claims and no update counts
        // without an answer from GitHub.)
        bool anyKnown = false;
        for (auto& [id, r] : snap.releases)
            anyKnown = anyKnown || r.state == 1;

        // "2 installed · 1 up to date · 1 update", drawn from the right edge to the left
        const juce::String a = juce::String(inst) + " installed", b = juce::String(ok) + " up to date",
                           c = !anyKnown  ? juce::String()
                               : upd == 1 ? juce::String("1 update")
                                          : juce::String(upd) + " updates";
        const juce::String dotSep = juce::String(juce::CharPointer_UTF8("   \xc2\xb7   "));
        const float wc = juce::GlyphArrangement::getStringWidth(f, c),
                    ws = juce::GlyphArrangement::getStringWidth(f, dotSep),
                    wb = juce::GlyphArrangement::getStringWidth(f, b),
                    wa = juce::GlyphArrangement::getStringWidth(f, a);

        if (c.isEmpty()) {
            g.setFont(f);
            g.setColour(p.ink);
            g.drawText(a, juce::Rectangle<float>((float)(W - PAD) - wa - 2, (float)y + 12, wa + 2, 16),
                       juce::Justification::centredRight, false);
        } else {
            float x = (float)(W - PAD) - wc;
            const float ty = (float)y + 12;
            g.setFont(f);
            g.setColour(upd > 0 ? p.redText : p.sub);
            g.drawText(c, juce::Rectangle<float>(x, ty, wc + 2, 16), juce::Justification::centredLeft, false);

            if (upd > 0) {
                g.setColour(p.red);
                g.fillEllipse(x - 11, ty + 4.5f, 7, 7);
                x -= 12;
            }

            x -= ws;
            g.setColour(p.sub);
            g.drawText(dotSep, juce::Rectangle<float>(x, ty, ws + 2, 16), juce::Justification::centredLeft, false);
            x -= wb;
            g.setColour(ok > 0 ? p.green : p.sub);
            g.drawText(b, juce::Rectangle<float>(x, ty, wb + 2, 16), juce::Justification::centredLeft, false);
            x -= ws;
            g.setColour(p.sub);
            g.drawText(dotSep, juce::Rectangle<float>(x, ty, ws + 2, 16), juce::Justification::centredLeft, false);
            x -= wa;
            g.setColour(p.ink);
            g.drawText(a, juce::Rectangle<float>(x, ty, wa + 2, 16), juce::Justification::centredLeft, false);
        }
    }

    y += SECTION;
    for (int i = 0; i < (int)snap.tools.size(); i++) {
        paintRow(g, i, { 0, y, W, ROW });
        y += ROW;
    }

    // the note when GitHub doesn't answer (gray when the versions from last time are shown, red when there are none)
    if (snap.problem.isNotEmpty() && mode == picking) {
        g.setColour(snap.problemSoft ? p.sub : p.redText);
        g.setFont(L.sans(12.5f, snap.problemSoft ? 400 : 600));
        g.drawFittedText(snap.problem, PAD, y + 4, W - 2 * PAD, BANNER - 8, juce::Justification::centredLeft, 2);
        y += BANNER;
    }

    if (mode == picking) {
        // ---- plug-in formats: one choice for all plug-ins ----

        g.setColour(p.sub);
        g.setFont(L.sans(11.5f, 700));
        g.drawText("Plug-in formats", PAD, y + 12, 200, 16, juce::Justification::centredLeft, false);
        y += SECTION;

        const auto fh = formatsHere();
        int lastX = PAD;

        for (auto& h : hits) {
            if (h.kind != chip)
                continue;
            const juce::String f = fh[h.index];
            const bool on = formats.count(f) > 0;
            const auto r = h.r.toFloat();

            // on: blue outline and a light blue fill; off: a gray outline
            g.setColour(on ? p.accent : p.line);
            g.drawRoundedRectangle(r.reduced(0.6f), 7.0f, 1.2f);
            if (on) {
                g.setColour(p.accent.withAlpha(L.isDark() ? 0.14f : 0.07f));
                g.fillRoundedRectangle(r.reduced(1.0f), 6.5f);
            }
            g.setColour(on ? p.accent : p.sub);
            g.setFont(L.sans(12.5f, 700));
            g.drawText(formatLabel(f), h.r, juce::Justification::centred, false);
            lastX = h.r.getRight();
        }

        // right of the chips: which tools are plug-ins ("for Ahh!, Alfred, Binocular")
        juce::StringArray plugins;
        for (auto& t : snap.tools)
            if (t.isPlugin())
                plugins.add(t.name);
        g.setColour(p.sub);
        g.setFont(L.sans(12.0f));
        g.drawText("for " + plugins.joinIntoString(", "), lastX + 12, y + 4, W - PAD - lastX - 12, 26,
                   juce::Justification::centredLeft, true);
        y += CHIPS;

        // ---- extras: a checkbox, the title, the download size on the right ----

        const auto ex = shownExtras();
        if (!ex.empty()) {
            g.setColour(p.sub);
            g.setFont(L.sans(11.5f, 700));
            g.drawText("Extras", PAD, y + 12, 200, 16, juce::Justification::centredLeft, false);
            y += SECTION;

            for (int i = 0; i < (int)ex.size(); i++) {
                const auto& x = *ex[(size_t)i];
                const bool on = extrasOn.count(x.id) && extrasOn.at(x.id);
                paintCheckbox(g, { (float)PAD, (float)y + 6.0f, 18, 18 }, on, true);

                g.setColour(p.ink);
                g.setFont(L.sans(13.5f));
                juce::String title = x.title;

                // the old Roomservice: which formats were found ("found: VST3, AU")
                if (x.id == "roomservice") {
                    juce::StringArray kinds;
                    for (auto& f : oldRoomservice)
                        kinds.addIfNotAlreadyThere(f.getFileExtension() == ".component"
                                                       ? "AU"
                                                       : f.getFileExtension().substring(1).toUpperCase());
                    title << "  (found: " << kinds.joinIntoString(", ") << ")";
                }
                g.drawText(title, PAD + 30, y, W - 2 * PAD - 30 - 110, EXTRA, juce::Justification::centredLeft, true);

                if (x.size.isNotEmpty()) {
                    g.setColour(p.sub);
                    g.setFont(L.mono(12.0f));
                    g.drawText(x.size, W - PAD - 110, y, 110, EXTRA, juce::Justification::centredRight, false);
                }
                y += EXTRA;
            }
        }
        y += 8;
    } else {
        // ---- while installing and after: one line under the rows ----
        g.setColour(p.sub);
        g.setFont(L.sans(13.0f));
        g.drawText(mode == running ? "Quit your DAW first. Collector installs one tool after the other." : doneLine,
                   PAD, y + 6, W - 2 * PAD, 30, juce::Justification::centredLeft, true);
        y += 44;
    }

    // ---- action bar: the hint on the left (or what's under the mouse), the button on the right ----

    g.setColour(p.line);
    g.fillRect(0, y, W, 1);

    // the hint: what the mouse points at - otherwise the run's line, the download size, or "Everything is up to date."
    juce::String left;
    if (hoverKind != none && hoverKind != button) {
        for (auto& h : hits)
            if (h.kind == hoverKind && h.index == hoverIndex)
                left = hintFor(h);
    }
    if (left.isEmpty()) {
        if (mode == running)
            left = runLine;
        else if (mode == finished)
            left = {};
        else if (pickedCount() > 0) {
            const double mb = (double)pickedBytes() / (1024.0 * 1024.0);
            left = "Download about " + juce::String(juce::jmax(1, juce::roundToInt(mb))) +
                   juce::String(juce::CharPointer_UTF8(" MB \xc2\xb7 needs internet"));
        } else if (!detecting && !snap.loading) {
            // Nothing is ticked (as when Collector opens): say what could be done. "Up to date" only when GitHub told
            // us the newest versions.
            bool allKnown = !snap.tools.empty();
            int updates = 0, missing = 0;
            for (auto& t : snap.tools) {
                const auto it = snap.releases.find(t.id);
                allKnown = allKnown && it != snap.releases.end() && it->second.state == 1;
                const auto m = markOf(t);
                if (m == Mark::update)
                    updates++;
                else if (m == Mark::plain && actionable(t))
                    missing++;
            }
            if (updates > 0)
                left = (updates == 1 ? juce::String("1 update is out") : juce::String(updates) + " updates are out") +
                       ". Tick what you want to install.";
            else if (missing > 0)
                left = "Tick the tools you want to install.";
            else if (allKnown)
                left = "Everything is up to date.";
        }
    }

    g.setColour(p.sub);
    g.setFont(L.sans(12.0f));
    g.drawFittedText(left, PAD, y + 8, W - 2 * PAD - 186, ACTION - 16, juce::Justification::centredLeft, 3, 1.0f);

    // the button: Install (blue) / Cancel (outline) / Done
    for (auto& h : hits) {
        if (h.kind != button)
            continue;

        juce::String label;
        bool primary = true, enabled = true;
        if (mode == running) {
            label = "Cancel";
            primary = false;
        } else if (mode == finished) {
            label = "Done";
        } else {
            const int n = pickedCount();
            const bool rs = extrasOn.count("roomservice") && extrasOn.at("roomservice") && !oldRoomservice.isEmpty();
            label = n == 1  ? "Install 1 item"
                    : n > 1 ? "Install " + juce::String(n) + " items"
                    : rs    ? "Remove Roomservice"
                            : "Nothing to install";
            enabled = n > 0 || rs;
        }

        const auto r = h.r.toFloat();
        if (primary) {
            g.setColour(p.accent.withMultipliedAlpha(enabled ? (hoverKind == button ? 0.88f : 1.0f) : 0.35f));
            g.fillRoundedRectangle(r, 8.0f);
            g.setColour(juce::Colours::white.withMultipliedAlpha(enabled ? 1.0f : 0.8f));
        } else {
            g.setColour(p.line);
            g.drawRoundedRectangle(r.reduced(0.6f), 8.0f, 1.2f);
            g.setColour(p.ink);
        }
        g.setFont(L.sans(14.0f, 700));
        g.drawText(label, h.r, juce::Justification::centred, false);
    }
    y += ACTION;

    // ---- footer ----
    paintFooter(g, { 0, y, W, FOOTER });
}

// ---------------------------------------------------------------------------------------------------------------------
//  Hints: the line left of the button tells what the mouse points at (instead of pop-up tooltips)
// ---------------------------------------------------------------------------------------------------------------------

juce::String MainComponent::hintFor(const Hit& h) const {
    switch (h.kind) {
        case qicon:
            return "Click to switch the look: System, Dark or Light (now: " + Look::get().modeName() + ").";
        case refresh:
            return "Ask GitHub again for the newest versions.";
        case logNote:
            return ErrorLog::get().hasUnseen()
                       ? "Something went wrong. Click to see the log, save it or email it to support."
                       : "Click to see Collector's log, save it or email it to support.";
        case row: {
            if (h.index < 0 || h.index >= (int)snap.tools.size())
                return {};
            const auto& t = snap.tools[(size_t)h.index];
            if (mode != picking)
                return {};
            return "Click to pick or unpick " + t.name + ". Right-click: uninstall, what's new, manual.";
        }
        case chip: {
            const auto fh = formatsHere();
            return formatHint(fh[h.index]) + " Applies to every plug-in.";
        }
        case extra: {
            const auto ex = shownExtras();
            return h.index < (int)ex.size() ? ex[(size_t)h.index]->tip : juce::String();
        }
        case updateNote:
            if (!self)
                return {};
            if (self->state() == SelfUpdate::failed)
                return "The update didn't work: " + self->error() + ". Click to try again.";
            return "Collector " + shownVersion(self->tag()) +
                   " is out. Click to download and install it - Collector starts again by itself. Right-click: what's "
                   "new.";
        case site:
            return "Open dmajorsound.com/software.";
        case bannerUpdate:
            return "Downloads the new Collector and puts it in place. Collector starts again by itself.";
        case bannerLater:
            return "Hide this until Collector starts again. The red note in the footer stays.";
        case bannerNotes:
            return "Open the release page: what's new in this version.";
        default:
            return {};
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The mouse
// ---------------------------------------------------------------------------------------------------------------------

// Hand cursor over what can be clicked; a repaint when the mouse moves to another thing (hint line, highlights).
void MainComponent::mouseMove(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    const Kind k = h ? h->kind : none;
    const int i = h ? h->index : -1;

    bool clickable = h != nullptr && (k != row || mode == picking);
    if (k == updateNote && (!self || (self->state() != SelfUpdate::newerOut && self->state() != SelfUpdate::failed)))
        clickable = false;
    setMouseCursor(clickable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);

    if (k != hoverKind || i != hoverIndex) {
        hoverKind = k;
        hoverIndex = i;
        repaint();
    }
}

void MainComponent::mouseExit(const juce::MouseEvent&) {
    hoverKind = none;
    hoverIndex = -1;
    repaint();
}

// A click: what happens depends on what was clicked. Right-click (or ctrl-click) opens a menu where there is one.
void MainComponent::mouseUp(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    if (h == nullptr || !e.mouseWasClicked())
        return;

    const bool menu = e.mods.isPopupMenu();

    switch (h->kind) {
        case logNote:
            LogView::open(this);
            repaint();
            break;
        case qicon: {
            // the look: System -> Dark -> Light -> System
            auto& L = Look::get();
            L.setMode((Look::Mode)(((int)L.mode() + 1) % 3));
            repaint();
            break;
        }
        case refresh:
            // ask GitHub again and look at the computer again; the user's own ticks are forgotten
            if (mode != running && catalog) {
                touched.clear();
                catalog->refresh();
                detect();
            }
            break;
        case row:
            if (mode != picking)
                break;
            if (menu)
                showRowMenu(h->index);
            else
                toggleRow(h->index);
            break;
        case chip: {
            if (mode != picking)
                break;
            const juce::String f = formatsHere()[h->index];

            if (formats.count(f)) {
                // at least one format must stay on
                int onHere = 0;
                for (auto& x : formatsHere())
                    if (formats.count(x))
                        onHere++;
                if (onHere > 1)
                    formats.erase(f);
            } else {
                formats.insert(f);
            }

            // remembered for the next start
            juce::StringArray all;
            for (auto& x : formats)
                all.add(x);
            settings().setValue("formats", all.joinIntoString(","));
            settings().saveIfNeeded();
            repaint();
            break;
        }
        case extra: {
            if (mode != picking)
                break;
            const auto ex = shownExtras();
            if (h->index < (int)ex.size())
                toggleExtra(*ex[(size_t)h->index]);
            break;
        }
        case button:
            if (mode == running) {
                runner.cancel();
            } else if (mode == finished) {
                // "Done": back to picking, with fresh ticks
                mode = picking;
                runStatus.clear();
                touched.clear();
                recomputeDefaults();
                relayout();
            } else {
                startInstall();
            }
            break;

        case updateNote:
            if (!self)
                break;
            if (menu) {
                juce::PopupMenu m;
                m.addItem(1, "Download and install",
                          self->state() == SelfUpdate::newerOut || self->state() == SelfUpdate::failed);
                m.addItem(2, "What's new", self->page().isNotEmpty());
                m.showMenuAsync(
                    juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(h->r)),
                    [w = juce::WeakReference<MainComponent>(this)](int r) {
                        if (w == nullptr)
                            return;
                        if (r == 1)
                            w->self->install();
                        if (r == 2)
                            w->openUrl(w->self->page());
                    });
            } else
                self->install();
            break;
        case site:
            openUrl("https://dmajorsound.com/software/");
            break;
        case bannerUpdate:
            if (self && (self->state() == SelfUpdate::newerOut || self->state() == SelfUpdate::failed))
                self->install();
            break;
        case bannerLater:
            bannerDismissed = true;
            relayout();
            break;
        case bannerNotes:
            if (self)
                openUrl(self->page());
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Picking, menus, links
// ---------------------------------------------------------------------------------------------------------------------

// Tick or untick a tool. The row is marked as "touched", so a refresh doesn't change it back.
void MainComponent::toggleRow(int i) {
    if (i < 0 || i >= (int)snap.tools.size())
        return;
    const auto& t = snap.tools[(size_t)i];
    if (!actionable(t))
        return;

    ticked[t.id] = !(ticked.count(t.id) && ticked[t.id]);
    touched.insert(t.id);
    repaint();
}

// Tick or untick an extra.
void MainComponent::toggleExtra(const ExtraDef& x) {
    const bool on = extrasOn.count(x.id) && extrasOn[x.id];

    // switching it, remembered for the next start
    const auto apply = [this, id = x.id, tool = x.tool](bool v) {
        extrasOn[id] = v;
        // an extra of a tool comes with that tool's installer: the tool is picked too
        if (v && tool.isNotEmpty()) {
            ticked[tool] = true;
            touched.insert(tool);
        }
        settings().setValue("extra." + id, v);
        settings().saveIfNeeded();
        repaint();
    };

    apply(!on);
}

// The right-click menu of a row: Uninstall ..., What's new, Open manual.
void MainComponent::showRowMenu(int i) {
    if (i < 0 || i >= (int)snap.tools.size())
        return;

    const auto t = snap.tools[(size_t)i];
    const auto rit = snap.releases.find(t.id);
    const bool hasRel = rit != snap.releases.end() && rit->second.state == 1;
    const auto iit = installed.find(t.id);
    const bool present = iit != installed.end() && iit->second.present;

#if JUCE_MAC
    const bool canRemove =
        present && actionable(t) && t.os.uninstall.isNotEmpty(); // (the uninstaller is in the tool's disk image)
#else
    const bool canRemove = present;
#endif

    juce::PopupMenu m;
    m.addItem(1, "Uninstall " + t.name + juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6")), canRemove);
    m.addSeparator();
    m.addItem(2, "What's new", hasRel && rit->second.page.isNotEmpty());
    m.addItem(3, "Open manual", t.manual.isNotEmpty());

    juce::Rectangle<int> area;
    for (auto& h : hits)
        if (h.kind == row && h.index == i)
            area = h.r;
    m.showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
        [w = juce::WeakReference<MainComponent>(this), t, page = hasRel ? rit->second.page : juce::String()](int r) {
            if (w == nullptr)
                return;
            if (r == 2)
                w->openUrl(page);
            if (r == 3)
                w->openUrl(t.manual);

            // Uninstall: asked once more, then a run with only this tool
            if (r == 1) {
                juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                                 .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                                 .withTitle("Uninstall " + t.name + "?")
                                                 .withMessage("Collector removes " + t.name +
                                                              " from this computer, in every format. Your projects and "
                                                              "presets stay as they are.\n\nQuit your DAW first.")
                                                 .withButton("Uninstall", 1)
                                                 .withButton("Cancel", 0)
                                                 .withAssociatedComponent(w.get()),
                                             [w, t](int b) {
                                                 if (b == 1 && w != nullptr)
                                                     w->startUninstall(t);
                                             });
            }
        });
    juce::ignoreUnused(area);
}

// Opens a web page - only addresses Collector trusts (GitHub and dmajorsound).
void MainComponent::openUrl(const juce::String& u) const {
    if (trustedUrl(u))
        juce::URL(u).launchInDefaultBrowser();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Starting a run
// ---------------------------------------------------------------------------------------------------------------------

// What the Runner should do: the ticked tools with the installer choices to switch on (formats, extras), the old
// Roomservice files and the manual links. With uninstallOnly: only that one tool, to remove it.
Plan MainComponent::makePlan(const ToolDef* uninstallOnly) const {
    Plan pl;

    for (auto& t : snap.tools) {
        if (uninstallOnly != nullptr) {
            if (t.id != uninstallOnly->id)
                continue;
        } else if (!(ticked.count(t.id) && ticked.at(t.id)) || !actionable(t))
            continue;

        PlanItem it;
        it.tool = t;
        it.release = snap.releases.at(t.id);
        it.uninstall = uninstallOnly != nullptr;

        // old files are cleared away only by the version that no longer has them ("since" in remove_old): an older
        // release (Alfred 0.54 still uses its Restore/Sidon models) keeps them
        // Why (2026-12-13): built while Alfred 0.55 was not online yet, so a Collector 1.5 that installs 0.54 can never
        // delete models 0.54 still needs.
        if (it.tool.os.oldSince.isNotEmpty() && newer(it.tool.os.oldSince, it.release.tag)) {
            it.tool.os.oldFolder.clear();
            it.tool.os.oldFiles.clear();
            it.tool.os.oldReceipts.clear();
        }

        // every choice the tool's installer has, and the ones to switch on
        for (auto& [f, c] : t.os.formats) {
            it.known.addIfNotAlreadyThere(c);
            if (formats.count(f))
                it.on.addIfNotAlreadyThere(c);
        }

        // choices that are always on (the tool itself, its manual ...)
        for (auto& c : t.os.always) {
            it.known.addIfNotAlreadyThere(c);
            it.on.addIfNotAlreadyThere(c);
        }

        // the extras of this tool; some can make the Windows setup show its own pages (visible_with)
        for (auto& [xid, cs] : t.os.extras) {
            const bool on = extrasOn.count(xid) && extrasOn.at(xid);
            for (auto& c : cs) {
                it.known.addIfNotAlreadyThere(c);
                if (on)
                    it.on.addIfNotAlreadyThere(c);
            }
            if (on && t.os.visibleWith.contains(xid))
                it.visible = true;
        }

        // a plug-in needs at least one of the picked formats
        if (!it.uninstall && t.isPlugin()) {
            bool anyFormat = false;
            for (auto& [f, c] : t.os.formats)
                anyFormat = anyFormat || formats.count(f) > 0;
            if (!anyFormat)
                continue; // (none of the picked formats exists for this plug-in here)
        }

        pl.items.push_back(it);
    }

    // the old Roomservice and the manual links come with an install run only
    if (uninstallOnly == nullptr) {
        if (extrasOn.count("roomservice") && extrasOn.at("roomservice"))
            pl.removeFiles = oldRoomservice;
        if (extrasOn.count("manuals") && extrasOn.at("manuals"))
            for (auto& it : pl.items)
                if (it.tool.manual.isNotEmpty())
                    pl.manualLinks.push_back({ it.tool.name, it.tool.manual });
    }

    return pl;
}

// The Install button.
void MainComponent::startInstall() {
    if (testMode)
        return;

    const Plan pl = makePlan();
    if (pl.items.empty() && pl.removeFiles.isEmpty())
        return;

    runOrder.clear();
    for (auto& it : pl.items)
        runOrder.push_back(it.tool.id);

    mode = running;
    runStatus.clear();
    runner.start(pl);
    runStatus = runner.status();
    relayout();
}

// "Uninstall" from a row's menu (after the question).
void MainComponent::startUninstall(const ToolDef& t) {
    if (runner.isRunning() || testMode)
        return;

    const Plan pl = makePlan(&t);
    if (pl.items.empty())
        return;

    runOrder = { t.id };
    mode = running;
    runner.start(pl);
    runStatus = runner.status();
    relayout();
}

// ---------------------------------------------------------------------------------------------------------------------
//  The big update message
//
//  Shown under the header as soon as Collector knows there's a newer Collector - big and friendly, not just the small
//  footer note. "Later" hides it until Collector starts again; it is also hidden while a run goes on.
//
//  (2026-11-30, commit 1a97fd3: "Big, friendly update message for Q itself at start", on top of the footer note.)
// ---------------------------------------------------------------------------------------------------------------------

bool MainComponent::showBanner() const {
    if (!self || bannerDismissed || mode == running)
        return false;

    const auto st = self->state();
    return st == SelfUpdate::newerOut || st == SelfUpdate::downloading || st == SelfUpdate::installing ||
           st == SelfUpdate::failed;
}

void MainComponent::paintBanner(juce::Graphics& g, juce::Rectangle<int> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto box = r.toFloat();

    // light: white with a blue frame (no tinted surfaces); dark: a little lighter than the window
    // (Bernd's look rule: light mode is white - never gray or beige surfaces.)
    if (L.isDark()) {
        g.setColour(p.accent.withAlpha(0.12f));
        g.fillRoundedRectangle(box, 12.0f);
    }
    g.setColour(p.accent);
    g.drawRoundedRectangle(box.reduced(0.75f), 12.0f, 1.5f);

    // the Collector icon, then the words
    if (auto* d = L.qIcon())
        d->drawWithin(g, { box.getX() + 16, box.getY() + 18, 44, 44 }, juce::RectanglePlacement::centred, 1.0f);

    // title and one line of text - they say what is going on
    const int tx = r.getX() + 16 + 56, tw = r.getWidth() - 16 - 56 - 16;
    const auto st = self->state();
    const juce::String v = shownVersion(self->tag());
    juce::String title, body;
    switch (st) {
        case SelfUpdate::downloading:
            title = "Updating Collector to " + v + juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6"));
            body = "Downloading " + juce::String(juce::roundToInt(juce::jmax(0.0, self->progress()) * 100)) +
                   "%. Collector starts again by itself when it's done.";
            break;
        case SelfUpdate::installing:
            title = "Updating Collector to " + v + juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6"));
            body = "Putting the new Collector in place. See you in a second.";
            break;
        case SelfUpdate::failed:
            title = "The update didn't work";
            body = "Reason: " + self->error() + ". Try again, or get it from the release page.";
            break;
        default:
            title = "Good news: Collector " + v + " is here!";
            body = "One click and Collector updates itself and starts again. Your tools stay as they are.";
            break;
    }

    g.setColour(p.ink);
    g.setFont(L.sans(18.0f, 700));
    g.drawText(title, tx, r.getY() + 12, tw, 24, juce::Justification::centredLeft, true);
    g.setColour(p.ink.withAlpha(0.8f));
    g.setFont(L.sans(13.0f));
    g.drawFittedText(body, tx, r.getY() + 36, tw, 18, juce::Justification::centredLeft, 1, 0.9f);

    // the buttons (their places come from layout()): What's new, Later, Update now - or a progress bar while it works
    const bool busy = st == SelfUpdate::downloading || st == SelfUpdate::installing;

    for (auto& h : hits) {
        if (h.kind == bannerNotes) {
            g.setColour(hoverKind == bannerNotes ? p.ink : p.accent);
            g.setFont(L.sans(13.0f, 600));
            g.drawText("What's new", h.r, juce::Justification::centredLeft, false);
        }
        if (h.kind == bannerLater && !busy) {
            g.setColour(hoverKind == bannerLater ? p.ink : p.sub);
            g.setFont(L.sans(14.0f, 600));
            g.drawText("Later", h.r, juce::Justification::centred, false);
        }
        if (h.kind == bannerUpdate) {
            const auto b = h.r.toFloat();
            if (busy) {
                // a progress bar in place of the button
                const auto bar = b.withSizeKeepingCentre(b.getWidth(), 6);
                g.setColour(p.barBg);
                g.fillRoundedRectangle(bar, 3);
                g.setColour(p.accent);
                const double v2 = st == SelfUpdate::installing ? 1.0 : juce::jmax(0.0, self->progress());
                g.fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * v2)), 3);
            } else {
                g.setColour(p.accent.withMultipliedAlpha(hoverKind == bannerUpdate ? 0.88f : 1.0f));
                g.fillRoundedRectangle(b, 8.0f);
                g.setColour(juce::Colours::white);
                g.setFont(L.sans(14.0f, 700));
                g.drawText(st == SelfUpdate::failed ? "Try again" : "Update now", h.r, juce::Justification::centred,
                           false);
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The timer (every 100 ms): the update note blinks every 0.7 s; progress and the busy bar move
// ---------------------------------------------------------------------------------------------------------------------

// The log dot blinks only for a few seconds after a serious problem, and not while installing - it should be seen,
// but not distract from the work.
// Why (2026-12-14, Bernd, Collector 1.6): it blinks only for serious problems (failed install or own update, a crash
// last time) and "should not distract". 8 seconds was in the preview he said OK to.
bool MainComponent::logBlinking() const {
    const auto& elog = ErrorLog::get();
    if (!elog.hasUnseen() || mode == running)
        return false;
    return (juce::Time::getCurrentTime() - elog.unseenSince()).inSeconds() < 8.0;
}

void MainComponent::timerCallback() {
    if (++blinkTicks >= 7) {
        blinkTicks = 0;
        blinkOn = !blinkOn;
        if ((self && self->state() == SelfUpdate::newerOut) || logBlinking())
            repaint();
    }

    // (the log dot's blinking has just ended: draw it still)
    const bool lb = logBlinking();
    if (lb != logWasBlinking) {
        logWasBlinking = lb;
        repaint();
    }

    if (mode == running ||
        (self && (self->state() == SelfUpdate::downloading || self->state() == SelfUpdate::installing)))
        repaint();
}

} // namespace q
