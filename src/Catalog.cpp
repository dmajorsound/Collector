// See Catalog.h.
#include "Catalog.h"
#include "Net.h"
#include "Util.h"
#include "QData.h"

namespace q {

static const char* kList = "https://raw.githubusercontent.com/dmajorsound/Collector/main/tools.json";
// the version list the GitHub Action "Versions" keeps up to date (see tools/make_versions.py)
static const char* kVersions = "https://raw.githubusercontent.com/dmajorsound/Collector/versions/versions.json";
static const char* kRaw = "https://raw.githubusercontent.com/dmajorsound/Collector/main/";

bool installerForThisSystem(const juce::String& url, const juce::String& repo) {
    if (!url.startsWith("https://github.com/dmajorsound/" + repo + "/releases/download/") || !trustedUrl(url)) return false;
    const juce::String low = url.toLowerCase();
    if (low.contains("uninstall")) return false;
#if JUCE_MAC
    return low.endsWith("mac.dmg");
#elif JUCE_WINDOWS
    return low.endsWith("win64.exe");
#else
    return low.endsWith("mac.dmg");   // (Linux: not shipped; the snapshot test pretends to be a Mac)
#endif
}

// ---- tools.json -------------------------------------------------------------------------------------------------
// Every text from the list is checked: it ends up in the window, in file names and - on the Mac - in the one shell
// script Collector runs with administrator rights. What doesn't pass is left out.

static juce::String str(const juce::var& v, const char* key) { return v[key].toString().trim(); }

static bool shownText(const juce::String& s, int maxLen) {
    if (s.isEmpty() || s.length() > maxLen) return false;
    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p) if (*p < ' ') return false;
    return true;
}

static juce::StringArray idList(const juce::var& v) {
    juce::StringArray r;
    if (auto* a = v.getArray())
        for (auto& x : *a) if (plainId(x.toString())) r.add(x.toString());
    return r;
}

static OsDef parseOs(const juce::var& o) {
    OsDef d;
    if (!o.isObject()) return d;
    d.pkg = str(o, "pkg"); d.uninstall = str(o, "uninstall"); d.receipt = str(o, "receipt");
    d.bundle = str(o, "bundle"); d.file = str(o, "file"); d.appid = str(o, "appid");
    d.admin = o.hasProperty("admin") ? (bool)o["admin"] : true;
    // file names inside the disk image: letters, digits, space and a few marks - nothing a shell would read
    if (d.pkg.isNotEmpty() && !plain(d.pkg, 60, " ._-!")) return {};
    if (d.uninstall.isNotEmpty() && !plain(d.uninstall, 60, " ._-!")) d.uninstall.clear();
    if (d.receipt.isNotEmpty() && !plain(d.receipt, 80, ".-_")) return {};
    if (d.bundle.isNotEmpty() && !plain(d.bundle, 40, "._-")) return {};
    if (d.file.isNotEmpty() && !plain(d.file, 200, " ._-/\\~%")) return {};
    if (d.appid.isNotEmpty() && !plain(d.appid, 60, "{}-_ ")) return {};
    if (auto* f = o["formats"].getDynamicObject())
        for (auto& p : f->getProperties())
            if (plainId(p.name.toString()) && plainId(p.value.toString())) d.formats[p.name.toString()] = p.value.toString();
    d.always = idList(o["always"]);
    if (auto* e = o["extras"].getDynamicObject())
        for (auto& p : e->getProperties())
            if (plainId(p.name.toString())) d.extras[p.name.toString()] = idList(p.value);
    d.visibleWith = idList(o["visible_with"]);
    d.valid = true;
    return d;
}

