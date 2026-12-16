// =====================================================================================================================
//  ErrorLog.cpp - Collector's problem log (see ErrorLog.h)
//
//  Files, all in Collector's log folder (macOS: ~/Library/Logs/dmajorsound, Windows: %APPDATA%\dmajorsound\Collector):
//    Collector.log            what the installers said (written by the Runner)
//    Collector problems.txt   this list: one problem per line, "time <tab> ! or . <tab> text"
//    Collector crash.txt      written by the crash handler, read and removed at the next start
// =====================================================================================================================

#include "ErrorLog.h"
#include "Util.h"

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Files
// ---------------------------------------------------------------------------------------------------------------------

// Collector's log folder.
static juce::File logFolder() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Logs/dmajorsound");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("dmajorsound/Collector");
#endif
}

juce::File ErrorLog::installerLogFile() {
    return logFolder().getChildFile("Collector.log");
}

static juce::File problemsFile() {
    return logFolder().getChildFile("Collector problems.txt");
}

static juce::File crashFile() {
    return logFolder().getChildFile("Collector crash.txt");
}

// How many problems the list keeps (the oldest go first).
static constexpr int MAX_ENTRIES = 100;

// ---------------------------------------------------------------------------------------------------------------------
//  The crash handler
//
//  Called by the operating system when Collector crashes. It writes the time and the backtrace (which functions were
//  running) into the crash file; the next start puts that into the list. It must be short: the app is already broken
//  at this point, so it only does the one write. The path is worked out before, at the start.
// ---------------------------------------------------------------------------------------------------------------------

static juce::File* crashPath = nullptr;

static void onCrash(void*) {
    if (crashPath == nullptr)
        return;

    crashPath->replaceWithText(juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S") + "\n" +
                               juce::SystemStats::getStackBacktrace());
}

// ---------------------------------------------------------------------------------------------------------------------
//  Setup
// ---------------------------------------------------------------------------------------------------------------------

ErrorLog& ErrorLog::get() {
    static ErrorLog log;
    return log;
}

ErrorLog::ErrorLog() {
    load();
}

// Reads the list file and the dot from Collector's settings.
void ErrorLog::load() {
    list.clear();

    juce::StringArray lines;
    problemsFile().readLines(lines);

    for (auto& line : lines) {
        const auto parts = juce::StringArray::fromTokens(line, "\t", "");
        if (parts.size() < 3)
            continue;

        Entry e;
        e.time = juce::Time::fromISO8601(parts[0]);
        e.level = parts[1] == "!" ? serious : note;
        // (line breaks inside a problem are kept as "\n" in the file)
        e.text = parts[2].replace("\\n", "\n");
        list.push_back(e);
    }

    unseen = settings().getBoolValue("log.unseen", false);
    unseenTime = juce::Time(settings().getValue("log.unseenTime", "0").getLargeIntValue());
}

// Writes the list file (the newest MAX_ENTRIES) and the dot.
void ErrorLog::save() const {
    if (testOnly)
        return;

    juce::String out;
    for (auto& e : list)
        out << e.time.toISO8601(true) << "\t" << (e.level == serious ? "!" : ".") << "\t"
            << e.text.replace("\t", " ").replace("\r", "").replace("\n", "\\n") << "\n";

    logFolder().createDirectory();
    problemsFile().replaceWithText(out, false, false, "\n");

    settings().setValue("log.unseen", unseen);
    settings().setValue("log.unseenTime", juce::String(unseenTime.toMilliseconds()));
    settings().saveIfNeeded();
}

