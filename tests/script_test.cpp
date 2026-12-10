// =====================================================================================================================
//  script_test.cpp - q_script_test <folder>   (Linux only, not shipped)
//
//  Writes the macOS install script for all tools in tools.json (one of them an uninstall, plus the old Roomservice)
//  into a folder, so the build can check it with sh -n / bash --posix -n and run it with stand-ins for hdiutil and
//  installer. This is the exact script Collector runs on a Mac (Runner.cpp, macInstallScript).
// =====================================================================================================================

#include "Runner.h"
#include "QData.h"

int main(int argc, char** argv) {
    const juce::File dir(argc > 1 ? juce::String(argv[1]) : juce::String("/tmp/q-script"));
    dir.deleteRecursively();
    dir.createDirectory();
    std::vector<q::ToolDef> tools;
    std::vector<q::ExtraDef> extras;
    q::Catalog::parse(juce::String::fromUTF8(QData::tools_json, QData::tools_jsonSize), tools, extras);
    std::vector<q::PlanItem> items;
    for (auto& t : tools) {
        q::PlanItem it;
        it.tool = t;
        for (auto& [f, c] : t.os.formats) {
            it.known.add(c);
            if (f != "clap")
                it.on.add(c);
        }
        for (auto& c : t.os.always) {
            it.known.add(c);
            it.on.add(c);
        }
        for (auto& [x, cs] : t.os.extras)
            for (auto& c : cs)
                it.known.add(c);
        items.push_back(it);
    }
    items.back().uninstall = true; // the last one: an uninstall
    std::vector<q::PlanItem*> ptrs;
    for (auto& it : items)
        ptrs.push_back(&it);
    juce::Array<juce::File> old{ juce::File("/Library/Audio/Plug-Ins/VST3/Roomservice.vst3") };
    const auto sh = q::macInstallScript(ptrs, old, dir, dir.getChildFile("status.txt"), dir.getChildFile("log.txt"));
    dir.getChildFile("install.sh").replaceWithText(sh, false, false, "\n");
    std::printf("%s", sh.toRawUTF8());
    return 0;
}
