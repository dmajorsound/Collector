// =====================================================================================================================
//  SelfUpdate.cpp - is there a newer Collector, and putting it in place (see SelfUpdate.h)
// =====================================================================================================================

#include "SelfUpdate.h"
#include "Catalog.h" // fetchVersionList, fetchNewestRelease
#include "Net.h"
#include "Runner.h" // workFolder
#include "Util.h"

namespace q {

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
    stopThread(20000);
    cancelPendingUpdate(); // (after the thread has ended: it can't announce anything new any more)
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
    if (!canInstall())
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
// can't be read. Tag, release page and installer are checked there (Catalog.cpp); here only: is it newer than this
// Collector? Without an answer there is no note - Collector asks again at the next start.
// (2026-12-08, Collector 1.3: the self-update check uses the version list too, because of GitHub's 60-an-hour limit.)
void SelfUpdate::check() {
    const auto cancelled = [this] {
        return threadShouldExit();
    };
    juce::var list;
    int status = 0;

    const bool listed = fetchVersionList(list, status, cancelled) && list["collector"].isObject();
    const Release newest =
        listed ? releaseFromList(list["collector"], "Collector") : fetchNewestRelease("Collector", status, cancelled);

    if (!newest.isFound() || !newer(newest.tag, Q_VERSION_FULL)) {
        st = upToDate;
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mu);
        tg = newest.tag;
        pg = newest.page;
        asset = newest.asset;
    }
    st = newerOut;
}

void SelfUpdate::fail(const juce::String& why) {
    {
        std::lock_guard<std::mutex> lock(mu);
        err = why;
    }
    st = failed;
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
        fail(downloadError);
        return;
    }

    // ---- 2. put it in place ----

    st = installing;
    triggerAsyncUpdate();

    if (putInPlace(file)) {
        std::lock_guard<std::mutex> lock(mu);
        quitNow = true; // the new Collector is starting: this one quits (see handleAsyncUpdate)
    }
}

#if JUCE_MAC

// Runs one of macOS' own tools and waits for it. True when it ended in time (its exit code isn't looked at).
static bool runTool(const juce::StringArray& command, int timeoutMs) {
    juce::ChildProcess tool;
    return tool.start(command, 0) && tool.waitForProcessToFinish(timeoutMs);
}

// Swaps this Collector.app for the new one: copies it next to this one first, then exchanges the two. True when the
// new one is in place; otherwise this one is still where it was.
static bool swapApp(const juce::File& me, const juce::File& fresh, const juce::File& old) {
    if (!fresh.isDirectory() || me.getFileExtension() != ".app" || !me.getParentDirectory().hasWriteAccess())
        return false;

    const juce::File staged = me.getSiblingFile("Collector.app.new"); // the copy, next to this one
    staged.deleteRecursively();

    bool swapped = false;

    // ditto copies an app with everything in it (signature, links, rights)
    juce::ChildProcess copy;
    if (copy.start(juce::StringArray{ "/usr/bin/ditto", fresh.getFullPathName(), staged.getFullPathName() }, 0) &&
        copy.waitForProcessToFinish(120000) && copy.getExitCode() == 0 && staged.isDirectory()) {
        old.deleteRecursively();

        if (me.moveFileTo(old)) {
            swapped = staged.moveFileTo(me);
            if (!swapped)
                old.moveFileTo(me); // the swap failed: put this one back
        }
    }

    staged.deleteRecursively();
    return swapped;
}

// macOS: mount the disk image, swap the two apps, start the new one.
bool SelfUpdate::putInPlace(const juce::File& file) {
    const juce::File dir = file.getParentDirectory();
    const juce::File mount = dir.getChildFile("mnt");
    mount.createDirectory();

    if (!runTool({ "/usr/bin/hdiutil", "attach", "-nobrowse", "-noautoopen", "-quiet", "-mountpoint",
                   mount.getFullPathName(), file.getFullPathName() },
                 60000)) {
        fail("the download couldn't be opened");
        return false;
    }

    const juce::File me = juce::File::getSpecialLocation(juce::File::currentApplicationFile);
    const bool swapped = swapApp(me, mount.getChildFile("Collector.app"), dir.getChildFile("Collector-old.app"));

    runTool({ "/usr/bin/hdiutil", "detach", "-quiet", mount.getFullPathName() }, 30000);

    if (!swapped) {
        // The folder isn't writable (or something went wrong): the disk image opens, the user drags Collector over.
        runTool({ "/usr/bin/open", file.getFullPathName() }, 10000);
        fail("drag the new Collector into Applications");
        return false;
    }

    // start the new Collector ("-n": a new copy, even though this one still runs)
    juce::ChildProcess open;
    open.start(juce::StringArray{ "/usr/bin/open", "-n", me.getFullPathName() }, 0);
    return true;
}

#elif JUCE_WINDOWS

// Windows: the new setup, quiet. It closes nothing but this Collector (which quits now) and starts Collector again
// when it's done.
bool SelfUpdate::putInPlace(const juce::File& file) {
    if (file.startAsProcess("/SILENT /SUPPRESSMSGBOXES /NORESTART /SP-"))
        return true;

    fail("the setup couldn't be started");
    return false;
}

#else

// (Linux is not shipped)
bool SelfUpdate::putInPlace(const juce::File&) {
    fail("not on this system");
    return false;
}

#endif

} // namespace q