void ErrorLog::changed() {
    save();
    if (onChange)
        onChange();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Writing
// ---------------------------------------------------------------------------------------------------------------------

void ErrorLog::add(Level level, const juce::String& text) {
    const auto t = text.trim();
    if (t.isEmpty())
        return;

    // the same note again: once is enough
    if (level == note && !list.empty() && list.back().level == note && list.back().text == t)
        return;

    list.push_back({ juce::Time::getCurrentTime(), level, t });
    while ((int)list.size() > MAX_ENTRIES)
        list.erase(list.begin());

    // a serious problem lights the dot (and starts the short blinking again)
    if (level == serious) {
        unseen = true;
        unseenTime = juce::Time::getCurrentTime();
    }

    changed();
}

void ErrorLog::clear() {
    list.clear();
    unseen = false;
    changed();
}

void ErrorLog::markSeen() {
    if (!unseen)
        return;
    unseen = false;
    changed();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Exporting
// ---------------------------------------------------------------------------------------------------------------------

// Takes the user's home folder and login name out of a text: "/Users/bernd/Desktop" -> "~/Desktop".
// (2026-12-14, approved with the 1.6 plan: the login name in paths is replaced, nothing else personal is in the log.)
static juce::String anonymous(juce::String s) {
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName();
    if (home.length() > 3)
        s = s.replace(home, "~");

    const auto user = juce::SystemStats::getLogonName();
    if (user.length() >= 3)
        s = s.replace(user, "<user>");
    return s;
}

// One problem as a line in the report: "2026-12-14 08:31  !  Ahh! 1.5.5: download failed: no connection".
static juce::String entryText(const ErrorLog::Entry& e) {
    const juce::String mark = e.level == ErrorLog::serious ? "!" : " ";
    // (further lines of a problem are indented under its text)
    return e.time.formatted("%Y-%m-%d %H:%M") + "  " + mark + "  " + e.text.replace("\n", "\n                     ");
}

juce::String ErrorLog::report() const {
    juce::String r;

    r << "Collector " << Q_VERSION_FULL << " log\n";
    r << "System:  " << juce::SystemStats::getOperatingSystemName()
      << (juce::SystemStats::isOperatingSystem64Bit() ? ", 64-bit" : ", 32-bit") << "\n";
    r << "Saved:   " << juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M") << "\n\n";

    // ---- the problems, newest last ----
    r << "Problems  (! = serious)\n";
    if (list.empty())
        r << "  none\n";
    for (auto& e : list)
        r << entryText(e) << "\n";

    // ---- the end of what the installers said ----
    juce::StringArray lines;
    installerLogFile().readLines(lines);
    if (!lines.isEmpty()) {
        const int from = juce::jmax(0, lines.size() - 150);
        r << "\nInstaller log (last " << (lines.size() - from) << " lines)\n";
        for (int i = from; i < lines.size(); i++)
            r << lines[i] << "\n";
    }

    return anonymous(r);
}

juce::String ErrorLog::shortReport(int maxChars) const {
    juce::String r;
    r << "Collector " << Q_VERSION_FULL << ", " << juce::SystemStats::getOperatingSystemName() << "\n\n";

    // the newest problems first, as many as fit
    juce::StringArray shown;
    int used = r.length();
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const auto line = entryText(*it).upToFirstOccurrenceOf("\n", false, false);
        if (used + line.length() + 1 > maxChars)
            break;
        shown.insert(0, line);
        used += line.length() + 1;
    }

    r << (shown.isEmpty() ? juce::String("No problems in the list.") : shown.joinIntoString("\n"));
    return anonymous(r);
}

juce::String ErrorLog::exportFileName() {
    return "Collector log " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M") + ".txt";
}

// ---------------------------------------------------------------------------------------------------------------------
//  The app's start and end
// ---------------------------------------------------------------------------------------------------------------------

// Held while Collector runs, so a second open Collector knows it isn't the only one (and leaves the mark alone).
static juce::InterProcessLock runningLock("dmajorsound-Collector-running");

void ErrorLog::appStarted() {
    // the crash handler, with its file worked out now
    static juce::File path = crashFile();
    crashPath = &path;
    logFolder().createDirectory();
    juce::SystemStats::setApplicationCrashHandler(onCrash);

    // another Collector is open: it looks after the mark
    if (!runningLock.enter(0))
        return;
    ownsRunningMark = true;

    // ---- did the last run end badly? ----
    // (2026-12-14, proposed to Bernd and approved for 1.6: Collector notes "I am running" at start; if the mark is
    // still there at the next start, it wasn't quit normally - it crashed or was forced to quit.)
    const bool crashed = crashFile().existsAsFile();
    const bool markLeft = settings().getBoolValue("running", false);

    if (crashed) {
        const auto txt = crashFile().loadFileAsString().trim();
        add(serious, "Collector crashed last time (" + txt.upToFirstOccurrenceOf("\n", false, false) + ").\n" +
                         txt.fromFirstOccurrenceOf("\n", false, false));
        crashFile().deleteFile();
    } else if (markLeft) {
        add(serious, "Collector closed unexpectedly last time (it crashed or was forced to quit).");
    }

    // ---- this run: the mark is set until a normal quit ----
    settings().setValue("running", true);
    settings().saveIfNeeded();
}

void ErrorLog::appEnded() {
    if (!ownsRunningMark)
        return;

    settings().setValue("running", false);
    settings().saveIfNeeded();
    runningLock.exit();
}

// ---------------------------------------------------------------------------------------------------------------------
//  The snapshot test
// ---------------------------------------------------------------------------------------------------------------------

void ErrorLog::setTestEntries(const std::vector<Entry>& e, bool unseenDot) {
    testOnly = true;
    list = e;
    unseen = unseenDot;
    unseenTime = juce::Time::getCurrentTime();
    if (onChange)
        onChange();
}

} // namespace q
