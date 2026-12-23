// =====================================================================================================================
//  MainComponent.cpp - Collector's one window: workers, layout, mouse, actions (see MainComponent.h)
//
//  Layout and colors follow the approved mockup (Collector app mockup, 2026-11-29). The drawing is in MainPaint.cpp.
//
//  The order in this file:
//    setup - news from the workers - layout - hints - mouse - menus and links - starting a run - the timer
// =====================================================================================================================

#include "MainComponent.h"
#include "ErrorLog.h"
#include "LogView.h"
#include "Look.h"
#include "MainSizes.h"
#include "Util.h"

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Small helpers
// ---------------------------------------------------------------------------------------------------------------------

juce::String versionText(const juce::String& v) {
    return v.isEmpty() ? utf8("\xe2\x80\x93") : shownVersion(v);
}

juce::String formatLabel(const juce::String& format) {
    return format.toUpperCase();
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
//  Setup
// ---------------------------------------------------------------------------------------------------------------------

MainComponent::MainComponent(bool off) : offline(off) {
    setOpaque(true);

    // the workers: tool list and versions, Collector's own update, what is installed
    if (!offline) {
        catalog = std::make_unique<Catalog>();
        catalog->onChange = [this] {
            catalogChanged();
        };
        model.setCatalog(catalog->snapshot());

        self = std::make_unique<SelfUpdate>();
        self->onChange = [this] {
            selfUpdateChanged();
        };
        self->onQuitForUpdate = [this] {
            if (onQuitForUpdate)
                onQuitForUpdate();
        };
        detect();
    }

    // the Runner reports while it works ...
    runner.onChange = [this] {
        runStatus = runner.status();
        runLine = runner.current();
        repaint();
    };

    // ... and once at the end
    runner.onFinished = [this] {
        if (mode == running)
            runFinished();
    };

    // the "Log" note in the footer follows the log
    ErrorLog::get().onChange = [this] {
        relayout();
    };

    // dark mode follows the system (unless the user picked a look); the timer moves blinking and busy bars
    juce::Desktop::getInstance().addDarkModeSettingListener(this);
    relayout();
    startTimer(100);
}

MainComponent::~MainComponent() {
    ErrorLog::get().onChange = nullptr;
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    stopTimer();
}

// (the Linux snapshot test only)
void MainComponent::setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, Mode m,
                                 const std::map<juce::String, ItemStatus>& run, const juce::String& line) {
    testMode = true;
#if JUCE_LINUX
    if (std::getenv("Q_TEST_UPDATE") != nullptr && !self)
        self = std::make_unique<SelfUpdate>();
#endif
    model.setCatalog(s);
    model.setFound({ inst, {} });
    mode = m;
    runStatus = run;
    runLine = line;
    if (mode == finished)
        doneLine = "1 step didn't work. Details: click Log at the bottom left.";
    relayout();
}

// ---------------------------------------------------------------------------------------------------------------------
//  News from the workers
// ---------------------------------------------------------------------------------------------------------------------

// New tool list or versions from GitHub.
void MainComponent::catalogChanged() {
    model.setCatalog(catalog->snapshot());

    // GitHub doesn't answer: a quiet note in the log (it fixes itself, so no dot)
    // (2026-12-14, Bernd, Collector 1.6: small things like no connection or GitHub's limit go into the log quietly.)
    const juce::String& problem = model.catalog().problem;
    if (problem.isNotEmpty() && problem != lastProblem)
        ErrorLog::get().add(ErrorLog::note, problem);
    lastProblem = problem;

    // A tool that is new in the list hasn't been looked for yet. (While the first look goes on: see detected().)
    // Why (2026-12-23, found while cleaning up): the computer was only searched for the tools built into Collector. A
    // tool added to tools.json later would have said "Checking ..." until the refresh arrow was clicked.
    if (!model.isDetecting() && model.hasUncheckedTools())
        detect();

    relayout();
}

