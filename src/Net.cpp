// =====================================================================================================================
//  Net.cpp - Collector's two network calls (see Net.h)
//
//  1. httpGet / httpGetData: read a small text or file (the version list, tools.json, an icon)
//  2. download:              download an installer into a file, with progress, safely
//
//  The download is the same one Ahh! and OLAAF use for their own updates (UpdateCheck.cpp), made into a plain
//  function here.
// =====================================================================================================================

#include "Net.h"
#include "Util.h"

#include <atomic>

namespace q {

// ---------------------------------------------------------------------------------------------------------------------
//  GitHub's request limit
//
//  When GitHub refuses a request because too many came from this internet connection (status 403 or 429), it says in
//  the header "X-RateLimit-Reset" when the limit ends. We keep that time, so the window can say "again from 15:40".
//  (2026-12-08, bug "No answer from GitHub", Collector 1.3: tell the reason, with the time the limit ends.)
// ---------------------------------------------------------------------------------------------------------------------

static std::atomic<juce::int64> limitEnds{ 0 }; // seconds since 1970, 0 = GitHub never said no

juce::int64 githubLimitEnds() {
    return limitEnds.load();
}

// Every request says who is asking - GitHub refuses requests without a "User-Agent".
static juce::String userAgent() {
    return "User-Agent: Collector/" Q_VERSION_FULL " (dmajorsound)\r\n";
}

static bool isCancelled(const Cancelled& cancelled) {
    return cancelled && cancelled();
}

// ---------------------------------------------------------------------------------------------------------------------
//  Reading a small text or file
// ---------------------------------------------------------------------------------------------------------------------

bool httpGetData(const juce::String& url, juce::MemoryBlock& data, int& status, int timeoutMs,
                 const Cancelled& cancelled, int maxBytes) {
    status = 0;
    data.reset();

    // only our own places (see trustedUrl), and GitHub's API for our own repositories
    if (!trustedUrl(url) && !url.startsWith("https://api.github.com/repos/dmajorsound/"))
        return false;

    juce::WebInputStream in(juce::URL(url), false);
    in.withExtraHeaders("Accept: application/vnd.github+json\r\n" + userAgent())
        .withConnectionTimeout(timeoutMs)
        .withNumRedirectsToFollow(5);

    if (!in.connect(nullptr))
        return false; // no connection at all (status stays 0)

    status = in.getStatusCode();

    if (status == 403 || status == 429) {
        // GitHub's request limit: remember when it ends
        const auto headers = in.getResponseHeaders();
        for (auto& key : headers.getAllKeys())
            if (key.equalsIgnoreCase("X-RateLimit-Reset"))
                limitEnds.store(headers[key].getLargeIntValue());
    }

    if (status != 200)
        return false;

    // read in small pieces, so a cancel or a stalled connection is noticed quickly
    juce::MemoryOutputStream out;
    const double giveUpAt = juce::Time::getMillisecondCounterHiRes() + timeoutMs * 2.0;

    while (!in.isExhausted() && (int)out.getDataSize() < maxBytes) {
        if (isCancelled(cancelled))
            return false;

        char buffer[8192];
        const int got = in.read(buffer, (int)sizeof(buffer));
        if (got <= 0)
            break;

        out.write(buffer, (size_t)got);

        if (juce::Time::getMillisecondCounterHiRes() > giveUpAt)
            return false;
    }

    if (in.isError())
        return false;

    data = out.getMemoryBlock();
    return true;
}

bool httpGet(const juce::String& url, juce::String& body, int& status, int timeoutMs, const Cancelled& cancelled,
             int maxBytes) {
    juce::MemoryBlock bytes;
    body.clear();

    if (!httpGetData(url, bytes, status, timeoutMs, cancelled, maxBytes))
        return false;

    body = bytes.toString(); // (UTF-8)
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Downloading an installer
//
//  The file is first written as "<name>.part" and only renamed to its real name when it arrived completely - exactly
//  as many bytes as the server announced. So a broken download never looks like a finished one.
// ---------------------------------------------------------------------------------------------------------------------

// Reads what the server sends into the file "part". True when all of it arrived.
static bool receive(const juce::String& url, const juce::File& part, const std::function<void(double)>& progress,
                    const Cancelled& cancelled, juce::String& error) {
    static constexpr int BLOCK = 0x10000; // 64 KB at a time

    juce::WebInputStream in(juce::URL(url), false);
    in.withExtraHeaders(userAgent())
        .withConnectionTimeout(30000) // also: gives up when nothing arrives for 30 s
        .withNumRedirectsToFollow(5); // GitHub hands the file out from objects.githubusercontent.com

    if (isCancelled(cancelled) || !in.connect(nullptr)) {
        error = "no connection";
        return false;
    }

    if (const int code = in.getStatusCode(); code != 200) {
        error = "the server answered " + juce::String(code);
        return false;
    }

    auto out = part.createOutputStream(BLOCK);
    if (out == nullptr) {
        error = "the folder can't be written";
        return false;
    }

    const juce::int64 total = in.getTotalLength(); // what the server announced (-1: it didn't say)
    juce::int64 done = 0;                          // what arrived so far
    int lastPercent = -2;                          // the progress reported last (-2: none yet)
    juce::HeapBlock<char> buffer(BLOCK);
    error = "the connection broke off";

    while (!in.isExhausted() && !in.isError() && !isCancelled(cancelled)) {
        const int got = in.read(buffer.get(), BLOCK);
        if (got <= 0)
            break;

        if (!out->write(buffer.get(), (size_t)got)) {
            error = "the disk is full or the folder can't be written";
            return false;
        }

        done += got;

        // progress 0..1, or -1 while the size is unknown
        // Why only when it moved by a whole percent (2026-12-23, Bernd's wish: speed up): the window shows whole
        // percents. Before, every 64 KB drew the window again - for Alfred's 90 MB about 1,400 times instead of 100.
        const double now = total > 0 ? juce::jlimit(0.0, 1.0, (double)done / (double)total) : -1.0;
        const int percent = total > 0 ? (int)(now * 100.0) : -1;
        if (progress && percent != lastPercent) {
            lastPercent = percent;
            progress(now);
        }

        if (total > 0 && done >= total)
            break;
    }

    out->flush();
    out.reset(); // closes the file before its size is checked

    if (in.isError())
        return false;

    // complete = exactly as long as the server said; without a length: big enough to be an installer and not an
    // error page
    return total > 0 ? done == total && part.getSize() == total : done > 100000;
}

bool download(const juce::String& url, const juce::File& target, const std::function<void(double)>& progress,
              const Cancelled& cancelled, juce::String& error) {
    const juce::File part = target.getSiblingFile(target.getFileName() + ".part");

    if (!trustedUrl(url)) {
        error = "not one of our files";
        return false;
    }

    if (!target.getParentDirectory().createDirectory()) {
        error = "the folder can't be written";
        return false;
    }

    part.deleteFile(); // (a left-over from an earlier, broken try)

    const bool whole = receive(url, part, progress, cancelled, error);

    if (isCancelled(cancelled)) {
        part.deleteFile();
        error = "cancelled";
        return false;
    }

    if (!whole) {
        part.deleteFile();
        return false;
    }

    // complete: give it its real name
    target.deleteFile();
    if (!part.moveFileTo(target)) {
        part.deleteFile();
        error = "the file can't be saved";
        return false;
    }

    error.clear();
    return true;
}

} // namespace q
