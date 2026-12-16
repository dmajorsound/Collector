// =====================================================================================================================
//  Installed.cpp - finding the tools on this computer (see Installed.h)
// =====================================================================================================================

#include "Installed.h"
#include "Util.h"

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Plug-in folders
// ---------------------------------------------------------------------------------------------------------------------

juce::String pluginExtension(const juce::String& format) {
    if (format == "vst3")
        return ".vst3";

    if (format == "au")
        return ".component";

    if (format == "clap")
        return ".clap";

    return {};
}

std::map<juce::String, juce::File> pluginFolders(bool userLevel) {
    std::map<juce::String, juce::File> folders;

#if JUCE_WINDOWS
    // Windows has one place for everyone: C:\Program Files\Common Files\VST3 and \CLAP.
    // (Collector itself is 64-bit, so %CommonProgramFiles% is the 64-bit folder.)
    juce::ignoreUnused(userLevel);

    const juce::File fallback =
        juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getSiblingFile("Common Files");
    const juce::File common =
        juce::File(juce::SystemStats::getEnvironmentVariable("CommonProgramFiles", fallback.getFullPathName()));

    folders["vst3"] = common.getChildFile("VST3");
    folders["clap"] = common.getChildFile("CLAP");
#else
    // macOS: /Library/Audio/Plug-Ins for everyone, ~/Library/Audio/Plug-Ins for one user
    const juce::File base =
        userLevel ? juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Audio/Plug-Ins")
                  : juce::File("/Library/Audio/Plug-Ins");

    folders["vst3"] = base.getChildFile("VST3");
    folders["au"] = base.getChildFile("Components");
    folders["clap"] = base.getChildFile("CLAP");
#endif

    return folders;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Version numbers the installers left behind
// ---------------------------------------------------------------------------------------------------------------------

#if JUCE_MAC
// macOS: every installer package leaves a receipt. "pkgutil --pkg-info <id>" prints, among other lines,
// "version: 1.4.0". Returns "" when the package isn't known.
static juce::String receiptVersion(const juce::String& id) {
    juce::ChildProcess pkgutil;
    if (!pkgutil.start(juce::StringArray{ "/usr/sbin/pkgutil", "--pkg-info", id }, juce::ChildProcess::wantStdOut))
        return {};

    const juce::String out = pkgutil.readAllProcessOutput();
    pkgutil.waitForProcessToFinish(5000);

    for (auto& line : juce::StringArray::fromLines(out))
        if (line.startsWith("version:"))
            return line.fromFirstOccurrenceOf(":", false, false).trim();

    return {};
}
#endif

#if JUCE_WINDOWS
// Windows: Inno Setup writes "DisplayVersion" into the tool's uninstall entry
//   ...\CurrentVersion\Uninstall\<AppId>_is1
// Setups with administrator rights write it for the whole machine (64-bit view), the others for the user. Both
// places are tried, the expected one first.
static juce::String innoVersion(const juce::String& appid, bool admin) {
    const juce::String key =
        "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + appid + "_is1\\DisplayVersion";

    const juce::String first = admin ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER";
    const juce::String second = admin ? "HKEY_CURRENT_USER" : "HKEY_LOCAL_MACHINE";

    juce::String version = juce::WindowsRegistry::getValue(first + key, {}, juce::WindowsRegistry::WoW64_64bit);
    if (version.isEmpty())
        version = juce::WindowsRegistry::getValue(second + key, {}, juce::WindowsRegistry::WoW64_64bit);

    return version;
}
#endif

// ---------------------------------------------------------------------------------------------------------------------
//  Looking for one tool
// ---------------------------------------------------------------------------------------------------------------------

InstalledInfo detectInstalled(const ToolDef& t) {
    InstalledInfo info;
    const OsDef& os = t.os;

    // 1. Are its files there? The files count, not the receipts - a receipt can outlive the tool.
    //    (2026-11-30, commit 68b8e1a: Collector shows what is installed - version and formats.)
    if (t.isPlugin()) {
        // a plug-in: look for every format, in the folders for everyone and in the user's own
        for (bool user : { false, true })
            for (auto& [format, folder] : pluginFolders(user))
                if (os.formats.count(format) && folder.getChildFile(os.bundle + pluginExtension(format)).exists())
                    info.formats.addIfNotAlreadyThere(format);

        info.present = !info.formats.isEmpty();
    } else if (os.file.isNotEmpty()) {
        // another tool (OLAAF, a REAPER extension): the one file tools.json names
        info.present = expandPath(os.file).exists();
    }

    if (!info.present)
        return info;

        // 2. Which version? From what the installer left behind.
#if JUCE_MAC
    if (t.isPlugin()) {
        // each format has its own receipt ("com.dmajorsound.ahh.vst3", ...); the newest one counts
        for (auto& format : info.formats) {
            const juce::String v = receiptVersion(os.receipt + "." + format);
            if (v.isNotEmpty() && (info.version.isEmpty() || newer(v, info.version)))
                info.version = v;
        }
    } else {
        info.version = receiptVersion(os.receipt);
    }
#elif JUCE_WINDOWS
    info.version = innoVersion(os.appid, os.admin);
#endif

    return info;
}

// ---------------------------------------------------------------------------------------------------------------------
//  The old Roomservice
// ---------------------------------------------------------------------------------------------------------------------

juce::Array<juce::File> findOldRoomservice() {
    juce::Array<juce::File> found;

    for (bool user : { false, true })
        for (auto& [format, folder] : pluginFolders(user))
            for (auto* name : { "Roomservice", "RoomservicePro" }) {
                const juce::File file = folder.getChildFile(juce::String(name) + pluginExtension(format));
                if (file.exists())
                    found.addIfNotAlreadyThere(file);
            }

    return found;
}

} // namespace q
