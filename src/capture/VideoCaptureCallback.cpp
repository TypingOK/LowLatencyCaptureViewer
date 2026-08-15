#include "capture/VideoCaptureCallback.h"
#include "video/LatestVideoFrame.h"

#include <atomic>

namespace {
class VideoCaptureCallback final : public ISampleGrabberCB {
public:
    VideoCaptureCallback(
        LatestVideoFrame& frame,
        VideoStatisticsTrackingPredicate statisticsTrackingActive)
        : frame_(frame), statisticsTrackingActive_(statisticsTrackingActive) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** output) override {
        if (!output) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(ISampleGrabberCB)) { *output = static_cast<ISampleGrabberCB*>(this); AddRef(); return S_OK; }
        *output = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++references_; }
    STDMETHODIMP_(ULONG) Release() override { const ULONG count = --references_; if (!count) delete this; return count; }
    STDMETHODIMP SampleCB(double, IMediaSample* sample) override {
        if (sample && !surfaceCapabilityProbed_.exchange(true, std::memory_order_acq_rel)) {
            IMediaSample2Config* configuration = nullptr; IUnknown* surface = nullptr;
            const HRESULT configurationHr = sample->QueryInterface(IID_PPV_ARGS(&configuration));
            const HRESULT surfaceHr = SUCCEEDED(configurationHr) ? configuration->GetSurface(&surface) : configurationHr;
            fwprintf(stderr, L"[video] DirectShow VRAM sample surface: %s (interface 0x%08X, surface 0x%08X)\n", SUCCEEDED(surfaceHr) && surface ? L"available" : L"not available", static_cast<unsigned>(configurationHr), static_cast<unsigned>(surfaceHr));
            if (surface) surface->Release(); if (configuration) configuration->Release();
        }
        frame_.Replace(sample, statisticsTrackingActive_ &&
                                   statisticsTrackingActive_());
        return S_OK;
    }
    STDMETHODIMP BufferCB(double, BYTE*, long) override { return E_NOTIMPL; }
private:
    std::atomic<ULONG> references_{1};
    std::atomic<bool> surfaceCapabilityProbed_{false};
    LatestVideoFrame& frame_;
    VideoStatisticsTrackingPredicate statisticsTrackingActive_ = nullptr;
};
}
ISampleGrabberCB* CreateVideoCaptureCallback(
    LatestVideoFrame& frame,
    VideoStatisticsTrackingPredicate statisticsTrackingActive) {
    return new VideoCaptureCallback(frame, statisticsTrackingActive);
}
