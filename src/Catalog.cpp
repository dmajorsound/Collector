// =====================================================================================================================
//  Catalog.cpp - the tool list and the newest releases (see Catalog.h)
//
//  Order of work in the background thread (Catalog::run):
//    1. the tool list (tools.json from GitHub, else the built-in copy)
//    2. the newest release of every tool (version list -> GitHub's API -> last time's versions)
//    3. icons of tools that were added after this Collector was built
// =====================================================================================================================

#include "Catalog.h"
#include "Net.h"
#include "Util.h"
#include "QData.h" // the built-in copy of tools.json and the built-in tool icons

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Where Collector reads from (all plain files - not under GitHub's API limit)
// ---------------------------------------------------------------------------------------------------------------------

// the tool list, from the main branch of the Collector repository
// Why (2026-11-29, Q 1.0 concept): read on every start, so a new tool shows up in every Collector without a new
// Collector version. The copy built into the app is only for when GitHub can't be reached.
static const char* kList = "https://raw.githubusercontent.com/dmajorsound/Collector/main/tools.json";

// the version list the GitHub Action "Versions" keeps up to date (see tools/make_versions.py)
// The version list comes from dmajorsound.com first: the website asks GitHub itself (every 5 minutes at the most) and
// has the newest releases within minutes of a release. The file on the "versions" branch is the second source: GitHub
// runs its scheduled action late, sometimes hours.
// Why (2026-12-08, bug: "No answer from GitHub" for every tool, Collector 1.3): GitHub allows 60 API requests an
// hour per internet connection. Collector (5 per start) and the tools' own update checks share them, and at a school
// all computers share one connection. Rejected: asking GitHub's API tool by tool on every start (that used the limit
// up). Since then one plain file, not counted against the limit.
// Why the website first (2026-12-10, Collector 1.4): it knows a new release within minutes, the "versions" branch
// sometimes only hours later.
static const char* kVersionsSite = "https://dmajorsound.com/software/dl.php?info=all";
static const char* kVersions = "https://raw.githubusercontent.com/dmajorsound/Collector/versions/versions.json";

// the Collector repository itself, for the icons of new tools
static const char* kRaw = "https://raw.githubusercontent.com/dmajorsound/Collector/main/";

// ---------------------------------------------------------------------------------------------------------------------
//  This system's installer among a release's files
// ---------------------------------------------------------------------------------------------------------------------

bool installerForThisSystem(const juce::String& url, const juce::String& repo) {
    // only the tool's own release downloads
    if (!url.startsWith("https://github.com/dmajorsound/" + repo + "/releases/download/") || !trustedUrl(url))
        return false;

    const juce::String lower = url.toLowerCase();

    // never an uninstaller ("...-mac-uninstall.pkg", "..._uninstaller_mac.pkg")
    if (lower.contains("uninstall"))
        return false;

#if JUCE_MAC
    return lower.endsWith("mac.dmg");
#elif JUCE_WINDOWS
    return lower.endsWith("win64.exe");
#else
    return lower.endsWith("mac.dmg"); // (Linux is not shipped; the snapshot test pretends to be a Mac)
#endif
}

// ---------------------------------------------------------------------------------------------------------------------
//  Reading tools.json
//
//  Every text from the list is checked: it ends up in the window, in file names and - on the Mac - in the one shell
//  script Collector runs with administrator rights. What doesn't pass is left out.
// ---------------------------------------------------------------------------------------------------------------------

// A text property of a JSON object, without spaces around it.
static juce::String str(const juce::var& v, const char* key) {
    return v[key].toString().trim();
}

// A text shown in the window: not empty, not too long, no control characters.
static bool shownText(const juce::String& s, int maxLen) {
    if (s.isEmpty() || s.length() > maxLen)
        return false;

    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p)
        if (*p < ' ')
            return false;

    return true;
}

// A list of ids (["neural"], ["vst3", "clap"]); entries that aren't plain ids are left out.
static juce::StringArray idList(const juce::var& v) {
    juce::StringArray ids;

    if (auto* array = v.getArray())
        for (auto& x : *array)
            if (plainId(x.toString()))
                ids.add(x.toString());

    return ids;
}

