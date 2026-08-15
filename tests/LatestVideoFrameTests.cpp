#include "video/LatestVideoFrame.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool value, const char* expression) {
    if (!value) { std::fprintf(stderr, "Requirement failed: %s\n", expression); std::abort(); }
}
#define REQUIRE(expression) Require((expression), #expression)

class FakeSample final : public IMediaSample {
public:
    STDMETHODIMP QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++references_; }
    STDMETHODIMP_(ULONG) Release() override { return --references_; }
    STDMETHODIMP GetPointer(BYTE**) override { return E_NOTIMPL; }
    STDMETHODIMP_(long) GetSize() override { return 16; }
    STDMETHODIMP GetTime(REFERENCE_TIME*, REFERENCE_TIME*) override { return E_NOTIMPL; }
    STDMETHODIMP SetTime(REFERENCE_TIME*, REFERENCE_TIME*) override { return E_NOTIMPL; }
    STDMETHODIMP IsSyncPoint() override { return S_OK; }
    STDMETHODIMP SetSyncPoint(BOOL) override { return S_OK; }
    STDMETHODIMP IsPreroll() override { return S_FALSE; }
    STDMETHODIMP SetPreroll(BOOL) override { return S_OK; }
    STDMETHODIMP_(long) GetActualDataLength() override { return 16; }
    STDMETHODIMP SetActualDataLength(long) override { return S_OK; }
    STDMETHODIMP GetMediaType(AM_MEDIA_TYPE**) override { return S_FALSE; }
    STDMETHODIMP SetMediaType(AM_MEDIA_TYPE*) override { return S_OK; }
    STDMETHODIMP IsDiscontinuity() override { return S_FALSE; }
    STDMETHODIMP SetDiscontinuity(BOOL) override { return S_OK; }
    STDMETHODIMP GetMediaTime(LONGLONG*, LONGLONG*) override { return E_NOTIMPL; }
    STDMETHODIMP SetMediaTime(LONGLONG*, LONGLONG*) override { return E_NOTIMPL; }
    ULONG References() const { return references_.load(); }
private: std::atomic<ULONG> references_{1};
};

void TestReplaceKeepsOnlyNewestSample() {
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<uint64_t> captured{0}, replaced{0};
    LatestVideoFrame frame(0, ready, captured, replaced);
    FakeSample first, second;
    frame.Replace(&first, true);
    frame.Replace(&second, true);
    int64_t arrival = 0;
    IMediaSample* taken = frame.Take(arrival);
    REQUIRE(taken == &second);
    REQUIRE(first.References() == 1);
    REQUIRE(second.References() == 2);
    REQUIRE(captured.load() == 2);
    REQUIRE(replaced.load() == 1);
    taken->Release();
    REQUIRE(frame.Take(arrival) == nullptr);
    CloseHandle(ready);
}
}
int wmain() { TestReplaceKeepsOnlyNewestSample(); return 0; }
