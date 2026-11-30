// See Util.h.
#include "Util.h"
#include <cstring>

namespace q {

std::vector<int> versionParts(const juce::String& v) {
    std::vector<int> r;
    int cur = -1;
    for (auto p = v.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar ch = *p;
        if (ch >= '0' && ch <= '9') cur = (cur < 0 ? 0 : (cur < 100000 ? cur * 10 : cur)) + (int)(ch - '0');
        else if (cur >= 0) {
            r.push_back(cur);
            cur = -1;
            if (ch != '.') break;   // "1.1.0-beta": stop at the suffix
        }
    }
    if (cur >= 0) r.push_back(cur);
    while (r.size() < 3) r.push_back(0);
    return r;
}

bool newer(const juce::String& a, const juce::String& b) { return versionParts(a) > versionParts(b); }
bool sameVersion(const juce::String& a, const juce::String& b) { return versionParts(a) == versionParts(b); }

juce::String shownVersion(const juce::String& tag) {
    juce::String s = tag.trim();
    if (s.startsWithIgnoreCase("v")) s = s.substring(1);
    return s.replaceCharacter('-', ' ').replaceCharacter('_', ' ');
}

bool plain(const juce::String& s, int maxLen, const char* extra) {
    if (s.isEmpty() || s.length() > maxLen) return false;
    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                     || (c < 128 && c != 0 && std::strchr(extra, (int)c) != nullptr);
        if (!ok) return false;
    }
    return true;
}

bool plainId(const juce::String& s) {
    if (!plain(s, 32, "-")) return false;
    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p)
        if (*p >= 'A' && *p <= 'Z') return false;
    return true;
}

bool plainTag(const juce::String& t) { return plain(t, 24, ".-_"); }

bool trustedUrl(const juce::String& u) {
    static const char* places[] = {
        "https://github.com/dmajorsound/", "https://dmajorsound.com/", "https://www.dmajorsound.com/",
        "https://raw.githubusercontent.com/dmajorsound/", "https://huggingface.co/audiojs/restore/" };
    if (u.length() > 400) return false;
    bool known = false;
    for (auto* p : places) if (u.startsWith(p)) known = true;
    if (!known || u.contains("..")) return false;
    for (auto p = u.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar c = *p;
        if (c <= ' ' || c >= 127 || c == '"' || c == '\'' || c == '`' || c == '\\' || c == '<' || c == '>') return false;
    }
    return true;
}

juce::String shellQuote(const juce::String& s) { return "'" + s.replace("'", "'\\''") + "'"; }

juce::PropertiesFile& settings() {
    static juce::PropertiesFile pf([] {
        juce::PropertiesFile::Options o;
        o.applicationName = "Collector"; o.folderName = "dmajorsound"; o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    return pf;
}

juce::File expandPath(const juce::String& p) {
    if (p.startsWith("~/"))
        return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(p.substring(2));
    if (p.startsWithIgnoreCase("%APPDATA%\\"))
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(p.substring(10).replaceCharacter('\\', juce::File::getSeparatorChar()));
    return juce::File(p);
}

} // namespace q
