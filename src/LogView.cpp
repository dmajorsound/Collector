// =====================================================================================================================
//  LogView.cpp - the log window (see LogView.h)
// =====================================================================================================================

#include "LogView.h"
#include "ErrorLog.h"
#include "Look.h"

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Sizes (logical pixels)
// ---------------------------------------------------------------------------------------------------------------------

static constexpr int LW = 600, // window width
    LH = 460,                  // window height
    LPAD = 20,                 // margin all around
    TEXT_TOP = 76,             // where the text box starts (under title and subtitle)
    BTN_H = 34;                // button height

// the support address - the only one the email goes to
static const char* SUPPORT = "support@dmajorsound.com";

// ---------------------------------------------------------------------------------------------------------------------
//  Small helpers
// ---------------------------------------------------------------------------------------------------------------------

// Percent-encoding for a mailto link: everything but letters, digits and - . _ ~ becomes %XX (UTF-8 bytes), so
// spaces are %20 (not "+", which mail programs would show).
static juce::String mailEncode(const juce::String& s) {
    juce::String out;
    for (auto* p = s.toRawUTF8(); *p != 0; ++p) {
        const auto c = (unsigned char)*p;
        if (juce::CharacterFunctions::isLetterOrDigit((char)c) && c < 128)
            out << (char)c;
        else if (c == '-' || c == '.' || c == '_' || c == '~')
            out << (char)c;
        else
            out << "%" << juce::String::toHexString((int)c).paddedLeft('0', 2).toUpperCase();
    }
    return out;
}

