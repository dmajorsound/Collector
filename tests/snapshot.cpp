// =====================================================================================================================
//  snapshot.cpp - q_snapshot <folder>   (Linux only, not shipped)
//
//  Draws Collector's window in a few made-up states (light and dark, picking, installing, finished, update note) into
//  PNG files, so the layout can be checked without a Mac or a PC. Nothing here asks GitHub or looks at the computer.
// =====================================================================================================================

#include "MainComponent.h"
#include "Look.h"
#include "ErrorLog.h"
#include "LogView.h"
#include "QData.h"

using namespace q;

// One picture of the window, at the given scale (2 = Retina).
static void shot(MainComponent& c, const juce::File& f, float scale) {
    auto img = c.createComponentSnapshot(c.getLocalBounds(), true, scale);
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir(argc > 1 ? juce::String(argv[1]) : juce::String("/tmp/q-shots"));
    dir.createDirectory();

    Catalog::Snapshot s;
    Catalog::parse(juce::String::fromUTF8(QData::tools_json, QData::tools_jsonSize), s.tools, s.extras);
    const char* tags[] = { "v1.5.5", "v0.55-beta", "v1.4.0", "v1.0.3" };
    const juce::int64 sizes[] = { 9500000, 90000000, 7000000, 2500000 };
    for (int i = 0; i < (int)s.tools.size() && i < 4; i++) {
        Release r;
        r.state = Release::found;
        r.tag = tags[i];
        r.page = "https://github.com/dmajorsound/" + s.tools[(size_t)i].repo + "/releases/tag/" + tags[i];
        r.asset = "https://github.com/dmajorsound/" + s.tools[(size_t)i].repo + "/releases/download/" + tags[i] +
                  "/x-mac.dmg";
        r.size = sizes[i];
        s.releases[s.tools[(size_t)i].id] = r;
        int sz = 0;
        if (auto* d = QData::getNamedResource((s.tools[(size_t)i].id + "_png").toRawUTF8(), sz))
            s.icons[s.tools[(size_t)i].id] = juce::ImageFileFormat::loadFrom(d, (size_t)sz);
    }
    s.loading = false;
    std::map<juce::String, InstalledInfo> inst;
    inst["ahh"] = { true, "1.5.4", { "vst3", "au" } };
    inst["alfred"] = { true, "0.54.0", { "vst3", "au" } };
    inst["binocular"] = { false, {}, {} };
    inst["olaaf"] = { true, "1.0.3", {} };

    for (int dark = 0; dark < 2; dark++) {
        Look::get().setMode(dark ? Look::dark : Look::light);
        const juce::String sfx = dark ? "dark" : "light";
        {
            MainComponent c(true);
            c.setTestState(s, inst, MainComponent::picking, {}, {});
            shot(c, dir.getChildFile("pick_" + sfx + ".png"), 2.0f);
        }
        {
            std::map<juce::String, ItemStatus> run;
            run["ahh"] = { ItemStatus::done, 1.0, {} };
            run["binocular"] = { ItemStatus::downloading, 0.42, {} };
            run["olaaf"] = { ItemStatus::waiting, 0.0, {} };
            MainComponent c(true);
            c.setTestState(s, inst, MainComponent::running, run,
                           juce::String(juce::CharPointer_UTF8("2 of 3 \xc2\xb7 Binocular 1.3.1")));
            shot(c, dir.getChildFile("run_" + sfx + ".png"), 2.0f);
        }
        {
            std::map<juce::String, ItemStatus> run;
            run["ahh"] = { ItemStatus::done, 1.0, {} };
            run["binocular"] = { ItemStatus::done, 1.0, {} };
            run["olaaf"] = { ItemStatus::failed, 0.0, "Download failed: no connection" };
            MainComponent c(true);
            c.setTestState(s, inst, MainComponent::finished, run, {});
            shot(c, dir.getChildFile("done_" + sfx + ".png"), 2.0f);
        }
    }
    // GitHub doesn't answer: a) versions from last time (soft note), b) nothing known yet (red)
    Look::get().setMode(Look::light);
    {
        auto s2 = s;
        s2.problem = "GitHub limits how often it can be asked (again from 15:40). Collector shows the versions it saw "
                     "on 08 Dec, 14:20.";
        s2.problemSoft = true;
        MainComponent c(true);
        c.setTestState(s2, inst, MainComponent::picking, {}, {});
        shot(c, dir.getChildFile("cached_light.png"), 2.0f);
    }
    {
        auto s3 = s;
        for (auto& [id, r] : s3.releases) {
            r.state = Release::notFound;
            r.error = "no connection";
            r.asset.clear();
            r.tag.clear();
        }
        s3.problem = "GitHub can't be reached right now. Check your internet connection, then try again (arrow at the "
                     "top right).";
        s3.problemSoft = false;
        MainComponent c(true);
        c.setTestState(s3, inst, MainComponent::picking, {}, {});
        shot(c, dir.getChildFile("offline_light.png"), 2.0f);
    }
    // the problem log: the red "Log" note in the footer after a failed install, the quiet gray one, and the log window
    {
        const auto now = juce::Time::getCurrentTime();
        std::vector<ErrorLog::Entry> e = {
            { now - juce::RelativeTime::hours(26), ErrorLog::note,
              "GitHub can't be reached right now. Check your internet connection, then try again." },
            { now - juce::RelativeTime::minutes(3), ErrorLog::serious, "OLAAF 1.0.3: download failed: no connection" },
            { now - juce::RelativeTime::minutes(1), ErrorLog::serious,
              "Collector closed unexpectedly last time (it crashed or was forced to quit)." },
        };
        for (int dark = 0; dark < 2; dark++) {
            Look::get().setMode(dark ? Look::dark : Look::light);
            const juce::String sfx = dark ? "dark" : "light";

            ErrorLog::get().setTestEntries(e, true);
            {
                MainComponent c(true);
                c.setTestState(s, inst, MainComponent::picking, {}, {});
                shot(c, dir.getChildFile("log_alert_" + sfx + ".png"), 2.0f);
            }
            ErrorLog::get().setTestEntries(e, false);
            {
                MainComponent c(true);
                c.setTestState(s, inst, MainComponent::picking, {}, {});
                shot(c, dir.getChildFile("log_quiet_" + sfx + ".png"), 2.0f);
            }
            {
                LogView v;
                v.setStatus("Your email program opens. Please attach \"Collector log 2026-12-14 08-30.txt\" from your "
                            "Desktop.");
                auto img = v.createComponentSnapshot(v.getLocalBounds(), true, 2.0f);
                const auto f = dir.getChildFile("logwindow_" + sfx + ".png");
                f.deleteFile();
                juce::FileOutputStream out(f);
                juce::PNGImageFormat().writeImageToStream(img, out);
            }
        }
        ErrorLog::get().setTestEntries({}, false);
    }

    Look::get().setMode(Look::system);
    std::printf("snapshots in %s\n", dir.getFullPathName().toRawUTF8());
    return 0;
}
