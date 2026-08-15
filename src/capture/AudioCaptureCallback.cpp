#include "capture/AudioCaptureCallback.h"

#include "app/AppTypes.h"
#include "audio/PcmRingBuffer.h"

#include <chrono>
#include <algorithm>

namespace {
class AudioCaptureCallback final : public ISampleGrabberCB {
public:
    AudioCaptureCallback(PcmRingBuffer& ring, AudioCaptureStats stats,
                         std::atomic<uint64_t>& trackingStartMs,
                         CaptureAudioFormat format)
        : ring_(ring), stats_(stats), trackingStartMs_(trackingStartMs),
          format_(format) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(ISampleGrabberCB)) {
            *ppv = static_cast<ISampleGrabberCB*>(this); AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++references_; }
    STDMETHODIMP_(ULONG) Release() override { const ULONG count = --references_; if (!count) delete this; return count; }
    STDMETHODIMP SampleCB(double, IMediaSample* sample) override {
        if (!sample) return E_POINTER;
        BYTE* data = nullptr; HRESULT hr = sample->GetPointer(&data);
        if (FAILED(hr) || !data) return hr;
        const long bytes = sample->GetActualDataLength();
        if (bytes <= 0 || format_.blockAlign == 0 ||
            bytes % format_.blockAlign != 0) return S_OK;
        const size_t frameCount = static_cast<size_t>(bytes / format_.blockAlign);
        const uint64_t nowMs = GetTickCount64();
        const bool tracking = nowMs >= trackingStartMs_.load(std::memory_order_acquire);
        if (tracking) {
            uint64_t unset = 0; stats_.monitorStartMs.compare_exchange_strong(unset, nowMs, std::memory_order_release, std::memory_order_relaxed);
            stats_.packetFrames.store(static_cast<UINT32>(frameCount), std::memory_order_release);
        }
        const auto now = std::chrono::steady_clock::now();
        if (hasPrevious_ && tracking) {
            const int64_t interval = std::chrono::duration_cast<std::chrono::microseconds>(now - previous_).count();
            stats_.intervalUs.store(interval, std::memory_order_release);
            stats_.intervalTotalUs.fetch_add(static_cast<uint64_t>((std::max)(int64_t{0}, interval)), std::memory_order_relaxed);
        }
        previous_ = now; hasPrevious_ = true;
        stats_.lastCallbackMs.store(nowMs, std::memory_order_release);
        if (tracking) { stats_.callbacks.fetch_add(1, std::memory_order_relaxed); stats_.frames.fetch_add(frameCount, std::memory_order_relaxed); }
        if (format_.path == CaptureAudioPath::Direct) {
            ring_.Push(reinterpret_cast<const int16_t*>(data), frameCount,
                       tracking, nowMs);
        } else {
            ring_.PushConverted(data, frameCount, format_, tracking, nowMs);
        }
        return S_OK;
    }
    STDMETHODIMP BufferCB(double, BYTE*, long) override { return E_NOTIMPL; }
private:
    std::atomic<ULONG> references_{1}; PcmRingBuffer& ring_; AudioCaptureStats stats_; std::atomic<uint64_t>& trackingStartMs_;
    std::chrono::steady_clock::time_point previous_{}; bool hasPrevious_ = false;
    CaptureAudioFormat format_{};
};
}

ISampleGrabberCB* CreateAudioCaptureCallback(PcmRingBuffer& ring, AudioCaptureStats stats,
                                             std::atomic<uint64_t>& trackingStartMs,
                                             CaptureAudioFormat format) {
    return new AudioCaptureCallback(ring, stats, trackingStartMs, format);
}