// The Desktop, where "Email Support" puts the file (easy to find for attaching).
static juce::File desktop() {
    return juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Opening
// ---------------------------------------------------------------------------------------------------------------------

void LogView::open(juce::Component* over) {
    ErrorLog::get().markSeen();

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new LogView());
    o.dialogTitle = "Collector Log";
    o.dialogBackgroundColour = Look::get().pal().bg;
    o.componentToCentreAround = over;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

LogView::LogView() {
    const auto& L = Look::get();
    const auto& p = L.pal();

    // the report: read-only, in the mono font, white (or dark) like the main window, a thin line around it
    text.setMultiLine(true, false);
    text.setReadOnly(true);
    text.setScrollbarsShown(true);
    text.setCaretVisible(false);
    text.setFont(L.mono(11.5f));
    text.setColour(juce::TextEditor::backgroundColourId, p.bg);
    text.setColour(juce::TextEditor::textColourId, p.ink);
    text.setColour(juce::TextEditor::outlineColourId, p.line);
    text.setColour(juce::TextEditor::focusedOutlineColourId, p.line);
    text.setColour(juce::TextEditor::highlightColourId, p.accent.withAlpha(0.25f));
    text.setIndents(10, 8);
    addAndMakeVisible(text);

    refreshText();
    setSize(LW, LH);
}

// The report again (after "Clear"), scrolled to the end, where the newest problems are.
void LogView::refreshText() {
    text.setText(ErrorLog::get().report(), false);
    text.moveCaretToEnd();
}

void LogView::resized() {
    text.setBounds(LPAD, TEXT_TOP, getWidth() - 2 * LPAD, getHeight() - TEXT_TOP - 96);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Buttons
// ---------------------------------------------------------------------------------------------------------------------

// Clear on the left (it deletes, so away from the others); Save Log... and Email Support on the right.
juce::Rectangle<int> LogView::buttonBox(Btn b) const {
    const int y = getHeight() - LPAD - BTN_H;
    switch (b) {
        case clearBtn:
            return { LPAD, y, 84, BTN_H };
        case saveBtn:
            return { getWidth() - LPAD - 160 - 10 - 118, y, 118, BTN_H };
        case mailBtn:
            return { getWidth() - LPAD - 160, y, 160, BTN_H };
        default:
            return {};
    }
}

LogView::Btn LogView::buttonAt(juce::Point<int> pt) const {
    for (auto b : { clearBtn, saveBtn, mailBtn })
        if (buttonBox(b).contains(pt))
            return b;
    return none;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Painting
// ---------------------------------------------------------------------------------------------------------------------

void LogView::paint(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    g.fillAll(p.bg);

    // ---- title and what this is ----
    g.setColour(p.ink);
    g.setFont(L.sans(18.0f, 700));
    g.drawText("Collector Log", LPAD, 18, getWidth() - 2 * LPAD, 26, juce::Justification::centredLeft, false);

    g.setColour(p.sub);
    g.setFont(L.sans(12.5f));
    g.drawText("What went wrong, for dmajorsound support. Nothing is sent by itself.", LPAD, 44, getWidth() - 2 * LPAD,
               20, juce::Justification::centredLeft, false);

    // ---- the status line under the text (what the last button did) ----
    if (status.isNotEmpty()) {
        g.setColour(p.sub);
        g.setFont(L.sans(12.0f));
        g.drawFittedText(status, LPAD, text.getBottom() + 8, getWidth() - 2 * LPAD, 20,
                         juce::Justification::centredLeft, 1, 1.0f);
    }

    // ---- the buttons: Email Support filled blue, the others an outline ----
    for (auto b : { clearBtn, saveBtn, mailBtn }) {
        const auto r = buttonBox(b).toFloat();
        const bool over = hover == b;

        if (b == mailBtn) {
            g.setColour(p.accent.withMultipliedAlpha(over ? 0.88f : 1.0f));
            g.fillRoundedRectangle(r, 8.0f);
            g.setColour(juce::Colours::white);
        } else {
            g.setColour(over ? p.sub : p.line);
            g.drawRoundedRectangle(r.reduced(0.6f), 8.0f, 1.2f);
            g.setColour(p.ink);
        }

        const juce::String label = b == clearBtn  ? juce::String("Clear")
                                   : b == saveBtn ? juce::String(juce::CharPointer_UTF8("Save Log\xe2\x80\xa6"))
                                                  : juce::String("Email Support");
        g.setFont(L.sans(13.5f, 700));
        g.drawText(label, buttonBox(b), juce::Justification::centred, false);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The mouse
// ---------------------------------------------------------------------------------------------------------------------

void LogView::mouseMove(const juce::MouseEvent& e) {
    const auto b = buttonAt(e.getPosition());
    if (b != hover) {
        hover = b;
        setMouseCursor(b == none ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
        repaint();
    }
}

void LogView::mouseExit(const juce::MouseEvent&) {
    hover = none;
    repaint();
}

void LogView::mouseUp(const juce::MouseEvent& e) {
    if (!e.mouseWasClicked())
        return;

    switch (buttonAt(e.getPosition())) {
        case clearBtn:
            ErrorLog::get().clear();
            refreshText();
            setStatus("The list of problems is empty now.");
            break;
        case saveBtn:
            saveLog();
            break;
        case mailBtn:
            emailSupport();
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Save Log... and Email Support
// ---------------------------------------------------------------------------------------------------------------------

// Asks where to save (the Desktop is suggested), then writes the report there.
void LogView::saveLog() {
    chooser = std::make_unique<juce::FileChooser>("Save the Collector log",
                                                  desktop().getChildFile(ErrorLog::exportFileName()), "*.txt");

    juce::Component::SafePointer<LogView> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                             juce::FileBrowserComponent::warnAboutOverwriting,
                         [safe](const juce::FileChooser& fc) {
                             if (safe == nullptr)
                                 return;
                             const auto f = fc.getResult();
                             if (f == juce::File())
                                 return; // (cancelled)

                             if (f.replaceWithText(ErrorLog::get().report()))
                                 safe->setStatus("Saved: " + f.getFullPathName());
                             else
                                 safe->setStatus("Collector couldn't write " + f.getFullPathName() + ".");
                         });
}

// Saves the report on the Desktop, shows the file, and opens a new email to support with the problems in its text.
// Why (2026-12-14, Collector 1.6, agreed with Bernd): a program can't reliably put an attachment into a new email, so
// the file lies on the Desktop to drag in, and the problems are in the email's text as well. Rejected: sending the
// log in the background - nothing is ever sent by itself, the user presses Send.
void LogView::emailSupport() {
    const auto f = desktop().getChildFile(ErrorLog::exportFileName());
    const bool saved = f.replaceWithText(ErrorLog::get().report());
    if (saved)
        f.revealToUser();

    // the email: to support, a subject with the version, the problems (short - a link can't be long)
    const juce::String subject = "Collector " Q_VERSION_SHOWN " log";
    juce::String body;
    body << "Hello dmajorsound support,\n\n"
         << "(What were you doing when it happened?)\n\n\n";
    if (saved)
        body << "Please find the full log attached: " << f.getFileName() << "\n\n";
    body << ErrorLog::get().shortReport(1200);

    const juce::String link =
        juce::String("mailto:") + SUPPORT + "?subject=" + mailEncode(subject) + "&body=" + mailEncode(body);
    const bool opened = juce::Process::openDocument(link, {});

    if (opened && saved)
        setStatus("Your email program opens. Please attach \"" + f.getFileName() + "\" from your Desktop.");
    else if (saved)
        setStatus("No email program opened. Please send \"" + f.getFileName() + "\" (Desktop) to " + SUPPORT + ".");
    else
        setStatus("Collector couldn't write to the Desktop. Use Save Log... and send the file to " +
                  juce::String(SUPPORT) + ".");
}

} // namespace q
