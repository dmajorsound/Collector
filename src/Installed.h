// =====================================================================================================================
//  Installed.h - which tools are on this computer, and in which version
//
//  macOS:   the package receipts (pkgutil) the tool's installer left, checked against the files themselves
//           (an old uninstaller may have left a receipt behind for a tool that is gone)
//  Windows: the version Inno Setup wrote into the tool's uninstall entry, checked against the files
// =====================================================================================================================

#pragma once

#include "Catalog.h"

namespace q {

// What Collector found of one tool.
struct InstalledInfo {
    bool present = false;      // any of its files is there
    juce::String version;      // "" = there, but the version is unknown (e.g. copied by hand)
    juce::StringArray formats; // plug-ins: the formats found ("vst3", "au", "clap")
};

// What Collector found on this computer (see Detector.h).
struct FoundTools {
    std::map<juce::String, InstalledInfo> tools; // by tool id, also the ones that aren't there
    juce::Array<juce::File> oldRoomservice;      // files of the old Roomservice, if any
};

// Looks for one tool. On the Mac this runs pkgutil, which takes a moment - call it from a background thread.
InstalledInfo detectInstalled(const ToolDef& t);

// The old Roomservice / RoomservicePro (Ahh!'s name up to 1.0.4) in every format, in the system's and the user's
// plug-in folders. Returns the files that were found.
juce::Array<juce::File> findOldRoomservice();

// The plug-in folders of this system: format ("vst3", "au", "clap") -> folder.
//   userLevel = false: the folders for all users (/Library/Audio/Plug-Ins/..., C:\Program Files\Common Files\...)
//   userLevel = true:  the user's own folders (macOS only: ~/Library/Audio/Plug-Ins/...)
std::map<juce::String, juce::File> pluginFolders(bool userLevel);

// The file extension of a plug-in format: "vst3" -> ".vst3", "au" -> ".component", "clap" -> ".clap".
juce::String pluginExtension(const juce::String& format);

} // namespace q
