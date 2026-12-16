// =====================================================================================================================
//  SelfUpdate.cpp - is there a newer Collector, and putting it in place (see SelfUpdate.h)
// =====================================================================================================================

#include "SelfUpdate.h"
#include "Catalog.h" // fetchVersionList, installerForThisSystem
#include "Net.h"
#include "Runner.h" // workFolder
#include "Util.h"

namespace q {

// GitHub's API, only asked when the version list can't be read
// (2026-12-08, Collector 1.3: the self-update check uses the version list too, because of GitHub's 60-an-hour limit.)
static const char* kApi = "https://api.github.com/repos/dmajorsound/Collector/releases?per_page=1";

// ---------------------------------------------------------------------------------------------------------------------
//  Start and stop
// ---------------------------------------------------------------------------------------------------------------------

SelfUpdate::SelfUpdate() : juce::Thread("Collector self update") {
#if JUCE_LINUX
    // Test hook (Linux builds are not shipped): Q_TEST_UPDATE=v9.9 pretends that this release is out, so the snapshot
    // test can show the update note.
    if (const char* fakeTag = std::getenv("Q_TEST_UPDATE")) {
        tg = fakeTag;
        st = newerOut;
        return;
    }
#endif

    startThread(juce::Thread::Priority::low);
}

SelfUpdate::~SelfUpdate() {
    cancelPendingUpdate();
    stopThread(20000);
}

// ---------------------------------------------------------------------------------------------------------------------
//  What the window reads (under the lock - the background thread writes these)
// ---------------------------------------------------------------------------------------------------------------------

juce::String SelfUpdate::tag() const {
    std::lock_guard<std::mutex> lock(mu);
    return tg;
}

juce::String SelfUpdate::page() const {
    std::lock_guard<std::mutex> lock(mu);
    return pg;
}

double SelfUpdate::progress() const {
    std::lock_guard<std::mutex> lock(mu);
    return prog;
}

juce::String SelfUpdate::error() const {
    std::lock_guard<std::mutex> lock(mu);
    return err;
}

// On the message thread: tell the window, and quit when the new Collector is already starting.
void SelfUpdate::handleAsyncUpdate() {
    if (onChange)
        onChange();

    bool quit;
    {
        std::lock_guard<std::mutex> lock(mu);
        quit = quitNow;
    }

    if (quit && onQuitForUpdate)
        onQuitForUpdate();
}

// ---------------------------------------------------------------------------------------------------------------------
//  The click on the note
// ---------------------------------------------------------------------------------------------------------------------

void SelfUpdate::install() {
    // only when there is something to install (or a failed try to repeat)
    const State now = st.load();
    if (now != newerOut && now != failed)
        return;

    juce::String installer, releasePage;
    {
        std::lock_guard<std::mutex> lock(mu);
        installer = asset;
        releasePage = pg;
    }

    // no installer for this system in the release: show the release page instead
    if (installer.isEmpty()) {
        if (trustedUrl(releasePage))
            juce::URL(releasePage).launchInDefaultBrowser();
        return;
    }

    // the check has finished long ago - start the thread again, this time to install
    stopThread(2000);
    {
        std::lock_guard<std::mutex> lock(mu);
        wantInstall = true;
        prog = 0.0;
        err.clear();
    }

    st = downloading;
    triggerAsyncUpdate();
    startThread(juce::Thread::Priority::normal);
}

// ---------------------------------------------------------------------------------------------------------------------
//  The background thread
// ---------------------------------------------------------------------------------------------------------------------

void SelfUpdate::run() {
    bool doInstall;
    {
        std::lock_guard<std::mutex> lock(mu);
        doInstall = wantInstall;
    }

    if (doInstall)
        apply();
    else
        check();

    triggerAsyncUpdate();
}

// The newest Collector release - from the version list (tools/make_versions.py), or from GitHub's API when the list
// can't be read. It is accepted only with a plain tag that is newer than this Collector and our own release page;
// the installer must be our own as well.
void SelfUpdate::check() {
    juce::String newTag, newPage, newInstaller;
    juce::var list;
    int status = 0;

    if (fetchVersionList(list, status, [this] { return threadShouldExit(); }) && list["collector"].isObject()) {
        // ---- a) the version list ----
        const juce::var collector = list["collector"];
        newTag = collector["tag"].toString();
        newPage = collector["page"].toString();

        if (auto* files = collector["files"].getArray())
            for (auto& f : *files)
                if (installerForThisSystem(f["url"].toString(), "Collector")) {
                    newInstaller = f["url"].toString();
                    break;
                }
    } else {
        // ---- b) GitHub's API ----
        juce::String body;
        if (!httpGet(kApi, body, status, 5000, [this] { return threadShouldExit(); })) {
            st = upToDate; // (no answer: no note - Collector asks again at the next start)
            return;
        }

        const juce::var releases = juce::JSON::parse(body);
        const juce::var newest = releases.isArray() && releases.size() > 0 ? releases[0] : juce::var();
        newTag = newest["tag_name"].toString();
        newPage = newest["html_url"].toString();

        if (auto* files = newest["assets"].getArray())
            for (auto& f : *files)
                if (installerForThisSystem(f["browser_download_url"].toString(), "Collector")) {
                    newInstaller = f["browser_download_url"].toString();
                    break;
                }
    }

    if (!plainTag(newTag) || !trustedUrl(newPage) || !newer(newTag, Q_VERSION_FULL)) {
        st = upToDate;
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mu);
        tg = newTag;
        pg = newPage;
        asset = newInstaller;
    }
    st = newerOut;
}

