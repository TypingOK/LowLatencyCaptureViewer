#pragma once

#include "app/AppTypes.h"
#include "capture/DirectShowTypes.h"

#include <string>
#include <vector>

bool VideoFormatDetails(const AM_MEDIA_TYPE* mediaType, int& width,
                        int& height, REFERENCE_TIME& frameDuration,
                        DWORD& imageBytes,
                        VideoPixelFormat* pixelFormat = nullptr);
HRESULT ConfigureVideoPin(IPin* videoPin, int wantedWidth, int wantedHeight,
                          int wantedFps, VideoPixelFormat wantedFormat,
                          DWORD& imageBytes, UINT32& stride,
                          int& configuredFps,
                          VideoPixelFormat& configuredFormat);
HRESULT GetActiveVideoPinFormat(IPin* videoPin, AM_MEDIA_TYPE** mediaType);
std::vector<PixelFormatSupport> ProbePixelFormats(
    const std::wstring& captureDeviceId, int width, int height);
