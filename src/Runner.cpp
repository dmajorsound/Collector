// See Runner.h.
#include "Runner.h"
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

juce::File workFolder() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Caches/com.dmajorsound.Collector");
#else
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dmajorsound-Q");
#endif
}

static juce::File logFile() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Logs/dmajorsound/Collector.log");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("dmajorsound/Collector/Collector.log");
#endif
}

static void logLine(const juce::String& s) {
    const juce::File f = logFile();
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 2000000) f.deleteFile();   // keeps the log small
    f.appendText(juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S  ") + s + "\n");
}

Runner::Runner() : juce::Thread("Collector runner") {}
Runner::~Runner() { stopRequested = true; cancelPendingUpdate(); stopThread(60000); }

void Runner::start(const Plan& p) {
    if (running.load()) return;
    stopThread(1000);
    plan = p;
    {
        std::lock_guard<std::mutex> l(mu);
        st.clear();
        for (auto& it : plan.items) st[it.tool.id] = {};
        if (!plan.removeFiles.isEmpty()) st["roomservice"] = {};
        if (!plan.manualLinks.empty()) st["manuals"] = {};
        cur.clear();
    }
    stopRequested = false;
    running = true;
    startThread(juce::Thread::Priority::normal);
}

void Runner::cancel() { stopRequested = true; }

std::map<juce::String, ItemStatus> Runner::status() const { std::lock_guard<std::mutex> l(mu); return st; }
juce::String Runner::current() const { std::lock_guard<std::mutex> l(mu); return cur; }

void Runner::set(const juce::String& id, ItemStatus::Phase ph, double prog, const juce::String& note) {
    { std::lock_guard<std::mutex> l(mu); auto& s = st[id]; s.phase = ph; s.progress = prog; s.note = note; }
    triggerAsyncUpdate();
}

void Runner::handleAsyncUpdate() {
    if (onChange) onChange();
    if (!running.load() && onFinished) onFinished();
}

// ---- the run --------------------------------------------------------------------------------------------------------

void Runner::run() {
    const juce::File dir = workFolder().getChildFile("run");
    dir.deleteRecursively();
    dir.createDirectory();
    logLine("---- run with " + juce::String((int)plan.items.size()) + " tool(s)");

    // 1. downloads, one after the other (their progress shows in the rows)
    std::vector<PlanItem*> ready;
    const int n = (int)plan.items.size();
    for (int i = 0; i < n; i++) {
        auto& it = plan.items[(size_t)i];
        if (stopRequested.load()) { set(it.tool.id, ItemStatus::cancelled); continue; }
#if JUCE_WINDOWS
        if (it.uninstall) { ready.push_back(&it); continue; }   // (Windows uninstalls with the tool's own uninstaller: no download)
#endif
        { std::lock_guard<std::mutex> l(mu); cur = juce::String(i + 1) + " of " + juce::String(n) + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + it.tool.name + " " + shownVersion(it.release.tag); }
        const juce::String ext = it.release.asset.fromLastOccurrenceOf(".", true, false).toLowerCase();
        const juce::File target = dir.getChildFile(it.tool.id + ext);     // (a name Collector chose: nothing from the network)
        set(it.tool.id, ItemStatus::downloading, 0.0);
        juce::String err;
        const bool ok = download(it.release.asset, target,
                                 [this, &it](double p) { std::lock_guard<std::mutex> l(mu); st[it.tool.id].progress = p; triggerAsyncUpdate(); },
                                 [this] { return stopRequested.load() || threadShouldExit(); }, err);
        if (!ok) {
            logLine(it.tool.id + ": download failed: " + err);
            set(it.tool.id, stopRequested.load() ? ItemStatus::cancelled : ItemStatus::failed, 0.0, "Download failed: " + err);
            continue;
        }
        set(it.tool.id, ItemStatus::waiting, 1.0, "Downloaded");
        ready.push_back(&it);
    }

    // 2. the installers (and the removal of the old Roomservice), with administrator rights asked for once
    if (!stopRequested.load() && (!ready.empty() || !plan.removeFiles.isEmpty())) {
        { std::lock_guard<std::mutex> l(mu); cur = juce::String(juce::CharPointer_UTF8("Installing \xe2\x80\xa6")); }
        triggerAsyncUpdate();
        installAll(ready, dir);
    } else if (!plan.removeFiles.isEmpty()) set("roomservice", ItemStatus::cancelled);

    // 3. the manual links (the user's own Desktop: no rights needed)
    if (!plan.manualLinks.empty()) {
        if (stopRequested.load()) set("manuals", ItemStatus::cancelled);
        else writeManualLinks();
    }

    dir.deleteRecursively();
    { std::lock_guard<std::mutex> l(mu); cur.clear(); }
    running = false;
    triggerAsyncUpdate();
}

