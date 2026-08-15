#pragma once

// Included after the common video subtype helpers during staged extraction.
static bool VideoFormatDetails(const AM_MEDIA_TYPE* mediaType, int& width,
                               int& height, REFERENCE_TIME& frameDuration,
                               DWORD& imageBytes,
                               VideoPixelFormat* pixelFormat = nullptr) {
    if (!mediaType || mediaType->majortype != MEDIATYPE_Video) {
        return false;
    }
    const VideoPixelFormat detected =
        VideoPixelFormatFromSubtype(mediaType->subtype);
    if (detected == VideoPixelFormat::Auto) return false;
    if (pixelFormat) {
        *pixelFormat = detected;
    }
    const BITMAPINFOHEADER* bitmap = nullptr;
    frameDuration = 0;
    if (mediaType->formattype == FORMAT_VideoInfo2 &&
        mediaType->cbFormat >= sizeof(VIDEOINFOHEADER2)) {
        const auto* info =
            reinterpret_cast<const VIDEOINFOHEADER2*>(mediaType->pbFormat);
        bitmap = &info->bmiHeader;
        frameDuration = info->AvgTimePerFrame;
    } else if (mediaType->formattype == FORMAT_VideoInfo &&
               mediaType->cbFormat >= sizeof(VIDEOINFOHEADER)) {
        const auto* info =
            reinterpret_cast<const VIDEOINFOHEADER*>(mediaType->pbFormat);
        bitmap = &info->bmiHeader;
        frameDuration = info->AvgTimePerFrame;
    } else if (mediaType->formattype == FORMAT_MPEG2Video &&
               mediaType->cbFormat >=
                   FIELD_OFFSET(MPEG2VIDEOINFO, dwSequenceHeader)) {
        const auto* info =
            reinterpret_cast<const MPEG2VIDEOINFO*>(mediaType->pbFormat);
        bitmap = &info->hdr.bmiHeader;
        frameDuration = info->hdr.AvgTimePerFrame;
    }
    if (!bitmap) return false;
    width = static_cast<int>(bitmap->biWidth);
    height = std::abs(static_cast<int>(bitmap->biHeight));
    imageBytes = bitmap->biSizeImage;
    return width > 0 && height > 0;
}

