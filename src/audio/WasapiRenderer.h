#pragma once

#include "config/AppSettings.h"
#include "audio/AudioRuntimeContext.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

struct AudioMixSnapshot;

class WasapiRenderer {
public:
    explicit WasapiRenderer(AudioRuntimeContext context);
    ~WasapiRenderer();
    WasapiRenderer(const WasapiRenderer&) = delete;
    WasapiRenderer& operator=(const WasapiRenderer&) = delete;

    bool Start(const AppSettings& settings);
    void Stop();
    void SetVolume(int percent);
    void SetBackgroundMuted(bool muted);
    void SetInitialEndpointName(std::wstring name);
    std::wstring ActiveEndpointName() const;
    uint64_t ActiveEndpointGeneration() const noexcept;

private:
    void ThreadMain();
    bool RunWasapi(bool reinitializingEndpoint);
    double TargetVolumeGain(const AudioMixSnapshot& controls) const;
    void SetActiveEndpointName(std::wstring name);

    AppSettings settings_{};
    AudioRuntimeContext context_;
    std::atomic<bool> running_{false};
    std::atomic<int> volumePercent_{100};
    std::atomic<bool> backgroundMuted_{false};
    HANDLE stopEvent_ = nullptr;
    std::thread thread_;
    mutable std::mutex endpointNameMutex_;
    std::wstring activeEndpointName_ = L"Windows 기본 장치";
    std::atomic<uint64_t> endpointNameGeneration_{0};
};
