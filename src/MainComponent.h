// =====================================================================================================================
//  MainComponent.h - Collector's one window
//
//  From top to bottom:
//    header        Collector icon, name, subtitle; the refresh arrow and the dmajorsound logo on the right
//    update note   the big friendly message when a newer Collector is out (SelfUpdate)
//    Tools         one row per tool: newest version, what is installed here, status, checkbox
//    formats       VST3 / AU / CLAP - one choice for all plug-ins
//    Extras        removing the old Roomservice, manual links
//    action bar    a hint on the left (what the mouse points at), the Install button on the right
//    footer        the "Log" note (after problems), version, "developed with AI assistance", Collector's own update
//                  note, dmajorsound.com
//
//  Everything is drawn by hand (no stock widgets), so it looks the same on macOS and Windows.
//
//  Who does what:
//    Model               what is known and picked - no drawing
//    MainComponent.cpp   connects the workers (Catalog, Detector, Runner, SelfUpdate) with the Model, works out where
//                        everything is (layout), reacts to the mouse
//    MainPaint.cpp       draws it
//  layout() is the only place that decides where things are: it fills "places" (where each section starts) and "hits"
//  (every clickable area). Painting and the mouse only read them.
//  Why (2026-12-23, Bernd's wish: clean, readable code): before, paint() counted down the window a second time and moved
//  the clickable areas of the footer while drawing.
// =====================================================================================================================

#pragma once

#include "Detector.h"
#include "Model.h"
#include "SelfUpdate.h"

namespace q {

class MainComponent : public juce::Component, private juce::Timer, private juce::DarkModeSettingListener {
public:
    // offline: don't ask GitHub and don't look at the computer (the snapshot test fills in a state itself)
    explicit MainComponent(bool offline = false);
    ~MainComponent() override;

    void paint(juce::Graphics& g) override;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    // for the app: is a run going on (then quitting asks first), and stop it
    bool isBusy() const { return runner.isRunning(); }
    void cancelRun() { runner.cancel(); }

    // the new Collector is starting: the app should quit
    std::function<void()> onQuitForUpdate;

    // ---- what the window is doing ----
    enum Mode {
        picking, // the user picks tools, formats, extras
        running, // downloading and installing
        finished // done - the rows show the result until "Done" is clicked
    };

    // (the Linux snapshot test: shows a made-up state without asking GitHub)
    void setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, Mode m,
                      const std::map<juce::String, ItemStatus>& run, const juce::String& line);

private:
    // ---- the clickable things ----
    enum Kind {
        none,
        row,          // a tool's row
        qicon,        // the Collector icon (switches System / Dark / Light)
        refresh,      // the refresh arrow
        chip,         // a plug-in format
        extra,        // an extra's checkbox line
        button,       // Install / Cancel / Done
        updateNote,   // Collector's own update note in the footer
        logNote,      // "Log" at the left of the footer (opens the log window)
        site,         // dmajorsound.com in the footer
        bannerUpdate, // "Update now" in the big update message
        bannerLater,  // "Later"
        bannerNotes   // "What's new"
    };

    // One clickable area: where it is, what it is, and which one (row number, format number, ...).
    struct Hit {
        juce::Rectangle<int> r;
        Kind kind;
        int index;
    };

    // Where each section of the window starts (y). -1: not shown right now.
    struct Places {
        int banner = -1;  // the big update message
        int tools = -1;   // the title "Tools"; the rows follow below it
        int problem = -1; // the note when GitHub doesn't answer
        int formats = -1; // the title "Plug-in formats"
        int extras = -1;  // the title "Extras"
        int runNote = -1; // the line while installing and after
        int action = -1;  // the action bar
        int footer = -1;

        // the footer's texts (x), from left to right
        float version = 0;
        float selfNote = 0;
        float siteText = 0;

        int rowTop(int i) const;
    };

    // ---- reacting to the background work ----
    void timerCallback() override; // blinking dots, the busy bars
    void darkModeSettingChanged() override { repaint(); }
    void catalogChanged();    // new tool list or versions from GitHub
    void selfUpdateChanged(); // Collector's own update moved on
    void runFinished();       // the Runner is through
    void detect();            // which tools are installed (background thread)
    void detected(const FoundTools& found);

