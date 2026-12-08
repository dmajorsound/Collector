// See SelfUpdate.h.
#include "SelfUpdate.h"
#include "Catalog.h"
#include "Net.h"
#include "Runner.h"
#include "Util.h"

namespace q {

static const char* kApi = "https://api.github.com/repos/dmajorsound/Collector/releases?per_page=1";

SelfUpdate::SelfUpdate() : juce::Thread("Collector self update") {
#if JUCE_LINUX
    // test hook (Linux builds are not shipped): pretend that this release is out
    if (const char* t = std::getenv("Q_TEST_UPDATE")) { tg = t; st = newerOut; return; }
#endif
    startThread(juce::Thread::Priority::low);
}
SelfUpdate::~SelfUpdate() { cancelPendingUpdate(); stopThread(20000); }

juce::String SelfUpdate::tag() const { std::lock_guard<std::mutex> l(mu); return tg; }
juce::String SelfUpdate::page() const { std::lock_guard<std::mutex> l(mu); return pg; }
double SelfUpdate::progress() const { std::lock_guard<std::mutex> l(mu); return prog; }
juce::String SelfUpdate::error() const { std::lock_guard<std::mutex> l(mu); return err; }

void SelfUpdate::handleAsyncUpdate() {
    if (onChange) onChange();
    bool q; { std::lock_guard<std::mutex> l(mu); q = quitNow; }
    if (q && onQuitForUpdate) onQuitForUpdate();
}

void SelfUpdate::install() {
    const State s = st.load();
    if (s != newerOut && s != failed) return;
    juce::String a, p; { std::lock_guard<std::mutex> l(mu); a = asset; p = pg; }
    if (a.isEmpty()) { if (trustedUrl(p)) juce::URL(p).launchInDefaultBrowser(); return; }   // no installer for this system
    stopThread(2000);
    { std::lock_guard<std::mutex> l(mu); wantInstall = true; prog = 0.0; err.clear(); }
    st = downloading;
    triggerAsyncUpdate();
    startThread(juce::Thread::Priority::normal);
}

void SelfUpdate::run() {
    bool inst; { std::lock_guard<std::mutex> l(mu); inst = wantInstall; }
    if (inst) apply(); else check();
    triggerAsyncUpdate();
}

// the newest Collector release - from the version list (tools/make_versions.py), or GitHub's API when the list is
// missing - accepted only with a plain tag newer than this Collector, our own page and our own installer
void SelfUpdate::check() {
    juce::String t, p, a;
    juce::var list; int status = 0;
    if (fetchVersionList(list, status, [this] { return threadShouldExit(); }) && list["collector"].isObject()) {
        const juce::var c = list["collector"];
        t = c["tag"].toString(); p = c["page"].toString();
        if (auto* files = c["files"].getArray())
            for (auto& f : *files)
                if (installerForThisSystem(f["url"].toString(), "Collector")) { a = f["url"].toString(); break; }
    } else {
        juce::String body;
        if (!httpGet(kApi, body, status, 5000, [this] { return threadShouldExit(); })) { st = upToDate; return; }
        const juce::var v = juce::JSON::parse(body);
        const juce::var first = v.isArray() && v.size() > 0 ? v[0] : juce::var();
        t = first["tag_name"].toString(); p = first["html_url"].toString();
        if (auto* files = first["assets"].getArray())
            for (auto& f : *files)
                if (installerForThisSystem(f["browser_download_url"].toString(), "Collector")) { a = f["browser_download_url"].toString(); break; }
    }
    if (!plainTag(t) || !trustedUrl(p) || !newer(t, Q_VERSION_FULL)) { st = upToDate; return; }
    { std::lock_guard<std::mutex> l(mu); tg = t; pg = p; asset = a; }
    st = newerOut;
}

void SelfUpdate::apply() {
    const juce::File dir = workFolder().getChildFile("self");
    dir.deleteRecursively();
    dir.createDirectory();
    juce::String url; { std::lock_guard<std::mutex> l(mu); url = asset; }
    const juce::File file = dir.getChildFile(url.endsWithIgnoreCase(".exe") ? "Collector-setup.exe" : "Collector.dmg");
    juce::String e;
    const bool ok = download(url, file, [this](double p) { { std::lock_guard<std::mutex> l(mu); prog = p; } triggerAsyncUpdate(); },
                             [this] { return threadShouldExit(); }, e);
    if (!ok) { std::lock_guard<std::mutex> l(mu); err = e; st = failed; return; }
    st = installing;
    triggerAsyncUpdate();
#if JUCE_MAC
    // mount, copy the new Collector.app next to this one, swap them, start the new one
    const juce::File mount = dir.getChildFile("mnt");
    mount.createDirectory();
    juce::ChildProcess att;
    if (!att.start(juce::StringArray { "/usr/bin/hdiutil", "attach", "-nobrowse", "-noautoopen", "-quiet", "-mountpoint",
                                       mount.getFullPathName(), file.getFullPathName() }, 0) || !att.waitForProcessToFinish(60000)) {
        std::lock_guard<std::mutex> l(mu); err = "the download couldn't be opened"; st = failed; return;
    }
    const juce::File fresh = mount.getChildFile("Collector.app");
    const juce::File me = juce::File::getSpecialLocation(juce::File::currentApplicationFile);
    const juce::File staged = me.getSiblingFile("Collector.app.new"), old = dir.getChildFile("Collector-old.app");
    bool swapped = false;
    if (fresh.isDirectory() && me.getFileExtension() == ".app" && me.getParentDirectory().hasWriteAccess()) {
        staged.deleteRecursively();
        juce::ChildProcess cp;
        if (cp.start(juce::StringArray { "/usr/bin/ditto", fresh.getFullPathName(), staged.getFullPathName() }, 0) && cp.waitForProcessToFinish(120000)
            && cp.getExitCode() == 0 && staged.isDirectory()) {
            old.deleteRecursively();
            if (me.moveFileTo(old)) {
                if (staged.moveFileTo(me)) swapped = true;
                else old.moveFileTo(me);   // put this one back
            }
        }
        staged.deleteRecursively();
    }
    juce::ChildProcess det;
    if (det.start(juce::StringArray { "/usr/bin/hdiutil", "detach", "-quiet", mount.getFullPathName() }, 0)) det.waitForProcessToFinish(30000);
    if (!swapped) {
        // the folder isn't writable (or something went wrong): the disk image opens, the user drags Collector over
        juce::ChildProcess op;
        if (op.start(juce::StringArray { "/usr/bin/open", file.getFullPathName() }, 0)) op.waitForProcessToFinish(10000);
        std::lock_guard<std::mutex> l(mu); err = "drag the new Collector into Applications"; st = failed; return;
    }
    juce::ChildProcess op;
    op.start(juce::StringArray { "/usr/bin/open", "-n", me.getFullPathName() }, 0);
    { std::lock_guard<std::mutex> l(mu); quitNow = true; }
#elif JUCE_WINDOWS
    // the new setup: quiet, it closes nothing but this Collector (which quits now) and starts Collector again when it's done
    if (!file.startAsProcess("/SILENT /SUPPRESSMSGBOXES /NORESTART /SP-")) {
        std::lock_guard<std::mutex> l(mu); err = "the setup couldn't be started"; st = failed; return;
    }
    { std::lock_guard<std::mutex> l(mu); quitNow = true; }
#else
    std::lock_guard<std::mutex> l(mu); err = "not on this system"; st = failed;
#endif
}

} // namespace q