bool Catalog::parse(const juce::String& json, std::vector<ToolDef>& tools, std::vector<ExtraDef>& extras) {
    const juce::var v = juce::JSON::parse(json);
    if (!v.isObject() || (int)v["schema"] != 1) return false;
    tools.clear(); extras.clear();
    if (auto* a = v["tools"].getArray())
        for (auto& t : *a) {
            ToolDef d;
            d.id = str(t, "id"); d.name = str(t, "name"); d.what = str(t, "what"); d.repo = str(t, "repo");
            d.kind = str(t, "kind"); d.iconPath = str(t, "icon"); d.manual = str(t, "manual");
#if JUCE_WINDOWS
            d.os = parseOs(t["win"]);
#else
            d.os = parseOs(t["mac"]);
#endif
            if (!plainId(d.id) || !shownText(d.name, 30) || !plain(d.repo, 60, "._-")) continue;
            if (d.what.length() > 60) d.what = d.what.substring(0, 60);
            if (d.manual.isNotEmpty() && !trustedUrl(d.manual)) d.manual.clear();
            if (d.iconPath.isNotEmpty() && !plain(d.iconPath, 100, "/._-")) d.iconPath.clear();
            if (!d.os.valid) continue;   // nothing for this system
#if JUCE_MAC || !JUCE_WINDOWS
            if (d.os.pkg.isEmpty()) continue;
#else
            if (d.os.appid.isEmpty()) continue;
#endif
            bool dup = false;
            for (auto& x : tools) dup = dup || x.id == d.id;
            if (!dup && tools.size() < 40) tools.push_back(d);
        }
    if (auto* a = v["extras"].getArray())
        for (auto& e : *a) {
            ExtraDef d;
            d.id = str(e, "id"); d.tool = str(e, "tool"); d.title = str(e, "title"); d.size = str(e, "size");
            d.tip = str(e, "tip"); d.byDefault = (bool)e["default"];
            const juce::var lic = e["license"];
            if (lic.isObject()) {
                d.licTitle = str(lic, "title"); d.licIntro = str(lic, "intro");
                d.licTextUrl = str(lic, "text_url"); d.licPage = str(lic, "page");
                if (!trustedUrl(d.licTextUrl)) d.licTextUrl.clear();
                if (!trustedUrl(d.licPage)) d.licPage.clear();
                if (d.licTitle.isEmpty()) d.licTitle = "License";
            }
            if (!plainId(d.id) || !shownText(d.title, 60)) continue;
            if (d.tip.length() > 400) d.tip = d.tip.substring(0, 400);
            if (extras.size() < 10) extras.push_back(d);
        }
    return !tools.empty();
}

// ---- loading ------------------------------------------------------------------------------------------------------

static juce::Image builtInIcon(const juce::String& id) {
    int size = 0;
    const juce::String res = id + "_png";
    if (auto* data = QData::getNamedResource(res.toRawUTF8(), size))
        return juce::ImageFileFormat::loadFrom(data, (size_t)size);
    return {};
}

Catalog::Catalog() : juce::Thread("Collector catalog") {
    // the built-in list first, so the window is never empty
    std::vector<ToolDef> t; std::vector<ExtraDef> e;
    parse(juce::String::fromUTF8(QData::tools_json, QData::tools_jsonSize), t, e);
    s.tools = t; s.extras = e;
    for (auto& d : t) s.icons[d.id] = builtInIcon(d.id);
    startThread(juce::Thread::Priority::normal);
}

Catalog::~Catalog() { cancelPendingUpdate(); stopThread(15000); }

void Catalog::refresh() {
    if (isThreadRunning()) return;
    { std::lock_guard<std::mutex> l(mu); s.loading = true; s.problem.clear(); s.releases.clear(); }
    triggerAsyncUpdate();
    startThread(juce::Thread::Priority::normal);
}

Catalog::Snapshot Catalog::snapshot() const { std::lock_guard<std::mutex> l(mu); return s; }

void Catalog::handleAsyncUpdate() { if (onChange) onChange(); }

