#pragma once

#include "capture/DirectShowTypes.h"

#include <atomic>

// Frees nested AM_MEDIA_TYPE storage. DeleteMediaType also frees the outer allocation.
void FreeMediaType(AM_MEDIA_TYPE& mediaType);
void DeleteMediaType(AM_MEDIA_TYPE* mediaType);

// Successful IPin results carry one COM reference owned by the caller.
HRESULT FindOutputPinByName(IBaseFilter* filter, const wchar_t* name, IPin** out);
HRESULT GetFirstPin(IBaseFilter* filter, PIN_DIRECTION wanted, IPin** out);
HRESULT FindOutputPinByMajorType(IBaseFilter* filter, const GUID& majorType, IPin** out);
void LogFilterPins(IBaseFilter* filter, const wchar_t* label);
void SuggestCaptureBuffer(IPin* audioPin);
void ReportConnectedAudioAllocator(IPin* inputPin,
                                   std::atomic<LONG>& allocatorFrames,
                                   std::atomic<LONG>& allocatorBuffers);