// The "mac" or "win" part of one tool. Returns an invalid OsDef when a file name or id doesn't pass the checks.
static OsDef parseOs(const juce::var& o) {
    OsDef d;
    if (!o.isObject())
        return d;

    d.pkg = str(o, "pkg");
    d.uninstall = str(o, "uninstall");
    d.receipt = str(o, "receipt");
    d.bundle = str(o, "bundle");
    d.file = str(o, "file");
    d.appid = str(o, "appid");
    d.admin = o.hasProperty("admin") ? (bool)o["admin"] : true;

    // file names inside the disk image: letters, digits, space and a few marks - nothing a shell would read
    if (d.pkg.isNotEmpty() && !plain(d.pkg, 60, " ._-!"))
        return {};
    if (d.uninstall.isNotEmpty() && !plain(d.uninstall, 60, " ._-!"))
        d.uninstall.clear(); // (only the uninstall menu entry goes away)
    if (d.receipt.isNotEmpty() && !plain(d.receipt, 80, ".-_"))
        return {};
    if (d.bundle.isNotEmpty() && !plain(d.bundle, 40, "._-"))
        return {};
    if (d.file.isNotEmpty() && !plain(d.file, 200, " ._-/\\~%"))
        return {};
    if (d.appid.isNotEmpty() && !plain(d.appid, 60, "{}-_ "))
        return {};

    // formats: Collector's name -> the installer's choice ("vst3" -> "vst3")
    if (auto* formats = o["formats"].getDynamicObject())
        for (auto& p : formats->getProperties())
            if (plainId(p.name.toString()) && plainId(p.value.toString()))
                d.formats[p.name.toString()] = p.value.toString();

    d.always = idList(o["always"]);

    // extras: extra id -> the installer's choices it switches on ("some-extra" -> ["choice-a", "choice-b"])
    if (auto* extras = o["extras"].getDynamicObject())
        for (auto& p : extras->getProperties())
            if (plainId(p.name.toString()))
                d.extras[p.name.toString()] = idList(p.value);

    d.visibleWith = idList(o["visible_with"]);

    // remove_old: { "folder": ..., "files": [...], "receipts": [...] } - old files to clear away after an install.
    // Anything that doesn't pass the checks is dropped (then nothing is removed), the tool itself stays.
    const juce::var old = o["remove_old"];
    if (old.isObject() && oldFilesFolder(str(old, "folder"))) {
        d.oldFolder = str(old, "folder");
        d.oldSince = plainTag(str(old, "since")) ? str(old, "since") : juce::String();

        if (auto* files = old["files"].getArray())
            for (auto& f : *files)
                if (plain(f.toString(), 80, "._-"))
                    d.oldFiles.addIfNotAlreadyThere(f.toString());

        if (auto* receipts = old["receipts"].getArray())
            for (auto& r : *receipts)
                if (r.toString().startsWith("com.dmajorsound.") && plain(r.toString(), 80, ".-_"))
                    d.oldReceipts.addIfNotAlreadyThere(r.toString());

        if (d.oldFiles.isEmpty() && d.oldReceipts.isEmpty())
            d.oldFolder.clear();
    }

    d.valid = true;
    return d;
}

