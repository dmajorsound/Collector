// =====================================================================================================================
//  Main.cpp - the start of the app: one window with MainComponent in it
//
//  Windows only: started as "Collector.exe --q-jobs <file>" (by Collector itself, with administrator rights), it runs
//  the setups listed in that file and quits, without a window - see Runner::runElevatedJobs.
// =====================================================================================================================

#include "MainComponent.h"
#include "Look.h"
#include "ErrorLog.h"

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  The window
// ---------------------------------------------------------------------------------------------------------------------

class MainWindow final : public juce::DocumentWindow {
public:
    // The title bar says "Collector - Dedicated to sound."; the window can't be resized (its height follows the
    // content).
    // (2026-11-30, commits 05cc7a1 and a55d566: "Dedicated to sound." moved from the footer to the title bar; the
    // old subtitle "Gadget Specialist" went with the name Q.)
    MainWindow()
        : juce::DocumentWindow("Collector - Dedicated to sound.", Look::get().pal().bg,
                               juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton) {
        setUsingNativeTitleBar(true);

        auto* mc = new MainComponent();

        // the self-update has started the new Collector: this one quits
        mc->onQuitForUpdate = [] {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        };

        setContentOwned(mc, true);
        setResizable(false, false);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

// ---------------------------------------------------------------------------------------------------------------------
//  The app
// ---------------------------------------------------------------------------------------------------------------------

class QApp final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Collector"; }

    const juce::String getApplicationVersion() override { return Q_VERSION_FULL; }

    // (the elevated helper on Windows is a second copy of Collector)
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& args) override {
        // the elevated helper: run the jobs, no window
        const auto a = juce::StringArray::fromTokens(args, true);
        if (a.size() >= 2 && a[0] == "--q-jobs") {
            exitCode = Runner::runElevatedJobs(juce::File(a[1].unquoted()));
            quit();
            return;
        }

        // the normal start: the problem log looks whether the last run ended badly (and catches crashes from now on)
        ErrorLog::get().appStarted();
        normalStart = true;
        window = std::make_unique<MainWindow>();
    }

    void shutdown() override {
        window.reset();

        // a normal quit: the next start doesn't report "closed unexpectedly"
        if (normalStart)
            ErrorLog::get().appEnded();
        setApplicationReturnValue(exitCode);
    }

    // While installing, the window asks first: quitting stops the downloads (a running installer finishes its tool).
    void systemRequestedQuit() override {
        if (window != nullptr)
            if (auto* mc = dynamic_cast<MainComponent*>(window->getContentComponent()); mc != nullptr && mc->isBusy()) {
                juce::AlertWindow::showAsync(
                    juce::MessageBoxOptions()
                        .withIconType(juce::MessageBoxIconType::WarningIcon)
                        .withTitle("Collector is still installing")
                        .withMessage("Quit anyway? The downloads stop. A tool that is being installed right now is "
                                     "finished first.")
                        .withButton("Quit", 1)
                        .withButton("Keep going", 0)
                        .withAssociatedComponent(mc),
                    [this](int b) {
                        if (b == 1) {
                            if (window)
                                if (auto* m = dynamic_cast<MainComponent*>(window->getContentComponent()))
                                    m->cancelRun();
                            quit();
                        }
                    });
                return;
            }

        quit();
    }

private:
    std::unique_ptr<MainWindow> window;
    int exitCode = 0;         // (the elevated helper's result)
    bool normalStart = false; // the app with its window (not the Windows helper)
};

} // namespace q

START_JUCE_APPLICATION(q::QApp)
