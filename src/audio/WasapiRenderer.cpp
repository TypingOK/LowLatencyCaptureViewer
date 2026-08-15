#include "audio/WasapiRenderer.h"
#include "audio/AudioRuntimeContext.h"
#include "audio/AudioEndpointEnumerator.h"
#include "audio/DefaultEndpointWatcher.h"
#include "audio/DriftResampler.h"
#include "audio/AudioLatencyStats.h"
#include "audio/AudioMixer.h"
#include "audio/AudioMeterState.h"
#include "diagnostics/Logger.h"
#include <audioclient.h>
#include <avrt.h>
#include <algorithm>
#include <cmath>
#include <climits>
#include <cstdio>
#include <cstring>
#include <vector>
template <class T> void SafeRelease(T*& value) { if (value) { value->Release(); value = nullptr; } }
WAVEFORMATEX PcmOutputFormat() { WAVEFORMATEX format{}; format.wFormatTag=WAVE_FORMAT_PCM; format.nChannels=kChannels; format.nSamplesPerSec=kSampleRate; format.wBitsPerSample=kBitsPerSample; format.nBlockAlign=format.nChannels*format.wBitsPerSample/8; format.nAvgBytesPerSec=format.nSamplesPerSec*format.nBlockAlign; return format; }
double WasapiRenderer::TargetVolumeGain(const AudioMixSnapshot& controls) const {
    if (backgroundMuted_.load(std::memory_order_acquire)) return 0.0;
    return controls.masterPercent / 100.0;
}