void MainComponent::selfUpdateChanged() {
    // a failed own update goes into the log once (until it is tried again)
    const bool failed = self->state() == SelfUpdate::failed;
    if (failed && !selfFailLogged)
        ErrorLog::get().add(ErrorLog::serious,
                            "Collector's update to " + shownVersion(self->tag()) + " didn't work: " + self->error());
    selfFailLogged = failed;
    relayout();
}

// Looks (again) which tools are installed - in the background; the window updates when the answer is in. Until then
// the old state stays ("Checking ..." shows only the first time).
void MainComponent::detect() {
    if (offline)
        return;

    detector.reset(); // (a detector that still runs is stopped first)
    detector = std::make_unique<Detector>(model.tools(),
                                          [w = juce::WeakReference<MainComponent>(this)](const FoundTools& found) {
                                              juce::MessageManager::callAsync([w, found] {
                                                  if (w != nullptr)
                                                      w->detected(found);
                                              });
                                          });
}

void MainComponent::detected(const FoundTools& found) {
    model.setFound(found);

    // the tool list from GitHub came in while the detector was looking, with a tool it didn't know
    if (model.hasUncheckedTools())
        detect();

    relayout();
}

// The end of a run: count what worked, write down what didn't, look at the computer again.
void MainComponent::runFinished() {
    mode = finished;
    runStatus = runner.status();

    int ok = 0, bad = 0;
    for (auto& [id, status] : runStatus) {
        if (status.phase == ItemStatus::done)
            ok++;
        if (status.phase != ItemStatus::failed)
            continue;
        bad++;

        // every step that didn't work goes into the log as a serious problem: "Ahh! 1.5.5: download failed: ..."
        // (2026-12-14, Bernd's wish, Collector 1.6: app errors should light up a log that can be sent to support.)
        juce::String name = id;
        if (const auto* t = findById(model.tools(), id)) {
            const auto* release = model.catalog().foundRelease(id);
            name = t->name + " " + versionText(release != nullptr ? release->tag : juce::String());
        }
        ErrorLog::get().add(ErrorLog::serious,
                            name + ": " + (status.note.isNotEmpty() ? status.note : juce::String("didn't work")));
    }

    if (bad > 0)
        doneLine = juce::String(bad) + (bad == 1 ? " step" : " steps") +
                   " didn't work. Details: click Log at the bottom left.";
    else
        doneLine = ok > 0 ? "All done. Rescan your plug-ins in your DAW." : "Nothing was changed.";

    detect();

    // (a Windows uninstaller may still be finishing: look once more a little later)
    juce::Timer::callAfterDelay(6000, [w = juce::WeakReference<MainComponent>(this)] {
        if (w != nullptr && !w->runner.isRunning())
            w->detect();
    });

    relayout();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Layout: where everything is. Goes down the window from top to bottom and returns the height the window needs.
// ---------------------------------------------------------------------------------------------------------------------

int MainComponent::Places::rowTop(int i) const {
    return tools + SECTION + i * ROW;
}

int MainComponent::layout() {
    places = {};
    hits.clear();

    // ---- header ----
    hits.push_back({ { PAD, 16, 42, 42 }, qicon, 0 });
    hits.push_back({ refreshBox(), refresh, 0 });
    int y = HEADER;

    // ---- the big update message ----
    if (showBanner()) {
        layoutBanner(y);
        y += UPDATE_BOX;
    }

    // ---- the tools ----
    places.tools = y;
    const int toolCount = (int)model.tools().size();
    for (int i = 0; i < toolCount; i++)
        hits.push_back({ { 0, places.rowTop(i), W, ROW }, row, i });
    y = places.rowTop(toolCount);

    if (mode == picking) {
        // ---- the note when GitHub doesn't answer ----
        if (model.catalog().problem.isNotEmpty()) {
            places.problem = y;
            y += PROBLEM;
        }

        // ---- the format chips (each as wide as its name) ----
        places.formats = y;
        y += SECTION;
        int x = PAD;
        const auto formats = Model::formatsHere();
        for (int i = 0; i < formats.size(); i++) {
            const int w = (int)textWidth(Look::get().sans(12.5f, 700), formatLabel(formats[i])) + 26;
            hits.push_back({ { x, y + 4, w, 26 }, chip, i });
            x += w + 8;
        }
        y += CHIPS;

        // ---- the extras ----
        const int extraCount = (int)model.shownExtras().size();
        if (extraCount > 0) {
            places.extras = y;
            y += SECTION;
            for (int i = 0; i < extraCount; i++) {
                hits.push_back({ { PAD - 6, y, W - 2 * PAD + 12, EXTRA }, extra, i });
                y += EXTRA;
            }
        }
        y += 8;
    } else {
        places.runNote = y;
        y += RUN_NOTE;
    }

    // ---- the button ----
    places.action = y;
    hits.push_back({ { W - PAD - 170, y + 14, 170, 36 }, button, 0 });
    y += ACTION;

    layoutFooter(y);
    return y + FOOTER;
}

// The buttons of the big update message: Update now, Later, What's new. While the update runs there is a progress bar
// instead of the first two, so they can't be clicked then.
void MainComponent::layoutBanner(int y) {
    places.banner = y;
    const auto update = updateButtonBox(y);

    if (!self->isWorking()) {
        hits.push_back({ update, bannerUpdate, 0 });
        hits.push_back({ { update.getX() - 10 - 86, update.getY(), 86, 36 }, bannerLater, 0 });
    }
    hits.push_back({ { PAD + 16 + 56, update.getY() + 8, 90, 22 }, bannerNotes, 0 });
}

// The footer's texts are as wide as they are: from the left "Log" (only when the log has something in it) and the
// version, from the right dmajorsound.com and Collector's own update note (only when there is one).
void MainComponent::layoutFooter(int y) {
    places.footer = y;
    places.version = (float)PAD;

    if (!ErrorLog::get().entries().empty()) {
        // "Log" - with a dot before it as long as there's an unseen problem - then a thin line, 11 px before the version
        const float dot = ErrorLog::get().hasUnseen() ? 12.0f : 0.0f;
        const float line = (float)PAD + dot + textWidth(footerLogFont(), "Log") + 10;
        hits.push_back({ { PAD - 4, y + 6, (int)(line - PAD + 2), 22 }, logNote, 0 });
        places.version = line + 11;
    }

    places.siteText = (float)(W - PAD) - textWidth(footerFont(), "dmajorsound.com");
    hits.push_back({ { (int)places.siteText, y + 6, (int)(W - PAD - places.siteText), 22 }, site, 0 });

    if (const auto note = selfNoteText(); note.isNotEmpty()) {
        const float width = textWidth(footerFont(), note);
        places.selfNote = places.siteText - 18 - width;
        hits.push_back({ { (int)(places.selfNote - 12) - 4, y + 6, (int)(width + 20), 22 }, updateNote, 0 });
    }
}

// Layout, window size, repaint - after anything that changes what the window shows.
void MainComponent::relayout() {
    setSize(W, layout());
    repaint();
}

void MainComponent::repaintFooter() {
    repaint(0, places.footer, W, FOOTER);
}

// The clickable thing under the mouse.
const MainComponent::Hit* MainComponent::hitAt(juce::Point<int> p) const {
    for (auto& h : hits)
        if (h.r.contains(p))
            return &h;

    return nullptr;
}

const MainComponent::Hit* MainComponent::findHit(Kind k, int index) const {
    for (auto& h : hits)
        if (h.kind == k && h.index == index)
            return &h;

    return nullptr;
}

// The big update message is shown under the header as soon as Collector knows there's a newer Collector - big and
// friendly, not just the small footer note. "Later" hides it until Collector starts again; it is also hidden while a
// run goes on.
// (2026-11-30, commit 1a97fd3: "Big, friendly update message for Q itself at start", on top of the footer note.)
bool MainComponent::showBanner() const {
    return self != nullptr && !bannerDismissed && mode != running && (self->canInstall() || self->isWorking());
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
        case row:
            if (mode != picking)
                return {};
            return "Click to pick or unpick " + model.tools()[(size_t)h.index].name +
                   ". Right-click: uninstall, what's new, manual.";
        case chip:
            return formatHint(Model::formatsHere()[h.index]) + " Applies to every plug-in.";
        case extra:
            return model.shownExtras()[(size_t)h.index]->tip;
        case updateNote:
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
        case button:
        case none:
            break;
    }

    return {};
}

