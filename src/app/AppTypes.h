#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

constexpr wchar_t kCaptureName[] = L"AVerMedia HD Capture GC573 1";
constexpr wchar_t kAudioPinName[] = L"Audio";
constexpr wchar_t kVideoPinName[] = L"Video";

constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;
constexpr int kBitsPerSample = 16;
constexpr wchar_t kAppVersionLabel[] = L"v1.1.0-alpha";
constexpr int kRecommendedCaptureBufferMs = 20;
constexpr int kMaximumVolumePercent = 200;
constexpr int kRecommendedWasapiBufferMs = 20;
constexpr int kLowestPcmQueueMs = 10;
constexpr int kRelativeScaleUnit = 1'000'000;
inline constexpr int kWasapiBufferOptionsMs[] = {5, 10, 15, 20, 30, 40};
inline constexpr int kPcmQueueOptionsMs[] = {10, 15, 20, 30};

enum class AudioMode { WasapiShared, WasapiExclusive };
enum class RunMode { VideoAndAudio, AudioOnly };
enum class AudioChannelMode { Stereo, Mono, LeftToBoth, RightToBoth, Swap };
enum class AudioMixerTheme { Light, Dark };
enum class DriftCorrectionMode { Off, Resample };
enum class VolumeHudPosition { TopLeft, TopRight, BottomLeft, BottomRight };
enum class VideoPreset { R1920x1080, R2560x1440, R3840x2160 };
enum class PresentationMode { AllowTearing, VSync };
enum class ScalingMode { Smooth, Sharp };
enum class VideoPixelFormat { Auto, Nv12, Yuy2, Mjpeg };
enum class TransientHudContent { Volume, OneToOne, OneToOneUnavailable };
enum class UiLanguage { Auto, Korean, English };
enum class InternalCaptureAudioState { Checking, Available, SeparateDeviceNeeded, Unknown };

struct CaptureDeviceInfo { std::wstring id; std::wstring name; };
struct AudioEndpointInfo { std::wstring id; std::wstring name; bool isDefault = false; };
struct PixelFormatSupport { VideoPixelFormat format = VideoPixelFormat::Auto; int selectedFps = 0; };
struct InternalCaptureAudioProbe {
    InternalCaptureAudioState state = InternalCaptureAudioState::Checking;
    HRESULT result = S_OK;
};

struct VideoPresetInfo {
    VideoPreset preset;
    int width;
    int height;
    int framerate;
    const wchar_t* label;
};

inline constexpr VideoPresetInfo kVideoPresets[] = {
    {VideoPreset::R1920x1080, 1920, 1080, 120, L"1920 x 1080"},
    {VideoPreset::R2560x1440, 2560, 1440, 120, L"2560 x 1440"},
    {VideoPreset::R3840x2160, 3840, 2160, 60, L"3840 x 2160"},
};
