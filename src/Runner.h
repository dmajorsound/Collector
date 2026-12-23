#pragma once
// The work behind the Install button (and behind "Uninstall" in a tool's menu): downloads each picked tool's own
// installer from its newest GitHub release, then runs those installers one after the other, silently, with only the
// picked formats and extras.
//
// Administrator rights are asked for once per run:
//   macOS:   one shell script (written by Collector, see Runner.cpp) runs all installers through `installer`, started with
//            "do shell script ... with administrator privileges" - one password dialog
//   Windows: Collector starts a second copy of itself with administrator rights ("runas", one UAC prompt) that runs the
//            setups of the tools that need them; tools that don't (OLAAF) run without
#include "Catalog.h"
#include "Installed.h"

namespace q {

struct PlanItem {
    ToolDef tool;
    Release release;
    bool uninstall = false;
    juce::StringArray on;    // the installer's choices / components to install
    juce::StringArray known; // every choice the installer has (those not in "on" are switched off)
    bool visible = false;    // Windows: run the setup with its own pages (visible_with in tools.json)
};

struct Plan {
    std::vector<PlanItem> items;
    juce::Array<juce::File> removeFiles;                            // old Roomservice files
    std::vector<std::pair<juce::String, juce::String>> manualLinks; // tool name, manual address
};

struct ItemStatus {
    enum Phase { waiting, downloading, installing, done, failed, cancelled };
    bool isEnded() const { return phase == done || phase == failed || phase == cancelled; }

    Phase phase = waiting;
    double progress = 0.0; // downloading: 0..1, -1 = size unknown
    juce::String note;     // failed: the reason
};

class Runner : private juce::Thread, private juce::AsyncUpdater {
public:
    Runner();
    ~Runner() override;
    void start(const Plan& p);
    void cancel(); // stops downloads; an installer that already runs finishes its tool
    bool isRunning() const { return running.load(); }
    std::map<juce::String, ItemStatus> status() const; // by tool id, plus "roomservice" and "manuals"
    juce::String current() const;                      // "2 of 3 · Binocular 1.3.1"
    std::function<void()> onChange;                    // message thread
    std::function<void()> onFinished;

    // Windows: the copy of Collector started with administrator rights runs this and quits (see Main.cpp)
    static int runElevatedJobs(const juce::File& jobFile);

private:
    void run() override;
    void handleAsyncUpdate() override;
    void set(const juce::String& id, ItemStatus::Phase ph, double prog = 0.0, const juce::String& note = {});
    void readStatusFile(const juce::File& f, const std::vector<PlanItem*>& items);
    void setCurrent(const juce::String& line); // the line current() returns
    void installAll(const std::vector<PlanItem*>& items, const juce::File& dir);
    void endUnfinished(bool refused, const char* installerName);
    void writeManualLinks();
    Plan plan;
    mutable std::mutex mu;
    std::map<juce::String, ItemStatus> st;
    juce::String cur;
    std::atomic<bool> running{ false }, stopRequested{ false };
};

// macOS: the shell script that installs the picked tools (run once with administrator rights). Also writes each
// tool's choices file into dir.
juce::String macInstallScript(const std::vector<PlanItem*>& items, const juce::Array<juce::File>& removeFiles,
                              const juce::File& dir, const juce::File& status, const juce::File& log);

// the folder Collector downloads into (its cache folder)
juce::File workFolder();

} // namespace q
