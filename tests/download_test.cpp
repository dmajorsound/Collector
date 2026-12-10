// =====================================================================================================================
//  download_test.cpp - q_download_test <release file address> <folder>
//
//  Run by the GitHub build on macOS and Windows: downloads a tool installer that is already released, with exactly
//  the download code Collector uses (Net.cpp), and checks that it arrived whole. If this fails, nothing is published.
// =====================================================================================================================

#include "Net.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: q_download_test <url> <folder>\n");
        return 2;
    }
    const juce::String url = juce::String::fromUTF8(argv[1]);
    const juce::File target =
        juce::File(juce::String::fromUTF8(argv[2])).getChildFile(url.fromLastOccurrenceOf("/", false, false));
    juce::String err;
    double last = 0;
    const bool ok = q::download(url, target, [&last](double p) { last = p; }, {}, err);
    if (!ok) {
        std::fprintf(stderr, "download failed: %s\n", err.toRawUTF8());
        return 1;
    }
    const long long size = (long long)target.getSize();
    std::printf("downloaded %s (%lld bytes, progress %.2f)\n", target.getFullPathName().toRawUTF8(), size, last);
    if (target.getSiblingFile(target.getFileName() + ".part").exists()) {
        std::fprintf(stderr, "the .part file is still there\n");
        return 1;
    }
    return size > 500000 ? 0 : 1; // an installer, not an error page
}
