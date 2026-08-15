#include "capture/CaptureGraphRuntime.h"
#include "capture/CaptureGraph.h"
#include "capture/AudioCaptureCallback.h"
#include "capture/VideoCaptureCallback.h"
#include "capture/DirectShowHelpers.h"
#include "capture/DeviceEnumerator.h"
#include "capture/PcmAudioBranch.h"
#include "audio/PcmRingBuffer.h"
#include "diagnostics/Logger.h"
#include "video/CompressedDecoder.h"
#include "video/D3D11Renderer.h"
#include "video/LatestVideoFrame.h"
#include "video/VideoFormats.h"
#include "video/VideoTypes.h"

#include <audioclient.h>
#include <avrt.h>
#include <chrono>
#include <mfapi.h>
#include <mfidl.h>
#include <memory>
#include <thread>

WAVEFORMATEX PcmOutputFormat();

namespace {
template<class T>
void SafeRelease(T*& value) {
    if (value) { value->Release(); value = nullptr; }
}
}

#define fwprintf TeeFwprintf

bool RunCaptureGraph(HWND host, CaptureGraphRuntime& runtime) {
    const auto& preset = runtime.currentVideoPreset();
    runtime.captureFailureHr.store(S_OK, std::memory_order_release);
    runtime.captureAudioAvailable.store(false, std::memory_order_release);
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        LogHr(L"CoInitializeEx(direct video)", hr);
        runtime.captureFailureHr.store(hr, std::memory_order_release);
        return false;
    }

    DWORD videoTaskIndex = 0;
    HANDLE videoMmcss =
        AvSetMmThreadCharacteristicsW(L"Playback", &videoTaskIndex);
    if (videoMmcss) {
        AvSetMmThreadPriority(videoMmcss, AVRT_PRIORITY_HIGH);
    }

    CaptureGraph captureGraph;
    IGraphBuilder* graph = nullptr;
    IMediaControl* control = nullptr;
    IBaseFilter* capture = nullptr;
    IBaseFilter* audioCapture = nullptr;
    IPin* videoPin = nullptr;
    IPin* audioPin = nullptr;
    IBaseFilter* grabberFilter = nullptr;
    ISampleGrabber* grabber = nullptr;
    IBaseFilter* nullRenderer = nullptr;
    IPin* grabberIn = nullptr;
    IPin* grabberOut = nullptr;
    IPin* nullIn = nullptr;
    ISampleGrabberCB* callback = nullptr;
    IBaseFilter* audioGrabberFilter = nullptr;
    ISampleGrabber* audioGrabber = nullptr;
    IBaseFilter* audioNullRenderer = nullptr;
    IPin* audioGrabberIn = nullptr;
    IPin* audioGrabberOut = nullptr;
    IPin* audioNullIn = nullptr;
    ISampleGrabberCB* audioCallback = nullptr;
    PcmAudioBranch pcmAudioBranch;
    std::unique_ptr<LatestVideoFrame> latest;
    AM_MEDIA_TYPE* activeVideoType = nullptr;
    HANDLE frameEvent = nullptr;
    bool initialized = false;
    const wchar_t* initializationStage = L"create DirectShow graph";
    D3D11Renderer renderer({runtime.settings, runtime.osdVisible, runtime.overlayGeneration,
                            runtime.overlayRenderedFrames, runtime.volumeHudUntilMs,
                            runtime.transientHudContent, runtime.fullscreen, runtime.outputConfigurationGeneration,
                            runtime.volumePercent, runtime.isEnglishUi,
                            runtime.buildRuntimeOsdText});
    CompressedDecoder compressedDecoder;

    do {
        initializationStage = L"create DirectShow graph";
        hr = captureGraph.Create();
        if (FAILED(hr)) break;
        graph = captureGraph.graph();
        control = captureGraph.control();

        initializationStage = L"find selected video capture filter";
        hr = FindCaptureFilter(runtime.settings.captureDeviceId, &capture,
                               &runtime.activeCaptureDeviceName);
        if (FAILED(hr)) break;
        initializationStage = L"add selected video capture filter";
        hr = graph->AddFilter(capture, L"Selected Capture Device");
        if (FAILED(hr)) break;
        initializationStage = L"find video output pin";
        hr = FindOutputPinByMajorType(capture, MEDIATYPE_Video, &videoPin);
        if (FAILED(hr)) break;

        DWORD imageBytes = 0;
        UINT32 stride = 0;
        int configuredFps = 0;
        VideoPixelFormat configuredFormat = VideoPixelFormat::Nv12;
        initializationStage = L"negotiate video resolution/FPS/pixel format";
        hr = ConfigureVideoPin(videoPin, preset.width, preset.height,
                               runtime.requestedVideoFrameRate(),
                               runtime.settings.pixelFormat,
                               imageBytes, stride, configuredFps,
                               configuredFormat);
        if (FAILED(hr)) {
            LogHr(L"ConfigureVideoPin(exact format)", hr);
            break;
        }
        initializationStage = L"read active video capture format";
        hr = GetActiveVideoPinFormat(videoPin, &activeVideoType);
        if (FAILED(hr) || !activeVideoType) break;
        const bool compressedVideo = IsCompressedVideoFormat(configuredFormat);
        const VideoPixelFormat rendererInputFormat = compressedVideo
            ? VideoPixelFormat::Nv12 : configuredFormat;
        runtime.activePixelFormat.store(static_cast<int>(configuredFormat),
                                  std::memory_order_release);

        runtime.videoConfiguredFps.store(configuredFps,
                                   std::memory_order_release);
        initializationStage = L"initialize D3D11 video renderer";
        hr = renderer.initialize(host, preset.width, preset.height,
                                 configuredFps, rendererInputFormat);
        if (FAILED(hr)) {
            LogHr(L"D3D11Renderer::initialize", hr);
            break;
        }
        if (compressedVideo) {
            initializationStage = L"initialize Media Foundation compressed decoder";
            hr = compressedDecoder.initialize(configuredFormat, preset.width,
                                              preset.height, configuredFps,
                                              activeVideoType);
            if (FAILED(hr)) {
                LogHr(L"Media Foundation compressed decoder", hr);
                break;
            }
        }
        runtime.updateConfiguredVideoTitle(host, configuredFps);

        frameEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!frameEvent) { hr = HRESULT_FROM_WIN32(GetLastError()); break; }
        latest = std::make_unique<LatestVideoFrame>(compressedVideo ? 0 : imageBytes, frameEvent,
                                                    runtime.videoCapturedFrames, runtime.videoReplacedFrames);

        initializationStage = L"build video sample path";
        hr = CoCreateInstance(CLSID_SampleGrabber, nullptr,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&grabberFilter));
        if (FAILED(hr)) break;
        hr = graph->AddFilter(grabberFilter, L"Latest Video Frame");
        if (FAILED(hr)) break;
        hr = grabberFilter->QueryInterface(
            __uuidof(ISampleGrabber),
            reinterpret_cast<void**>(&grabber));
        if (FAILED(hr)) break;
        AM_MEDIA_TYPE requested{};
        requested.majortype = MEDIATYPE_Video;
        requested.subtype = activeVideoType->subtype;
        requested.formattype = GUID_NULL;
        hr = grabber->SetMediaType(&requested);
        if (FAILED(hr)) break;
        grabber->SetOneShot(FALSE);
        grabber->SetBufferSamples(FALSE);
        callback = CreateVideoCaptureCallback(*latest, runtime.osdTrackingActive);
        hr = grabber->SetCallback(callback, 0);
        if (FAILED(hr)) break;

        hr = CoCreateInstance(CLSID_NullRenderer, nullptr,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&nullRenderer));
        if (FAILED(hr)) break;
        hr = graph->AddFilter(nullRenderer, L"Video Null Renderer");
        if (FAILED(hr)) break;
        if (FAILED(hr = GetFirstPin(grabberFilter, PINDIR_INPUT,
                                    &grabberIn))) break;
        if (FAILED(hr = GetFirstPin(grabberFilter, PINDIR_OUTPUT,
                                    &grabberOut))) break;
        if (FAILED(hr = GetFirstPin(nullRenderer, PINDIR_INPUT,
                                    &nullIn))) break;
        if (FAILED(hr = graph->ConnectDirect(videoPin, grabberIn,
                                             nullptr))) break;
        if (FAILED(hr = graph->ConnectDirect(grabberOut, nullIn,
                                             nullptr))) break;
        // Prefer an audio pin on the selected video filter. Many USB UVC
        // capture devices instead expose their capture audio as a separate
        // DirectShow audio-input filter, which is added to this same graph.
        IBaseFilter* audioSource = capture;
        runtime.activeCaptureAudioDeviceName = runtime.activeCaptureDeviceName;
        initializationStage = L"find audio output pin on video capture filter";
        hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        if (runtime.settings.captureAudioDeviceId.empty()) {
            hr = FindOutputPinByName(capture, kAudioPinName, &audioPin);
            if (FAILED(hr)) {
                hr = FindOutputPinByMajorType(capture, MEDIATYPE_Audio, &audioPin);
            }
        }
        if (FAILED(hr)) {
            initializationStage = runtime.settings.captureAudioDeviceId.empty()
                ? L"find matching separate capture audio filter"
                : L"find selected separate capture audio filter";
            hr = FindCaptureAudioFilter(runtime.settings.captureAudioDeviceId,
                                        runtime.activeCaptureDeviceName,
                                        &audioCapture,
                                        &runtime.activeCaptureAudioDeviceName);
            if (FAILED(hr)) break;
            initializationStage = L"add separate capture audio filter";
            hr = graph->AddFilter(audioCapture, L"Selected Capture Audio Device");
            if (FAILED(hr)) break;
            audioSource = audioCapture;
            initializationStage = L"find audio output pin on separate capture filter";
            hr = FindOutputPinByMajorType(audioSource, MEDIATYPE_Audio, &audioPin);
        }
        if (FAILED(hr)) break;
        runtime.captureAudioAvailable.store(true, std::memory_order_release);
        SuggestCaptureBuffer(audioPin);

        initializationStage = L"build PCM audio sample path";