// ---------------------------------------------------------------------------------------------------------------------
//  The mouse
// ---------------------------------------------------------------------------------------------------------------------

// Hand cursor over what can be clicked; a repaint when the mouse moves to another thing (hint line, highlights).
void MainComponent::mouseMove(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    const Kind k = h ? h->kind : none;
    const int i = h ? h->index : -1;

    const bool clickable = h != nullptr && (k != row || mode == picking) && (k != updateNote || self->canInstall());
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

// A click. Right-click (or ctrl-click) opens a menu where there is one.
void MainComponent::mouseUp(const juce::MouseEvent& e) {
    const Hit* found = hitAt(e.getPosition());
    if (found == nullptr || !e.mouseWasClicked())
        return;

    const Hit h = *found; // (a copy: a click can lay the window out again)

    if (e.mods.isPopupMenu() && h.kind == row) {
        if (mode == picking)
            showRowMenu(model.tools()[(size_t)h.index]);
    } else if (e.mods.isPopupMenu() && h.kind == updateNote) {
        showUpdateMenu(h.r);
    } else {
        clicked(h);
    }
}

// What a click does depends on what was clicked.
void MainComponent::clicked(const Hit& h) {
    switch (h.kind) {
        case logNote:
            LogView::open(this);
            break;
        case qicon:
            switchLook();
            break;
        case refresh:
            refreshAll();
            break;
        case row:
            if (mode == picking)
                model.togglePick(model.tools()[(size_t)h.index]);
            break;
        case chip:
            model.toggleFormat(Model::formatsHere()[h.index]);
            break;
        case extra:
            model.toggleExtra(*model.shownExtras()[(size_t)h.index]);
            break;
        case button:
            if (mode == running)
                runner.cancel();
            else if (mode == finished)
                backToPicking();
            else
                startRun(model.installPlan());
            break;
        case updateNote:
        case bannerUpdate:
            self->install();
            break;
        case bannerLater:
            bannerDismissed = true;
            relayout();
            break;
        case bannerNotes:
            openUrl(self->page());
            break;
        case site:
            openUrl("https://dmajorsound.com/software/");
            break;
        case none:
            break;
    }

    repaint();
}

// The Collector icon: System -> Dark -> Light -> System.
void MainComponent::switchLook() {
    auto& look = Look::get();
    look.setMode((Look::Mode)(((int)look.mode() + 1) % 3));
}

// The refresh arrow: ask GitHub and look at the computer again; the user's ticks are forgotten.
void MainComponent::refreshAll() {
    if (mode == running || !catalog)
        return;

    model.clearPicks();
    catalog->refresh();
    detect();
}

// "Done" after a run.
void MainComponent::backToPicking() {
    mode = picking;
    runStatus.clear();
    model.clearPicks();
    relayout();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Menus, links
// ---------------------------------------------------------------------------------------------------------------------

// The right-click menu of a row: Uninstall ..., What's new, Open manual.
void MainComponent::showRowMenu(const ToolDef& t) {
    const auto* release = model.catalog().foundRelease(t.id);
    const juce::String page = release != nullptr ? release->page : juce::String();

    const auto* info = model.installedInfo(t.id);
    bool canRemove = info != nullptr && info->present;
#if JUCE_MAC
    canRemove = canRemove && model.canInstall(t) && t.os.uninstall.isNotEmpty(); // (it is in the tool's disk image)
#endif

    enum { uninstallItem = 1, notesItem, manualItem };
    juce::PopupMenu m;
    m.addItem(uninstallItem, "Uninstall " + t.name + utf8(" \xe2\x80\xa6"), canRemove);
    m.addSeparator();
    m.addItem(notesItem, "What's new", page.isNotEmpty());
    m.addItem(manualItem, "Open manual", t.manual.isNotEmpty());

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [w = juce::WeakReference<MainComponent>(this), t, page](int picked) {
                        if (w == nullptr)
                            return;
                        if (picked == uninstallItem)
                            w->askUninstall(t);
                        if (picked == notesItem)
                            w->openUrl(page);
                        if (picked == manualItem)
                            w->openUrl(t.manual);
                    });
}

// Uninstall: asked once more, then a run with only this tool.
void MainComponent::askUninstall(const ToolDef& t) {
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                     .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle("Uninstall " + t.name + "?")
                                     .withMessage("Collector removes " + t.name +
                                                  " from this computer, in every format. Your projects and "
                                                  "presets stay as they are.\n\nQuit your DAW first.")
                                     .withButton("Uninstall", 1)
                                     .withButton("Cancel", 0)
                                     .withAssociatedComponent(this),
                                 [w = juce::WeakReference<MainComponent>(this), id = t.id](int answer) {
                                     if (answer == 1 && w != nullptr)
                                         w->startRun(w->model.uninstallPlan(id));
                                 });
}

