#pragma once
#include "capture/AudioCaptureCallback.h"
#include "config/AppSettings.h"
#include <atomic>
#include <string>
class PcmRingBuffer; class SpectrumSampleTap;
struct AudioOnlyCaptureRuntime { const AppSettings& settings; PcmRingBuffer& ring; AudioCaptureStats stats; std::atomic<uint64_t>& trackingStartMs; SpectrumSampleTap& spectrumTap; HANDLE stopEvent; std::wstring& activeCaptureDeviceName; std::wstring& activeCaptureAudioDeviceName; std::atomic<LONG>& allocatorFrames; std::atomic<LONG>& allocatorBuffers; };
bool RunAudioOnlyCapture(AudioOnlyCaptureRuntime& runtime);
