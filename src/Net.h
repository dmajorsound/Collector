// =====================================================================================================================
//  Net.h - Collector's two network calls
//
//  - read a small text or file: the version list, tools.json, an icon
//  - download a file: a tool's installer, or the new Collector
//
//  Both only go to the places Util.h's trustedUrl allows (plus GitHub's API for our own repositories), and both can be
//  cancelled from another thread.
// =====================================================================================================================

#pragma once

#include <juce_core/juce_core.h>

#include <functional>

namespace q {

// Asked again and again while a request runs; returns true when the request should stop.
using Cancelled = std::function<bool()>;

// Reads at most maxBytes into data. status: the HTTP status (0 = no connection at all). Gives up after timeoutMs.
bool httpGetData(const juce::String& url, juce::MemoryBlock& data, int& status, int timeoutMs = 8000,
                 const Cancelled& cancelled = {}, int maxBytes = 2000000);

// The same, as text (UTF-8).
bool httpGet(const juce::String& url, juce::String& body, int& status, int timeoutMs = 8000,
             const Cancelled& cancelled = {}, int maxBytes = 2000000);

// Downloads url into target. The file is first written as "<target>.part" and renamed only when all of it arrived
// (exactly as long as the server said). Gives up when nothing arrives for 30 seconds.
//   progress: 0..1, or -1 while the size is unknown; called only when it moved on by a whole percent
//   error:    a short reason for the user ("no connection", "the server answered 404", ...)
bool download(const juce::String& url, const juce::File& target, const std::function<void(double)>& progress,
              const Cancelled& cancelled, juce::String& error);

// When GitHub last said "too many requests": the time its limit ends (seconds since 1970), 0 = never.
juce::int64 githubLimitEnds();

} // namespace q
