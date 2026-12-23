// =====================================================================================================================
//  Runner.cpp - downloads and installs the picked tools (see Runner.h)
//
//  One run, in the background thread (Runner::run):
//    1. download each tool's installer, one after the other
//    2. run the installers - with administrator rights asked for once:
//         macOS:   one shell script, started through AppleScript ("with administrator privileges")
//         Windows: one elevated copy of Collector ("--q-jobs <file>") that runs the setups needing rights
//       Both report back through a small status file, one line per step, which Collector reads while they work.
//    3. the manual links on the Desktop (no rights needed)
//
//  Everything that ends up in the Mac script or the Windows job file was checked before (Catalog.cpp) and is quoted
//  again here: ids are a-z, 0-9 and dash; package names letters, digits, space and . _ - !; file paths are
//  Collector's own.
// =====================================================================================================================

#include "Runner.h"
#include "ErrorLog.h"
#include "Net.h"
#include "Util.h"

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Folders and the log
// ---------------------------------------------------------------------------------------------------------------------

// Where the downloads go (emptied after every run).
juce::File workFolder() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("Library/Caches/com.dmajorsound.Collector");
#else
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dmajorsound-Q");
#endif
}

// Collector's log - what the installers said, for when something goes wrong (the same file the problem log's report
// ends with, see ErrorLog).
static juce::File logFile() {
    return ErrorLog::installerLogFile();
}