// The status file the installer script (macOS) or the elevated copy of Collector (Windows) writes, one line per step:
//   start <id> | ok <id> | fail <id> <reason>
void Runner::readStatusFile(const juce::File& f, const std::vector<PlanItem*>& items) {
    for (auto& line : juce::StringArray::fromLines(f.loadFileAsString())) {
        const juce::String word = line.upToFirstOccurrenceOf(" ", false, false);
        const juce::String rest = line.fromFirstOccurrenceOf(" ", false, false);
        const juce::String id = rest.upToFirstOccurrenceOf(" ", false, false);
        if (!plainId(id)) continue;
        bool known = id == "roomservice";
        for (auto* it : items) known = known || it->tool.id == id;
        if (!known) continue;
        ItemStatus now;
        { std::lock_guard<std::mutex> l(mu); now = st[id]; }
        if (word == "start" && now.phase == ItemStatus::waiting) {
            set(id, ItemStatus::installing, 1.0);
            for (auto* it : items)
                if (it->tool.id == id) { std::lock_guard<std::mutex> l(mu); cur = (it->uninstall ? "Removing " : "Installing ") + it->tool.name; }
        }
        else if (word == "ok" && now.phase != ItemStatus::done) set(id, ItemStatus::done, 1.0);
        else if (word == "fail" && now.phase != ItemStatus::failed) {
            const juce::String why = rest.fromFirstOccurrenceOf(" ", false, false);
            set(id, ItemStatus::failed, 0.0, why == "mount" ? "The download couldn't be opened"
                                           : why == "missing" ? "The installer isn't in the download"
                                           : "The installer stopped with an error (see the log)");
        }
    }
}

// ---- macOS: the install script (built on every system, so the Linux test can check it) ------------------------
// The choices file for `installer -applyChoiceChangesXML`: every choice the tool's installer has, on or off.
static bool writeChoices(const PlanItem& it, const juce::File& f) {
    juce::String x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                     "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                     "<plist version=\"1.0\"><array>\n";
    for (auto& c : it.known)
        x << "<dict><key>attributeSetting</key><integer>" << (it.on.contains(c) ? 1 : 0) << "</integer>"
          << "<key>choiceAttribute</key><string>selected</string>"
          << "<key>choiceIdentifier</key><string>" << c << "</string></dict>\n";   // (ids: a-z, 0-9, dash only)
    x << "</array></plist>\n";
    return f.replaceWithText(x, false, false, "\n");   // (JUCE writes \r\n by default)
}