void Catalog::run() {
    const auto cancelled = [this] { return threadShouldExit(); };
    // 1. the tool list
    juce::String body; int status = 0;
    std::vector<ToolDef> tools; std::vector<ExtraDef> extras;
    const bool fromNet = httpGet(kList, body, status, 6000, cancelled, 200000) && parse(body, tools, extras);
    if (threadShouldExit()) return;
    {
        std::lock_guard<std::mutex> l(mu);
        if (fromNet) { s.tools = tools; s.extras = extras; }
        else tools = s.tools;
        s.listFromNetwork = fromNet;
    }
    triggerAsyncUpdate();
    // 2. the newest release of every tool:
    //    a) the version list in the Collector repository - one plain file, not under GitHub's limit of 60 requests
    //       an hour per internet connection (which the tools' own update notes use up quickly)
    //    b) only when that list is missing or older than 6 hours: GitHub's API, tool by tool
    //    c) when nothing answers: the versions Collector saw last time, with a note
    std::map<juce::String, Release> found;
    juce::int64 listTime = 0;
    int listStatus = 0;
    const bool haveList = loadVersionList(tools, found, listTime, listStatus, cancelled);
    if (threadShouldExit()) return;
    const juce::int64 now = juce::Time::currentTimeMillis() / 1000;
    int apiStatus = listStatus;
    if (!haveList || now - listTime > 6 * 3600) {
        for (auto& t : tools) {
            if (threadShouldExit()) return;
            int st = 0;
            Release r = fetchRelease(t, st);
            if (r.state == 1 || !found.count(t.id)) found[t.id] = r;
            if (r.state != 1) apiStatus = st;
        }
    }
    int answered = 0;
    for (auto& [id, r] : found) if (r.state == 1) answered++;
    juce::String note;
    bool soft = false;              // true: versions are shown (from last time), the note only informs
    if (answered > 0) saveCache(found);
    else {
        juce::int64 cacheTime = 0;
        std::map<juce::String, Release> cached;
        // why GitHub didn't answer, in words
        juce::String why = "GitHub can't be reached right now";
        if (apiStatus == 403 || apiStatus == 429) {
            why = "GitHub limits how often it can be asked";
            if (const juce::int64 end = githubLimitEnds(); end > now)
                why << " (again from " << juce::Time(end * 1000).formatted("%H:%M") << ")";
        } else if (apiStatus > 0) why = "GitHub answered with an error (" + juce::String(apiStatus) + ")";
        if (loadCache(tools, cached, cacheTime)) {
            found = cached;
            soft = true;
            note = why + ". Collector shows the versions it saw on "
                 + juce::Time(cacheTime * 1000).formatted("%d %b, %H:%M") + ".";
        } else {
            note = why + ". Check your internet connection, then try again (arrow at the top right).";
        }
    }
    {
        std::lock_guard<std::mutex> l(mu);
        s.releases = found;
        s.problem = note;
        s.problemSoft = soft;
    }
    triggerAsyncUpdate();
    // 3. icons of tools that came after this Collector was built
    for (auto& t : tools) {
        if (threadShouldExit()) return;
        bool have;
        { std::lock_guard<std::mutex> l(mu); have = s.icons[t.id].isValid(); }
        if (have || t.iconPath.isEmpty()) continue;
        juce::MemoryBlock mb; int st = 0;
        if (httpGetData(kRaw + t.iconPath, mb, st, 6000, cancelled, 1000000)) {
            auto img = juce::ImageFileFormat::loadFrom(mb.getData(), mb.getSize());
            std::lock_guard<std::mutex> l(mu); s.icons[t.id] = img;
        }
    }
    {
        std::lock_guard<std::mutex> l(mu);
        s.loading = false;
    }
    triggerAsyncUpdate();
}

// One release, checked: a plain tag, our own release page, and this system's installer among its files.
static Release checkedRelease(const juce::String& tag, const juce::String& page, const juce::var& files,
                              const juce::String& repo, const char* urlKey) {
    Release r;
    r.tag = tag; r.page = page;
    if (!plainTag(r.tag) || !trustedUrl(r.page)) { r.tag.clear(); r.page.clear(); }
    if (auto* fs = files.getArray())
        for (auto& f : *fs) {
            const juce::String u = f[urlKey].toString();
            if (installerForThisSystem(u, repo)) { r.asset = u; r.size = (juce::int64)f["size"]; break; }
        }
    r.state = r.tag.isNotEmpty() ? 1 : 2;
    if (r.state == 2) r.error = "no release";
    else if (r.asset.isEmpty()) r.error = "no installer for this system";
    return r;
}