// One line in the log, with date and time.
static void logLine(const juce::String& s) {
    const juce::File f = logFile();
    f.getParentDirectory().createDirectory();

    if (f.getSize() > 2000000)
        f.deleteFile(); // keeps the log small (it starts again at 2 MB)

    f.appendText(juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S  ") + s + "\n");
}

// ---------------------------------------------------------------------------------------------------------------------
//  Start, cancel, status
// ---------------------------------------------------------------------------------------------------------------------

Runner::Runner() : juce::Thread("Collector runner") {
}

Runner::~Runner() {
    stopRequested = true;
    cancelPendingUpdate();
    stopThread(60000); // (an installer that already runs is allowed to finish)
}

void Runner::start(const Plan& p) {
    if (running.load())
        return;

    stopThread(1000); // (the thread of the last run has ended - this only tidies up)
    plan = p;

    // every row of the plan starts as "waiting"
    {
        std::lock_guard<std::mutex> lock(mu);
        st.clear();

        for (auto& item : plan.items)
            st[item.tool.id] = {};
        if (!plan.removeFiles.isEmpty())
            st["roomservice"] = {};
        if (!plan.manualLinks.empty())
            st["manuals"] = {};

        cur.clear();
    }

    stopRequested = false;
    running = true;
    startThread(juce::Thread::Priority::normal);
}

void Runner::cancel() {
    stopRequested = true;
}

std::map<juce::String, ItemStatus> Runner::status() const {
    std::lock_guard<std::mutex> lock(mu);
    return st;
}

juce::String Runner::current() const {
    std::lock_guard<std::mutex> lock(mu);
    return cur;
}

// Sets one row's status and tells the window.
void Runner::set(const juce::String& id, ItemStatus::Phase ph, double prog, const juce::String& note) {
    {
        std::lock_guard<std::mutex> lock(mu);
        auto& s = st[id];
        s.phase = ph;
        s.progress = prog;
        s.note = note;
    }
    triggerAsyncUpdate();
}

// On the message thread: the window draws the new status; at the end of a run, onFinished.
void Runner::handleAsyncUpdate() {
    if (onChange)
        onChange();

    if (!running.load() && onFinished)
        onFinished();
}

// ---------------------------------------------------------------------------------------------------------------------
//  The run
// ---------------------------------------------------------------------------------------------------------------------

void Runner::run() {
    const juce::File dir = workFolder().getChildFile("run");
    dir.deleteRecursively();
    dir.createDirectory();

    logLine("---- run with " + juce::String((int)plan.items.size()) + " tool(s)");

    // ---- 1. downloads, one after the other (their progress shows in the rows) ----

    std::vector<PlanItem*> ready; // downloaded and ready to install
    const int count = (int)plan.items.size();

    for (int i = 0; i < count; i++) {
        auto& item = plan.items[(size_t)i];

        if (stopRequested.load()) {
            set(item.tool.id, ItemStatus::cancelled);
            continue;
        }

#if JUCE_WINDOWS
        // Windows uninstalls with the tool's own uninstaller: nothing to download
        if (item.uninstall) {
            ready.push_back(&item);
            continue;
        }
#endif

        // the line above the button: "2 of 3 · Binocular 1.4.0"
        {
            std::lock_guard<std::mutex> lock(mu);
            cur = juce::String(i + 1) + " of " + juce::String(count) +
                  juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + item.tool.name + " " +
                  shownVersion(item.release.tag);
        }

        // the file gets a name Collector chose ("binocular.dmg") - nothing from the network
        const juce::String ext = item.release.asset.fromLastOccurrenceOf(".", true, false).toLowerCase();
        const juce::File target = dir.getChildFile(item.tool.id + ext);

        set(item.tool.id, ItemStatus::downloading, 0.0);

        juce::String err;
        const bool ok = download(
            item.release.asset, target,
            [this, &item](double p) {
                std::lock_guard<std::mutex> lock(mu);
                st[item.tool.id].progress = p;
                triggerAsyncUpdate();
            },
            [this] { return stopRequested.load() || threadShouldExit(); }, err);

        if (!ok) {
            logLine(item.tool.id + ": download failed: " + err);
            set(item.tool.id, stopRequested.load() ? ItemStatus::cancelled : ItemStatus::failed, 0.0,
                "Download failed: " + err);
            continue;
        }

        set(item.tool.id, ItemStatus::waiting, 1.0, "Downloaded");
        ready.push_back(&item);
    }

    // ---- 2. the installers (and the removal of the old Roomservice), administrator rights asked for once ----

    if (!stopRequested.load() && (!ready.empty() || !plan.removeFiles.isEmpty())) {
        {
            std::lock_guard<std::mutex> lock(mu);
            cur = juce::String(juce::CharPointer_UTF8("Installing \xe2\x80\xa6"));
        }
        triggerAsyncUpdate();

        installAll(ready, dir);
    } else if (!plan.removeFiles.isEmpty()) {
        set("roomservice", ItemStatus::cancelled);
    }

    // ---- 3. the manual links (the user's own Desktop: no rights needed) ----

    if (!plan.manualLinks.empty()) {
        if (stopRequested.load())
            set("manuals", ItemStatus::cancelled);
        else
            writeManualLinks();
    }

    // ---- done: tidy up ----

    dir.deleteRecursively();
    {
        std::lock_guard<std::mutex> lock(mu);
        cur.clear();
    }

    running = false;
    triggerAsyncUpdate();
}

// The status file the install script (macOS) or the elevated copy of Collector (Windows) writes, one line per step:
//   start <id>  |  ok <id>  |  fail <id> <reason>
// Read again and again while they work, so the rows follow along. Only ids of this run count.
void Runner::readStatusFile(const juce::File& f, const std::vector<PlanItem*>& items) {
    for (auto& line : juce::StringArray::fromLines(f.loadFileAsString())) {
        const juce::String word = line.upToFirstOccurrenceOf(" ", false, false);
        const juce::String rest = line.fromFirstOccurrenceOf(" ", false, false);
        const juce::String id = rest.upToFirstOccurrenceOf(" ", false, false);

        // only ids of this run
        if (!plainId(id))
            continue;

        bool known = id == "roomservice";
        for (auto* item : items)
            known = known || item->tool.id == id;
        if (!known)
            continue;

        ItemStatus now;
        {
            std::lock_guard<std::mutex> lock(mu);
            now = st[id];
        }

        // each line changes a row only once (the file is read many times)
        if (word == "start" && now.phase == ItemStatus::waiting) {
            set(id, ItemStatus::installing, 1.0);

            for (auto* item : items)
                if (item->tool.id == id) {
                    std::lock_guard<std::mutex> lock(mu);
                    cur = (item->uninstall ? "Removing " : "Installing ") + item->tool.name;
                }
        } else if (word == "ok" && now.phase != ItemStatus::done) {
            set(id, ItemStatus::done, 1.0);
        } else if (word == "fail" && now.phase != ItemStatus::failed) {
            const juce::String why = rest.fromFirstOccurrenceOf(" ", false, false);
            set(id, ItemStatus::failed, 0.0,
                why == "mount"     ? "The download couldn't be opened"
                : why == "missing" ? "The installer isn't in the download"
                                   : "The installer stopped with an error (see the log)");
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  macOS: the install script
//
//  Built on every system (not only on the Mac), so the Linux test q_script_test can check its syntax.
// ---------------------------------------------------------------------------------------------------------------------

// The choices file for `installer -applyChoiceChangesXML`: every choice the tool's installer has, switched on or off.
// (Choice ids are a-z, 0-9 and dash only - nothing that needs escaping in XML.)
static bool writeChoices(const PlanItem& item, const juce::File& f) {
    juce::String xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><array>\n";

    for (auto& choice : item.known)
        xml << "<dict><key>attributeSetting</key><integer>" << (item.on.contains(choice) ? 1 : 0) << "</integer>"
            << "<key>choiceAttribute</key><string>selected</string>" << "<key>choiceIdentifier</key><string>" << choice
            << "</string></dict>\n";

    xml << "</array></plist>\n";

    return f.replaceWithText(xml, false, false, "\n"); // (JUCE writes \r\n by default)
}

// The lines that clear away a tool's old files ("remove_old" in tools.json) after its installer ran without an error.
// Each file is looked at on its own and removed only when it is still there: the tool's installer may have done it.
// A package receipt is forgotten only when macOS still knows it. Every step writes a line to the log.
// Why (2026-12-13, Bernd's decision for Alfred 0.55, see OsDef in Catalog.h): the receipts are forgotten too, or
// macOS would still list Restore and Sidon as installed.
static juce::String macRemoveOld(const PlanItem& item) {
    const OsDef& os = item.tool.os;
    if (item.uninstall || os.oldFolder.isEmpty())
        return {};

    juce::String sh;
    sh << "    # old files this version no longer has: removed only if the installer left them\n"
       << "    D=" << shellQuote(os.oldFolder) << "\n";

    for (auto& f : os.oldFiles) {
        const juce::String q = shellQuote(f);
        sh << "    if [ -e \"$D\"/" << q << " ]; then /bin/rm -f \"$D\"/" << q << " && echo \"removed old file \"" << q
           << " >> \"$L\"; else echo \"old file already gone: \"" << q << " >> \"$L\"; fi\n";
    }

    for (auto& r : os.oldReceipts) {
        const juce::String q = shellQuote(r);
        sh << "    if /usr/sbin/pkgutil --pkg-info " << q << " >/dev/null 2>&1; then /usr/sbin/pkgutil --forget " << q
           << " >> \"$L\" 2>&1; fi\n";
    }

    return sh;
}

juce::String macInstallScript(const std::vector<PlanItem*>& items, const juce::Array<juce::File>& removeFiles,
                              const juce::File& dir, const juce::File& status, const juce::File& log) {
    // The script is written out step by step, one block per tool: mount its disk image, run the package, unmount,
    // and write one line to the status file Collector reads. No functions, no loops - plain and easy to check.
    // Why (2026-11-30, bug: the Mac install did nothing, commit 05cc7a1): the first script had Windows line endings
    // and /bin/sh refused it. Since then it is written step by step per tool, and the Linux test q_script_test
    // checks its syntax and does a dry run before anything goes out.

    juce::String sh;

    // ---- the head: where the status lines and the installers' output go ----
    sh << "#!/bin/sh\n"
       << "# Written by Collector (dmajorsound): installs the tools you picked, one after the other.\n"
       << "# Runs once, with administrator rights, then this folder is deleted.\n"
       << "S=" << shellQuote(status.getFullPathName()) << "\n"
       << "L=" << shellQuote(log.getFullPathName()) << "\n";

    // ---- one block per tool ----
    for (auto* item : items) {
        const juce::String id = item->tool.id; // (a-z, 0-9, dash: safe inside the echo lines below)
        const juce::File dmg = dir.getChildFile(id + ".dmg");
        const juce::String pkg = shellQuote(item->uninstall ? item->tool.os.uninstall : item->tool.os.pkg);

        // the formats and extras: a choices file next to the download (not for uninstalling)
        juce::String choices;
        if (!item->uninstall && !item->known.isEmpty()) {
            const juce::File choicesFile = dir.getChildFile(id + "-choices.plist");
            if (writeChoices(*item, choicesFile))
                choices = " -applyChoiceChangesXML " + shellQuote(choicesFile.getFullPathName());
        }

        sh << "\n# ---- " << id << "\n"
           << "echo \"start " << id << "\" >> \"$S\"\n"
           << "M=$(/usr/bin/mktemp -d /tmp/q-mount.XXXXXX)\n"
           << "if [ -z \"$M\" ]; then\n"
           << "  echo \"fail " << id << " mount\" >> \"$S\"\n"
           << "elif /usr/bin/hdiutil attach -nobrowse -noautoopen -noverify -quiet -mountpoint \"$M\" "
           << shellQuote(dmg.getFullPathName()) << " >> \"$L\" 2>&1; then\n"
           << "  if [ ! -e \"$M\"/" << pkg << " ]; then\n"
           << "    echo \"fail " << id << " missing\" >> \"$S\"\n"
           << "  elif /usr/sbin/installer -pkg \"$M\"/" << pkg << " -target /" << choices << " >> \"$L\" 2>&1; then\n"
           << macRemoveOld(*item) << "    echo \"ok " << id << "\" >> \"$S\"\n"
           << "  else\n"
           << "    echo \"fail " << id << " installer\" >> \"$S\"\n"
           << "  fi\n"
           << "  /usr/bin/hdiutil detach -quiet \"$M\" >/dev/null 2>&1 || /usr/bin/hdiutil detach -force -quiet \"$M\" "
              ">/dev/null 2>&1\n"
           << "  rmdir \"$M\" 2>/dev/null\n"
           << "else\n"
           << "  rmdir \"$M\" 2>/dev/null\n"
           << "  echo \"fail " << id << " mount\" >> \"$S\"\n"
           << "fi\n";
    }

    // ---- the old Roomservice ----
    if (!removeFiles.isEmpty()) {
        sh << "\n# ---- the old Roomservice\n"
           << "echo \"start roomservice\" >> \"$S\"\n";

        for (auto& f : removeFiles)
            sh << "/bin/rm -rf " << shellQuote(f.getFullPathName()) << "\n";

        sh << "/usr/bin/killall -9 AudioComponentRegistrar >/dev/null 2>&1\n" // hosts read the Audio Unit list again
           << "echo \"ok roomservice\" >> \"$S\"\n";
    }

    // ---- the end ----
    sh << "\necho \"end\" >> \"$S\"\nexit 0\n";

    return sh;
}

#if JUCE_MAC

// ---------------------------------------------------------------------------------------------------------------------
//  macOS: one script, one password
//
//  Why (2026-11-29, Q 1.0 concept): one password dialog for all picked tools, not one per installer.
// ---------------------------------------------------------------------------------------------------------------------

bool Runner::installAll(const std::vector<PlanItem*>& items, const juce::File& dir) {
    const juce::File status = dir.getChildFile("status.txt");
    const juce::File script = dir.getChildFile("install.sh");
    status.replaceWithText({});

    const juce::File log = logFile();
    log.getParentDirectory().createDirectory();

    // ---- write the script ----

    // Everything in the script that isn't Collector's own text is quoted (shellQuote) and was checked before:
    // ids (a-z, 0-9, dash), package names (letters, digits, space, . _ - !), Collector's own file paths.
    const juce::String sh = macInstallScript(items, plan.removeFiles, dir, status, log);

    // Unix line endings: JUCE writes \r\n by default, and /bin/sh can't read that
    // ("syntax error near unexpected token {")
    if (!script.replaceWithText(sh, false, false, "\n")) {
        for (auto* item : items)
            set(item->tool.id, ItemStatus::failed, 0, "Collector can't write to its cache folder");
        return false;
    }
    logLine("install script: " + script.getFullPathName());

    // ---- run it: the password dialog is AppleScript's "do shell script ... with administrator privileges" ----

    const juce::String path = script.getFullPathName().replace("\\", "\\\\").replace("\"", "\\\"");
    const juce::String appleScript =
        "do shell script \"/bin/sh \" & quoted form of \"" + path +
        "\" with administrator privileges "
        "with prompt \"Collector wants to install the tools you picked. Quit your DAW first.\"";

    juce::ChildProcess osascript;
    if (!osascript.start(juce::StringArray{ "/usr/bin/osascript", "-e", appleScript },
                         juce::ChildProcess::wantStdErr | juce::ChildProcess::wantStdOut)) {
        for (auto* item : items)
            set(item->tool.id, ItemStatus::failed, 0, "The installer couldn't be started");
        return false;
    }

    // While it runs: collect what it says, and follow the status file so the rows move along.
    juce::MemoryOutputStream out;

    while (osascript.isRunning()) {
        char buffer[512];
        const int got = osascript.readProcessOutput(buffer, (int)sizeof(buffer));
        if (got > 0)
            out.write(buffer, (size_t)got);

        readStatusFile(status, items);
        juce::Thread::sleep(150);
    }

    // whatever it said after the last look
    for (;;) {
        char buffer[512];
        const int got = osascript.readProcessOutput(buffer, (int)sizeof(buffer));
        if (got <= 0)
            break;
        out.write(buffer, (size_t)got);
    }
    readStatusFile(status, items);

    // ---- the result ----

    // -128 / "User canceled": the password dialog was closed
    const juce::String said = out.toString();
    const bool refused = said.contains("-128") || said.containsIgnoreCase("User canceled");

    if (said.isNotEmpty())
        logLine("osascript: " + said.trim());

    // whatever didn't finish: cancelled (password dialog closed) or failed
    for (auto& [id, s] : this->status())
        if (id != "manuals" && s.phase != ItemStatus::done && s.phase != ItemStatus::failed &&
            s.phase != ItemStatus::cancelled)
            set(id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0,
                refused ? "Cancelled" : "The installer didn't finish (see the log)");

    return !refused;
}

#elif JUCE_WINDOWS

// ---------------------------------------------------------------------------------------------------------------------
//  Windows: the setups
//
//  Those that need administrator rights run in one elevated copy of Collector (one UAC prompt); those that don't
//  (OLAAF) are run by Collector itself.
//
//  Why (2026-11-29, Q 1.0 concept): one UAC prompt for all picked tools, the same idea as the one password on the Mac.
// ---------------------------------------------------------------------------------------------------------------------

// The Inno Setup arguments for one tool: quiet (unless it must show its own pages), only the picked components.
static juce::StringArray setupArgs(const PlanItem& item) {
    juce::StringArray args;

    if (!item.visible)
        args.addArray({ "/VERYSILENT", "/SUPPRESSMSGBOXES" });

    args.addArray({ "/NORESTART", "/SP-" });

    if (!item.on.isEmpty())
        args.add("/COMPONENTS=" + item.on.joinIntoString(","));

    return args;
}

// The tool's own uninstaller ("C:\...\unins000.exe") from its uninstall entry in the registry. Empty when none.
static juce::String uninstaller(const ToolDef& t) {
    const juce::String key =
        "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + t.os.appid + "_is1\\UninstallString";

    juce::String path = juce::WindowsRegistry::getValue((t.os.admin ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER") + key,
                                                        {}, juce::WindowsRegistry::WoW64_64bit);
    path = path.trim().unquoted();

    return path.endsWithIgnoreCase(".exe") && juce::File::isAbsolutePath(path) ? path : juce::String();
}

// Runs one program and waits for it (a setup gets up to 20 minutes).
// Returns its exit code; -1 when it couldn't start, -2 when it took too long.
static int runAndWait(const juce::String& exe, const juce::StringArray& args) {
    juce::StringArray cmd;
    cmd.add(exe);
    cmd.addArray(args);

    juce::ChildProcess p;
    if (!p.start(cmd, 0))
        return -1;

    if (!p.waitForProcessToFinish(20 * 60 * 1000)) {
        p.kill();
        return -2;
    }

    return (int)p.getExitCode();
}

bool Runner::installAll(const std::vector<PlanItem*>& items, const juce::File& dir) {
    const juce::File status = dir.getChildFile("status.txt");
    const juce::File jobs = dir.getChildFile("jobs.json");
    status.replaceWithText({});

    // ---- sort: jobs for the elevated copy of Collector, and the ones Collector runs itself ----

    juce::Array<juce::var> list; // the jobs that need administrator rights
    std::vector<PlanItem*> mine; // the tools Collector runs itself

    for (auto* item : items) {
        if (!item->tool.os.admin) {
            mine.push_back(item);
            continue;
        }

        auto* job = new juce::DynamicObject();
        job->setProperty("id", item->tool.id);

        if (item->uninstall) {
            const juce::String u = uninstaller(item->tool);
            if (u.isEmpty()) {
                set(item->tool.id, ItemStatus::failed, 0, "No uninstaller found");
                delete job;
                continue;
            }
            job->setProperty("uninstall", u);
        } else {
            job->setProperty("exe", dir.getChildFile(item->tool.id + ".exe").getFullPathName());

            // old files to clear away after the setup ("remove_old" in tools.json)
            if (item->tool.os.oldFolder.isNotEmpty()) {
                job->setProperty("old_folder", item->tool.os.oldFolder);
                juce::Array<juce::var> names;
                for (auto& f : item->tool.os.oldFiles)
                    names.add(f);
                job->setProperty("old_files", names);
            }
        }

        juce::Array<juce::var> args;
        for (auto& s : (item->uninstall ? juce::StringArray{ "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" }
                                        : setupArgs(*item)))
            args.add(s);
        job->setProperty("args", args);

        list.add(juce::var(job));
    }

    // the old Roomservice files (Program Files: needs rights as well)
    if (!plan.removeFiles.isEmpty()) {
        auto* job = new juce::DynamicObject();
        job->setProperty("id", "roomservice");

        juce::Array<juce::var> files;
        for (auto& f : plan.removeFiles)
            files.add(f.getFullPathName());
        job->setProperty("remove", files);

        list.add(juce::var(job));
    }

    // ---- the elevated copy of Collector: one UAC prompt for all of them ----

    bool refused = false;

    if (!list.isEmpty()) {
        auto* root = new juce::DynamicObject();
        root->setProperty("status", status.getFullPathName());
        root->setProperty("jobs", list);
        jobs.replaceWithText(juce::JSON::toString(juce::var(root)));

        const juce::String self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        const juce::String params = "--q-jobs \"" + jobs.getFullPathName() + "\"";

        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"runas"; // "run as administrator"
        sei.lpFile = self.toWideCharPointer();
        sei.lpParameters = params.toWideCharPointer();
        sei.nShow = SW_HIDE;

        if (ShellExecuteExW(&sei) && sei.hProcess != nullptr) {
            // follow the status file until the copy has finished
            while (WaitForSingleObject(sei.hProcess, 150) == WAIT_TIMEOUT)
                readStatusFile(status, items);
            CloseHandle(sei.hProcess);
        } else {
            refused = GetLastError() == ERROR_CANCELLED; // "No" in the UAC prompt
        }

        readStatusFile(status, items);
    }

    // ---- the tools without administrator rights (OLAAF): Collector runs them itself ----

    for (auto* item : mine) {
        if (stopRequested.load()) {
            set(item->tool.id, ItemStatus::cancelled);
            continue;
        }

        set(item->tool.id, ItemStatus::installing, 1.0);

        int rc;
        if (item->uninstall) {
            const juce::String u = uninstaller(item->tool);
            rc = u.isEmpty() ? -1 : runAndWait(u, { "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" });
        } else {
            rc = runAndWait(dir.getChildFile(item->tool.id + ".exe").getFullPathName(), setupArgs(*item));
        }

        logLine(item->tool.id + ": setup ended with " + juce::String(rc));
        set(item->tool.id, rc == 0 ? ItemStatus::done : ItemStatus::failed, 1.0,
            rc == 0 ? juce::String() : "The setup stopped with an error (" + juce::String(rc) + ")");
    }

    // ---- whatever didn't finish: cancelled (UAC prompt declined) or failed ----

    for (auto& [id, s] : this->status())
        if (id != "manuals" && (s.phase == ItemStatus::waiting || s.phase == ItemStatus::installing))
            set(id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0,
                refused ? "Cancelled" : "The setup didn't finish (see the log)");

    return !refused;
}

// The elevated copy of Collector (started with "--q-jobs <file>", see Main.cpp): runs the jobs and quits.
// It only does what Collector itself could have put there: setups and the status file in the job file's own folder,
// the tools' own uninstallers, and the removal of old Roomservice files.
int Runner::runElevatedJobs(const juce::File& jobFile) {
    const juce::var root = juce::JSON::parse(jobFile.loadFileAsString());
    const juce::File status(root["status"].toString());
    const juce::File folder = jobFile.getParentDirectory();

    if (status.getParentDirectory() != folder)
        return 2;

    // one line in the status file (the normal copy of Collector reads it)
    const auto step = [&status](const juce::String& s) {
        status.appendText(s + "\n");
    };

    if (auto* jobs = root["jobs"].getArray())
        for (auto& job : *jobs) {
            const juce::String id = job["id"].toString();
            if (!plainId(id))
                continue;

            step("start " + id);

            // setup arguments only ("/VERYSILENT", "/COMPONENTS=..."), nothing else
            juce::StringArray args;
            if (auto* a = job["args"].getArray())
                for (auto& x : *a)
                    if (x.toString().startsWith("/"))
                        args.add(x.toString());

            int rc = 0;

            if (job.hasProperty("exe")) {
                // a setup Collector downloaded
                const juce::File exe(job["exe"].toString());
                if (exe.getParentDirectory() != folder || !exe.hasFileExtension("exe")) {
                    step("fail " + id + " missing");
                    continue;
                }
                rc = runAndWait(exe.getFullPathName(), args);

                // after a good setup: the old files it no longer has, only those still there (the setup may have
                // removed them itself). Checked again here: only dmajorsound's folders, plain file names.
                // (2026-12-13, Bernd's decision for Alfred 0.55 - see OsDef in Catalog.h.)
                const juce::String oldFolder = job["old_folder"].toString();
                if (rc == 0 && oldFilesFolder(oldFolder))
                    if (auto* names = job["old_files"].getArray())
                        for (auto& n : *names) {
                            const juce::String name = n.toString();
                            if (!plain(name, 80, "._-"))
                                continue;
                            const juce::File f = expandPath(oldFolder).getChildFile(name);
                            if (f.existsAsFile())
                                logLine(id + ": old file " + name +
                                        (f.deleteFile() ? " removed" : " can't be removed"));
                            else
                                logLine(id + ": old file " + name + " already gone");
                        }
            } else if (job.hasProperty("uninstall")) {
                // a tool's own uninstaller (Inno Setup names it "unins000.exe")
                const juce::File u(job["uninstall"].toString());
                if (!u.hasFileExtension("exe") || !u.getFileName().startsWithIgnoreCase("unins")) {
                    step("fail " + id + " missing");
                    continue;
                }
                rc = runAndWait(u.getFullPathName(), args);
            } else if (auto* rm = job["remove"].getArray()) {
                // old Roomservice files - nothing with another name
                for (auto& x : *rm) {
                    const juce::File f(x.toString());
                    const juce::String name = f.getFileNameWithoutExtension();
                    if (name == "Roomservice" || name == "RoomservicePro")
                        f.deleteRecursively();
                }
            }

            step((rc == 0 ? "ok " : "fail ") + id + (rc == 0 ? juce::String() : " installer"));
        }

    return 0;
}

#else

// ---------------------------------------------------------------------------------------------------------------------
//  Linux: not shipped. Pretends to install, so the window can be tried out.
// ---------------------------------------------------------------------------------------------------------------------

bool Runner::installAll(const std::vector<PlanItem*>& items, const juce::File&) {
    for (auto* item : items) {
        set(item->tool.id, ItemStatus::installing, 1.0);
        juce::Thread::sleep(400);
        set(item->tool.id, ItemStatus::done, 1.0);
    }

    if (!plan.removeFiles.isEmpty())
        set("roomservice", ItemStatus::done, 1.0);

    return true;
}

#endif

#if !JUCE_WINDOWS
// (only Windows has an elevated copy)
int Runner::runElevatedJobs(const juce::File&) {
    return 2;
}
#endif

// ---------------------------------------------------------------------------------------------------------------------
//  The manual links: a folder "dmajorsound Manuals" on the Desktop with one web link per tool
//
//  (2026-11-29, Q 1.0 concept: one of the extras.) It stays ticked by default: asked on 2026-12-14 (Collector 1.7,
//  "nothing ticked at start"), Bernd left it that way. It only acts when something is installed.
// ---------------------------------------------------------------------------------------------------------------------

void Runner::writeManualLinks() {
    set("manuals", ItemStatus::installing, 1.0);

    const juce::File folder =
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("dmajorsound Manuals");
    bool ok = folder.createDirectory();

    for (auto& [name, url] : plan.manualLinks) {
        if (!trustedUrl(url))
            continue;

        const juce::String base = juce::File::createLegalFileName(name + " manual");

#if JUCE_WINDOWS
        // Windows: an .url file
        ok = folder.getChildFile(base + ".url").replaceWithText("[InternetShortcut]\r\nURL=" + url + "\r\n") && ok;
#else
        // macOS: a .webloc file (a small plist)
        ok = folder.getChildFile(base + ".webloc")
                 .replaceWithText("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                  "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                                  "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                                  "<plist version=\"1.0\"><dict><key>URL</key><string>" +
                                      url + "</string></dict></plist>\n",
                                  false, false, "\n") &&
             ok;
#endif
    }

    set("manuals", ok ? ItemStatus::done : ItemStatus::failed, 1.0,
        ok ? juce::String() : "The Desktop folder can't be written");
}

} // namespace q
