// =====================================================================================================================
//  Detector.h - looks in the background which tools are installed
//
//  Reading receipts (macOS) and the registry (Windows) takes a moment, so it doesn't happen on the message thread.
//  A Detector starts looking as soon as it is made, calls back once with what it found, and ends. Deleting it early
//  stops it (then it doesn't call back).
// =====================================================================================================================

#pragma once

#include "Installed.h"

namespace q {

class Detector final : private juce::Thread {
public:
    // onDone is called on the background thread.
    Detector(std::vector<ToolDef> toolsToFind, std::function<void(const FoundTools&)> onDone);
    ~Detector() override;

private:
    void run() override;

    const std::vector<ToolDef> tools;
    const std::function<void(const FoundTools&)> done;
};

} // namespace q
