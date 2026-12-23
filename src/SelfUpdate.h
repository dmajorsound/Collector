#pragma once
// =====================================================================================================================
//  SelfUpdate.h - is there a newer Collector?
//
//  Collector asks once at start, in the background (the same check as the update notes in the tools). When a newer
//  release is out, the window shows a big friendly note. A click on it downloads the new Collector and puts it in place:
//
//    macOS:   the new Collector.app replaces this one (when its folder can be written; otherwise the disk image opens
//             and the user drags it over), then the new Collector starts
//    Windows: the new setup runs on its own and starts Collector again when it's done
//
//  The work happens on a background thread; the window hears about every change through onChange.
//
//  (2026-11-30, commit 1a97fd3: own update with a big message at start. Mac install and self-update confirmed working
//  by Bernd on 2026-12-10 with Collector 1.4.)
// =====================================================================================================================

#include <juce_gui_basics/juce_gui_basics.h>
#include <mutex>

namespace q {

class SelfUpdate : private juce::Thread, private juce::AsyncUpdater {
public:
    SelfUpdate(); // starts the check right away
    ~SelfUpdate() override;

    // Where the self-update stands.
    enum State {
        asking,      // the check is still running
        newerOut,    // a newer Collector is out (tag(), page())
        upToDate,    // this is the newest Collector - or GitHub couldn't be asked (then nothing is shown)
        downloading, // the new Collector is coming in (progress())
        installing,  // it is being put in place
        failed       // something went wrong (error())
    };

    State state() const { return st.load(); }

    // Can install() do something right now (a newer Collector is out, or a failed try can be repeated)?
    bool canInstall() const {
        const State now = state();
        return now == newerOut || now == failed;
    }

    // Is the new Collector coming in or being put in place?
    bool isWorking() const {
        const State now = state();
        return now == downloading || now == installing;
    }

    juce::String tag() const;   // the newer release, e.g. "v1.4"
    juce::String page() const;  // its release page on GitHub
    double progress() const;    // while downloading: 0..1
    juce::String error() const; // when failed: what went wrong, in plain words

    // The click on the note: download the new Collector and put it in place. (Without an installer for this system,
    // the release page opens in the browser instead.)
    void install();

    std::function<void()> onChange;        // something changed (called on the message thread)
    std::function<void()> onQuitForUpdate; // the new Collector is starting: this one should quit now

private:
    void run() override;               // the background thread: check() or apply()
    void handleAsyncUpdate() override; // passes changes on to the window

    void check();                         // is a newer Collector out?
    void apply();                         // download it and put it in place
    bool putInPlace(const juce::File& f); // step 2 of apply(), different on every system; false: failed (see error())
    void fail(const juce::String& why);   // state "failed" with this reason

    std::atomic<State> st{ asking };

    // shared between the background thread and the window - only touched under the lock
    mutable std::mutex mu;
    juce::String tg;          // the newer release's tag
    juce::String pg;          // its release page
    juce::String asset;       // its installer for this system (empty: none)
    juce::String err;         // what went wrong
    double prog = 0.0;        // download progress
    bool wantInstall = false; // the next run of the thread installs (instead of checking)
    bool quitNow = false;     // the new Collector has been started
};

} // namespace q
