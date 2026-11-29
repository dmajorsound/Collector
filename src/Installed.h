#pragma once
// Which tools are on this computer, and in which version.
//   macOS:   the package receipts (pkgutil) of the tool's installer, checked against the files themselves
//            (an old uninstaller may have left a receipt behind)
//   Windows: the version Inno Setup wrote into the tool's uninstall entry, checked against the files
#include "Catalog.h"

namespace q {

struct InstalledInfo {
    bool present = false;
    juce::String version;            // "" = there, but the version is unknown
    juce::StringArray formats;       // plug-ins: the formats found ("vst3", "au", "clap")
};

// (runs pkgutil on the Mac: call it from a background thread)
InstalledInfo detectInstalled(const ToolDef& t);

// The old Roomservice / RoomservicePro (Ahh!'s name up to 1.0.4) in every format, in the system's and the user's
// plug-in folders. Returns what was found.
juce::Array<juce::File> findOldRoomservice();

// the plug-in folders of this system: format -> folder
std::map<juce::String, juce::File> pluginFolders(bool userLevel);
juce::String pluginExtension(const juce::String& format);   // "vst3" -> ".vst3", "au" -> ".component"

} // namespace q