#if 0
        hr = CoCreateInstance(CLSID_SampleGrabber, nullptr,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&audioGrabberFilter));
        if (FAILED(hr)) break;
        hr = graph->AddFilter(audioGrabberFilter, L"PCM Latest Audio");
        if (FAILED(hr)) break;
        hr = audioGrabberFilter->QueryInterface(
            __uuidof(ISampleGrabber),
            reinterpret_cast<void**>(&audioGrabber));
        if (FAILED(hr)) break;

        WAVEFORMATEX audioFormat = PcmOutputFormat();
        AM_MEDIA_TYPE requestedAudio{};
        requestedAudio.majortype = MEDIATYPE_Audio;
        requestedAudio.subtype = MEDIASUBTYPE_PCM;
        requestedAudio.bFixedSizeSamples = TRUE;
        requestedAudio.bTemporalCompression = FALSE;
        requestedAudio.lSampleSize = audioFormat.nBlockAlign;
        requestedAudio.formattype = FORMAT_WaveFormatEx;
        requestedAudio.cbFormat = sizeof(audioFormat);
        requestedAudio.pbFormat =
            reinterpret_cast<BYTE*>(&audioFormat);
        hr = audioGrabber->SetMediaType(&requestedAudio);
        if (FAILED(hr)) break;
        audioGrabber->SetOneShot(FALSE);
        audioGrabber->SetBufferSamples(FALSE);
        audioCallback = CreateAudioCaptureCallback(
            runtime.ring,
            {runtime.audioCapturePacketFrames, runtime.audioCaptureIntervalUs,
             runtime.audioCaptureIntervalTotalUs, runtime.audioCaptureCallbacks,
             runtime.audioCaptureFrames, runtime.audioMonitorStartMs,
             runtime.audioLastCaptureCallbackMs},
            runtime.audioTrackingStartMs);
        hr = audioGrabber->SetCallback(audioCallback, 0);
        if (FAILED(hr)) break;

        hr = CoCreateInstance(CLSID_NullRenderer, nullptr,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&audioNullRenderer));
        if (FAILED(hr)) break;
        hr = graph->AddFilter(audioNullRenderer, L"Audio Null Renderer");
        if (FAILED(hr)) break;
        if (FAILED(hr = GetFirstPin(audioGrabberFilter, PINDIR_INPUT,
                                    &audioGrabberIn))) break;
        if (FAILED(hr = GetFirstPin(audioGrabberFilter, PINDIR_OUTPUT,
                                    &audioGrabberOut))) break;
        if (FAILED(hr = GetFirstPin(audioNullRenderer, PINDIR_INPUT,
                                    &audioNullIn))) break;
        if (FAILED(hr = graph->Connect(audioPin, audioGrabberIn))) break;
        ReportConnectedAudioAllocator(audioGrabberIn,
                                      runtime.audioCaptureAllocatorFrames,
                                      runtime.audioCaptureAllocatorBuffers);
        if (FAILED(hr = graph->Connect(audioGrabberOut, audioNullIn))) break;
