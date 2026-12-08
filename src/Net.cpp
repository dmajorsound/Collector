// See Net.h. The download is the one from Ahh! and OLAAF (UpdateCheck.cpp), made into a plain function.
#include "Net.h"
#include "Util.h"

namespace q {

static std::atomic<juce::int64> limitEnds { 0 };
juce::int64 githubLimitEnds() { return limitEnds.load(); }

static juce::String userAgent() { return "User-Agent: Collector/" Q_VERSION_FULL " (dmajorsound)\r\n"; }

bool httpGetData(const juce::String& url, juce::MemoryBlock& data, int& status, int timeoutMs, const Cancelled& cancelled, int maxBytes) {
    status = 0;
    data.reset();
    if (!trustedUrl(url) && !url.startsWith("https://api.github.com/repos/dmajorsound/")) return false;
    juce::WebInputStream in(juce::URL(url), false);
    in.withExtraHeaders("Accept: application/vnd.github+json\r\n" + userAgent())
      .withConnectionTimeout(timeoutMs)
      .withNumRedirectsToFollow(5);
    if (!in.connect(nullptr)) return false;
    status = in.getStatusCode();
    if (status == 403 || status == 429) {
        // GitHub's request limit: remember when it ends ("X-RateLimit-Reset", seconds since 1970)
        const auto h = in.getResponseHeaders();
        for (auto& k : h.getAllKeys())
            if (k.equalsIgnoreCase("X-RateLimit-Reset")) limitEnds.store(h[k].getLargeIntValue());
    }
    if (status != 200) return false;
    juce::MemoryOutputStream out;
    const double until = juce::Time::getMillisecondCounterHiRes() + timeoutMs * 2.0;
    while (!in.isExhausted() && (int)out.getDataSize() < maxBytes) {
        if (cancelled && cancelled()) return false;
        char buf[8192];
        const int n = in.read(buf, (int)sizeof(buf));
        if (n <= 0) break;
        out.write(buf, (size_t)n);
        if (juce::Time::getMillisecondCounterHiRes() > until) return false;
    }
    if (in.isError()) return false;
    data = out.getMemoryBlock();
    return true;
}

bool httpGet(const juce::String& url, juce::String& body, int& status, int timeoutMs, const Cancelled& cancelled, int maxBytes) {
    juce::MemoryBlock mb;
    body.clear();
    if (!httpGetData(url, mb, status, timeoutMs, cancelled, maxBytes)) return false;
    body = mb.toString();
    return true;
}

bool download(const juce::String& url, const juce::File& target, const std::function<void(double)>& progress,
              const Cancelled& cancelled, juce::String& error) {
    const juce::File part = target.getSiblingFile(target.getFileName() + ".part");
    error = "no connection";
    if (!trustedUrl(url)) { error = "not one of our files"; return false; }
    if (!target.getParentDirectory().createDirectory()) { error = "the folder can't be written"; return false; }
    part.deleteFile();
    juce::int64 total = -1, done = 0;
    bool whole = false;
    {
        juce::WebInputStream in(juce::URL(url), false);
        in.withExtraHeaders(userAgent())
          .withConnectionTimeout(30000)      // also: gives up when nothing arrives for 30 s
          .withNumRedirectsToFollow(5);      // GitHub hands the file out from objects.githubusercontent.com
        if (!(cancelled && cancelled()) && in.connect(nullptr)) {
            const int code = in.getStatusCode();
            if (code != 200) error = "the server answered " + juce::String(code);
            else if (auto out = part.createOutputStream(0x10000)) {
                total = in.getTotalLength();
                juce::HeapBlock<char> buf(0x10000);
                error = "the connection broke off";
                while (!in.isExhausted() && !in.isError()) {
                    if (cancelled && cancelled()) break;
                    const int n = in.read(buf.get(), 0x10000);
                    if (n <= 0) break;
                    if (!out->write(buf.get(), (size_t)n)) { error = "the disk is full or the folder can't be written"; done = -1; break; }
                    done += n;
                    if (progress) progress(total > 0 ? juce::jlimit(0.0, 1.0, (double)done / (double)total) : -1.0);
                    if (total > 0 && done >= total) break;
                }
                out->flush();
                out.reset();
                // whole: exactly as long as the server said (without a length: an installer, not an error page)
                whole = done > 0 && !in.isError() && (total > 0 ? done == total && part.getSize() == total : done > 100000);
            } else error = "the folder can't be written";
        }
    }
    if (cancelled && cancelled()) { part.deleteFile(); error = "cancelled"; return false; }
    if (!whole) { part.deleteFile(); return false; }
    target.deleteFile();
    if (!part.moveFileTo(target)) { part.deleteFile(); error = "the file can't be saved"; return false; }
    error.clear();
    return true;
}

} // namespace q
