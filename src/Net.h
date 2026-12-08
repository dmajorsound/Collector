#pragma once
// Collector's two network calls: read a small text (GitHub's release list, tools.json, a license) and download a file.
// Both only go to the places Util.h's trustedUrl allows, and both can be cancelled from another thread.
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>

namespace q {

using Cancelled = std::function<bool()>;

// Reads a text of at most maxBytes. status: the HTTP status (0 = no connection). Gives up after timeoutMs.
bool httpGetData(const juce::String& url, juce::MemoryBlock& data, int& status, int timeoutMs = 8000,
                 const Cancelled& cancelled = {}, int maxBytes = 2000000);
bool httpGet(const juce::String& url, juce::String& body, int& status, int timeoutMs = 8000,
             const Cancelled& cancelled = {}, int maxBytes = 2000000);

// Downloads url into target: first as "<target>.part", renamed only when the whole file arrived (as long as the
// server said). progress: 0..1, or -1 while the size is unknown. Gives up when nothing arrives for 30 s.
// error: a short reason for the user ("no connection", "the server answered 404", ...).
bool download(const juce::String& url, const juce::File& target, const std::function<void(double)>& progress,
              const Cancelled& cancelled, juce::String& error);

// When GitHub last said "too many requests": the time its limit ends (seconds since 1970), 0 = never
juce::int64 githubLimitEnds();

} // namespace q
