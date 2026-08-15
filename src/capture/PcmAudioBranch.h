#pragma once

#include "capture/AudioCaptureCallback.h"

#include <atomic>

class PcmRingBuffer;
class SpectrumSampleTap;

struct PcmAudioBranchConfig {
    PcmRingBuffer& ring;
    AudioCaptureStats stats;
    std::atomic<uint64_t>& trackingStartMs;
    SpectrumSampleTap* spectrumTap = nullptr;
    std::atomic<LONG>& allocatorFrames;
    std::atomic<LONG>& allocatorBuffers;
};

bool IsExactCapturePcmFormat(const WAVEFORMATEX& format) noexcept;
bool IsExactCapturePcmMediaType(const AM_MEDIA_TYPE& type) noexcept;

class PcmAudioBranch {
public:
    ~PcmAudioBranch();
    PcmAudioBranch() = default;
    PcmAudioBranch(const PcmAudioBranch&) = delete;
    PcmAudioBranch& operator=(const PcmAudioBranch&) = delete;
    HRESULT Connect(IGraphBuilder& graph, IPin& sourcePin, const PcmAudioBranchConfig& config);
    void DetachCallback() noexcept;
    void ReleaseGraphReferences() noexcept;
    void ReleaseCallback() noexcept;
    void Reset() noexcept;
private:
    IBaseFilter* grabberFilter_ = nullptr;
    ISampleGrabber* grabber_ = nullptr;
    IBaseFilter* nullRenderer_ = nullptr;
    IPin* grabberIn_ = nullptr;
    IPin* grabberOut_ = nullptr;
    IPin* nullIn_ = nullptr;
    ISampleGrabberCB* callback_ = nullptr;
};
