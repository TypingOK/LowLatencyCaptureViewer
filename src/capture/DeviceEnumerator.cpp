#include "capture/DeviceEnumerator.h"

#include "diagnostics/Logger.h"

#include <algorithm>
#include <cwctype>

namespace {

template <class T>
void SafeRelease(T*& value) {
    if (value) {
        value->Release();
        value = nullptr;
    }
}

std::wstring MonikerDisplayName(IMoniker* moniker) {
    if (!moniker) return {};
    IBindCtx* bindContext = nullptr;
    if (FAILED(CreateBindCtx(0, &bindContext))) return {};
    LPOLESTR value = nullptr;
    std::wstring result;
    if (SUCCEEDED(moniker->GetDisplayName(bindContext, nullptr, &value)) && value) {
        result = value;
    }
    CoTaskMemFree(value);
    bindContext->Release();
    return result;
}

std::wstring MonikerFriendlyName(IMoniker* moniker) {
    if (!moniker) return {};
    IPropertyBag* bag = nullptr;
    VARIANT value;
    VariantInit(&value);
    std::wstring result;
    if (SUCCEEDED(moniker->BindToStorage(nullptr, nullptr, IID_PPV_ARGS(&bag))) &&
        SUCCEEDED(bag->Read(L"FriendlyName", &value, nullptr)) &&
        value.vt == VT_BSTR && value.bstrVal) {
        result = value.bstrVal;
    }
    VariantClear(&value);
    SafeRelease(bag);
    return result;
}

std::vector<CaptureDeviceInfo> EnumerateInputDevices(const CLSID& category) {
    std::vector<CaptureDeviceInfo> devices;
    HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitialize = SUCCEEDED(initHr);
    if (initHr == RPC_E_CHANGED_MODE) initHr = S_OK;
    if (FAILED(initHr)) return devices;
    ICreateDevEnum* deviceEnumerator = nullptr;
    IEnumMoniker* monikers = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&deviceEnumerator));
    if (SUCCEEDED(hr)) hr = deviceEnumerator->CreateClassEnumerator(category, &monikers, 0);
    IMoniker* moniker = nullptr;
    while (monikers && monikers->Next(1, &moniker, nullptr) == S_OK) {
        CaptureDeviceInfo info{};
        info.id = MonikerDisplayName(moniker);
        info.name = MonikerFriendlyName(moniker);
        if (!info.id.empty() && !info.name.empty()) devices.push_back(std::move(info));
        SafeRelease(moniker);
    }
    SafeRelease(monikers);
    SafeRelease(deviceEnumerator);
    if (uninitialize) CoUninitialize();
    return devices;
}

}  // namespace

std::vector<CaptureDeviceInfo> EnumerateCaptureDevices() {
    return EnumerateInputDevices(CLSID_VideoInputDeviceCategory);
}

std::vector<CaptureDeviceInfo> EnumerateCaptureAudioDevices() {
    return EnumerateInputDevices(CLSID_AudioInputDeviceCategory);
}

std::wstring NormalizedDeviceName(const std::wstring& value) {
    std::wstring normalized;
    bool previousWasSpace = true;
    for (const wchar_t ch : value) {
        if (std::iswalnum(ch)) {
            normalized.push_back(static_cast<wchar_t>(std::towlower(ch)));
            previousWasSpace = false;
        } else if (!previousWasSpace) {
            normalized.push_back(L' ');
            previousWasSpace = true;
        }
    }
    while (!normalized.empty() && normalized.back() == L' ') normalized.pop_back();
    return normalized;
}

int RelatedCaptureAudioScore(const std::wstring& videoName,
                             const std::wstring& audioName) {
    const std::wstring video = NormalizedDeviceName(videoName);
    const std::wstring audio = NormalizedDeviceName(audioName);
    if (video.empty() || audio.empty()) return 0;
    if (video == audio) return 1000;
    if (video.find(audio) != std::wstring::npos ||
        audio.find(video) != std::wstring::npos) return 800;
    int score = 0;
    size_t start = 0;
    while (start < video.size()) {
        const size_t end = video.find(L' ', start);
        const std::wstring token = video.substr(
            start, end == std::wstring::npos ? std::wstring::npos : end - start);
        if (token.size() >= 3 && token != L"avermedia" && token != L"elgato" &&
            token != L"capture" && token != L"video" && token != L"audio" &&
            audio.find(token) != std::wstring::npos) {
            score += 100;
        }
        if (end == std::wstring::npos) break;
        start = end + 1;
    }
    return score;
}

