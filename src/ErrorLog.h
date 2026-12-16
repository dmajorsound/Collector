// =====================================================================================================================
//  ErrorLog.h - Collector's problem log
//
//  A short list of what went wrong, for the user and for dmajorsound support:
//    serious   an install or uninstall didn't work, Collector's own update failed, Collector crashed or closed
//              unexpectedly last time. These make the "Log" dot in the footer light up (it blinks for a few seconds,
//              then stays still, so it doesn't distract while working).
//    note      small things that fix themselves (no connection, GitHub's limit). Written down quietly, no dot.
//
//  The list is kept in a small file next to the installer log, so it survives a restart (and a crash). The log
//  window (LogView) shows it, saves it as a text file and opens an email to support@dmajorsound.com. Nothing is ever
//  sent by itself.
//
//  Privacy: the exported text replaces the user's home folder with "~" and the login name with "<user>".
//
//  Everything here runs on the message thread, except the crash handler (see ErrorLog.cpp).
//
//  Why (2026-12-14, Bernd's wish, Collector 1.6): "when there are app errors, crashes or bugs, a log should blink
//  bottom left and be exportable; send to support@dmajorsound.com". Agreed with him before building: blink only for
//  serious problems and only shortly, small things quietly; buttons Save Log... / Email Support / Clear.
// =====================================================================================================================

#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

namespace q {

class ErrorLog {
public:
    // There is one log for the whole app.
    static ErrorLog& get();

    enum Level {
        note,   // written down quietly
        serious // lights up the dot in the footer
    };

    struct Entry {
        juce::Time time;
        Level level = note;
        juce::String text; // may have more than one line (a crash's backtrace)
    };

    // ---- writing ----

    // One problem. The same note twice in a row is written once (GitHub's limit would fill the list otherwise).
    void add(Level level, const juce::String& text);

    // Empties the list (the "Clear" button). The installer log stays.
    void clear();

    // ---- reading ----

    const std::vector<Entry>& entries() const { return list; }

    // Is there a serious problem the user hasn't looked at yet (the red dot)? And since when (the blinking)?
    bool hasUnseen() const { return unseen; }
    juce::Time unseenSince() const { return unseenTime; }

    // The user opened the log window: the dot goes out.
    void markSeen();

    // ---- exporting ----

    // The whole text for support: Collector and system version, the problems, the end of the installer log.
    juce::String report() const;

    // A short version for the email's text: the problems only, at most maxChars (an email link can't be long).
    juce::String shortReport(int maxChars) const;

    // A file name for the export: "Collector log 2026-12-14 08-30.txt".
    static juce::String exportFileName();

    // ---- the app's start and end (Main.cpp) ----

    // At the start of the normal app (not the Windows helper): installs the crash handler and looks whether the last
    // run ended badly (a crash file, or the "running" mark still set).
    void appStarted();

    // At a normal quit: takes the "running" mark away again.
    void appEnded();

    // Where the installers' output is written (Runner) - the end of it goes into the report.
    static juce::File installerLogFile();

    // Called whenever the list or the dot changes (MainComponent repaints the footer).
    std::function<void()> onChange;

    // (the Linux snapshot test: a made-up list, nothing is read or written)
    void setTestEntries(const std::vector<Entry>& e, bool unseenDot);

private:
    ErrorLog();

    void load();       // reads the list file
    void save() const; // writes it
    void changed();    // save + onChange

    std::vector<Entry> list;
    bool unseen = false;
    juce::Time unseenTime;
    bool testOnly = false;
    bool ownsRunningMark = false; // this copy set the "running" mark (a second open Collector doesn't)
};

} // namespace q
