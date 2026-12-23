// =====================================================================================================================
//  Model.cpp - what Collector knows and what the user picked (see Model.h)
// =====================================================================================================================

#include "Model.h"
#include "Util.h"

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  What comes in
// ---------------------------------------------------------------------------------------------------------------------

Model::Model() {
    // the picked formats from last time (first start: all formats)
    // (2026-11-29, Q 1.0 concept: the formats are picked once for all plug-ins, not per tool.)
    const juce::String saved = settings().getValue("formats", "vst3,au,clap");
    for (auto& f : juce::StringArray::fromTokens(saved, ",", ""))
        if (f.isNotEmpty())
            formats.insert(f);
}

void Model::setCatalog(const Catalog::Snapshot& newState) {
    snap = newState;

    // extras seen for the first time: what was picked last time, else their default
    for (auto& x : snap.extras)
        if (!extrasOn.count(x.id))
            extrasOn[x.id] = settings().getBoolValue("extra." + x.id, x.byDefault);
}

void Model::setFound(const FoundTools& newState) {
    found = newState;
    detecting = false;
}

// ---------------------------------------------------------------------------------------------------------------------
//  The tools
// ---------------------------------------------------------------------------------------------------------------------

const InstalledInfo* Model::installedInfo(const juce::String& id) const {
    const auto it = found.tools.find(id);
    return it == found.tools.end() ? nullptr : &it->second;
}

bool Model::hasUncheckedTools() const {
    for (auto& t : snap.tools)
        if (installedInfo(t.id) == nullptr)
            return true;

    return false;
}

// Green, red or plain (see the header). "Installed" without a known version counts as installed: nothing to compare.
Model::Mark Model::markOf(const ToolDef& t) const {
    const auto* info = installedInfo(t.id);
    if (detecting || info == nullptr || !info->present)
        return Mark::plain;

    const auto* release = snap.foundRelease(t.id);
    if (release != nullptr && info->version.isNotEmpty() && newer(release->tag, info->version))
        return Mark::update;

    return Mark::installed;
}

bool Model::canInstall(const ToolDef& t) const {
    const auto* release = snap.foundRelease(t.id);
    return release != nullptr && release->asset.isNotEmpty();
}

Model::Overview Model::overview() const {
    Overview o;
    o.allReleasesKnown = !snap.tools.empty();

    for (auto& t : snap.tools) {
        const bool known = snap.foundRelease(t.id) != nullptr;
        o.anyReleaseKnown = o.anyReleaseKnown || known;
        o.allReleasesKnown = o.allReleasesKnown && known;

        switch (markOf(t)) {
            case Mark::update:
                o.installed++;
                o.updates++;
                break;
            case Mark::installed:
                o.installed++;
                if (known && installedInfo(t.id)->version.isNotEmpty()) // (otherwise there is nothing to compare)
                    o.upToDate++;
                break;
            case Mark::plain:
                if (canInstall(t))
                    o.missing++;
                break;
        }
    }

    return o;
}

// ---------------------------------------------------------------------------------------------------------------------
//  The picked tools
//
//  Nothing is ticked by itself: when Collector opens, no tool is picked. The colors of the tiles (green = installed,
//  red = update) show what could be done; the user ticks what they want. A ticked row stays ticked when new versions
//  come in; the refresh arrow and "Done" untick everything.
//  Why (2026-12-14, Bernd's wish, Collector 1.7, PR #2): "nothing should be selected when the app opens". Until 1.6
//  every tool that was missing or had an update was ticked by itself.
// ---------------------------------------------------------------------------------------------------------------------

void Model::togglePick(const ToolDef& t) {
    if (canInstall(t) && picked.erase(t.id) == 0)
        picked.insert(t.id);
}

int Model::pickedCount() const {
    int n = 0;
    for (auto& t : snap.tools)
        if (isInstallPicked(t))
            n++;

    return n;
}