static HRESULT ConfigureVideoPin(IPin* videoPin, int wantedWidth,
                                 int wantedHeight, int wantedFps,
                                 VideoPixelFormat wantedFormat,
                                 DWORD& imageBytes, UINT32& stride,
                                 int& configuredFps,
                                 VideoPixelFormat& configuredFormat) {
    IAMStreamConfig* config = nullptr;
    HRESULT hr = videoPin->QueryInterface(IID_PPV_ARGS(&config));
    if (FAILED(hr)) return hr;

    int count = 0;
    int capBytes = 0;
    hr = config->GetNumberOfCapabilities(&count, &capBytes);
    if (FAILED(hr) || capBytes < static_cast<int>(sizeof(VIDEO_STREAM_CONFIG_CAPS))) {
        SafeRelease(config);
        return FAILED(hr) ? hr : E_FAIL;
    }

    struct FormatCandidate {
        AM_MEDIA_TYPE* mediaType = nullptr;
        int fps = 0;
        DWORD imageBytes = 0;
        VideoPixelFormat format = VideoPixelFormat::Nv12;
    };
    std::vector<BYTE> caps(static_cast<size_t>(capBytes));
    std::vector<FormatCandidate> candidates;
    for (int i = 0; i < count; ++i) {
        AM_MEDIA_TYPE* candidate = nullptr;
        hr = config->GetStreamCaps(i, &candidate, caps.data());
        if (FAILED(hr) || !candidate) continue;

        int width = 0;
        int height = 0;
        REFERENCE_TIME duration = 0;
        DWORD bytes = 0;
        VideoPixelFormat format = VideoPixelFormat::Nv12;
        const bool details = VideoFormatDetails(candidate, width, height,
                                                duration, bytes, &format);
        const int fps = duration > 0
                            ? static_cast<int>((10'000'000 + duration / 2) /
                                               duration)
                            : 0;
        // Compressed capture is opt-in. Auto preserves the original raw
        // NV12/YUY2 path even when the device advertises alternatives.
        const bool formatMatches = wantedFormat == VideoPixelFormat::Auto
            ? format == VideoPixelFormat::Nv12 ||
              format == VideoPixelFormat::Yuy2
            : format == wantedFormat;
        if (details && formatMatches && width == wantedWidth &&
            height == wantedHeight && fps > 0) {
            candidates.push_back({candidate, fps, bytes, format});
            continue;
        }
        DeleteMediaType(candidate);
    }

    if (candidates.empty()) {
        SafeRelease(config);
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }

    // Prefer the requested rate. Otherwise keep the exact pixel dimensions
    // and select the highest supported rate not exceeding the request. If the
    // driver exposes only higher rates, select the lowest of those.
    std::stable_sort(
        candidates.begin(), candidates.end(),
        [wantedFps, wantedFormat](const FormatCandidate& a,
                                 const FormatCandidate& b) {
            if (wantedFormat == VideoPixelFormat::Auto &&
                a.format != b.format) {
                const auto rank = [](VideoPixelFormat format) {
                    switch (format) {
                    case VideoPixelFormat::Nv12: return 0;
                    case VideoPixelFormat::Yuy2: return 1;
                    case VideoPixelFormat::Mjpeg: return 2;
                    case VideoPixelFormat::H264: return 3;
                    case VideoPixelFormat::Mpeg4: return 4;
                    default: return 5;
                    }
                };
                return rank(a.format) < rank(b.format);
            }
            if (a.fps == wantedFps || b.fps == wantedFps) {
                return a.fps == wantedFps && b.fps != wantedFps;
            }
            const bool aWithin = a.fps < wantedFps;
            const bool bWithin = b.fps < wantedFps;
            if (aWithin != bWithin) return aWithin;
            return aWithin ? a.fps > b.fps : a.fps < b.fps;
        });

    hr = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    FormatCandidate* selected = nullptr;
    for (auto& candidate : candidates) {
        hr = config->SetFormat(candidate.mediaType);
        if (SUCCEEDED(hr)) {
            selected = &candidate;
            break;
        }
    }

    if (selected) {
        imageBytes = selected->imageBytes;
        configuredFps = selected->fps;
        configuredFormat = selected->format;
        if (!imageBytes && !IsCompressedVideoFormat(configuredFormat)) {
            imageBytes = static_cast<DWORD>(
                configuredFormat == VideoPixelFormat::Yuy2
                    ? wantedWidth * wantedHeight * 2
                    : wantedWidth * wantedHeight * 3 / 2);
        }
        const uint64_t derivedStride = configuredFormat ==
                                                VideoPixelFormat::Yuy2
            ? static_cast<uint64_t>(imageBytes) / wantedHeight
            : (static_cast<uint64_t>(imageBytes) * 2) /
                  (static_cast<uint64_t>(wantedHeight) * 3);
        const UINT32 minimumStride = configuredFormat ==
                                             VideoPixelFormat::Yuy2
            ? static_cast<UINT32>(wantedWidth * 2)
            : static_cast<UINT32>(wantedWidth);
        stride = IsCompressedVideoFormat(configuredFormat)
            ? 0
            : static_cast<UINT32>(derivedStride >= minimumStride
                                      ? derivedStride : minimumStride);
        if (configuredFps != wantedFps) {
            fwprintf(stderr,
                     L"[video] requested %s %dx%d @ %d unavailable; "
                     L"using %d fps at the exact resolution.\n",
                     PixelFormatName(configuredFormat), wantedWidth,
                     wantedHeight, wantedFps, configuredFps);
        }
    }
    for (auto& candidate : candidates) {
        DeleteMediaType(candidate.mediaType);
    }
    SafeRelease(config);
    return hr;
}

static HRESULT GetActiveVideoPinFormat(IPin* videoPin,
                                       AM_MEDIA_TYPE** mediaType) {
    if (!videoPin || !mediaType) return E_POINTER;
    *mediaType = nullptr;
    IAMStreamConfig* config = nullptr;
    HRESULT hr = videoPin->QueryInterface(IID_PPV_ARGS(&config));
    if (SUCCEEDED(hr)) hr = config->GetFormat(mediaType);
    SafeRelease(config);
    return hr;
}

