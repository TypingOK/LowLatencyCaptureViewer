#pragma once

#include "app/AppTypes.h"
#include "audio/AudioLatencyStats.h"
#include "audio/AudioMeterState.h"
#include "audio/AudioMixer.h"
#include "audio/PcmRingBuffer.h"
#include "audio/SpectrumAnalyzer.h"
#include "config/AppSettings.h"
#include "ui/ViewerWindowState.h"

#include <atomic>
#include <mutex>
#include <string>

class WasapiRenderer;

class OwnedManualResetEvent {
public:
  ~OwnedManualResetEvent() {
    if (handle_)
      CloseHandle(handle_);
  }
  bool Ensure() {
    if (!handle_)
      handle_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return handle_ != nullptr;
  }
  void Reset() noexcept {
    if (handle_)
      ResetEvent(handle_);
  }
  void Signal() noexcept {
    if (handle_)
      SetEvent(handle_);
  }
  HANDLE get() const noexcept { return handle_; }
  OwnedManualResetEvent() = default;
  OwnedManualResetEvent(const OwnedManualResetEvent &) = delete;
  OwnedManualResetEvent &operator=(const OwnedManualResetEvent &) = delete;

private:
  HANDLE handle_ = nullptr;
};

struct ApplicationState {
  AppSettings settings{};
  HWND videoHost = nullptr;
  ViewerWindowState viewerWindow{};
  std::atomic<bool> running{true};
  std::atomic<bool> restartToSettings{false};
  std::atomic<uint64_t> videoCapturedFrames{0};
  std::atomic<uint64_t> videoPresentedFrames{0};
  std::atomic<uint64_t> videoReplacedFrames{0};
  std::atomic<int64_t> videoAppLatencyUs{-1};
  std::atomic<UINT32> videoStride{0};
  std::atomic<int> videoConfiguredFps{0};
  std::atomic<bool> videoTearing{false};
  std::atomic<bool> directVideoActive{false};
  std::atomic<HRESULT> captureFailureHr{S_OK};
  std::atomic<UINT32> audioActualBufferFrames{0};
  std::atomic<UINT32> audioWasapiPaddingFrames{0};
  std::atomic<UINT32> audioCapturePacketFrames{0};
  std::atomic<int64_t> audioCaptureIntervalUs{0};
  std::atomic<LONG> audioCaptureAllocatorFrames{0};
  std::atomic<LONG> audioCaptureAllocatorBuffers{0};
  std::atomic<UINT32> audioRingFrames{0};
  std::atomic<UINT32> audioResamplerFrames{0};
  std::atomic<int> audioResamplePpm{0};
  std::atomic<uint64_t> audioResampledOutputFrames{0};
  std::atomic<uint64_t> audioCaptureCallbacks{0};
  std::atomic<uint64_t> audioCaptureFrames{0};
  std::atomic<uint64_t> audioCaptureIntervalTotalUs{0};
  std::atomic<uint64_t> audioUnderrunFrames{0};
  std::atomic<uint64_t> audioOverrunFrames{0};
  std::atomic<uint64_t> audioMonitorStartMs{0};
  std::atomic<uint64_t> audioLastUnderrunMs{0};
  std::atomic<uint64_t> audioLastOverrunMs{0};
  std::atomic<uint64_t> audioLastCaptureCallbackMs{0};
  std::atomic<uint64_t> audioLatePacketUnderruns{0};
  std::atomic<uint64_t> audioResamplerUnderruns{0};
  std::atomic<UINT32> audioMinimumPreRenderFrames{UINT32_MAX};
  std::atomic<UINT32> audioQueueTargetFrames{0};
  std::atomic<int> volumePercent{100};
  std::atomic<bool> backgroundAudioMuted{false};
  std::atomic<uint64_t> volumeHudUntilMs{0};
  std::atomic<TransientHudContent> transientHudContent{
      TransientHudContent::Volume};
  std::atomic<bool> fullscreen{false};
  std::atomic<uint64_t> outputConfigurationGeneration{0};
  std::atomic<uint64_t> overlayGeneration{1};
  std::atomic<uint64_t> overlayRenderedFrames{0};
  std::atomic<double> osdInputFps{0.0};
  std::atomic<double> osdPresentFps{0.0};
  std::atomic<bool> osdVisible{false};
  std::atomic<uint64_t> osdTrackingStartMs{UINT64_MAX};
  std::atomic<uint64_t> audioTrackingStartMs{UINT64_MAX};
  std::atomic<bool> captureAudioAvailable{true};
  std::wstring activeCaptureDeviceName{kCaptureName};
  std::wstring activeCaptureAudioDeviceName;
  std::wstring activeAudioOutputName{L"Windows 기본 장치"};
  std::atomic<int> activePixelFormat{static_cast<int>(VideoPixelFormat::Nv12)};
  std::atomic<uint64_t> defaultAudioEndpointGeneration{0};
  std::mutex activeAudioOutputMutex;
  WasapiRenderer *activeWasapiRenderer = nullptr;
  PcmRingBuffer ring{24000, audioRingFrames, audioOverrunFrames,
                     audioLastOverrunMs};
  std::atomic<uint64_t> underruns{0};
  AudioMixControls audioMixControls{};
  std::atomic<uint64_t> audioClippedFrames{0};
  AudioLatencyStats audioLatencyStats{};
  AudioMeterState audioMeters{};
  SpectrumSampleTap spectrumTap{};
  OwnedManualResetEvent audioOnlyStopEvent{};
};
