// =====================================================================================================================
//  Detector.cpp - looks in the background which tools are installed (see Detector.h)
// =====================================================================================================================

#include "Detector.h"

namespace q {

Detector::Detector(std::vector<ToolDef> toolsToFind, std::function<void(const FoundTools&)> onDone)
    : juce::Thread("Collector detect"), tools(std::move(toolsToFind)), done(std::move(onDone)) {
    startThread(juce::Thread::Priority::normal);
}

Detector::~Detector() {
    stopThread(20000);
}

void Detector::run() {
    FoundTools found;

    for (auto& t : tools) {
        if (threadShouldExit())
            return;
        found.tools[t.id] = detectInstalled(t);
    }

    found.oldRoomservice = findOldRoomservice();

    if (!threadShouldExit())
        done(found);
}

} // namespace q
