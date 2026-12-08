#pragma once
// What Collector offers: the tool list (tools.json, read from GitHub on every start, the built-in copy when GitHub can't
// be reached), and for every tool its newest release on GitHub. Loads in the background; the window is told
// (onChange, on the message thread) whenever something arrived.
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <mutex>

namespace q {

// How one system (macOS or Windows) installs a tool - the "mac" / "win" part of a tool in tools.json.
struct OsDef {
    juce::String pkg, uninstall;          // macOS: the installer and uninstaller packages inside the tool's .dmg
    juce::String receipt;                 // macOS: package id; plug-ins add ".vst3" / ".au" / ".clap"
    juce::String bundle;                  // plug-ins: the file name without extension (Ahh -> Ahh.vst3)
    juce::String file;                    // other tools: the file that shows it is installed
    juce::String appid;                   // Windows: Inno Setup AppId (the uninstall key is "<appid>_is1")
    bool admin = true;                    // Windows: the setup needs administrator rights
    std::map<juce::String, juce::String> formats;      // Collector's format ("vst3", "au", "clap") -> the installer's choice
    juce::StringArray always;                          // choices that are always on (e.g. Alfred's neural engine)
    std::map<juce::String, juce::StringArray> extras;  // extra id -> the installer's choices it switches on
    juce::StringArray visibleWith;                     // Windows: with these extras the setup runs visibly
    bool valid = false;
};

struct ToolDef {
    juce::String id, name, what, repo, kind, iconPath, manual;
    OsDef os;                             // the part for the system Collector runs on
    bool isPlugin() const { return kind == "plugin"; }
};

struct ExtraDef {
    juce::String id, tool, title, size, tip;
    bool byDefault = false;
    juce::String licTitle, licIntro, licTextUrl, licPage;   // a license that must be accepted first (may be empty)
};

// The newest release of one tool
struct Release {
    int state = 0;                        // 0 still asking, 1 found, 2 no answer / no release
    juce::String tag, page, asset;        // tag, release page, this system's installer
    juce::int64 size = 0;                 // installer size in bytes
    juce::String error;                   // why there's no answer
};

class Catalog : private juce::Thread, private juce::AsyncUpdater {
public:
    Catalog();
    ~Catalog() override;
    void refresh();                       // asks GitHub again (the ↻ button)
    std::function<void()> onChange;

    // a copy of the current state, safe to use on the message thread
    struct Snapshot {
        std::vector<ToolDef> tools;
        std::vector<ExtraDef> extras;
        std::map<juce::String, Release> releases;
        std::map<juce::String, juce::Image> icons;
        bool listFromNetwork = false;     // false: GitHub didn't answer, the built-in list is shown
        bool loading = true;
        juce::String problem;             // a sentence for the user when GitHub doesn't answer
        bool problemSoft = false;         // true: Collector still shows versions (from last time) - not drawn in red
    };
    Snapshot snapshot() const;

    // parses a tools.json text; tools or extras that don't pass the checks are left out
    static bool parse(const juce::String& json, std::vector<ToolDef>& tools, std::vector<ExtraDef>& extras);

private:
    void run() override;
    void handleAsyncUpdate() override;
    Release fetchRelease(const ToolDef& t, int& status);
    bool loadVersionList(const std::vector<ToolDef>& tools, std::map<juce::String, Release>& found, juce::int64& time,
                         int& status, const std::function<bool()>& cancelled);
    static void saveCache(const std::map<juce::String, Release>& found);
    static bool loadCache(const std::vector<ToolDef>& tools, std::map<juce::String, Release>& found, juce::int64& time);
    mutable std::mutex mu;
    Snapshot s;
};

// the version list the Collector repository keeps (tools/make_versions.py), as JSON
bool fetchVersionList(juce::var& list, int& status, const std::function<bool()>& cancelled = {});

// this system's installer among a release's files: "...mac.dmg" on macOS, "...win64.exe" on Windows, never an uninstaller
bool installerForThisSystem(const juce::String& url, const juce::String& repo);

} // namespace q
