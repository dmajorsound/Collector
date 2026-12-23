// =====================================================================================================================
//  Util.cpp - small helpers used all over Collector (see Util.h for the overview)
// =====================================================================================================================

#include "Util.h"

#include <cstring>

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  Version numbers
// ---------------------------------------------------------------------------------------------------------------------

// Reads the numbers out of a version text, from left to right, and stops at the first suffix.
//   "v1.3.5"     -> {1, 3, 5}
//   "0.52-beta"  -> {0, 52, 0}   (the "-beta" is ignored, missing parts become 0)
//   "1.4"        -> {1, 4, 0}
// Very long numbers are capped, so a broken tag can't overflow.
std::vector<int> versionParts(const juce::String& v) {
    std::vector<int> parts;
    int current = -1; // -1: we are not inside a number right now

    for (auto p = v.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar ch = *p;

        if (ch >= '0' && ch <= '9') {
            // another digit of the current number
            const int sofar = current < 0 ? 0 : (current < 100000 ? current * 10 : current);
            current = sofar + (int)(ch - '0');
        } else if (current >= 0) {
            // the number has ended
            parts.push_back(current);
            current = -1;

            // a dot means another number follows; anything else ("-beta", " rc") is the end of the version
            if (ch != '.')
                break;
        }
    }

    if (current >= 0)
        parts.push_back(current);

    // always at least three parts, so "1.4" compares like "1.4.0"
    while (parts.size() < 3)
        parts.push_back(0);

    return parts;
}

// Is version a newer than version b? Compares the numbers part by part.
bool newer(const juce::String& a, const juce::String& b) {
    return versionParts(a) > versionParts(b);
}

// Are both the same version, ignoring suffixes and a leading "v"?
bool sameVersion(const juce::String& a, const juce::String& b) {
    return versionParts(a) == versionParts(b);
}

// A release tag as people read it: "v0.52-beta" -> "0.52 beta", "v1.4.0" -> "1.4.0".
juce::String shownVersion(const juce::String& tag) {
    juce::String s = tag.trim();

    if (s.startsWithIgnoreCase("v"))
        s = s.substring(1);

    return s.replaceCharacter('-', ' ').replaceCharacter('_', ' ');
}

// ---------------------------------------------------------------------------------------------------------------------
//  Checks for text that comes from the network
//
//  Everything Collector reads from GitHub or tools.json passes one of these checks before it is used. The texts end
//  up in the window, in file names and - on the Mac - in the one shell script that runs with administrator rights,
//  so only plain characters are let through.
// ---------------------------------------------------------------------------------------------------------------------

// True when s is not empty, not longer than maxLen, and has only letters, digits and the characters in "extra".
bool plain(const juce::String& s, int maxLen, const char* extra) {
    if (s.isEmpty() || s.length() > maxLen)
        return false;

    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar c = *p;

        const bool letterOrDigit = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        const bool allowedExtra = c < 128 && c != 0 && std::strchr(extra, (int)c) != nullptr;

        if (!letterOrDigit && !allowedExtra)
            return false;
    }

    return true;
}

// An id from tools.json ("ahh", "olaaf", "alfred-models"): lowercase letters, digits and dashes, at most 32.
bool plainId(const juce::String& s) {
    if (!plain(s, 32, "-"))
        return false;

    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p)
        if (*p >= 'A' && *p <= 'Z')
            return false;

    return true;
}

// A release tag ("v1.4.0", "v0.53-beta"): short, only letters, digits, dot, dash and underscore.
bool plainTag(const juce::String& t) {
    return plain(t, 24, ".-_");
}

// An address Collector may open in the browser or download from. Only these places are allowed, and the address
// must not contain spaces, quotes or other characters that could break out of a command line.
bool trustedUrl(const juce::String& u) {
    static const char* places[] = {
        "https://github.com/dmajorsound/",                // release pages and release files
        "https://dmajorsound.com/",                       // manuals
        "https://www.dmajorsound.com/",                   //
        "https://raw.githubusercontent.com/dmajorsound/", // tools.json, versions.json, icons of new tools
    };

    if (u.length() > 400)
        return false;

    bool known = false;
    for (auto* place : places)
        if (u.startsWith(place))
            known = true;

    if (!known || u.contains(".."))
        return false;

    for (auto p = u.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar c = *p;
        if (c <= ' ' || c >= 127 || c == '"' || c == '\'' || c == '`' || c == '\\' || c == '<' || c == '>')
            return false;
    }

    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Shell quoting (macOS install script)
// ---------------------------------------------------------------------------------------------------------------------

// Puts a text in single quotes for /bin/sh. A single quote inside is written as '\'' - the safe way that works for
// any text:  it's  ->  'it'\''s'
juce::String shellQuote(const juce::String& s) {
    return "'" + s.replace("'", "'\\''") + "'";
}

// ---------------------------------------------------------------------------------------------------------------------
//  Settings and paths
// ---------------------------------------------------------------------------------------------------------------------

// A folder Collector may clear old files from (see Util.h): dmajorsound's folder for one tool, nothing else.
// (2026-12-13, Alfred 0.55, commit eb43f14: "only dmajorsound folders" - a wrong tools.json can't delete anything
// else.)
bool oldFilesFolder(const juce::String& folder) {
    static const char* bases[] = { "/Library/Application Support/dmajorsound/", "%PROGRAMDATA%\\dmajorsound\\" };

    for (auto* base : bases)
        if (folder.startsWith(base)) {
            // the tool's folder name: letters, digits, dash, underscore (no dots, so no "..", and no sub folders)
            const juce::String name = folder.substring((int)std::strlen(base));
            return plain(name, 40, "-_");
        }

    return false;
}

// Collector's settings file (look, picked formats, extras):
//   macOS:   ~/Library/Application Support/dmajorsound/Collector.settings
//   Windows: %APPDATA%\dmajorsound\Collector.settings
// Made once, on first use, and kept for the whole run.
juce::PropertiesFile& settings() {
    static juce::PropertiesFile file([] {
        juce::PropertiesFile::Options o;
        o.applicationName = "Collector";
        o.folderName = "dmajorsound";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());

    return file;
}

// Turns a path from tools.json into a real file:
//   "~/Library/..."        -> the user's home folder (macOS)
//   "%APPDATA%\REAPER\..." -> the user's roaming application data folder (Windows)
//   "%PROGRAMDATA%\..."     -> the shared application data folder, C:\ProgramData (Windows)
//   anything else          -> taken as it is
juce::File expandPath(const juce::String& p) {
    if (p.startsWith("~/"))
        return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(p.substring(2));

    if (p.startsWithIgnoreCase("%APPDATA%\\")) {
        const juce::String rest = p.substring(10).replaceCharacter('\\', juce::File::getSeparatorChar());
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(rest);
    }

    if (p.startsWithIgnoreCase("%PROGRAMDATA%\\")) {
        const juce::String rest = p.substring(14).replaceCharacter('\\', juce::File::getSeparatorChar());
        return juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory).getChildFile(rest);
    }

    return juce::File(p);
}

} // namespace q
