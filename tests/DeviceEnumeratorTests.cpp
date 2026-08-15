#include "capture/DeviceEnumerator.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool condition, const char* expression) {
    if (!condition) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}

#define REQUIRE(expression) Require((expression), #expression)

}  // namespace

int wmain() {
    REQUIRE(NormalizedDeviceName(L"AVerMedia GC573-Pro") == L"avermedia gc573 pro");
    REQUIRE(RelatedCaptureAudioScore(L"GC573 Pro Capture", L"GC573 Pro Audio") == 200);
    REQUIRE(RelatedCaptureAudioScore(L"GC573 Pro Capture", L"GC573 Pro Capture") == 1000);
    REQUIRE(RelatedCaptureAudioScore(L"GC573 Pro", L"GC573 Pro Audio") == 800);
    REQUIRE(RelatedCaptureAudioScore(L"GC573 Capture", L"GC573 Audio") == 100);
    REQUIRE(RelatedCaptureAudioScore(L"AVerMedia Capture Video", L"AVerMedia Audio") == 0);
    REQUIRE(RelatedCaptureAudioScore(L"", L"GC573 Audio") == 0);
    REQUIRE(RelatedCaptureAudioScore(L"GC573 Capture", L"") == 0);
    return 0;
}
