#pragma once

#include "app/AppTypes.h"

#include <dshow.h>

#include <string>
#include <vector>

std::vector<CaptureDeviceInfo> EnumerateCaptureDevices();
std::vector<CaptureDeviceInfo> EnumerateCaptureAudioDevices();

// On success, *out owns one COM reference which the caller must Release().
HRESULT FindCaptureFilter(const std::wstring& selectedId, IBaseFilter** out,
                          std::wstring* selectedName = nullptr);
// On success, *out owns one COM reference which the caller must Release().
HRESULT FindCaptureAudioFilter(const std::wstring& selectedId,
                               const std::wstring& videoName,
                               IBaseFilter** out,
                               std::wstring* selectedName = nullptr);

std::wstring NormalizedDeviceName(const std::wstring& value);
int RelatedCaptureAudioScore(const std::wstring& videoName,
                             const std::wstring& audioName);
