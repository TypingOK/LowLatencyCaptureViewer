#pragma once

#include "audio/PcmRingBuffer.h"
#include "config/AppSettings.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

extern AppSettings g_settings;
extern std::atomic<bool> g_running;
extern std::atomic<UINT32> g_audioActualBufferFrames, g_audioWasapiPaddingFrames, g_audioCapturePacketFrames, g_audioRingFrames, g_audioResamplerFrames, g_audioMinimumPreRenderFrames, g_audioQueueTargetFrames;
extern std::atomic<int> g_audioResamplePpm, g_volumePercent;
extern std::atomic<bool> g_backgroundAudioMuted;
extern std::atomic<uint64_t> g_audioResampledOutputFrames, g_audioUnderrunFrames, g_audioLastUnderrunMs, g_audioLastCaptureCallbackMs, g_audioLatePacketUnderruns, g_audioResamplerUnderruns, g_defaultAudioEndpointGeneration, g_underruns;
extern PcmRingBuffer g_ring;
bool AudioTrackingActive();
void SetActiveAudioOutputName(const std::wstring& name);