juce::int64 Model::pickedBytes() const {
    juce::int64 bytes = 0;
    for (auto& t : snap.tools)
        if (isInstallPicked(t))
            bytes += snap.foundRelease(t.id)->size;

    return bytes;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Formats and extras (remembered for the next start)
// ---------------------------------------------------------------------------------------------------------------------

// Windows has no Audio Units.
juce::StringArray Model::formatsHere() {
#if JUCE_WINDOWS
    return { "vst3", "clap" };
#else
    return { "vst3", "au", "clap" };
#endif
}

void Model::toggleFormat(const juce::String& format) {
    if (!isFormatOn(format)) {
        formats.insert(format);
    } else {
        // at least one format must stay on
        int onHere = 0;
        for (auto& f : formatsHere())
            if (isFormatOn(f))
                onHere++;
        if (onHere > 1)
            formats.erase(format);
    }

    juce::StringArray all;
    for (auto& f : formats)
        all.add(f);
    settings().setValue("formats", all.joinIntoString(","));
    settings().saveIfNeeded();
}

// The extras worth showing: "remove the old Roomservice" only when one is there, a tool's extra only when the tool is.
// (2026-11-29, Q 1.0 concept: the Roomservice line is shown only when an old Roomservice is found. Roomservice is
// the old name of Ahh!.)
std::vector<const ExtraDef*> Model::shownExtras() const {
    std::vector<const ExtraDef*> shown;

    for (auto& x : snap.extras) {
        if (x.id == "roomservice" && found.oldRoomservice.isEmpty())
            continue;
        if (x.tool.isNotEmpty() && findById(snap.tools, x.tool) == nullptr)
            continue;
        shown.push_back(&x);
    }

    return shown;
}

bool Model::isExtraOn(const juce::String& id) const {
    const auto it = extrasOn.find(id);
    return it != extrasOn.end() && it->second;
}

void Model::toggleExtra(const ExtraDef& x) {
    const bool on = !isExtraOn(x.id);
    extrasOn[x.id] = on;

    // an extra of a tool comes with that tool's installer: the tool is picked too
    if (on && x.tool.isNotEmpty())
        picked.insert(x.tool);

    settings().setValue("extra." + x.id, on);
    settings().saveIfNeeded();
}

// ---------------------------------------------------------------------------------------------------------------------
//  What the Runner should do
// ---------------------------------------------------------------------------------------------------------------------

// One tool with the installer choices to switch on (formats, extras).
PlanItem Model::planItem(const ToolDef& t) const {
    PlanItem item;
    item.tool = t;

    // (uninstalling on Windows works without an answer from GitHub: then there is no release)
    if (const auto it = snap.releases.find(t.id); it != snap.releases.end())
        item.release = it->second;

    // old files are cleared away only by the version that no longer has them ("since" in remove_old): an older
    // release (Alfred 0.54 still uses its Restore/Sidon models) keeps them
    // Why (2026-12-13): built while Alfred 0.55 was not online yet, so a Collector 1.5 that installs 0.54 can never
    // delete models 0.54 still needs.
    OsDef& os = item.tool.os;
    if (os.oldSince.isNotEmpty() && newer(os.oldSince, item.release.tag)) {
        os.oldFolder.clear();
        os.oldFiles.clear();
        os.oldReceipts.clear();
    }

    // every choice the tool's installer has, and the ones to switch on
    const auto addChoice = [&item](const juce::String& choice, bool on) {
        item.known.addIfNotAlreadyThere(choice);
        if (on)
            item.on.addIfNotAlreadyThere(choice);
    };

    for (auto& [format, choice] : t.os.formats)
        addChoice(choice, isFormatOn(format));

    // choices that are always on (the tool itself, its manual ...)
    for (auto& choice : t.os.always)
        addChoice(choice, true);

    // the extras of this tool; some can make the Windows setup show its own pages (visible_with)
    for (auto& [extra, choices] : t.os.extras) {
        const bool on = isExtraOn(extra);
        for (auto& choice : choices)
            addChoice(choice, on);
        if (on && t.os.visibleWith.contains(extra))
            item.visible = true;
    }

    return item;
}

Plan Model::installPlan() const {
    Plan plan;
    const bool manuals = isExtraOn("manuals");

    for (auto& t : snap.tools) {
        if (!isInstallPicked(t))
            continue;

        // a plug-in needs at least one of the picked formats
        bool anyFormat = !t.isPlugin();
        for (auto& [format, choice] : t.os.formats)
            anyFormat = anyFormat || isFormatOn(format);
        if (!anyFormat)
            continue;

        plan.items.push_back(planItem(t));
        if (manuals && t.manual.isNotEmpty())
            plan.manualLinks.push_back({ t.name, t.manual });
    }

    if (removesRoomservice())
        plan.removeFiles = found.oldRoomservice;

    return plan;
}

Plan Model::uninstallPlan(const juce::String& id) const {
    Plan plan;

    if (const auto* t = findById(snap.tools, id)) {
        plan.items.push_back(planItem(*t));
        plan.items.back().uninstall = true;
    }

    return plan;
}

} // namespace q