bool Catalog::parse(const juce::String& json, std::vector<ToolDef>& tools, std::vector<ExtraDef>& extras) {
    const juce::var root = juce::JSON::parse(json);
    if (!root.isObject() || (int)root["schema"] != 1)
        return false;

    tools.clear();
    extras.clear();

    // ---- the tools ----
    if (auto* list = root["tools"].getArray())
        for (auto& t : *list) {
            ToolDef d;
            d.id = str(t, "id");
            d.name = str(t, "name");
            d.what = str(t, "what");
            d.repo = str(t, "repo");
            d.kind = str(t, "kind");
            d.iconPath = str(t, "icon");
            d.manual = str(t, "manual");

#if JUCE_WINDOWS
            d.os = parseOs(t["win"]);
#else
            d.os = parseOs(t["mac"]);
#endif

            // must have: a plain id, a name to show, a plain repository name
            if (!plainId(d.id) || !shownText(d.name, 30) || !plain(d.repo, 60, "._-"))
                continue;

            // may have: these are shortened or dropped when they don't pass
            if (d.what.length() > 60)
                d.what = d.what.substring(0, 60);
            if (d.manual.isNotEmpty() && !trustedUrl(d.manual))
                d.manual.clear();
            if (d.iconPath.isNotEmpty() && !plain(d.iconPath, 100, "/._-"))
                d.iconPath.clear();

            // nothing (valid) for this system: the tool isn't shown here
            if (!d.os.valid)
                continue;
#if JUCE_MAC || !JUCE_WINDOWS
            if (d.os.pkg.isEmpty())
                continue;
#else
            if (d.os.appid.isEmpty())
                continue;
#endif

            // each id once, and a sane number of tools
            bool duplicate = false;
            for (auto& x : tools)
                duplicate = duplicate || x.id == d.id;

            if (!duplicate && tools.size() < 40)
                tools.push_back(d);
        }

    // ---- the extras ----
    if (auto* list = root["extras"].getArray())
        for (auto& e : *list) {
            ExtraDef d;
            d.id = str(e, "id");
            d.tool = str(e, "tool");
            d.title = str(e, "title");
            d.size = str(e, "size");
            d.tip = str(e, "tip");
            d.byDefault = (bool)e["default"];

            // An extra with a license to accept first: Collector no longer has a license dialog (it was only for
            // Alfred's Restore model, gone since Alfred 0.55). Such an extra, e.g. from an old tools.json, is left out
            // rather than installed without asking.
            // (2026-12-13, Bernd's wish for Alfred 0.55: remove the Enhance extra and its license dialog, and make sure
            // an old tools.json in the cache doesn't trip Collector up.)
            if (e["license"].isObject())
                continue;

            if (!plainId(d.id) || !shownText(d.title, 60))
                continue;

            if (d.tip.length() > 400)
                d.tip = d.tip.substring(0, 400);

            if (extras.size() < 10)
                extras.push_back(d);
        }

    // A tool's choices for an extra count only when the list offers that extra. An old tools.json still names
    // Alfred's Enhance models there ("enhance" -> restore, sidon), whose extra is left out above (it has a license),
    // and the Alfred 0.55 installer no longer has those choices: they are dropped, not sent to the installer.
    for (auto& t : tools)
        for (auto it = t.os.extras.begin(); it != t.os.extras.end();) {
            bool listed = false;
            for (auto& x : extras)
                listed = listed || x.id == it->first;
            it = listed ? std::next(it) : t.os.extras.erase(it);
        }

    return !tools.empty();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Start, refresh, snapshot
// ---------------------------------------------------------------------------------------------------------------------

// The icon of a tool Collector knew when it was built ("ahh" -> resources/icons/ahh.png).
static juce::Image builtInIcon(const juce::String& id) {
    int size = 0;
    const juce::String resource = id + "_png";

    if (auto* data = QData::getNamedResource(resource.toRawUTF8(), size))
        return juce::ImageFileFormat::loadFrom(data, (size_t)size);

    return {};
}

Catalog::Catalog() : juce::Thread("Collector catalog") {
    // the built-in list first, so the window is never empty
    std::vector<ToolDef> tools;
    std::vector<ExtraDef> extras;
    parse(juce::String::fromUTF8(QData::tools_json, QData::tools_jsonSize), tools, extras);

    s.tools = tools;
    s.extras = extras;
    for (auto& t : tools)
        s.icons[t.id] = builtInIcon(t.id);

    // then ask GitHub, in the background
    startThread(juce::Thread::Priority::normal);
}

Catalog::~Catalog() {
    cancelPendingUpdate();
    stopThread(15000);
}

void Catalog::refresh() {
    if (isThreadRunning())
        return; // (already asking)

    {
        std::lock_guard<std::mutex> lock(mu);
        s.loading = true;
        s.problem.clear();
        s.releases.clear();
    }

    triggerAsyncUpdate(); // the rows show "Asking GitHub ..." right away
    startThread(juce::Thread::Priority::normal);
}

Catalog::Snapshot Catalog::snapshot() const {
    std::lock_guard<std::mutex> lock(mu);
    return s;
}

void Catalog::handleAsyncUpdate() {
    if (onChange)
        onChange();
}

// ---------------------------------------------------------------------------------------------------------------------
//  The background work
// ---------------------------------------------------------------------------------------------------------------------

void Catalog::run() {
    const auto cancelled = [this] {
        return threadShouldExit();
    };

    // ---- 1. the tool list ----------------------------------------------------------------------------------------

    juce::String body;
    int status = 0;
    std::vector<ToolDef> tools;
    std::vector<ExtraDef> extras;

    const bool fromNet = httpGet(kList, body, status, 6000, cancelled, 200000) && parse(body, tools, extras);
    if (threadShouldExit())
        return;

    {
        std::lock_guard<std::mutex> lock(mu);
        if (fromNet) {
            s.tools = tools;
            s.extras = extras;
        } else {
            tools = s.tools; // keep the built-in list
        }
        s.listFromNetwork = fromNet;
    }
    triggerAsyncUpdate();

    // ---- 2. the newest release of every tool ---------------------------------------------------------------------
    //   a) the version list in the Collector repository - one plain file, not under GitHub's limit of 60 requests an
    //      hour per internet connection (which the tools' own update notes use up quickly)
    //   b) only when that list is missing or older than 6 hours: GitHub's API, tool by tool
    //   c) when nothing answers: the versions Collector saw last time, with a note

    std::map<juce::String, Release> found;
    juce::int64 listTime = 0;
    int listStatus = 0;

    const bool haveList = loadVersionList(tools, found, listTime, listStatus, cancelled);
    if (threadShouldExit())
        return;

    const juce::int64 now = juce::Time::currentTimeMillis() / 1000;
    int apiStatus = listStatus; // the last HTTP status, to tell the user why GitHub didn't answer

    if (!haveList || now - listTime > 6 * 3600) {
        for (auto& t : tools) {
            if (threadShouldExit())
                return;

            int toolStatus = 0;
            Release r = fetchRelease(t, toolStatus);

            // an answer from the API wins; a failed one only fills a gap the version list left
            if (r.state == 1 || !found.count(t.id))
                found[t.id] = r;

            if (r.state != 1)
                apiStatus = toolStatus;
        }
    }

    int answered = 0;
    for (auto& [id, r] : found)
        if (r.state == 1)
            answered++;

    juce::String note;
    bool soft = false; // true: versions are shown (from last time), the note only informs

    // Why (2026-12-08, same bug, Collector 1.3): without an answer, Collector shows the versions it saw last time
    // with a calm gray note and the reason (limit with the time it ends / no connection / error). Red only when
    // nothing is known at all.
    if (answered > 0) {
        saveCache(found); // for the next time GitHub doesn't answer
    } else {
        // why GitHub didn't answer, in words
        juce::String why = "GitHub can't be reached right now";

        if (apiStatus == 403 || apiStatus == 429) {
            why = "GitHub limits how often it can be asked";
            if (const juce::int64 end = githubLimitEnds(); end > now)
                why << " (again from " << juce::Time(end * 1000).formatted("%H:%M") << ")";
        } else if (apiStatus > 0) {
            why = "GitHub answered with an error (" + juce::String(apiStatus) + ")";
        }

        // what Collector saw last time, if anything
        juce::int64 cacheTime = 0;
        std::map<juce::String, Release> cached;

        if (loadCache(tools, cached, cacheTime)) {
            found = cached;
            soft = true;
            note = why + ". Collector shows the versions it saw on " +
                   juce::Time(cacheTime * 1000).formatted("%d %b, %H:%M") + ".";
        } else {
            note = why + ". Check your internet connection, then try again (arrow at the top right).";
        }
    }

    {
        std::lock_guard<std::mutex> lock(mu);
        s.releases = found;
        s.problem = note;
        s.problemSoft = soft;
    }
    triggerAsyncUpdate();

    // ---- 3. icons of tools that came after this Collector was built ----------------------------------------------

    for (auto& t : tools) {
        if (threadShouldExit())
            return;

        bool haveIcon;
        {
            std::lock_guard<std::mutex> lock(mu);
            haveIcon = s.icons[t.id].isValid();
        }
        if (haveIcon || t.iconPath.isEmpty())
            continue;

        juce::MemoryBlock png;
        int iconStatus = 0;
        if (httpGetData(kRaw + t.iconPath, png, iconStatus, 6000, cancelled, 1000000)) {
            auto image = juce::ImageFileFormat::loadFrom(png.getData(), png.getSize());
            std::lock_guard<std::mutex> lock(mu);
            s.icons[t.id] = image;
        }
    }

    {
        std::lock_guard<std::mutex> lock(mu);
        s.loading = false;
    }
    triggerAsyncUpdate();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Releases: from the version list, from GitHub's API, from last time
// ---------------------------------------------------------------------------------------------------------------------

// One release, checked: a plain tag, our own release page, and this system's installer among its files.
//   urlKey: the name of a file's address - "url" in our own lists, "browser_download_url" in GitHub's API
static Release checkedRelease(const juce::String& tag, const juce::String& page, const juce::var& files,
                              const juce::String& repo, const char* urlKey) {
    Release r;
    r.tag = tag;
    r.page = page;

    if (!plainTag(r.tag) || !trustedUrl(r.page)) {
        r.tag.clear();
        r.page.clear();
    }

    if (auto* list = files.getArray())
        for (auto& f : *list) {
            const juce::String url = f[urlKey].toString();
            if (installerForThisSystem(url, repo)) {
                r.asset = url;
                r.size = (juce::int64)f["size"];
                break;
            }
        }

    r.state = r.tag.isNotEmpty() ? 1 : 2;

    if (r.state == 2)
        r.error = "no release";
    else if (r.asset.isEmpty())
        r.error = "no installer for this system";

    return r;
}

// Asks GitHub's API for a tool's newest release (betas included, like the update notes in the tools).
// Why betas too (2026-11-29, Q 1.0 concept): the online installer always installs each tool's latest GitHub release.
Release Catalog::fetchRelease(const ToolDef& t, int& status) {
    juce::String body;
    status = 0;

    const juce::String api = "https://api.github.com/repos/dmajorsound/" + t.repo + "/releases?per_page=1";

    if (httpGet(api, body, status, 6000, [this] { return threadShouldExit(); })) {
        const juce::var list = juce::JSON::parse(body);
        const juce::var newest = list.isArray() && list.size() > 0 ? list[0] : juce::var();

        return checkedRelease(newest["tag_name"].toString(), newest["html_url"].toString(), newest["assets"], t.repo,
                              "browser_download_url");
    }

    Release r;
    r.state = 2;
    r.error = status == 0 ? "no connection" : "GitHub answered " + juce::String(status);
    return r;
}

bool fetchVersionList(juce::var& list, int& status, const Cancelled& cancelled) {
    // 1. the website, 2. the file on the "versions" branch; each must have at least one tool in it
    for (auto* url : { kVersionsSite, kVersions }) {
        if (cancelled && cancelled())
            return false;

        juce::String body;
        if (!httpGet(url, body, status, 6000, cancelled, 500000))
            continue;

        list = juce::JSON::parse(body);
        if (list.isObject() && (int)list["schema"] == 1 && list["tools"].getDynamicObject() != nullptr &&
            list["tools"].getDynamicObject()->getProperties().size() > 0)
            return true;
    }

    return false;
}

// The version list from the Collector repository (see tools/make_versions.py). Fills "found", and "time" with the
// moment the list was made (seconds since 1970). True when at least one tool has a release in it.
bool Catalog::loadVersionList(const std::vector<ToolDef>& tools, std::map<juce::String, Release>& found,
                              juce::int64& time, int& status, const Cancelled& cancelled) {
    juce::var list;
    if (!fetchVersionList(list, status, cancelled))
        return false;

    time = (juce::int64)list["generated"];

    bool any = false;
    for (auto& t : tools) {
        const juce::var entry = list["tools"][t.id.toRawUTF8()];
        if (!entry.isObject())
            continue;

        found[t.id] = checkedRelease(entry["tag"].toString(), entry["page"].toString(), entry["files"], t.repo, "url");
        any = any || found[t.id].state == 1;
    }

    return any;
}

// ---------------------------------------------------------------------------------------------------------------------
//  The versions Collector saw last time
//
//  Kept in "Collector-versions.json" next to the settings file, in the same form as the version list, so the same
//  checks apply when it is read again.
// ---------------------------------------------------------------------------------------------------------------------

static juce::File cacheFile() {
    return settings().getFile().getSiblingFile("Collector-versions.json");
}

void Catalog::saveCache(const std::map<juce::String, Release>& found) {
    auto* root = new juce::DynamicObject();
    root->setProperty("saved", juce::Time::currentTimeMillis() / 1000);

    auto* toolList = new juce::DynamicObject();
    for (auto& [id, r] : found) {
        if (r.state != 1)
            continue;

        auto* entry = new juce::DynamicObject();
        entry->setProperty("tag", r.tag);
        entry->setProperty("page", r.page);

        juce::Array<juce::var> files;
        if (r.asset.isNotEmpty()) {
            auto* file = new juce::DynamicObject();
            file->setProperty("url", r.asset);
            file->setProperty("size", r.size);
            files.add(juce::var(file));
        }
        entry->setProperty("files", files);

        toolList->setProperty(id, juce::var(entry));
    }
    root->setProperty("tools", juce::var(toolList));

    cacheFile().getParentDirectory().createDirectory();
    cacheFile().replaceWithText(juce::JSON::toString(juce::var(root)), false, false, "\n");
}

bool Catalog::loadCache(const std::vector<ToolDef>& tools, std::map<juce::String, Release>& found, juce::int64& time) {
    const juce::var root = juce::JSON::parse(cacheFile().loadFileAsString());
    if (!root.isObject())
        return false;

    time = (juce::int64)root["saved"];

    bool any = false;
    for (auto& t : tools) {
        const juce::var entry = root["tools"][t.id.toRawUTF8()];
        if (!entry.isObject())
            continue;

        // (checked again, like everything read from a file)
        found[t.id] = checkedRelease(entry["tag"].toString(), entry["page"].toString(), entry["files"], t.repo, "url");
        any = any || found[t.id].state == 1;
    }

    return any;
}

} // namespace q