juce::String macInstallScript(const std::vector<PlanItem*>& items, const juce::Array<juce::File>& removeFiles,
                              const juce::File& dir, const juce::File& status, const juce::File& log) {
    // The script is written out step by step, one block per tool: mount its disk image, run the package, unmount,
    // and write one line to the status file Collector reads.
    juce::String sh;
    sh << "#!/bin/sh\n"
       << "# Written by Collector (dmajorsound): installs the tools you picked, one after the other.\n"
       << "# Runs once, with administrator rights, then this folder is deleted.\n"
       << "S=" << shellQuote(status.getFullPathName()) << "\n"
       << "L=" << shellQuote(log.getFullPathName()) << "\n";
    for (auto* it : items) {
        const juce::String id = it->tool.id;   // (a-z, 0-9, dash: safe inside the echo lines below)
        const juce::File dmg = dir.getChildFile(id + ".dmg");
        const juce::String pkg = shellQuote(it->uninstall ? it->tool.os.uninstall : it->tool.os.pkg);
        juce::String choices;
        if (!it->uninstall && !it->known.isEmpty()) {
            const juce::File cf = dir.getChildFile(id + "-choices.plist");
            if (writeChoices(*it, cf)) choices = " -applyChoiceChangesXML " + shellQuote(cf.getFullPathName());
        }
        sh << "\n# ---- " << id << "\n"
           << "echo \"start " << id << "\" >> \"$S\"\n"
           << "M=$(/usr/bin/mktemp -d /tmp/q-mount.XXXXXX)\n"
           << "if [ -z \"$M\" ]; then\n"
           << "  echo \"fail " << id << " mount\" >> \"$S\"\n"
           << "elif /usr/bin/hdiutil attach -nobrowse -noautoopen -noverify -quiet -mountpoint \"$M\" " << shellQuote(dmg.getFullPathName()) << " >> \"$L\" 2>&1; then\n"
           << "  if [ ! -e \"$M\"/" << pkg << " ]; then\n"
           << "    echo \"fail " << id << " missing\" >> \"$S\"\n"
           << "  elif /usr/sbin/installer -pkg \"$M\"/" << pkg << " -target /" << choices << " >> \"$L\" 2>&1; then\n"
           << "    echo \"ok " << id << "\" >> \"$S\"\n"
           << "  else\n"
           << "    echo \"fail " << id << " installer\" >> \"$S\"\n"
           << "  fi\n"
           << "  /usr/bin/hdiutil detach -quiet \"$M\" >/dev/null 2>&1 || /usr/bin/hdiutil detach -force -quiet \"$M\" >/dev/null 2>&1\n"
           << "  rmdir \"$M\" 2>/dev/null\n"
           << "else\n"
           << "  rmdir \"$M\" 2>/dev/null\n"
           << "  echo \"fail " << id << " mount\" >> \"$S\"\n"
           << "fi\n";
    }
    if (!removeFiles.isEmpty()) {
        sh << "\n# ---- the old Roomservice\n"
           << "echo \"start roomservice\" >> \"$S\"\n";
        for (auto& f : removeFiles) sh << "/bin/rm -rf " << shellQuote(f.getFullPathName()) << "\n";
        sh << "/usr/bin/killall -9 AudioComponentRegistrar >/dev/null 2>&1\n"   // hosts read the Audio Unit list again
           << "echo \"ok roomservice\" >> \"$S\"\n";
    }
    sh << "\necho \"end\" >> \"$S\"\nexit 0\n";
    return sh;
}

#if JUCE_MAC
// ---- macOS: one script, one password ---------------------------------------------------------------------------
bool Runner::installAll(const std::vector<PlanItem*>& items, const juce::File& dir) {
    const juce::File status = dir.getChildFile("status.txt"), script = dir.getChildFile("install.sh");
    status.replaceWithText({});
    const juce::File log = logFile();
    log.getParentDirectory().createDirectory();

    // Everything in the script that isn't Collector's own text is quoted (shellQuote) and was checked before:
    // ids (a-z, 0-9, dash), package names (letters, digits, space, . _ - !), Collector's own file paths.
    const juce::String sh = macInstallScript(items, plan.removeFiles, dir, status, log);

    // Unix line endings: JUCE writes \r\n by default, and /bin/sh can't read that ("syntax error near unexpected token {")
    if (!script.replaceWithText(sh, false, false, "\n")) { for (auto* it : items) set(it->tool.id, ItemStatus::failed, 0, "Collector can't write to its cache folder"); return false; }
    logLine("install script: " + script.getFullPathName());

    // the password dialog: AppleScript's "do shell script ... with administrator privileges"
    const juce::String path = script.getFullPathName().replace("\\", "\\\\").replace("\"", "\\\"");
    const juce::String as = "do shell script \"/bin/sh \" & quoted form of \"" + path + "\" with administrator privileges "
                            "with prompt \"Collector wants to install the tools you picked. Quit your DAW first.\"";
    juce::ChildProcess p;
    if (!p.start(juce::StringArray { "/usr/bin/osascript", "-e", as }, juce::ChildProcess::wantStdErr | juce::ChildProcess::wantStdOut)) {
        for (auto* it : items) set(it->tool.id, ItemStatus::failed, 0, "The installer couldn't be started");
        return false;
    }
    juce::MemoryOutputStream out;
    while (p.isRunning()) {
        char buf[512];
        const int got = p.readProcessOutput(buf, (int)sizeof(buf));
        if (got > 0) out.write(buf, (size_t)got);
        readStatusFile(status, items);
        juce::Thread::sleep(150);
    }
    for (;;) { char buf[512]; const int got = p.readProcessOutput(buf, (int)sizeof(buf)); if (got <= 0) break; out.write(buf, (size_t)got); }
    readStatusFile(status, items);
    const juce::String said = out.toString();
    const bool refused = said.contains("-128") || said.containsIgnoreCase("User canceled");
    if (said.isNotEmpty()) logLine("osascript: " + said.trim());
    // whatever didn't finish: cancelled (password dialog closed) or failed
    for (auto& [id, s] : this->status())
        if (id != "manuals" && s.phase != ItemStatus::done && s.phase != ItemStatus::failed && s.phase != ItemStatus::cancelled)
            set(id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0, refused ? "Cancelled" : "The installer didn't finish (see the log)");
    return !refused;
}