static std::vector<PixelFormatSupport> ProbePixelFormats(
    const std::wstring& captureDeviceId, int width, int height) {
    std::vector<PixelFormatSupport> result;
    HRESULT initHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize = SUCCEEDED(initHr);
    if (initHr == RPC_E_CHANGED_MODE) initHr = S_OK;
    if (FAILED(initHr)) return result;
    IBaseFilter* capture = nullptr;
    IPin* videoPin = nullptr;
    IAMStreamConfig* config = nullptr;
    HRESULT hr = FindCaptureFilter(captureDeviceId, &capture);
    if (SUCCEEDED(hr)) {
        hr = FindOutputPinByMajorType(capture, MEDIATYPE_Video, &videoPin);
    }
    if (SUCCEEDED(hr)) hr = videoPin->QueryInterface(IID_PPV_ARGS(&config));
    int count = 0;
    int capBytes = 0;
    if (SUCCEEDED(hr)) hr = config->GetNumberOfCapabilities(&count, &capBytes);
    std::vector<BYTE> caps(capBytes > 0 ? static_cast<size_t>(capBytes) : 1);
    for (int i = 0; SUCCEEDED(hr) && i < count; ++i) {
        AM_MEDIA_TYPE* mediaType = nullptr;
        if (FAILED(config->GetStreamCaps(i, &mediaType, caps.data())) ||
            !mediaType) continue;
        int candidateWidth = 0;
        int candidateHeight = 0;
        REFERENCE_TIME duration = 0;
        DWORD bytes = 0;
        VideoPixelFormat format = VideoPixelFormat::Auto;
        if (VideoFormatDetails(mediaType, candidateWidth, candidateHeight,
                               duration, bytes, &format) &&
            candidateWidth == width && candidateHeight == height &&
            duration > 0) {
            const int fps = static_cast<int>(
                (10'000'000 + duration / 2) / duration);
            const bool duplicate = std::any_of(
                result.begin(), result.end(),
                [format, fps](const PixelFormatSupport& support) {
                    return support.format == format &&
                           support.selectedFps == fps;
                });
            if (!duplicate) {
                result.push_back({format, fps});
            }
        }
        DeleteMediaType(mediaType);
    }
    std::sort(result.begin(), result.end(),
              [](const PixelFormatSupport& left,
                 const PixelFormatSupport& right) {
                  if (left.format != right.format) {
                      const auto rank = [](VideoPixelFormat format) {
                          switch (format) {
                          case VideoPixelFormat::Nv12: return 0;
                          case VideoPixelFormat::Yuy2: return 1;
                          case VideoPixelFormat::Mjpeg: return 2;
                          case VideoPixelFormat::H264: return 3;
                          case VideoPixelFormat::Mpeg4: return 4;
                          default: return 5;
                          }
                      };
                      return rank(left.format) < rank(right.format);
                  }
                  return left.selectedFps > right.selectedFps;
              });
    SafeRelease(config);
    SafeRelease(videoPin);
    SafeRelease(capture);
    if (uninitialize) CoUninitialize();
    return result;
}

// This runs only while the settings dialog is open. It enumerates the chosen
// DirectShow filter's advertised output pins without building or running a
// graph, so it cannot add capture-time latency or steady-state overhead.
static InternalCaptureAudioProbe ProbeInternalCaptureAudio(
    const std::wstring& captureDeviceId) {
    InternalCaptureAudioProbe probe{};
    HRESULT initHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize = SUCCEEDED(initHr);
    if (initHr == RPC_E_CHANGED_MODE) initHr = S_OK;
    if (FAILED(initHr)) {
        probe.state = InternalCaptureAudioState::Unknown;
        probe.result = initHr;
        return probe;
    }

    IBaseFilter* capture = nullptr;
    IPin* audioPin = nullptr;
    HRESULT hr = FindCaptureFilter(captureDeviceId, &capture);
    if (SUCCEEDED(hr)) {
        hr = FindOutputPinByName(capture, kAudioPinName, &audioPin);
    }
    if (FAILED(hr) && capture) {
        hr = FindOutputPinByMajorType(capture, MEDIATYPE_Audio, &audioPin);
    }
    if (SUCCEEDED(hr) && audioPin) {
        probe.state = InternalCaptureAudioState::Available;
    } else if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
        probe.state = InternalCaptureAudioState::SeparateDeviceNeeded;
    } else {
        probe.state = InternalCaptureAudioState::Unknown;
    }
    probe.result = hr;
    SafeRelease(audioPin);
    SafeRelease(capture);
    if (uninitialize) CoUninitialize();
    return probe;
}

static void UpdateConfiguredVideoTitle(HWND videoHost, int configuredFps) {
    HWND root = GetAncestor(videoHost, GA_ROOT);
    if (!root) return;
    const auto& video = CurrentVideoPreset();
    const wchar_t* audioLabel =
        g_settings.audioMode == AudioMode::WasapiExclusive
            ? L"WASAPI Exclusive" : L"WASAPI Shared";
    const wchar_t* presentationLabel =
        g_settings.presentationMode == PresentationMode::VSync
            ? L"VSync" : L"Immediate";
    const auto configuredFormat = static_cast<VideoPixelFormat>(
        g_activePixelFormat.load(std::memory_order_acquire));
    wchar_t title[512]{};
    const int requestedFps = RequestedVideoFrameRate();
    if (configuredFps == requestedFps) {
        swprintf_s(
            title,
            L"Low Latency Capture Viewer - %s - %dx%d @ %dfps %s - %s - %s",
            g_activeCaptureDeviceName.c_str(), video.width, video.height,
            configuredFps, PixelFormatName(configuredFormat), audioLabel,
            presentationLabel);
    } else {
        swprintf_s(
            title,
            L"Low Latency Capture Viewer - %s - %dx%d @ %dfps %s "
            L"(auto; requested %d) - %s - %s",
            g_activeCaptureDeviceName.c_str(), video.width, video.height,
            configuredFps, PixelFormatName(configuredFormat),
            requestedFps, audioLabel, presentationLabel);
    }
    SetWindowTextW(root, title);
}

static std::wstring BuildRuntimeOsdText(int outputWidth, int outputHeight);


