// =====================================================================================================================
//  Catalog.h - what Collector offers
//
//  - the tool list (tools.json): read from GitHub on every start; the copy built into the app when GitHub can't be
//    reached
//  - for every tool its newest release: from the version list the Collector repository keeps (versions.json), from
//    GitHub's API when that list is missing or old, or - when nothing answers - from what Collector saw last time
//
//  Everything loads in a background thread. The window is told (onChange, on the message thread) whenever something
//  arrived, and then takes a copy of the current state with snapshot().
// =====================================================================================================================

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <mutex>

namespace q {

// How one system (macOS or Windows) installs a tool: the "mac" or "win" part of a tool in tools.json.
struct OsDef {
    juce::String pkg;       // macOS: the installer package inside the tool's .dmg ("Install Ahh.pkg")
    juce::String uninstall; // macOS: the uninstaller package inside the same .dmg
    juce::String receipt;   // macOS: package id; plug-ins add ".vst3" / ".au" / ".clap"
    juce::String bundle;    // plug-ins: the file name without extension (Ahh -> Ahh.vst3)
    juce::String file;      // other tools: the one file that shows the tool is installed
    juce::String appid;     // Windows: Inno Setup AppId (the uninstall key is "<appid>_is1")
    bool admin = true;      // Windows: the setup needs administrator rights

    std::map<juce::String, juce::String> formats;     // Collector's format ("vst3", ...) -> the installer's choice
    juce::StringArray always;                         // choices that are always on (e.g. Alfred's neural engine)
    std::map<juce::String, juce::StringArray> extras; // extra id -> the installer's choices it switches on
    juce::StringArray visibleWith;                    // Windows: with these extras the setup shows its own pages

    // Old files a newer version of the tool no longer has (Alfred's Restore/Sidon models before 0.55). After the
    // tool's installer ran without an error, Collector removes those of them that are still there - the installer
    // may have removed them itself already. "remove_old" in tools.json; see oldFilesFolder() in Util.h for where.
    // Why (2026-12-13, Bernd's decision for Alfred 0.55): Collector clears the old Restore/Sidon models away (about
    // 340 MB). Bernd first picked "Alfred's installer does it", then corrected it to Collector. His rules: only AFTER
    // the installer succeeded (a failed install leaves the old Alfred and its models alone), and each file is checked
    // first, because Alfred 0.55's own installer may have removed it already - so this is a safety net. The list sits
    // in tools.json, not in the code: no new Collector needed when it changes.
    juce::String oldFolder;        // the folder they lie in ("/Library/Application Support/dmajorsound/Alfred")
    juce::StringArray oldFiles;    // their names inside it ("restore.fp16.onnx", ...)
    juce::StringArray oldReceipts; // macOS: package ids for macOS to forget ("com.dmajorsound.alfred.restore")
    juce::String oldSince;         // only when the version installed is this one or newer ("0.55"; empty: always)
                                   // (2026-12-13: Alfred 0.55 was not online yet; 0.54 still needs its models)

    bool valid = false; // passed all checks (see Catalog::parse)
};

// One tool from tools.json.
struct ToolDef {
    juce::String id;       // "ahh"
    juce::String name;     // "Ahh!"
    juce::String what;     // "Room simulation · stereo, 5.1, Dolby Atmos"
    juce::String repo;     // the GitHub repository under dmajorsound ("Ahhh")
    juce::String kind;     // "plugin", or anything else (e.g. "reaper" for a REAPER extension)
    juce::String iconPath; // the icon in the Collector repository (for tools added after this build)
    juce::String manual;   // the manual's address
    OsDef os;              // the part for the system Collector runs on

    bool isPlugin() const { return kind == "plugin"; }
};

// One extra from tools.json (removing the old Roomservice, manual links).
struct ExtraDef {
    juce::String id, tool, title, size, tip; // tool: the tool it belongs to (may be empty)
    bool byDefault = false;
};

// The entry with this id in a list of tools or extras; nullptr when there is none.
template <typename Def>
const Def* findById(const std::vector<Def>& list, const juce::String& id) {
    for (auto& entry : list)
        if (entry.id == id)
            return &entry;

    return nullptr;
}

// The newest release of one tool.
struct Release {
    enum State {
        asking,  // no answer yet
        found,   // the release is known
        notFound // no answer / no release (see error)
    };

    State state = asking;
    juce::String tag;     // "v1.4.0"
    juce::String page;    // its release page
    juce::String asset;   // this system's installer
    juce::int64 size = 0; // installer size in bytes
    juce::String error;   // why there is no answer

    bool isFound() const { return state == found; }
};

class Catalog : private juce::Thread, private juce::AsyncUpdater {
public:
    Catalog(); // starts loading right away
    ~Catalog() override;

    void refresh(); // asks GitHub again (the refresh arrow)
    std::function<void()> onChange;

    // A copy of the current state, safe to use on the message thread.
    struct Snapshot {
        std::vector<ToolDef> tools;
        std::vector<ExtraDef> extras;
        std::map<juce::String, Release> releases;  // by tool id
        std::map<juce::String, juce::Image> icons; // by tool id
        bool loading = true;
        juce::String problem;     // a sentence for the user when GitHub doesn't answer
        bool problemSoft = false; // true: Collector still shows versions (from last time) - not drawn in red

        // The tool's newest release, or nullptr as long as it isn't known.
        const Release* foundRelease(const juce::String& toolId) const;
    };

    Snapshot snapshot() const;

    // Parses a tools.json text. Tools or extras that don't pass the checks are left out.
    static bool parse(const juce::String& json, std::vector<ToolDef>& tools, std::vector<ExtraDef>& extras);

private:
    void run() override;               // the background loading
    void handleAsyncUpdate() override; // passes onChange on to the message thread

    // The three steps of run().
    using Releases = std::map<juce::String, Release>; // by tool id
    struct VersionList;
    std::vector<ToolDef> loadToolList();
    void loadReleases(const std::vector<ToolDef>& tools, const VersionList& versions);
    void loadNewIcons(const std::vector<ToolDef>& tools);

    mutable std::mutex mu; // guards s (the background thread writes, the window reads)
    Snapshot s;
};

// The version list the Collector repository keeps (tools/make_versions.py), as JSON.
bool fetchVersionList(juce::var& list, int& status, const std::function<bool()>& cancelled = {});

// One entry of that list ({ "tag", "page", "files" }) as a checked release of the given repository.
Release releaseFromList(const juce::var& entry, const juce::String& repo);

// The newest release of a repository, straight from GitHub's API (counts against its limit of 60 requests an hour -
// only for when the version list can't be read). status: the HTTP status, 0 = no connection.
Release fetchNewestRelease(const juce::String& repo, int& status, const std::function<bool()>& cancelled = {});

// This system's installer among a release's files: "...mac.dmg" on macOS, "...win64.exe" on Windows, never an
// uninstaller, and only from the tool's own release downloads.
bool installerForThisSystem(const juce::String& url, const juce::String& repo);

} // namespace q