#elif JUCE_WINDOWS
// ---- Windows: the setups; those that need administrator rights through one elevated copy of Collector -------------------
static juce::StringArray setupArgs(const PlanItem& it) {
    juce::StringArray a;
    if (!it.visible) a.addArray({ "/VERYSILENT", "/SUPPRESSMSGBOXES" });
    a.addArray({ "/NORESTART", "/SP-" });
    if (!it.on.isEmpty()) a.add("/COMPONENTS=" + it.on.joinIntoString(","));
    return a;
}

// "C:\...\unins000.exe" from the tool's uninstall entry
static juce::String uninstaller(const ToolDef& t) {
    const juce::String key = "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + t.os.appid + "_is1\\UninstallString";
    juce::String s = juce::WindowsRegistry::getValue((t.os.admin ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER") + key, {}, juce::WindowsRegistry::WoW64_64bit);
    s = s.trim().unquoted();
    return s.endsWithIgnoreCase(".exe") && juce::File::isAbsolutePath(s) ? s : juce::String();
}

// runs one program and waits for it (setups: up to 20 minutes); returns its exit code, -1 when it couldn't start
static int runAndWait(const juce::String& exe, const juce::StringArray& args) {
    juce::StringArray cmd; cmd.add(exe); cmd.addArray(args);
    juce::ChildProcess p;
    if (!p.start(cmd, 0)) return -1;
    if (!p.waitForProcessToFinish(20 * 60 * 1000)) { p.kill(); return -2; }
    return (int)p.getExitCode();
}

bool Runner::installAll(const std::vector<PlanItem*>& items, const juce::File& dir) {
    const juce::File status = dir.getChildFile("status.txt"), jobs = dir.getChildFile("jobs.json");
    status.replaceWithText({});
    // the jobs for the elevated copy of Collector, and the ones Collector runs itself
    juce::Array<juce::var> list;
    std::vector<PlanItem*> mine;
    for (auto* it : items) {
        if (!it->tool.os.admin) { mine.push_back(it); continue; }
        auto* o = new juce::DynamicObject();
        o->setProperty("id", it->tool.id);
        if (it->uninstall) {
            const juce::String u = uninstaller(it->tool);
            if (u.isEmpty()) { set(it->tool.id, ItemStatus::failed, 0, "No uninstaller found"); delete o; continue; }
            o->setProperty("uninstall", u);
        } else o->setProperty("exe", dir.getChildFile(it->tool.id + ".exe").getFullPathName());
        juce::Array<juce::var> a;
        for (auto& s : (it->uninstall ? juce::StringArray { "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" } : setupArgs(*it))) a.add(s);
        o->setProperty("args", a);
        list.add(juce::var(o));
    }
    if (!plan.removeFiles.isEmpty()) {
        auto* o = new juce::DynamicObject();
        o->setProperty("id", "roomservice");
        juce::Array<juce::var> a;
        for (auto& f : plan.removeFiles) a.add(f.getFullPathName());
        o->setProperty("remove", a);
        list.add(juce::var(o));
    }

    bool refused = false;
    if (!list.isEmpty()) {
        auto* root = new juce::DynamicObject();
        root->setProperty("status", status.getFullPathName());
        root->setProperty("jobs", list);
        jobs.replaceWithText(juce::JSON::toString(juce::var(root)));
        // a second copy of Collector, with administrator rights: one UAC prompt for all of them
        const juce::String self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        const juce::String params = "--q-jobs \"" + jobs.getFullPathName() + "\"";
        SHELLEXECUTEINFOW sei {};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"runas";
        sei.lpFile = self.toWideCharPointer();
        sei.lpParameters = params.toWideCharPointer();
        sei.nShow = SW_HIDE;
        if (ShellExecuteExW(&sei) && sei.hProcess != nullptr) {
            while (WaitForSingleObject(sei.hProcess, 150) == WAIT_TIMEOUT) readStatusFile(status, items);
            CloseHandle(sei.hProcess);
        } else refused = GetLastError() == ERROR_CANCELLED;
        readStatusFile(status, items);
    }
    // the tools without administrator rights (OLAAF): Collector runs them itself
    for (auto* it : mine) {
        if (stopRequested.load()) { set(it->tool.id, ItemStatus::cancelled); continue; }
        set(it->tool.id, ItemStatus::installing, 1.0);
        int rc;
        if (it->uninstall) {
            const juce::String u = uninstaller(it->tool);
            rc = u.isEmpty() ? -1 : runAndWait(u, { "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" });
        } else rc = runAndWait(dir.getChildFile(it->tool.id + ".exe").getFullPathName(), setupArgs(*it));
        logLine(it->tool.id + ": setup ended with " + juce::String(rc));
        set(it->tool.id, rc == 0 ? ItemStatus::done : ItemStatus::failed, 1.0, rc == 0 ? juce::String() : "The setup stopped with an error (" + juce::String(rc) + ")");
    }
    for (auto& [id, s] : this->status())
        if (id != "manuals" && (s.phase == ItemStatus::waiting || s.phase == ItemStatus::installing))
            set(id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0, refused ? "Cancelled" : "The setup didn't finish (see the log)");
    return !refused;
}

int Runner::runElevatedJobs(const juce::File& jobFile) {
    const juce::var root = juce::JSON::parse(jobFile.loadFileAsString());
    const juce::File status(root["status"].toString());
    const juce::File folder = jobFile.getParentDirectory();
    // only what Collector itself put there: status file and setups in the job file's folder, removals of old Roomservice only
    if (status.getParentDirectory() != folder) return 2;
    const auto step = [&status](const juce::String& s) { status.appendText(s + "\n"); };
    if (auto* jobs = root["jobs"].getArray())
        for (auto& j : *jobs) {
            const juce::String id = j["id"].toString();
            if (!plainId(id)) continue;
            step("start " + id);
            juce::StringArray args;
            if (auto* a = j["args"].getArray()) for (auto& x : *a) if (x.toString().startsWith("/")) args.add(x.toString());
            int rc = 0;
            if (j.hasProperty("exe")) {
                const juce::File exe(j["exe"].toString());
                if (exe.getParentDirectory() != folder || !exe.hasFileExtension("exe")) { step("fail " + id + " missing"); continue; }
                rc = runAndWait(exe.getFullPathName(), args);
            } else if (j.hasProperty("uninstall")) {
                const juce::File u(j["uninstall"].toString());
                if (!u.hasFileExtension("exe") || !u.getFileName().startsWithIgnoreCase("unins")) { step("fail " + id + " missing"); continue; }
                rc = runAndWait(u.getFullPathName(), args);
            } else if (auto* rm = j["remove"].getArray()) {
                for (auto& x : *rm) {
                    const juce::File f(x.toString());
                    const juce::String n = f.getFileNameWithoutExtension();
                    if (n == "Roomservice" || n == "RoomservicePro") f.deleteRecursively();
                }
            }
            step((rc == 0 ? "ok " : "fail ") + id + (rc == 0 ? juce::String() : " installer"));
        }
    return 0;
}

#else
// ---- Linux: not shipped. Pretends to install, so the window can be tried out. ------------------------------------
bool Runner::installAll(const std::vector<PlanItem*>& items, const juce::File&) {
    for (auto* it : items) { set(it->tool.id, ItemStatus::installing, 1.0); juce::Thread::sleep(400); set(it->tool.id, ItemStatus::done, 1.0); }
    if (!plan.removeFiles.isEmpty()) set("roomservice", ItemStatus::done, 1.0);
    return true;
}
#endif

#if !JUCE_WINDOWS
int Runner::runElevatedJobs(const juce::File&) { return 2; }
#endif

// ---- manual links on the Desktop -------------------------------------------------------------------------------------
void Runner::writeManualLinks() {
    set("manuals", ItemStatus::installing, 1.0);
    const juce::File folder = juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("dmajorsound Manuals");
    bool ok = folder.createDirectory();
    for (auto& [name, url] : plan.manualLinks) {
        if (!trustedUrl(url)) continue;
        const juce::String base = juce::File::createLegalFileName(name + " manual");
#if JUCE_WINDOWS
        ok = folder.getChildFile(base + ".url").replaceWithText("[InternetShortcut]\r\nURL=" + url + "\r\n") && ok;
#else
        ok = folder.getChildFile(base + ".webloc").replaceWithText(
                 "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                 "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                 "<plist version=\"1.0\"><dict><key>URL</key><string>" + url + "</string></dict></plist>\n", false, false, "\n") && ok;
#endif
    }
    set("manuals", ok ? ItemStatus::done : ItemStatus::failed, 1.0, ok ? juce::String() : "The Desktop folder can't be written");
}

} // namespace q
