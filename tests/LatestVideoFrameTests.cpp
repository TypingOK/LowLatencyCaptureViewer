#include "video/LatestVideoFrame.h"
#include "capture/VideoCaptureCallback.h"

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
    explicit FakeSample(long length = 16) : length_(length) {}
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
    STDMETHODIMP_(long) GetActualDataLength() override { return length_; }
    STDMETHODIMP SetActualDataLength(long) override { return S_OK; }
    STDMETHODIMP GetMediaType(AM_MEDIA_TYPE**) override { return S_FALSE; }
    STDMETHODIMP SetMediaType(AM_MEDIA_TYPE*) override { return S_OK; }
    STDMETHODIMP IsDiscontinuity() override { return S_FALSE; }
    STDMETHODIMP SetDiscontinuity(BOOL) override { return S_OK; }
    STDMETHODIMP GetMediaTime(LONGLONG*, LONGLONG*) override { return E_NOTIMPL; }
    STDMETHODIMP SetMediaTime(LONGLONG*, LONGLONG*) override { return E_NOTIMPL; }
    ULONG References() const { return references_.load(); }
private:
    std::atomic<ULONG> references_{1};
    long length_ = 16;
};

bool TrackingDisabled() { return false; }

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

void TestCallbackPreservesWarmupStatisticsGate() {
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<uint64_t> captured{0}, replaced{0};
    LatestVideoFrame frame(0, ready, captured, replaced);
    ISampleGrabberCB* callback =
        CreateVideoCaptureCallback(frame, &TrackingDisabled);
    FakeSample first, second;
    REQUIRE(SUCCEEDED(callback->SampleCB(0.0, &first)));
    REQUIRE(SUCCEEDED(callback->SampleCB(0.0, &second)));
    REQUIRE(captured.load() == 0);
    REQUIRE(replaced.load() == 0);
    callback->Release();
    frame.Clear();
    CloseHandle(ready);
}

void TestRejectsUndersizedSamplesWithoutSignaling() {
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<uint64_t> captured{0}, replaced{0};
    LatestVideoFrame frame(32, ready, captured, replaced);
    FakeSample undersized(16);
    frame.Replace(&undersized, true);
    REQUIRE(WaitForSingleObject(ready, 0) == WAIT_TIMEOUT);
    REQUIRE(undersized.References() == 1);
    REQUIRE(captured.load() == 0);
    int64_t arrival = 0;
    REQUIRE(frame.Take(arrival) == nullptr);
    CloseHandle(ready);
}

void TestClearReleasesOwnedSample() {
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<uint64_t> captured{0}, replaced{0};
    LatestVideoFrame frame(0, ready, captured, replaced);
    FakeSample sample;
    frame.Replace(&sample, false);
    REQUIRE(WaitForSingleObject(ready, 0) == WAIT_OBJECT_0);
    REQUIRE(sample.References() == 2);
    frame.Clear();
    REQUIRE(sample.References() == 1);
    int64_t arrival = 0;
    REQUIRE(frame.Take(arrival) == nullptr);
    CloseHandle(ready);
}
}
int wmain() {
    TestReplaceKeepsOnlyNewestSample();
    TestCallbackPreservesWarmupStatisticsGate();
    TestRejectsUndersizedSamplesWithoutSignaling();
    TestClearReleasesOwnedSample();
    return 0;
}