// Downloads the new Collector into the work folder and puts it in place.
void SelfUpdate::apply() {
    // ---- 1. download ----

    const juce::File dir = workFolder().getChildFile("self");
    dir.deleteRecursively();
    dir.createDirectory();

    juce::String url;
    {
        std::lock_guard<std::mutex> lock(mu);
        url = asset;
    }

    const juce::File file = dir.getChildFile(url.endsWithIgnoreCase(".exe") ? "Collector-setup.exe" : "Collector.dmg");

    juce::String downloadError;
    const bool downloaded = download(
        url, file,
        [this](double p) {
            {
                std::lock_guard<std::mutex> lock(mu);
                prog = p;
            }
            triggerAsyncUpdate(); // the note shows the progress
        },
        [this] { return threadShouldExit(); }, downloadError);

    if (!downloaded) {
        std::lock_guard<std::mutex> lock(mu);
        err = downloadError;
        st = failed;
        return;
    }

    // ---- 2. put it in place ----

    st = installing;
    triggerAsyncUpdate();

#if JUCE_MAC
    // Mount the disk image, copy the new Collector.app next to this one, swap the two, start the new one.

    const juce::File mount = dir.getChildFile("mnt");
    mount.createDirectory();

    juce::ChildProcess attach;
    if (!attach.start(juce::StringArray{ "/usr/bin/hdiutil", "attach", "-nobrowse", "-noautoopen", "-quiet",
                                         "-mountpoint", mount.getFullPathName(), file.getFullPathName() },
                      0) ||
        !attach.waitForProcessToFinish(60000)) {
        std::lock_guard<std::mutex> lock(mu);
        err = "the download couldn't be opened";
        st = failed;
        return;
    }

    const juce::File fresh = mount.getChildFile("Collector.app");                             // the new one
    const juce::File me = juce::File::getSpecialLocation(juce::File::currentApplicationFile); // this one
    const juce::File staged = me.getSiblingFile("Collector.app.new"); // the copy, next to this one
    const juce::File old = dir.getChildFile("Collector-old.app");     // where this one goes

    bool swapped = false;

    if (fresh.isDirectory() && me.getFileExtension() == ".app" && me.getParentDirectory().hasWriteAccess()) {
        staged.deleteRecursively();

        // ditto copies an app with everything in it (signature, links, rights)
        juce::ChildProcess copy;
        if (copy.start(juce::StringArray{ "/usr/bin/ditto", fresh.getFullPathName(), staged.getFullPathName() }, 0) &&
            copy.waitForProcessToFinish(120000) && copy.getExitCode() == 0 && staged.isDirectory()) {
            old.deleteRecursively();

            if (me.moveFileTo(old)) {
                if (staged.moveFileTo(me))
                    swapped = true;
                else
                    old.moveFileTo(me); // the swap failed: put this one back
            }
        }

        staged.deleteRecursively();
    }

    juce::ChildProcess detach;
    if (detach.start(juce::StringArray{ "/usr/bin/hdiutil", "detach", "-quiet", mount.getFullPathName() }, 0))
        detach.waitForProcessToFinish(30000);

    if (!swapped) {
        // The folder isn't writable (or something went wrong): the disk image opens, the user drags Collector over.
        juce::ChildProcess open;
        if (open.start(juce::StringArray{ "/usr/bin/open", file.getFullPathName() }, 0))
            open.waitForProcessToFinish(10000);

        std::lock_guard<std::mutex> lock(mu);
        err = "drag the new Collector into Applications";
        st = failed;
        return;
    }

    // start the new Collector ("-n": a new copy, even though this one still runs) - this one quits
    juce::ChildProcess open;
    open.start(juce::StringArray{ "/usr/bin/open", "-n", me.getFullPathName() }, 0);
    {
        std::lock_guard<std::mutex> lock(mu);
        quitNow = true;
    }

#elif JUCE_WINDOWS
    // The new setup, quiet: it closes nothing but this Collector (which quits now) and starts Collector again when
    // it's done.
    if (!file.startAsProcess("/SILENT /SUPPRESSMSGBOXES /NORESTART /SP-")) {
        std::lock_guard<std::mutex> lock(mu);
        err = "the setup couldn't be started";
        st = failed;
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mu);
        quitNow = true;
    }

#else
    // (Linux is not shipped)
    std::lock_guard<std::mutex> lock(mu);
    err = "not on this system";
    st = failed;
#endif
}

} // namespace q