#endif
        hr = pcmAudioBranch.Connect(*graph, *audioPin,
            {runtime.ring,
             {runtime.audioCapturePacketFrames, runtime.audioCaptureIntervalUs,
              runtime.audioCaptureIntervalTotalUs, runtime.audioCaptureCallbacks,
              runtime.audioCaptureFrames, runtime.audioMonitorStartMs,
              runtime.audioLastCaptureCallbackMs},
             runtime.audioTrackingStartMs, nullptr,
             runtime.audioCaptureAllocatorFrames, runtime.audioCaptureAllocatorBuffers});
        if (FAILED(hr)) break;

        initializationStage = L"connect and start capture graph";
        hr = control->Run();
        if (FAILED(hr)) break;
        initialized = true;
        runtime.videoStride.store(stride, std::memory_order_release);
        const bool tearingActive = renderer.allowTearing() &&
            runtime.settings.presentationMode == PresentationMode::AllowTearing;
        runtime.videoTearing.store(tearingActive, std::memory_order_release);
        fwprintf(stderr,
                 L"[capture] graph running: video %s · audio %s · %s %dx%d @ %d + "
                 L"PCM 48k stereo, stride %u, frame bytes %lu, present %s\n",
                 runtime.activeCaptureDeviceName.c_str(),
                 runtime.activeCaptureAudioDeviceName.c_str(),
                 PixelFormatName(configuredFormat), preset.width,
                 preset.height, configuredFps, stride, imageBytes,
                 runtime.settings.presentationMode == PresentationMode::VSync
                     ? L"VSync" : tearingActive ? L"Tearing" : L"Immediate");
        fwprintf(stderr,
                 L"[video] upload ring: %u %s GPU surfaces; update: %s\n",
                 D3D11Renderer::kUploadSurfaceCount,
                 PixelFormatName(rendererInputFormat),
                 renderer.discardUpdateAvailable()
                     ? L"D3D11.1 discard" : L"D3D11 fallback");
        if (compressedVideo) {
            fwprintf(stderr,
                     L"[video] experimental compressed path: %s capture -> "
                     L"Media Foundation NV12 decode -> D3D11; latest frame only.\n",
                     PixelFormatName(configuredFormat));
        }

        auto recoverRenderer = [&](const wchar_t* failedStage,
                                   HRESULT failure) {
            LogHr(failedStage, failure);
            const HRESULT removedReason = renderer.deviceRemovedReason();
            if (FAILED(removedReason)) {
                LogHr(L"ID3D11Device::GetDeviceRemovedReason",
                      removedReason);
            }
            runtime.directVideoActive.store(false, std::memory_order_release);

            constexpr DWORD retryDelaysMs[] = {0, 100, 250};
            for (size_t attempt = 0;
                 attempt < ARRAYSIZE(retryDelaysMs) && runtime.running.load();
                 ++attempt) {
                if (retryDelaysMs[attempt]) Sleep(retryDelaysMs[attempt]);
                const HRESULT recoveryHr = renderer.initialize(
                    host, preset.width, preset.height, configuredFps,
                    rendererInputFormat);
                if (SUCCEEDED(recoveryHr)) {
                    const bool recoveredTearing = renderer.allowTearing() &&
                        runtime.settings.presentationMode ==
                            PresentationMode::AllowTearing;
                    runtime.videoTearing.store(recoveredTearing,
                                         std::memory_order_release);
                    runtime.overlayGeneration.fetch_add(
                        1, std::memory_order_relaxed);
                    fwprintf(stderr,
                             L"[video] D3D11 renderer recovered on attempt "
                             L"%zu; capture graph and WASAPI remained active.\n",
                             attempt + 1);
                    return true;
                }
                LogHr(L"D3D11 renderer recovery", recoveryHr);
                hr = recoveryHr;
            }
            return false;
        };

        int64_t arrivalUs = 0;
        bool presentedAnyFrame = false;
        const auto firstFrameDeadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (runtime.running.load()) {
            if (WaitForSingleObject(frameEvent, 100) != WAIT_OBJECT_0) {
                if (!presentedAnyFrame &&
                    std::chrono::steady_clock::now() >= firstFrameDeadline) {
                    fwprintf(stderr,
                             L"[video] direct path received no %s frame "
                             L"within 3 seconds.\n",
                             PixelFormatName(configuredFormat));
                    hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
                    initialized = false;
                    break;
                }
                continue;
            }
            IMediaSample* videoSample = latest->Take(arrivalUs);
            if (!videoSample) continue;
            if (renderer.outputConfigurationChanged()) {
                hr = renderer.initialize(host, preset.width, preset.height,
                                         configuredFps, rendererInputFormat);
                if (FAILED(hr) && !recoverRenderer(L"D3D11 output resize", hr)) {
                    videoSample->Release(); initialized = false; break;
                }
                hr = S_OK;
                runtime.overlayGeneration.fetch_add(1, std::memory_order_relaxed);
            }
            BYTE* sampleData = nullptr;
            IMFMediaBuffer* decodedBuffer = nullptr;
            if (compressedVideo) {
                hr = compressedDecoder.decode(videoSample, &decodedBuffer);
                if (SUCCEEDED(hr) && decodedBuffer) {
                    DWORD maximum = 0;
                    DWORD current = 0;
                    hr = decodedBuffer->Lock(&sampleData, &maximum, &current);
                    if (SUCCEEDED(hr) && sampleData && current != 0 &&
                        compressedDecoder.stride() > 0) {
                        renderer.upload(sampleData,
                                        static_cast<UINT32>(
                                            compressedDecoder.stride()));
                    } else if (SUCCEEDED(hr)) {
                        hr = E_FAIL;
                    }
                    if (sampleData) decodedBuffer->Unlock();
                }
            } else {
                hr = videoSample->GetPointer(&sampleData);
                if (SUCCEEDED(hr) && sampleData) {
                    renderer.upload(sampleData, stride);
                }
            }
            videoSample->Release();
            const bool hasDecodedFrame = decodedBuffer != nullptr;
            SafeRelease(decodedBuffer);
            if (FAILED(hr)) {
                LogHr(compressedVideo ? L"Media Foundation video decode/transfer"
                                      : L"D3D11 video transfer", hr);
                initialized = false;
                break;
            }
            // A compressed decoder can retain an access unit while waiting for
            // a complete picture. There is nothing to present until it emits
            // an NV12 frame; the next capture callback still replaces stale
            // compressed input rather than extending an application queue.
            if (compressedVideo && !hasDecodedFrame) continue;
            hr = renderer.presentUploaded();
            if (hr == DXGI_STATUS_OCCLUDED) {
                continue;
            }
            if (FAILED(hr)) {
                if (recoverRenderer(L"D3D11 direct Present", hr)) {
                    hr = S_OK;
                    continue;
                }
                initialized = false;
                break;
            }
            const int64_t presentedUs =
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
            if (runtime.osdTrackingActive()) {
                runtime.videoAppLatencyUs.store(presentedUs - arrivalUs,
                                          std::memory_order_release);
                runtime.videoPresentedFrames.fetch_add(1,
                                                 std::memory_order_relaxed);
            }
            runtime.directVideoActive.store(true, std::memory_order_release);
            presentedAnyFrame = true;
        }
        control->Stop();
    } while (false);

    if (!initialized) {
        const HRESULT failure = FAILED(hr) ? hr : E_FAIL;
        runtime.captureFailureHr.store(failure, std::memory_order_release);
        fwprintf(stderr, L"[capture] initialization stage: %s\n",
                 initializationStage);
        LogHr(L"Single capture graph initialization", failure);
        LogFilterPins(capture, L"video capture filter");
        if (audioCapture && audioCapture != capture) {
            LogFilterPins(audioCapture, L"separate capture audio filter");
        }
    }
    pcmAudioBranch.Reset();
    if (audioGrabber) audioGrabber->SetCallback(nullptr, 0);
    if (audioCallback) audioCallback->Release();
    if (grabber) grabber->SetCallback(nullptr, 0);
    if (callback) callback->Release();
    latest.reset();
    if (frameEvent) CloseHandle(frameEvent);
    SafeRelease(nullIn);
    SafeRelease(audioNullIn);
    SafeRelease(audioGrabberOut);
    SafeRelease(audioGrabberIn);
    SafeRelease(audioNullRenderer);
    SafeRelease(audioGrabber);
    SafeRelease(audioGrabberFilter);
    SafeRelease(grabberOut);
    SafeRelease(grabberIn);
    SafeRelease(nullRenderer);
    SafeRelease(grabber);
    SafeRelease(grabberFilter);
    DeleteMediaType(activeVideoType);
    SafeRelease(videoPin);
    SafeRelease(audioPin);
    SafeRelease(audioCapture);
    SafeRelease(capture);
    renderer.reset();
    compressedDecoder.reset();
    captureGraph.Reset();
    if (videoMmcss) AvRevertMmThreadCharacteristics(videoMmcss);
    CoUninitialize();
    return initialized;
}