// The right-click menu of Collector's own update note.
void MainComponent::showUpdateMenu(juce::Rectangle<int> note) {
    enum { installItem = 1, notesItem };
    juce::PopupMenu m;
    m.addItem(installItem, "Download and install", self->canInstall());
    m.addItem(notesItem, "What's new", self->page().isNotEmpty());

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(note)),
                    [w = juce::WeakReference<MainComponent>(this)](int picked) {
                        if (w == nullptr)
                            return;
                        if (picked == installItem)
                            w->self->install();
                        if (picked == notesItem)
                            w->openUrl(w->self->page());
                    });
}

// Opens a web page - only addresses Collector trusts (GitHub and dmajorsound).
void MainComponent::openUrl(const juce::String& u) const {
    if (trustedUrl(u))
        juce::URL(u).launchInDefaultBrowser();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Starting a run (the Install button, or "Uninstall" from a row's menu)
// ---------------------------------------------------------------------------------------------------------------------

void MainComponent::startRun(const Plan& plan) {
    if (testMode || runner.isRunning() || (plan.items.empty() && plan.removeFiles.isEmpty()))
        return;

    mode = running;
    runner.start(plan);
    runStatus = runner.status();
    relayout();
}

// ---------------------------------------------------------------------------------------------------------------------
//  The timer (every 100 ms): the dots in the footer blink every 0.7 s, the busy bars move
//
//  Why only parts of the window are drawn again (2026-12-23, Bernd's wish: speed up): what moves is a few pixels wide.
//  Before, the whole window with every icon and text was drawn 10 times a second during an install.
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
    const bool logBlinks = logBlinking();

    if (++blinkTicks >= 7) {
        blinkTicks = 0;
        blinkOn = !blinkOn;
        if (logBlinks || (self && self->state() == SelfUpdate::newerOut))
            repaintFooter();
    }

    // (the log dot's blinking has just begun or ended: draw it still)
    if (logBlinks != logWasBlinking) {
        logWasBlinking = logBlinks;
        repaintFooter();
    }

    // the moving highlight in the bar of a tool that is being installed
    if (mode == running)
        for (int i = 0; i < (int)model.tools().size(); i++)
            if (const auto* status = runStatusOf(model.tools()[(size_t)i]);
                status != nullptr && status->phase == ItemStatus::installing)
                repaint(checkColumn(places.rowTop(i)));
}

} // namespace q
