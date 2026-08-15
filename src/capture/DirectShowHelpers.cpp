#include "capture/DirectShowHelpers.h"

#include "app/AppTypes.h"
#include "diagnostics/Logger.h"

namespace {
template <class T>
void SafeRelease(T*& value) { if (value) { value->Release(); value = nullptr; } }
}

void FreeMediaType(AM_MEDIA_TYPE& mediaType) {
    if (mediaType.cbFormat != 0) {
        CoTaskMemFree(mediaType.pbFormat);
        mediaType.cbFormat = 0;
        mediaType.pbFormat = nullptr;
    }
    if (mediaType.pUnk) { mediaType.pUnk->Release(); mediaType.pUnk = nullptr; }
}

void DeleteMediaType(AM_MEDIA_TYPE* mediaType) {
    if (!mediaType) return;
    FreeMediaType(*mediaType);
    CoTaskMemFree(mediaType);
}

HRESULT FindOutputPinByName(IBaseFilter* filter, const wchar_t* name, IPin** out) {
    if (!filter || !out) return E_POINTER;
    *out = nullptr;
    IEnumPins* pins = nullptr;
    HRESULT hr = filter->EnumPins(&pins);
    if (FAILED(hr)) return hr;
    IPin* pin = nullptr;
    while (pins->Next(1, &pin, nullptr) == S_OK) {
        PIN_DIRECTION direction{};
        PIN_INFO info{};
        if (SUCCEEDED(pin->QueryDirection(&direction)) && direction == PINDIR_OUTPUT &&
            SUCCEEDED(pin->QueryPinInfo(&info))) {
            if (info.pFilter) info.pFilter->Release();
            if (_wcsicmp(info.achName, name) == 0) {
                *out = pin;
                pins->Release();
                return S_OK;
            }
        }
        pin->Release();
    }
    pins->Release();
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

HRESULT GetFirstPin(IBaseFilter* filter, PIN_DIRECTION wanted, IPin** out) {
    if (!filter || !out) return E_POINTER;
    *out = nullptr;
    IEnumPins* pins = nullptr;
    HRESULT hr = filter->EnumPins(&pins);
    if (FAILED(hr)) return hr;
    IPin* pin = nullptr;
    while (pins->Next(1, &pin, nullptr) == S_OK) {
        PIN_DIRECTION direction{};
        if (SUCCEEDED(pin->QueryDirection(&direction)) && direction == wanted) {
            *out = pin;
            pins->Release();
            return S_OK;
        }
        pin->Release();
    }
    pins->Release();
    return E_FAIL;
}

HRESULT FindOutputPinByMajorType(IBaseFilter* filter, const GUID& majorType, IPin** out) {
    if (!filter || !out) return E_POINTER;
    *out = nullptr;
    IEnumPins* pins = nullptr;
    HRESULT hr = filter->EnumPins(&pins);
    if (FAILED(hr)) return hr;
    IPin* pin = nullptr;
    while (pins->Next(1, &pin, nullptr) == S_OK) {
        PIN_DIRECTION direction{};
        if (SUCCEEDED(pin->QueryDirection(&direction)) && direction == PINDIR_OUTPUT) {
            IEnumMediaTypes* types = nullptr;
            if (SUCCEEDED(pin->EnumMediaTypes(&types))) {
                AM_MEDIA_TYPE* type = nullptr;
                while (types->Next(1, &type, nullptr) == S_OK) {
                    const bool matches = type && type->majortype == majorType;
                    DeleteMediaType(type);
                    if (matches) { SafeRelease(types); *out = pin; SafeRelease(pins); return S_OK; }
                }
                SafeRelease(types);
            }
        }
        SafeRelease(pin);
    }
    SafeRelease(pins);
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

void LogFilterPins(IBaseFilter* filter, const wchar_t* label) {
    if (!filter || !label) return;
    IEnumPins* pins = nullptr;
    if (FAILED(filter->EnumPins(&pins))) return;
    TeeFwprintf(stderr, L"[capture] %s pin diagnostics:\n", label);
    IPin* pin = nullptr;
    while (pins->Next(1, &pin, nullptr) == S_OK) {
        PIN_INFO info{}; PIN_DIRECTION direction{};
        pin->QueryDirection(&direction);
        const bool hasInfo = SUCCEEDED(pin->QueryPinInfo(&info));
        TeeFwprintf(stderr, L"[capture]   %s: %s\n", hasInfo ? info.achName : L"(unnamed pin)",
                    direction == PINDIR_OUTPUT ? L"output" : L"input");
        if (hasInfo && info.pFilter) info.pFilter->Release();
        IEnumMediaTypes* types = nullptr;
        if (SUCCEEDED(pin->EnumMediaTypes(&types))) {
            int index = 0; AM_MEDIA_TYPE* type = nullptr;
            while (index < 12 && types->Next(1, &type, nullptr) == S_OK) {
                wchar_t major[48]{}; wchar_t subtype[48]{};
                StringFromGUID2(type->majortype, major, ARRAYSIZE(major));
                StringFromGUID2(type->subtype, subtype, ARRAYSIZE(subtype));
                TeeFwprintf(stderr, L"[capture]     type %d: %s / %s\n", index + 1, major, subtype);
                DeleteMediaType(type); ++index;
            }
            SafeRelease(types);
        }
        SafeRelease(pin);
    }
    SafeRelease(pins);
}

void SuggestCaptureBuffer(IPin* audioPin) {
    IAMBufferNegotiation* negotiation = nullptr;
    if (FAILED(audioPin->QueryInterface(IID_PPV_ARGS(&negotiation)))) {
        TeeFwprintf(stderr, L"[audio] IAMBufferNegotiation unavailable; driver controls capture buffer.\n");
        return;
    }
    ALLOCATOR_PROPERTIES properties{};
    properties.cBuffers = 4;
    properties.cbBuffer = (kSampleRate * kChannels * (kBitsPerSample / 8) *
                           kRecommendedCaptureBufferMs) / 1000;
    properties.cbAlign = 1;
    HRESULT hr = negotiation->SuggestAllocatorProperties(&properties);
    if (FAILED(hr)) LogHr(L"IAMBufferNegotiation::SuggestAllocatorProperties", hr);
    else TeeFwprintf(stderr, L"[audio] requested DirectShow capture buffer: %d ms (%ld bytes)\n",
                     kRecommendedCaptureBufferMs, properties.cbBuffer);
    negotiation->Release();
}

void ReportConnectedAudioAllocator(IPin* inputPin, std::atomic<LONG>& allocatorFrames,
                                   std::atomic<LONG>& allocatorBuffers) {
    IMemInputPin* memoryInput = nullptr; IMemAllocator* allocator = nullptr;
    ALLOCATOR_PROPERTIES properties{};
    HRESULT hr = inputPin ? inputPin->QueryInterface(IID_PPV_ARGS(&memoryInput)) : E_POINTER;
    if (SUCCEEDED(hr)) hr = memoryInput->GetAllocator(&allocator);
    if (SUCCEEDED(hr)) hr = allocator->GetProperties(&properties);
    if (SUCCEEDED(hr)) {
        constexpr LONG bytesPerFrame = kChannels * (kBitsPerSample / 8);
        const LONG frames = bytesPerFrame > 0 ? properties.cbBuffer / bytesPerFrame : 0;
        allocatorFrames.store(frames, std::memory_order_release);
        allocatorBuffers.store(properties.cBuffers, std::memory_order_release);
        TeeFwprintf(stderr, L"[audio] actual DirectShow allocator: %ld buffers x %ld bytes (%ld frames / %.2f ms each)\n",
                    properties.cBuffers, properties.cbBuffer, frames, 1000.0 * frames / kSampleRate);
    } else LogHr(L"DirectShow audio allocator query", hr);
    SafeRelease(allocator); SafeRelease(memoryInput);
}
