// =====================================================================================================================
//  Model.h - what Collector knows and what the user picked
//
//  Everything the window shows, without any drawing:
//    from the network   the tool list with the newest releases (Catalog)
//    from the computer  which tools are installed (Detector)
//    from the user      picked tools, formats and extras (formats and extras are kept in the settings)
//  and what follows from it: is a tool up to date, how much is to download, what should the Runner do (makePlan).
//
//  Used on the message thread only.
//
//  Why a class of its own (2026-12-23, Bernd's wish: clean, object-oriented code): this used to sit in MainComponent
//  between the drawing code. Apart from it, the rules can be read (and tested) without the window.
// =====================================================================================================================

#pragma once

#include "Catalog.h"
#include "Installed.h"
#include "Runner.h"

#include <set>

namespace q {

class Model {
public:
    Model(); // reads the formats picked last time

    // ---- what comes in ----
    void setCatalog(const Catalog::Snapshot& newState);
    void setFound(const FoundTools& newState);

    // ---- the tools ----
    const Catalog::Snapshot& catalog() const { return snap; }
    const std::vector<ToolDef>& tools() const { return snap.tools; }

    bool isDetecting() const { return detecting; }                    // the first look at the computer isn't done yet
    bool hasUncheckedTools() const;                                   // is a tool in the list that wasn't looked for?
    const InstalledInfo* installedInfo(const juce::String& id) const; // nullptr: not looked for yet
    const juce::Array<juce::File>& oldRoomservice() const { return found.oldRoomservice; }

    // How a tool's tile is marked: green when it is installed and up to date, red when an update is out, plain when
    // it is not on this computer (or nothing is known yet).
    // Why (2026-12-14, Bernd's wish, Collector 1.7, PR #2): installed tools looked gray like the others; they should
    // be green (text and frame), and a tool with an update red.
    enum class Mark { plain, installed, update };
    Mark markOf(const ToolDef& t) const;

    bool canInstall(const ToolDef& t) const; // its newest release is known and has an installer for this system

    // The tools counted: for the line above the rows and the hint next to the button.
    struct Overview {
        int installed = 0; // on this computer
        int upToDate = 0;  // ... in the newest version
        int updates = 0;   // ... with an update out
        int missing = 0;   // not on this computer, but could be installed
        bool anyReleaseKnown = false;
        bool allReleasesKnown = false;
    };
    Overview overview() const;

    // ---- the picked tools ----
    bool isPicked(const ToolDef& t) const { return picked.count(t.id) > 0; }
    void togglePick(const ToolDef& t); // (only a tool that can be installed)
    void clearPicks() { picked.clear(); }
    int pickedCount() const;         // how many tools are ticked (and can be installed)
    juce::int64 pickedBytes() const; // how much they are to download

    // ---- the plug-in formats: one choice for all plug-ins ----
    static juce::StringArray formatsHere(); // the formats this system knows
    bool isFormatOn(const juce::String& format) const { return formats.count(format) > 0; }
    void toggleFormat(const juce::String& format); // (at least one stays on)

    // ---- the extras ----
    std::vector<const ExtraDef*> shownExtras() const; // the ones that make sense right now
    bool isExtraOn(const juce::String& id) const;
    void toggleExtra(const ExtraDef& x);
    bool removesRoomservice() const { return isExtraOn("roomservice") && !found.oldRoomservice.isEmpty(); }

    // ---- what the Runner should do ----
    Plan installPlan() const;                         // the picked tools and extras
    Plan uninstallPlan(const juce::String& id) const; // remove this one tool

private:
    bool isInstallPicked(const ToolDef& t) const { return isPicked(t) && canInstall(t); }
    PlanItem planItem(const ToolDef& t) const;

    Catalog::Snapshot snap;
    FoundTools found;
    bool detecting = true;

    std::set<juce::String> picked;         // ids of the ticked tools
    std::set<juce::String> formats;        // picked formats
    std::map<juce::String, bool> extrasOn; // extra id -> picked
};

} // namespace q