bool WasapiRenderer::RunWasapi(bool reinitializingEndpoint) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        LogHr(L"CoInitializeEx(audio render)", hr);
        return false;
    }

    const bool exclusive = settings_.audioMode == AudioMode::WasapiExclusive;
    const bool followDefault = settings_.audioOutputDeviceId.empty();
    uint64_t watchedDefaultGeneration =
        context_.defaultEndpointGeneration.load(std::memory_order_acquire);
    IMMDeviceEnumerator* en = nullptr;
    IMMDevice* dev = nullptr;
    IAudioClient* client = nullptr;
    IAudioClient3* client3 = nullptr;
    IAudioRenderClient* render = nullptr;
    DefaultEndpointWatcher* endpointNotification = nullptr;
    bool notificationRegistered = false;
    bool restartForDefaultChange = false;
    HANDLE eventHandle = nullptr;

    DWORD taskIndex = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

    do {
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&en));
        if (FAILED(hr)) { LogHr(L"CoCreateInstance(MMDeviceEnumerator)", hr); break; }

        if (followDefault) {
            endpointNotification = new DefaultEndpointWatcher(
                context_.defaultEndpointGeneration);
            hr = en->RegisterEndpointNotificationCallback(
                endpointNotification);
            if (SUCCEEDED(hr)) {
                notificationRegistered = true;
                watchedDefaultGeneration =
                    context_.defaultEndpointGeneration.load(
                        std::memory_order_acquire);
            } else {
                LogHr(L"RegisterEndpointNotificationCallback", hr);
                endpointNotification->Release();
                endpointNotification = nullptr;
            }
        }

        hr = GetConfiguredAudioEndpoint(
            en, settings_.audioOutputDeviceId, &dev);
        if (FAILED(hr)) { LogHr(L"GetConfiguredAudioEndpoint", hr); break; }
        std::wstring outputName = AudioEndpointFriendlyName(dev);
        if (outputName.empty()) {
            outputName = ActiveEndpointName();
        }
        fwprintf(stderr, L"[audio] output endpoint: %s%s\n",
                 outputName.c_str(),
                 followDefault ? L" (following Windows default)" : L"");
        SetActiveEndpointName(outputName);

        hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                           reinterpret_cast<void**>(&client));
        if (FAILED(hr)) { LogHr(L"Activate(IAudioClient)", hr); break; }

        WAVEFORMATEX wf = PcmOutputFormat();

        WAVEFORMATEX* closest = nullptr;
        const AUDCLNT_SHAREMODE shareMode = exclusive
                                                 ? AUDCLNT_SHAREMODE_EXCLUSIVE
                                                 : AUDCLNT_SHAREMODE_SHARED;
        hr = client->IsFormatSupported(shareMode, &wf, &closest);
        if (exclusive) {
            if (closest) CoTaskMemFree(closest);
            if (hr != S_OK) {
                LogHr(L"IAudioClient::IsFormatSupported(exclusive)", hr);
                break;
            }
        } else if (FAILED(hr)) {
            // Shared mode can still accept the requested PCM format through
            // the Windows Audio Engine's built-in converter.
            if (closest) CoTaskMemFree(closest);
            LogHr(L"IAudioClient::IsFormatSupported(shared)", hr);
            break;
        } else if (closest) {
            CoTaskMemFree(closest);
        }

        bool usingAudioClient3 = false;
        UINT32 selectedSharedPeriodFrames = 0;
        if (!exclusive) {
            AudioClient3Support support{};
            hr = client->QueryInterface(IID_PPV_ARGS(&client3));
            if (SUCCEEDED(hr)) {
                AudioClientProperties properties{};
                properties.cbSize = sizeof(properties);
                properties.eCategory = AudioCategory_Media;
                hr = client3->SetClientProperties(&properties);
            }
            if (SUCCEEDED(hr)) {
                hr = client3->GetSharedModeEnginePeriod(
                    &wf, &support.defaultFrames, &support.fundamentalFrames,
                    &support.minimumFrames, &support.maximumFrames);
                support.supported = SUCCEEDED(hr);
            }
            if (support.supported) {
                UINT32 requestedFrames = settings_.wasapiSharedPeriodFrames;
                if (requestedFrames == 0) {
                    requestedFrames = static_cast<UINT32>(
                        settings_.wasapiBufferMs * kSampleRate / 1000);
                }
                selectedSharedPeriodFrames =
                    ClosestSupportedSharedPeriod(requestedFrames, support);
                hr = client3->InitializeSharedAudioStream(
                    AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                    selectedSharedPeriodFrames, &wf, nullptr);
                if (SUCCEEDED(hr)) {
                    usingAudioClient3 = true;
                    fwprintf(stderr,
                             L"[audio] IAudioClient3 shared period: %u frames "
                             L"(%.2f ms)\n",
                             selectedSharedPeriodFrames,
                             1000.0 * selectedSharedPeriodFrames / kSampleRate);
                } else {
                    LogHr(L"IAudioClient3::InitializeSharedAudioStream", hr);
                }
            } else {
                fwprintf(stderr,
                         L"[audio] IAudioClient3 unavailable for this format; "
                         L"using classic Shared mode.\n");
            }

            if (!usingAudioClient3) {
                // A failed Initialize call can leave an audio client unusable.
                // Reactivate it before falling back to classic Shared mode.
                SafeRelease(client3);
                SafeRelease(client);
                hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER,
                                   nullptr,
                                   reinterpret_cast<void**>(&client));
                if (FAILED(hr)) {
                    LogHr(L"Activate(IAudioClient fallback)", hr);
                    break;
                }
                const REFERENCE_TIME hns =
                    static_cast<REFERENCE_TIME>(settings_.wasapiBufferMs) *
                    10'000;
                hr = client->Initialize(
                    AUDCLNT_SHAREMODE_SHARED,
                    AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                    hns, 0, &wf, nullptr);
                if (FAILED(hr)) {
                    LogHr(L"IAudioClient::Initialize(shared fallback/event)",
                          hr);
                    break;
                }
                fwprintf(stderr,
                         L"[audio] classic WASAPI Shared fallback active.\n");
            }
        } else {
            const REFERENCE_TIME hns =
                static_cast<REFERENCE_TIME>(settings_.wasapiBufferMs) * 10'000;
            hr = client->Initialize(
                AUDCLNT_SHAREMODE_EXCLUSIVE,
                AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                hns, hns, &wf, nullptr);
            if (FAILED(hr)) {
                LogHr(L"IAudioClient::Initialize(exclusive/event)", hr);
                break;
            }
        }

        eventHandle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!eventHandle) {
            fwprintf(stderr, L"CreateEvent failed.\n");
            break;
        }

        hr = client->SetEventHandle(eventHandle);
        if (FAILED(hr)) { LogHr(L"SetEventHandle", hr); break; }

        hr = client->GetService(IID_PPV_ARGS(&render));
        if (FAILED(hr)) { LogHr(L"GetService(IAudioRenderClient)", hr); break; }

        UINT32 bufferFrames = 0;
        hr = client->GetBufferSize(&bufferFrames);
        if (FAILED(hr)) { LogHr(L"GetBufferSize", hr); break; }
        context_.actualBufferFrames.store(bufferFrames,
                                        std::memory_order_release);

        fwprintf(stderr, L"[audio] WASAPI %s buffer: %u frames (%.2f ms)\n",
                  exclusive ? L"exclusive" : L"shared", bufferFrames,
                  1000.0 * bufferFrames / kSampleRate);
        if (exclusive || !usingAudioClient3) {
            fwprintf(stderr, L"[audio] requested WASAPI buffer: %d ms\n",
                     settings_.wasapiBufferMs);
        }

        BYTE* p = nullptr;
        hr = render->GetBuffer(bufferFrames, &p);
        if (FAILED(hr)) { LogHr(L"GetBuffer(prime)", hr); break; }
        memset(p, 0, static_cast<size_t>(bufferFrames) * wf.nBlockAlign);
        render->ReleaseBuffer(bufferFrames, 0);

        if (reinitializingEndpoint) {
            // Capture remains live while a new WASAPI client is constructed.
            // Drop everything accumulated during that construction immediately
            // before Start, otherwise every switch permanently adds that setup
            // time to the live audio delay.
            context_.ring.Clear();
            context_.resamplerFrames.store(0, std::memory_order_release);
            context_.minimumPreRenderFrames.store(UINT32_MAX,
                                                std::memory_order_release);
            fwprintf(stderr,
                     L"[audio] endpoint switch: discarded setup backlog "
                     L"immediately before Start.\n");
        }

        hr = client->Start();
        if (FAILED(hr)) { LogHr(L"IAudioClient::Start", hr); break; }
        context_.latencyStats.RequestReset(GetTickCount64(), 2000);

        fwprintf(stderr, L"[audio] WASAPI %s render running.\n",
                  exclusive ? L"exclusive" : L"shared");
        fwprintf(stderr, L"[audio] clock-drift correction: %s\n",
                 settings_.driftCorrection ==
                         DriftCorrectionMode::Resample
                     ? L"16-tap windowed-sinc resampling (+/-1000 ppm)"
                     : L"off (unaltered PCM samples)");

        std::vector<int16_t> temp(static_cast<size_t>(bufferFrames) * kChannels);
        DriftResampler driftResampler(context_.ring, context_.resamplerFrames);
        double filteredQueuedFrames = -1.0;
        double correctionPpm = 0.0;
        double currentVolumeGain = TargetVolumeGain(context_.mixControls.Load());
        bool audioStarted = false;
        const UINT32 queueTargetFrames = static_cast<UINT32>(
            settings_.pcmQueueTargetMs * kSampleRate / 1000);
        context_.queueTargetFrames.store(queueTargetFrames,
                                       std::memory_order_release);
        while (running_.load(std::memory_order_acquire)) {
            if (followDefault && notificationRegistered &&
                context_.defaultEndpointGeneration.load(
                    std::memory_order_acquire) !=
                    watchedDefaultGeneration) {
                restartForDefaultChange = true;
                fwprintf(stderr,
                         L"[audio] Windows default output changed; "
                         L"reinitializing WASAPI only.\n");
                break;
            }
            const HANDLE waitHandles[] = {eventHandle, stopEvent_};
            const DWORD waitResult = WaitForMultipleObjects(2, waitHandles, FALSE, 100);
            if (waitResult == WAIT_OBJECT_0 + 1) break;
            if (waitResult == WAIT_TIMEOUT) continue;
            if (waitResult != WAIT_OBJECT_0) continue;

            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) continue;
            context_.wasapiPaddingFrames.store(padding,
                                             std::memory_order_release);
            context_.latencyStats.Observe(
                context_.ringFrames.load(std::memory_order_acquire),
                context_.resamplerFrames.load(std::memory_order_acquire), padding,
                GetTickCount64());

            const UINT32 writable = bufferFrames > padding ? bufferFrames - padding : 0;
            if (!writable) continue;

            BYTE* out = nullptr;
            hr = render->GetBuffer(writable, &out);
            if (FAILED(hr)) continue;

            size_t got = 0;
            const size_t availableBeforeRender =
                context_.ring.AvailableFrames() + driftResampler.BufferedFrames();
            const bool tracking = GetTickCount64() >= context_.trackingStartMs.load(std::memory_order_acquire);
            if (audioStarted && tracking) {
                UINT32 observed = static_cast<UINT32>((std::min)(
                    availableBeforeRender,
                    static_cast<size_t>(UINT32_MAX)));
                UINT32 previousMinimum = context_.minimumPreRenderFrames.load(
                    std::memory_order_relaxed);
                while (observed < previousMinimum &&
                       !context_.minimumPreRenderFrames.compare_exchange_weak(
                           previousMinimum, observed,
                           std::memory_order_release,
                           std::memory_order_relaxed)) {}
            }
            if (settings_.driftCorrection ==
                DriftCorrectionMode::Resample) {
                const double targetFrames =
                    static_cast<double>(queueTargetFrames);
                const double queuedFrames = static_cast<double>(
                    context_.ringFrames.load(std::memory_order_acquire) +
                    static_cast<UINT32>((std::min)(
                        driftResampler.BufferedFrames(),
                        static_cast<size_t>(UINT32_MAX))));
                if (!audioStarted && queuedFrames >= targetFrames) {
                    audioStarted = true;
                }
                if (filteredQueuedFrames < 0.0) {
                    filteredQueuedFrames = queuedFrames;
                } else {
                    filteredQueuedFrames +=
                        (queuedFrames - filteredQueuedFrames) * 0.02;
                }
                const double requestedPpm = std::clamp(
                    (filteredQueuedFrames - targetFrames) * 2.0,
                    -1000.0, 1000.0);
                correctionPpm += (requestedPpm - correctionPpm) * 0.02;
                const double ratio = 1.0 + correctionPpm / 1'000'000.0;
                if (audioStarted) {
                    got = driftResampler.Render(temp.data(), writable, ratio);
                }
                context_.resamplePpm.store(
                    static_cast<int>(std::lround(correctionPpm)),
                    std::memory_order_release);
                context_.resampledOutputFrames.fetch_add(
                    got, std::memory_order_relaxed);
            } else {
                if (!audioStarted &&
                    context_.ring.AvailableFrames() >= queueTargetFrames) {
                    audioStarted = true;
                }
                if (audioStarted) {
                    got = context_.ring.Pop(temp.data(), writable);
                }
                context_.resamplePpm.store(0, std::memory_order_release);
                context_.resamplerFrames.store(0, std::memory_order_release);
            }
            const AudioMixSnapshot mixControls = context_.mixControls.Load();
            const bool channelMix = RequiresChannelMix(mixControls);
            const double targetVolumeGain = TargetVolumeGain(mixControls);
            const bool metersEnabled =
                context_.meters.enabled.load(std::memory_order_relaxed);
            uint16_t leftPeak = 0;
            uint16_t rightPeak = 0;
            uint64_t clipped = 0;
            const bool processPcm = currentVolumeGain != 1.0 ||
                targetVolumeGain != 1.0 || channelMix;
            if (got && processPcm) {
                const double gainStep =
                    (targetVolumeGain - currentVolumeGain) /
                    static_cast<double>(got);
                double gain = currentVolumeGain;
                for (size_t frame = 0; frame < got; ++frame) {
                    gain += gainStep;
                    const size_t index = frame * kChannels;
                    if (channelMix) {
                        const auto mixed = MixStereoFrame(temp[index], temp[index + 1], mixControls, gain);
                        temp[index] = mixed.left; temp[index + 1] = mixed.right;
                        clipped += mixed.clipped ? 1 : 0;
                    } else {
                        bool frameClipped = false;
                        for (int channel = 0; channel < kChannels; ++channel) {
                            const long scaled = std::lround(static_cast<double>(temp[index + channel]) * gain);
                            frameClipped = frameClipped || scaled < INT16_MIN || scaled > INT16_MAX;
                            temp[index + channel] = static_cast<int16_t>(std::clamp(scaled, static_cast<long>(INT16_MIN), static_cast<long>(INT16_MAX)));
                        }
                        clipped += frameClipped ? 1 : 0;
                    }
                    if (metersEnabled) {
                        leftPeak = (std::max)(leftPeak, PeakMagnitude(temp[index]));
                        rightPeak = (std::max)(rightPeak, PeakMagnitude(temp[index + 1]));
                    }
                }
            } else if (got && metersEnabled) {
                for (size_t frame = 0; frame < got; ++frame) {
                    const size_t index = frame * kChannels;
                    leftPeak = (std::max)(leftPeak, PeakMagnitude(temp[index]));
                    rightPeak = (std::max)(rightPeak, PeakMagnitude(temp[index + 1]));
                }
            }
            if (clipped) context_.clippedFrames.fetch_add(clipped, std::memory_order_relaxed);
            if (metersEnabled) {
                context_.meters.leftPeak.store(leftPeak, std::memory_order_relaxed);
                context_.meters.rightPeak.store(rightPeak, std::memory_order_relaxed);
            }
            currentVolumeGain = targetVolumeGain;
            if (got) memcpy(out, temp.data(), got * wf.nBlockAlign);
            if (got < writable) {
                memset(out + got * wf.nBlockAlign, 0,
                       (writable - static_cast<UINT32>(got)) * wf.nBlockAlign);
                if (audioStarted && tracking) {
                    context_.underruns.fetch_add(1, std::memory_order_relaxed);
                    context_.underrunFrames.fetch_add(
                        writable - static_cast<UINT32>(got),
                        std::memory_order_relaxed);
                    context_.lastUnderrunMs.store(
                        GetTickCount64(), std::memory_order_release);
                    if (settings_.driftCorrection ==
                            DriftCorrectionMode::Resample &&
                        availableBeforeRender >= writable) {
                        // PCM existed for this render request, but the sinc
                        // filter could not produce every output frame (usually
                        // insufficient look-ahead at the lowest queue target).
                        context_.resamplerUnderruns.fetch_add(
                            1, std::memory_order_relaxed);
                    } else {
                        const uint64_t callbackMs =
                            context_.lastCaptureCallbackMs.load(
                                std::memory_order_acquire);
                        const UINT32 packetFrames =
                            context_.capturePacketFrames.load(
                                std::memory_order_acquire);
                        const uint64_t lateThresholdMs = packetFrames
                            ? 5 + (1000ull * packetFrames / kSampleRate)
                            : 15;
                        const uint64_t nowMs = GetTickCount64();
                        if (callbackMs &&
                            nowMs > callbackMs + lateThresholdMs) {
                            context_.latePacketUnderruns.fetch_add(
                                1, std::memory_order_relaxed);
                        }
                    }
                }
            }
            render->ReleaseBuffer(writable, 0);
        }

        client->Stop();
    } while (false);

    if (eventHandle) CloseHandle(eventHandle);
    SafeRelease(render);
    SafeRelease(client3);
    SafeRelease(client);
    SafeRelease(dev);
    if (en && notificationRegistered && endpointNotification) {
        en->UnregisterEndpointNotificationCallback(endpointNotification);
    }
    if (endpointNotification) endpointNotification->Release();
    SafeRelease(en);
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    CoUninitialize();
    if (followDefault && notificationRegistered &&
        context_.defaultEndpointGeneration.load(std::memory_order_acquire) !=
            watchedDefaultGeneration) {
        restartForDefaultChange = true;
    }
    return restartForDefaultChange;
}