HRESULT FindCaptureFilter(const std::wstring& selectedId, IBaseFilter** out,
                          std::wstring* selectedName) {
    if (!out) return E_POINTER;
    *out = nullptr;
    ICreateDevEnum* devEnum = nullptr;
    IEnumMoniker* enumMon = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&devEnum));
    if (FAILED(hr)) return hr;
    hr = devEnum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &enumMon, 0);
    if (hr != S_OK) {
        SafeRelease(devEnum);
        return E_FAIL;
    }
    IMoniker* mon = nullptr;
    IMoniker* selectedMoniker = nullptr;
    std::wstring chosenName;
    int chosenRank = 0;
    while (enumMon->Next(1, &mon, nullptr) == S_OK) {
        const std::wstring name = MonikerFriendlyName(mon);
        const std::wstring id = MonikerDisplayName(mon);
        if (!name.empty()) TeeFwprintf(stderr, L"[capture] video device: %s\n", name.c_str());
        int rank = 0;
        if (!selectedId.empty()) {
            if (id == selectedId) rank = 100;
        } else {
            std::wstring lowerName(name);
            std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(),
                           [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
            if (_wcsicmp(name.c_str(), kCaptureName) == 0) rank = 30;
            else if (lowerName.find(L"gc573") != std::wstring::npos ||
                     lowerName.find(L"live gamer 4k") != std::wstring::npos) rank = 20;
            else rank = 10;
        }
        if (rank > chosenRank) {
            SafeRelease(selectedMoniker);
            selectedMoniker = mon;
            selectedMoniker->AddRef();
            chosenName = name;
            chosenRank = rank;
        }
        SafeRelease(mon);
    }
    if (selectedMoniker) {
        hr = selectedMoniker->BindToObject(nullptr, nullptr, IID_PPV_ARGS(out));
        if (SUCCEEDED(hr)) {
            TeeFwprintf(stderr, L"[capture] selected device: %s%s\n", chosenName.c_str(),
                        selectedId.empty() ? L" (auto)" : L"");
            if (selectedName) *selectedName = chosenName;
        }
    } else {
        hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    SafeRelease(selectedMoniker);
    SafeRelease(enumMon);
    SafeRelease(devEnum);
    return hr;
}

HRESULT FindCaptureAudioFilter(const std::wstring& selectedId,
                               const std::wstring& videoName, IBaseFilter** out,
                               std::wstring* selectedName) {
    if (!out) return E_POINTER;
    *out = nullptr;
    ICreateDevEnum* devEnum = nullptr;
    IEnumMoniker* enumMon = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&devEnum));
    if (FAILED(hr)) return hr;
    hr = devEnum->CreateClassEnumerator(CLSID_AudioInputDeviceCategory, &enumMon, 0);
    if (hr != S_OK) {
        SafeRelease(devEnum);
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    IMoniker* mon = nullptr;
    IMoniker* chosen = nullptr;
    std::wstring chosenName;
    int chosenScore = 0;
    while (enumMon->Next(1, &mon, nullptr) == S_OK) {
        const std::wstring name = MonikerFriendlyName(mon);
        const std::wstring id = MonikerDisplayName(mon);
        if (!name.empty()) TeeFwprintf(stderr, L"[capture] audio input: %s\n", name.c_str());
        const int score = !selectedId.empty() ? (id == selectedId ? 10000 : 0)
                                              : RelatedCaptureAudioScore(videoName, name);
        if (score > chosenScore) {
            SafeRelease(chosen);
            chosen = mon;
            chosen->AddRef();
            chosenName = name;
            chosenScore = score;
        }
        SafeRelease(mon);
    }
    if (chosen) {
        hr = chosen->BindToObject(nullptr, nullptr, IID_PPV_ARGS(out));
        if (SUCCEEDED(hr)) {
            TeeFwprintf(stderr, L"[capture] selected audio input: %s%s\n", chosenName.c_str(),
                        selectedId.empty() ? L" (auto match)" : L"");
            if (selectedName) *selectedName = chosenName;
        }
    } else {
        hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    SafeRelease(chosen);
    SafeRelease(enumMon);
    SafeRelease(devEnum);
    return hr;
}
