#pragma once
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
//  Everything is drawn by hand (no stock widgets), so it looks the same on macOS and Windows. Clicks are found through
//  a list of "hits": layout() writes down where every clickable thing is, the mouse functions look it up.
// =====================================================================================================================

#include "Catalog.h"
#include "Installed.h"
#include "Runner.h"
#include "SelfUpdate.h"
#include <set>

namespace q {

class MainComponent : public juce::Component, private juce::Timer, private juce::DarkModeSettingListener {
public:
    // offline: don't ask GitHub and don't look at the computer (the snapshot test fills in a state itself)
    explicit MainComponent(bool offline = false);
    ~MainComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override {}

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    // for the app: is a run going on (then quitting asks first), and stop it
    bool isBusy() const { return runner.isRunning(); }
    void cancelRun() { runner.cancel(); }

    // the new Collector is starting: the app should quit
    std::function<void()> onQuitForUpdate;

    // (the Linux snapshot test: shows a made-up state without asking GitHub)
    void setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, int mode,
                      const std::map<juce::String, ItemStatus>& run, const juce::String& runLine);

private:
    // ---- what the window is doing ----
    enum Mode {
        picking, // the user picks tools, formats, extras
        running, // downloading and installing
        finished // done - the rows show the result until "Done" is clicked
    };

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

    // ---- reacting to the background work ----
    void timerCallback() override; // blinking note, moving progress bars
    void darkModeSettingChanged() override { repaint(); }
    void catalogChanged();    // new tool list or versions from GitHub
    void detect();            // which tools are installed (background thread)
    void recomputeDefaults(); // untick the rows the user hasn't touched (nothing is ticked by itself since 1.7)

    // ---- layout and hits ----
    int layout();    // fills "hits", returns the window height
    void relayout(); // layout() + size + repaint
    const Hit* hitAt(juce::Point<int> p) const;
    juce::String hintFor(const Hit& h) const; // the hint text in the action bar

    // ---- what a row shows ----
    struct RowState {
        juce::String top;    // the newest version ("1.4.0")
        juce::String status; // "Up to date", "Update", "Not installed", "Downloading ... 40%", ...
        juce::Colour statusColour;
        bool dot = false;        // red dot before the status (an update is out)
        bool arrow = false;      // "Update a -> b" with a drawn arrow
        bool check = false;      // a check mark before the status
        juce::String from, to;   // the versions of "Update a -> b"
        bool selectable = false; // the checkbox can be used
    };
    RowState rowState(int i) const;

    // How a tool's tile is marked: green when it is installed and up to date, red when an update is out, plain when
    // it is not on this computer (or nothing is known yet).
    // Why (2026-12-14, Bernd's wish, Collector 1.7, PR #2): installed tools looked gray like the others; they should
    // be green (text and frame), and a tool with an update red.
    enum class Mark { plain, installed, update };
    Mark markOf(const ToolDef& t) const;

    bool actionable(const ToolDef& t) const;          // has an installer for this system
    juce::StringArray formatsHere() const;            // the formats this system knows
    std::vector<const ExtraDef*> shownExtras() const; // the extras that make sense right now
    int pickedCount() const;                          // how many tools are ticked
    juce::int64 pickedBytes() const;                  // how much they are to download

    // ---- actions ----
    Plan makePlan(const ToolDef* uninstallOnly = nullptr) const; // what the Runner should do
    void startInstall();
    void startUninstall(const ToolDef& t);
    void toggleRow(int i);
    void toggleExtra(const ExtraDef& x);
    void showRowMenu(int i);                   // right-click on a row
    void openUrl(const juce::String& u) const; // only our own addresses

    // ---- drawing ----
    void paintRow(juce::Graphics& g, int i, juce::Rectangle<int> r);
    void paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled);
    void paintFooter(juce::Graphics& g, juce::Rectangle<int> r);
    bool logBlinking() const; // is the log dot blinking right now (only shortly after a serious problem)?
    bool showBanner() const;  // is the big update message shown?
    void paintBanner(juce::Graphics& g, juce::Rectangle<int> r);

    // ---- the state ----
    bool offline;
    Catalog::Snapshot snap;                          // tool list, versions, icons (from Catalog)
    std::map<juce::String, InstalledInfo> installed; // what is on this computer
    juce::Array<juce::File> oldRoomservice;          // files of the old Roomservice, if any
    bool detecting = true;                           // still looking at the computer

    std::map<juce::String, bool> ticked;   // tool id -> picked
    std::set<juce::String> touched;        // rows the user changed (a refresh keeps them)
    std::set<juce::String> formats;        // picked formats
    std::map<juce::String, bool> extrasOn; // extra id -> picked

    Mode mode = picking;
    std::vector<juce::String> runOrder;           // the tools of the current run, in order
    std::map<juce::String, ItemStatus> runStatus; // their status (from the Runner)
    juce::String runLine;                         // "2 of 3 · Binocular 1.4.0"
    juce::String doneLine;                        // what the run came to
    bool testMode = false;
    bool bannerDismissed = false; // "Later" on the big update message (until Collector starts again)
    bool selfFailLogged = false;  // Collector's own failed update is in the log already
    juce::String lastProblem;     // the last "GitHub doesn't answer" note in the log (to write each one once)

    // ---- the mouse ----
    std::vector<Hit> hits;
    int hoverIndex = -1;
    Kind hoverKind = none;
    bool blinkOn = true; // the update note's dot
    int blinkTicks = 0;
    bool logWasBlinking = false; // (to draw the log dot still once its blinking ends)

    // ---- the workers ----
    std::unique_ptr<Catalog> catalog; // asks GitHub
    Runner runner;                    // downloads and installs
    std::unique_ptr<SelfUpdate> self; // Collector's own update
    std::unique_ptr<juce::Thread> detector;

    JUCE_DECLARE_WEAK_REFERENCEABLE(MainComponent)
};

} // namespace q
