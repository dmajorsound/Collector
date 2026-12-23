// =====================================================================================================================
//  Util.h - small helpers used all over Collector
//
//  - version numbers: read, compare and show them
//  - checks for every text that comes from the network (GitHub, tools.json)
//  - texts with characters outside plain ASCII ("…", "·")
//  - quoting for the one shell script Collector writes on the Mac
//  - Collector's settings file and paths from tools.json
// =====================================================================================================================

#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <vector>

namespace q {

// ---- texts -----------------------------------------------------------------------------------------------------------

// A text with characters outside plain ASCII, written as UTF-8 bytes: utf8("Installing \xe2\x80\xa6").
// (A plain juce::String("...") would show wrong characters for them.)
inline juce::String utf8(const char* bytes) {
    return juce::String(juce::CharPointer_UTF8(bytes));
}

// ---- version numbers -------------------------------------------------------------------------------------------------

// The numbers of a version, at least three: "v1.3.5" -> {1, 3, 5}, "0.52-beta" -> {0, 52, 0}.
std::vector<int> versionParts(const juce::String& v);

// Is version a newer than version b? A suffix like "-beta" is ignored, so "0.52-beta" equals "0.52.0".
bool newer(const juce::String& a, const juce::String& b);

// Are both the same version (suffixes and a leading "v" ignored)?
bool sameVersion(const juce::String& a, const juce::String& b);

// A release tag as people read it: "v0.52-beta" -> "0.52 beta", "v1.4.0" -> "1.4.0".
juce::String shownVersion(const juce::String& tag);

// ---- checks for everything that comes from GitHub or tools.json ------------------------------------------------------

// Not empty, not longer than maxLen, and only letters, digits and the characters listed in "extra".
bool plain(const juce::String& s, int maxLen, const char* extra);

// An id in tools.json: lowercase a-z, 0-9 and dash.
bool plainId(const juce::String& s);

// A version tag: short, only letters, digits, dot, dash and underscore.
bool plainTag(const juce::String& t);

// An address Collector may open in the browser or download from - only these places, and without odd characters:
//   https://github.com/dmajorsound/...                release pages and release files
//   https://dmajorsound.com/...                       manuals
//   https://raw.githubusercontent.com/dmajorsound/... tools.json, versions.json, icons of new tools
bool trustedUrl(const juce::String& u);

// A folder Collector may clear old files from ("remove_old" in tools.json): only dmajorsound's own folders,
//   macOS:   /Library/Application Support/dmajorsound/<name>
//   Windows: %PROGRAMDATA%\dmajorsound\<name>
// one level deep, plain characters only.
bool oldFilesFolder(const juce::String& folder);

// ---- the macOS install script ----------------------------------------------------------------------------------------

// Quoting for /bin/sh that is safe for any text: it's -> 'it'\''s'
juce::String shellQuote(const juce::String& s);

// ---- settings and paths ----------------------------------------------------------------------------------------------

// Collector's small settings file: dmajorsound/Collector.settings in the user's application data folder.
juce::PropertiesFile& settings();

// A path from tools.json as a file: "~/..." -> the home folder, "%APPDATA%\..." -> the roaming application data folder.
juce::File expandPath(const juce::String& p);

} // namespace q
