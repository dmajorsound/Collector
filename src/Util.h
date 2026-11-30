#pragma once
// Small helpers used all over Collector: version numbers, checks for text that comes from the network, quoting for the
// one shell script Collector writes on the Mac, and Collector's settings file.
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <vector>

namespace q {

// "v1.3.5", "0.52-beta", "1.4.0" -> {1, 3, 5}: the numbers of a version, at least three
std::vector<int> versionParts(const juce::String& v);
// is version a newer than version b? (a suffix like "-beta" is ignored: 0.52-beta == 0.52.0)
bool newer(const juce::String& a, const juce::String& b);
bool sameVersion(const juce::String& a, const juce::String& b);
// a release tag as people read it: "v0.52-beta" -> "0.52 beta", "v1.4.0" -> "1.4.0"
juce::String shownVersion(const juce::String& tag);

// ---- checks for everything that comes from GitHub or tools.json ----
// letters, digits and the given extra characters only, and not longer than maxLen
bool plain(const juce::String& s, int maxLen, const char* extra);
// ids in tools.json: a-z, 0-9 and dash
bool plainId(const juce::String& s);
// a version tag: short, only letters, digits, dot, dash, underscore
bool plainTag(const juce::String& t);
// an address Collector may open in the browser or download from: only these places, without odd characters
//   https://github.com/dmajorsound/...            release pages and release files
//   https://dmajorsound.com/...                   manuals
//   https://raw.githubusercontent.com/dmajorsound/ icons of new tools
//   https://huggingface.co/audiojs/restore/       the license of Alfred's Restore model
bool trustedUrl(const juce::String& u);

// quoting for /bin/sh: 'it'\''s' - safe for any text
juce::String shellQuote(const juce::String& s);

// Collector's small settings file: dmajorsound/Collector.settings in the user's application data
juce::PropertiesFile& settings();

// "~/..." -> the home folder, "%APPDATA%\..." -> the roaming application data folder
juce::File expandPath(const juce::String& p);

} // namespace q
