#pragma once
#include "capture/AudioCaptureCallback.h"
#include "config/AppSettings.h"
#include <atomic>
#include <string>
struct ExactPcmProbeResult {
  bool available = false;
  HRESULT result = E_FAIL;
  std::wstring deviceName;
};
ExactPcmProbeResult
ProbeExactCapturePcm(const std::wstring &captureDeviceId,
                     const std::wstring &captureAudioDeviceId);
class PcmRingBuffer;
class SpectrumSampleTap;
struct AudioOnlyCaptureRuntime {
  const AppSettings &settings;
  PcmRingBuffer &ring;
  AudioCaptureStats stats;
  std::atomic<uint64_t> &trackingStartMs;
  SpectrumSampleTap &spectrumTap;
  HANDLE stopEvent;
  std::wstring &activeCaptureDeviceName;
  std::wstring &activeCaptureAudioDeviceName;
  std::atomic<LONG> &allocatorFrames;
  std::atomic<LONG> &allocatorBuffers;
};
void AssignAudioOnlyCaptureNames(bool separateAudioDevice,
                                 const std::wstring &sourceName,
                                 std::wstring &captureDeviceName,
                                 std::wstring &captureAudioDeviceName);
bool RunAudioOnlyCapture(AudioOnlyCaptureRuntime &runtime);