// asks GitHub's API for a tool's newest release (betas included, like the update notes in the tools)
Release Catalog::fetchRelease(const ToolDef& t, int& status) {
    juce::String body;
    status = 0;
    const juce::String api = "https://api.github.com/repos/dmajorsound/" + t.repo + "/releases?per_page=1";
    if (httpGet(api, body, status, 6000, [this] { return threadShouldExit(); })) {
        const juce::var v = juce::JSON::parse(body);
        const juce::var first = v.isArray() && v.size() > 0 ? v[0] : juce::var();
        return checkedRelease(first["tag_name"].toString(), first["html_url"].toString(), first["assets"], t.repo, "browser_download_url");
    }
    Release r;
    r.state = 2;
    r.error = status == 0 ? "no connection" : "GitHub answered " + juce::String(status);
    return r;
}

bool fetchVersionList(juce::var& list, int& status, const Cancelled& cancelled) {
    juce::String body;
    if (!httpGet(kVersions, body, status, 6000, cancelled, 500000)) return false;
    list = juce::JSON::parse(body);
    return list.isObject() && (int)list["schema"] == 1;
}

// the version list from the Collector repository (see tools/make_versions.py): fills found, returns its time
bool Catalog::loadVersionList(const std::vector<ToolDef>& tools, std::map<juce::String, Release>& found,
                              juce::int64& time, int& status, const Cancelled& cancelled) {
    juce::var list;
    if (!fetchVersionList(list, status, cancelled)) return false;
    time = (juce::int64)list["generated"];
    bool any = false;
    for (auto& t : tools) {
        const juce::var e = list["tools"][t.id.toRawUTF8()];
        if (!e.isObject()) continue;
        found[t.id] = checkedRelease(e["tag"].toString(), e["page"].toString(), e["files"], t.repo, "url");
        any = any || found[t.id].state == 1;
    }
    return any;
}

// ---- the versions Collector saw last time (for when GitHub doesn't answer) --------------------------------------
static juce::File cacheFile() { return settings().getFile().getSiblingFile("Collector-versions.json"); }

void Catalog::saveCache(const std::map<juce::String, Release>& found) {
    auto* root = new juce::DynamicObject();
    root->setProperty("saved", juce::Time::currentTimeMillis() / 1000);
    auto* tl = new juce::DynamicObject();
    for (auto& [id, r] : found) {
        if (r.state != 1) continue;
        auto* o = new juce::DynamicObject();
        o->setProperty("tag", r.tag); o->setProperty("page", r.page);
        juce::Array<juce::var> files;
        if (r.asset.isNotEmpty()) {
            auto* f = new juce::DynamicObject();
            f->setProperty("url", r.asset); f->setProperty("size", r.size);
            files.add(juce::var(f));
        }
        o->setProperty("files", files);
        tl->setProperty(id, juce::var(o));
    }
    root->setProperty("tools", juce::var(tl));
    cacheFile().getParentDirectory().createDirectory();
    cacheFile().replaceWithText(juce::JSON::toString(juce::var(root)), false, false, "\n");
}

bool Catalog::loadCache(const std::vector<ToolDef>& tools, std::map<juce::String, Release>& found, juce::int64& time) {
    const juce::var root = juce::JSON::parse(cacheFile().loadFileAsString());
    if (!root.isObject()) return false;
    time = (juce::int64)root["saved"];
    bool any = false;
    for (auto& t : tools) {
        const juce::var e = root["tools"][t.id.toRawUTF8()];
        if (!e.isObject()) continue;
        found[t.id] = checkedRelease(e["tag"].toString(), e["page"].toString(), e["files"], t.repo, "url");   // (checked again)
        any = any || found[t.id].state == 1;
    }
    return any;
}

} // namespace q
