// Collector - the start of the app: one window with MainComponent in it.
// Windows: started as "Collector.exe --q-jobs <file>" (by Collector itself, with administrator rights) it runs the setups listed in
// that file and quits, without a window - see Runner::runElevatedJobs.
#include "MainComponent.h"
#include "Look.h"

namespace q {

class MainWindow final : public juce::DocumentWindow {
public:
    // the title bar: "Collector - Dedicated to sound."
    MainWindow() : juce::DocumentWindow("Collector - Dedicated to sound.", Look::get().pal().bg, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton) {
        setUsingNativeTitleBar(true);
        auto* mc = new MainComponent();
        mc->onQuitForUpdate = [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); };
        setContentOwned(mc, true);
        setResizable(false, false);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class QApp final : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Collector"; }
    const juce::String getApplicationVersion() override { return Q_VERSION_FULL; }
    bool moreThanOneInstanceAllowed() override { return true; }   // (the elevated helper is a second instance)

    void initialise(const juce::String& args) override {
        const auto a = juce::StringArray::fromTokens(args, true);
        if (a.size() >= 2 && a[0] == "--q-jobs") {
            exitCode = Runner::runElevatedJobs(juce::File(a[1].unquoted()));
            quit();
            return;
        }
        window = std::make_unique<MainWindow>();
    }

    void shutdown() override { window.reset(); setApplicationReturnValue(exitCode); }

    void systemRequestedQuit() override {
        // while installing, the window asks first: quitting stops the downloads (a running installer finishes its tool)
        if (window != nullptr)
            if (auto* mc = dynamic_cast<MainComponent*>(window->getContentComponent()); mc != nullptr && mc->isBusy()) {
                juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                    .withIconType(juce::MessageBoxIconType::WarningIcon)
                    .withTitle("Collector is still installing")
                    .withMessage("Quit anyway? The downloads stop. A tool that is being installed right now is finished first.")
                    .withButton("Quit", 1).withButton("Keep going", 0).withAssociatedComponent(mc),
                    [this](int b) { if (b == 1) { if (window) if (auto* m = dynamic_cast<MainComponent*>(window->getContentComponent())) m->cancelRun(); quit(); } });
                return;
            }
        quit();
    }

private:
    std::unique_ptr<MainWindow> window;
    int exitCode = 0;
};

} // namespace q

START_JUCE_APPLICATION(q::QApp)