void WasapiRenderer::ThreadMain() {
    bool reinitializingEndpoint = false;
    while (running_.load(std::memory_order_acquire)) {
        const bool restart = RunWasapi(reinitializingEndpoint);
        if (!restart || !running_.load(std::memory_order_acquire)) break;
        reinitializingEndpoint = true;
    }
}

WasapiRenderer::WasapiRenderer(AudioRuntimeContext context) : context_(context) {}
WasapiRenderer::~WasapiRenderer() { Stop(); }

bool WasapiRenderer::Start(const AppSettings& settings) {
    if (running_.exchange(true, std::memory_order_acq_rel)) return false;
    settings_ = settings;
    volumePercent_.store(settings.volumePercent, std::memory_order_release);
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent_) { running_.store(false, std::memory_order_release); return false; }
    thread_ = std::thread(&WasapiRenderer::ThreadMain, this);
    return true;
}

void WasapiRenderer::Stop() {
    if (!running_.exchange(false, std::memory_order_acq_rel) && !thread_.joinable()) return;
    if (stopEvent_) SetEvent(stopEvent_);
    if (thread_.joinable()) thread_.join();
    if (stopEvent_) { CloseHandle(stopEvent_); stopEvent_ = nullptr; }
}

void WasapiRenderer::SetVolume(int percent) {
    volumePercent_.store(percent, std::memory_order_release);
    auto controls = context_.mixControls.Load();
    controls.masterPercent = percent;
    context_.mixControls.Set(controls);
}
void WasapiRenderer::SetBackgroundMuted(bool muted) { backgroundMuted_.store(muted, std::memory_order_release); }
void WasapiRenderer::SetInitialEndpointName(std::wstring name) { SetActiveEndpointName(std::move(name)); }
std::wstring WasapiRenderer::ActiveEndpointName() const { std::lock_guard<std::mutex> lock(endpointNameMutex_); return activeEndpointName_; }
void WasapiRenderer::SetActiveEndpointName(std::wstring name) {
    {
        std::lock_guard<std::mutex> lock(endpointNameMutex_);
        activeEndpointName_ = std::move(name);
    }
    context_.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
}
