// See Installed.h.
#include "Installed.h"
#include "Util.h"

namespace q {

juce::String pluginExtension(const juce::String& format) {
    if (format == "vst3") return ".vst3";
    if (format == "au") return ".component";
    if (format == "clap") return ".clap";
    return {};
}

std::map<juce::String, juce::File> pluginFolders(bool userLevel) {
    std::map<juce::String, juce::File> m;
#if JUCE_WINDOWS
    juce::ignoreUnused(userLevel);
    // C:\Program Files\Common Files\VST3 and \CLAP (Collector itself is 64-bit, so this is the 64-bit folder)
    const juce::File common = juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory)
                                  .getSiblingFile("Common Files");
    juce::File cf = juce::File(juce::SystemStats::getEnvironmentVariable("CommonProgramFiles", common.getFullPathName()));
    m["vst3"] = cf.getChildFile("VST3");
    m["clap"] = cf.getChildFile("CLAP");
#else
    const juce::File base = userLevel ? juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Audio/Plug-Ins")
                                      : juce::File("/Library/Audio/Plug-Ins");
    m["vst3"] = base.getChildFile("VST3");
    m["au"] = base.getChildFile("Components");
    m["clap"] = base.getChildFile("CLAP");
#endif
    return m;
}

#if JUCE_MAC
// "version: 1.4.0" from pkgutil --pkg-info <id>; "" when the package isn't known
static juce::String receiptVersion(const juce::String& id) {
    juce::ChildProcess p;
    if (!p.start(juce::StringArray { "/usr/sbin/pkgutil", "--pkg-info", id }, juce::ChildProcess::wantStdOut)) return {};
    const juce::String out = p.readAllProcessOutput();
    p.waitForProcessToFinish(5000);
    for (auto& line : juce::StringArray::fromLines(out))
        if (line.startsWith("version:")) return line.fromFirstOccurrenceOf(":", false, false).trim();
    return {};
}
#endif

#if JUCE_WINDOWS
// DisplayVersion of an Inno Setup uninstall entry: machine-wide (64-bit view) for admin setups, the user's own
// for the others
static juce::String innoVersion(const juce::String& appid, bool admin) {
    const juce::String key = "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + appid + "_is1\\DisplayVersion";
    juce::String v = juce::WindowsRegistry::getValue((admin ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER") + key, {},
                                                     juce::WindowsRegistry::WoW64_64bit);
    if (v.isEmpty()) v = juce::WindowsRegistry::getValue((admin ? "HKEY_CURRENT_USER" : "HKEY_LOCAL_MACHINE") + key, {},
                                                         juce::WindowsRegistry::WoW64_64bit);
    return v;
}
#endif

InstalledInfo detectInstalled(const ToolDef& t) {
    InstalledInfo r;
    const OsDef& o = t.os;
    if (t.isPlugin()) {
        // the plug-in files themselves, in the system's and the user's folders
        for (bool user : { false, true })
            for (auto& [fmt, dir] : pluginFolders(user))
                if (o.formats.count(fmt) && dir.getChildFile(o.bundle + pluginExtension(fmt)).exists())
                    r.formats.addIfNotAlreadyThere(fmt);
        r.present = !r.formats.isEmpty();
    } else if (o.file.isNotEmpty()) {
        r.present = expandPath(o.file).exists();
    }
    if (!r.present) return r;
#if JUCE_MAC
    // the newest receipt among the formats (a plug-in) or the tool's one receipt
    if (t.isPlugin()) {
        for (auto& f : r.formats) {
            const juce::String v = receiptVersion(o.receipt + "." + f);
            if (v.isNotEmpty() && (r.version.isEmpty() || newer(v, r.version))) r.version = v;
        }
    } else r.version = receiptVersion(o.receipt);
#elif JUCE_WINDOWS
    r.version = innoVersion(o.appid, o.admin);
#endif
    return r;
}

juce::Array<juce::File> findOldRoomservice() {
    juce::Array<juce::File> found;
    for (bool user : { false, true })
        for (auto& [fmt, dir] : pluginFolders(user))
            for (auto* name : { "Roomservice", "RoomservicePro" }) {
                const juce::File f = dir.getChildFile(juce::String(name) + pluginExtension(fmt));
                if (f.exists()) found.addIfNotAlreadyThere(f);
            }
    return found;
}

} // namespace q
