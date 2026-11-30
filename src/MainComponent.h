#pragma once
// Collector's one window: the tools with what's new and what's missing, the plug-in formats, the extras, the Install
// button, and the footer every dmajorsound tool has. Everything is drawn here (no stock widgets), so it looks the
// same on macOS and Windows.
#include "Catalog.h"
#include "Installed.h"
#include "Runner.h"
#include "SelfUpdate.h"
#include <set>

namespace q {

class MainComponent : public juce::Component, private juce::Timer, private juce::DarkModeSettingListener {
public:
    explicit MainComponent(bool offline = false);
    ~MainComponent() override;
    void paint(juce::Graphics& g) override;
    void resized() override {}
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool isBusy() const { return runner.isRunning(); }
    void cancelRun() { runner.cancel(); }
    std::function<void()> onQuitForUpdate;

    // (the Linux snapshot test: shows a made-up state without asking GitHub)
    void setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst,
                      int mode, const std::map<juce::String, ItemStatus>& run, const juce::String& runLine);

private:
    enum Mode { picking, running, finished };
    enum Kind { none, row, qicon, refresh, chip, extra, button, updateNote, site, bannerUpdate, bannerLater, bannerNotes };
    struct Hit { juce::Rectangle<int> r; Kind kind; int index; };

    void timerCallback() override;
    void darkModeSettingChanged() override { repaint(); }
    void catalogChanged();
    void detect();                                  // which tools are installed (background)
    void recomputeDefaults();
    int layout();                                   // fills hits, returns the height
    void relayout();
    const Hit* hitAt(juce::Point<int> p) const;
    juce::String hintFor(const Hit& h) const;

    // what a row shows
    struct RowState { juce::String top, status; juce::Colour statusColour; bool dot = false, arrow = false, check = false;
                      juce::String from, to; bool selectable = false; };
    RowState rowState(int i) const;
    bool actionable(const ToolDef& t) const;        // has an installer for this system
    juce::StringArray formatsHere() const;          // the formats this system knows
    std::vector<const ExtraDef*> shownExtras() const;
    int pickedCount() const;
    juce::int64 pickedBytes() const;
    Plan makePlan(const ToolDef* uninstallOnly = nullptr) const;
    void startInstall();
    void startUninstall(const ToolDef& t);
    void toggleRow(int i);
    void toggleExtra(const ExtraDef& x);
    void showRowMenu(int i);
    void showLicense(const ExtraDef& x, std::function<void()> accepted);
    void openUrl(const juce::String& u) const;

    // drawing
    void paintRow(juce::Graphics& g, int i, juce::Rectangle<int> r);
    void paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled);
    void paintFooter(juce::Graphics& g, juce::Rectangle<int> r);

    bool offline;
    Catalog::Snapshot snap;
    std::map<juce::String, InstalledInfo> installed;
    juce::Array<juce::File> oldRoomservice;
    bool detecting = true;
    std::map<juce::String, bool> ticked;            // tool id -> picked
    std::set<juce::String> touched;                 // rows the user changed (refresh keeps them)
    std::set<juce::String> formats;                 // picked formats
    std::map<juce::String, bool> extrasOn;
    Mode mode = picking;
    std::vector<juce::String> runOrder;             // the tools of the current run, in order
    std::map<juce::String, ItemStatus> runStatus;
    juce::String runLine, doneLine;
    bool testMode = false;
    bool bannerDismissed = false;                   // "Later" on the big update message (until Collector starts again)
    bool showBanner() const;
    void paintBanner(juce::Graphics& g, juce::Rectangle<int> r);

    std::vector<Hit> hits;
    int hoverIndex = -1;
    Kind hoverKind = none;
    bool blinkOn = true;
    int blinkTicks = 0;

    std::unique_ptr<Catalog> catalog;
    Runner runner;
    std::unique_ptr<SelfUpdate> self;
    std::unique_ptr<juce::Thread> detector;
    JUCE_DECLARE_WEAK_REFERENCEABLE(MainComponent)
};

} // namespace q
