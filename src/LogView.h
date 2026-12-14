// =====================================================================================================================
//  LogView.h - the log window
//
//  Opens with a click on "Log" in the footer. Shows the report (ErrorLog::report) and three buttons:
//    Clear           empties the problem list (the dot goes out)
//    Save Log...     saves the report as a text file, where the user picks
//    Email Support   saves the report on the Desktop, shows it in the Finder / Explorer and opens a new email to
//                    support@dmajorsound.com with the problems in its text. The user attaches the file and presses
//                    Send - Collector never sends anything by itself.
//
//  Drawn by hand like the main window (only the scrolling text is a JUCE TextEditor, read-only).
// =====================================================================================================================

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace q {

class LogView : public juce::Component {
public:
    LogView();

    // Opens the log window over the given window (and marks the problems as seen).
    static void open(juce::Component* over);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    // (the snapshot test: the status line under the text)
    void setStatus(const juce::String& s) {
        status = s;
        repaint();
    }

private:
    enum Btn { none = -1, clearBtn, saveBtn, mailBtn };

    juce::Rectangle<int> buttonBox(Btn b) const;
    Btn buttonAt(juce::Point<int> p) const;
    void refreshText();

    void saveLog();
    void emailSupport();

    juce::TextEditor text;
    juce::String status; // what the last button did ("Saved to ...")
    Btn hover = none;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace q