    // ---- layout and hits ----
    int layout(); // fills "places" and "hits", returns the window height
    void layoutBanner(int y);
    void layoutFooter(int y);
    void relayout(); // layout() + size + repaint
    void repaintFooter();
    const Hit* hitAt(juce::Point<int> p) const;
    const Hit* findHit(Kind k, int index = 0) const; // nullptr: not in the window right now
    juce::String hintFor(const Hit& h) const;        // the hint text in the action bar

    // ---- what is shown ----
    struct RowState {
        juce::String status; // "Up to date", "Update", "Not installed", "Downloading ... 40%", ...
        juce::Colour statusColour;
        bool check = false;      // a check mark before the status
        juce::String from, to;   // an update is out: "Update <from> -> <to>", with a red dot and a drawn arrow
        bool selectable = false; // the checkbox can be used
    };
    RowState rowState(const ToolDef& t) const;
    RowState runRowState(const ToolDef& t) const;
    const ItemStatus* runStatusOf(const ToolDef& t) const; // nullptr: not part of this run
    juce::String installedText(const ToolDef& t) const;    // "Installed 1.3.5 · VST3, AU"
    juce::String extraTitle(const ExtraDef& x) const;
    juce::String actionText() const;   // the line left of the button
    juce::String selfNoteText() const; // Collector's own update note in the footer (empty: none)
    bool logBlinking() const;          // is the log dot blinking right now (only shortly after a serious problem)?
    bool showBanner() const;           // is the big update message shown?

    // ---- actions ----
    void clicked(const Hit& h);
    void startRun(const Plan& plan);
    void switchLook();
    void refreshAll();
    void backToPicking();
    void showRowMenu(const ToolDef& t);
    void showUpdateMenu(juce::Rectangle<int> note);
    void askUninstall(const ToolDef& t);
    void openUrl(const juce::String& u) const; // only our own addresses

    // ---- drawing (MainPaint.cpp) ----
    bool isHovered(Kind k, int index = 0) const { return hoverKind == k && hoverIndex == index; }
    void paintHeader(juce::Graphics& g);
    void paintBanner(juce::Graphics& g, int y);
    void paintSectionTitle(juce::Graphics& g, const juce::String& title, int y);
    void paintOverview(juce::Graphics& g, int y);
    void paintRow(juce::Graphics& g, int i);
    void paintRowStatus(juce::Graphics& g, const RowState& s, int y);
    void paintRowBar(juce::Graphics& g, const ItemStatus& status, juce::Rectangle<float> column);
    void paintProblem(juce::Graphics& g, int y);
    void paintFormats(juce::Graphics& g, int y);
    void paintExtras(juce::Graphics& g, int y);
    void paintRunNote(juce::Graphics& g, int y);
    void paintActionBar(juce::Graphics& g, int y);
    void paintFooter(juce::Graphics& g, int y);

    // ---- the state ----
    const bool offline;
    Model model; // tools, versions, what is installed, what is picked

    Mode mode = picking;
    std::map<juce::String, ItemStatus> runStatus; // the steps of the current run (from the Runner)
    juce::String runLine;                         // "2 of 3 · Binocular 1.4.0"
    juce::String doneLine;                        // what the run came to
    bool testMode = false;
    bool bannerDismissed = false; // "Later" on the big update message (until Collector starts again)
    bool selfFailLogged = false;  // Collector's own failed update is in the log already
    juce::String lastProblem;     // the last "GitHub doesn't answer" note in the log (to write each one once)

    // ---- where things are, and the mouse ----
    Places places;
    std::vector<Hit> hits;
    int hoverIndex = -1;
    Kind hoverKind = none;
    bool blinkOn = true; // the blinking dots in the footer
    int blinkTicks = 0;
    bool logWasBlinking = false; // (to draw the log dot still once its blinking ends)

    // ---- the workers ----
    std::unique_ptr<Catalog> catalog; // asks GitHub
    Runner runner;                    // downloads and installs
    std::unique_ptr<SelfUpdate> self; // Collector's own update
    std::unique_ptr<Detector> detector;

    JUCE_DECLARE_WEAK_REFERENCEABLE(MainComponent)
};

// A tool's version as shown: "1.4.0", "0.52 beta" - or a dash when there is none.
juce::String versionText(const juce::String& v);

// A format's name on its chip: "vst3" -> "VST3".
juce::String formatLabel(const juce::String& format);

} // namespace q
