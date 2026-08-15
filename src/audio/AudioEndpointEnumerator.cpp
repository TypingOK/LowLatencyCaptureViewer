#include "audio/AudioEndpointEnumerator.h"
#include "app/AppTypes.h"
#include <propkey.h>
#include <functiondiscoverykeys_devpkey.h>
#include <chrono>
#include <algorithm>

namespace {
template <class T> void SafeRelease(T*& value) { if (value) { value->Release(); value = nullptr; } }
WAVEFORMATEX PcmOutputFormat() {
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM; format.nChannels = kChannels;
    format.nSamplesPerSec = kSampleRate; format.wBitsPerSample = kBitsPerSample;
    format.nBlockAlign = format.nChannels * format.wBitsPerSample / 8;
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    return format;
}
}  // namespace

UINT32 ClosestSupportedSharedPeriod(
    UINT32 requestedFrames, const AudioClient3Support& support) {
    if (!support.supported || support.fundamentalFrames == 0) return 0;

    const UINT32 fundamental = support.fundamentalFrames;
    const UINT32 firstMultiple =
        (support.minimumFrames + fundamental - 1) / fundamental;
    const UINT32 lastMultiple = support.maximumFrames / fundamental;
    if (firstMultiple > lastMultiple) return 0;

    UINT32 requestedMultiple =
        (requestedFrames + fundamental / 2) / fundamental;
    requestedMultiple = (std::max)(firstMultiple, requestedMultiple);
    requestedMultiple = (std::min)(lastMultiple, requestedMultiple);
    return requestedMultiple * fundamental;
}

namespace {
AudioClient3Support QueryAudioClient3Support(IMMDevice* device) {
    AudioClient3Support support{};
    const auto begin = std::chrono::steady_clock::now();

    IAudioClient* baseClient = nullptr;
    IAudioClient3* client3 = nullptr;
    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER,
                                  nullptr,
                                  reinterpret_cast<void**>(&baseClient));
    if (SUCCEEDED(hr)) {
        hr = baseClient->QueryInterface(IID_PPV_ARGS(&client3));
    }
    if (SUCCEEDED(hr)) {
        AudioClientProperties properties{};
        properties.cbSize = sizeof(properties);
        properties.eCategory = AudioCategory_Media;
        const HRESULT propertiesHr = client3->SetClientProperties(&properties);
        if (FAILED(propertiesHr)) hr = propertiesHr;
    }
    if (SUCCEEDED(hr)) {
        const WAVEFORMATEX wf = PcmOutputFormat();
        hr = client3->GetSharedModeEnginePeriod(
            &wf, &support.defaultFrames, &support.fundamentalFrames,
            &support.minimumFrames, &support.maximumFrames);
    }

    support.result = hr;
    support.supported = SUCCEEDED(hr) && support.defaultFrames != 0 &&
                        support.fundamentalFrames != 0 &&
                        support.minimumFrames != 0 &&
                        support.maximumFrames >= support.minimumFrames;
    const auto end = std::chrono::steady_clock::now();
    support.probeMilliseconds =
        std::chrono::duration<double, std::milli>(end - begin).count();

    SafeRelease(client3);
    SafeRelease(baseClient);
    return support;
}

}  // namespace

HRESULT GetConfiguredAudioEndpoint(IMMDeviceEnumerator* enumerator,
                                          const std::wstring& endpointId,
                                          IMMDevice** device) {
    if (!enumerator || !device) return E_POINTER;
    *device = nullptr;
    return endpointId.empty()
               ? enumerator->GetDefaultAudioEndpoint(
                     eRender, eConsole, device)
               : enumerator->GetDevice(endpointId.c_str(), device);
}

AudioClient3Support ProbeAudioClient3Support(
    const std::wstring& endpointId) {
    AudioClient3Support support{};
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize = SUCCEEDED(hr);
    if (hr == RPC_E_CHANGED_MODE) hr = S_OK;
    if (FAILED(hr)) {
        support.result = hr;
        return support;
    }

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                          CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enumerator));
    if (SUCCEEDED(hr)) {
        hr = GetConfiguredAudioEndpoint(enumerator, endpointId, &device);
    }
    if (SUCCEEDED(hr)) {
        support = QueryAudioClient3Support(device);
    } else {
        support.result = hr;
    }

    SafeRelease(device);
    SafeRelease(enumerator);
    if (uninitialize) CoUninitialize();
    return support;
}

std::wstring AudioEndpointFriendlyName(IMMDevice* device) {
    IPropertyStore* store = nullptr;
    PROPVARIANT value;
    PropVariantInit(&value);
    std::wstring result;
    if (device && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)) &&
        SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) &&
        value.vt == VT_LPWSTR && value.pwszVal) {
        result = value.pwszVal;
    }
    PropVariantClear(&value);
    SafeRelease(store);
    return result;
}

std::vector<AudioEndpointInfo> EnumerateAudioEndpoints() {
    std::vector<AudioEndpointInfo> endpoints;
    HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitialize = SUCCEEDED(initHr);
    if (initHr == RPC_E_CHANGED_MODE) initHr = S_OK;
    if (FAILED(initHr)) return endpoints;
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDeviceCollection* collection = nullptr;
    IMMDevice* defaultDevice = nullptr;
    LPWSTR defaultIdRaw = nullptr;
    std::wstring defaultId;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&enumerator));
    if (SUCCEEDED(hr)) {
        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(
                eRender, eConsole, &defaultDevice)) &&
            SUCCEEDED(defaultDevice->GetId(&defaultIdRaw)) && defaultIdRaw) {
            defaultId = defaultIdRaw;
        }
        hr = enumerator->EnumAudioEndpoints(
            eRender, DEVICE_STATE_ACTIVE, &collection);
    }
    UINT count = 0;
    if (collection) collection->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        IMMDevice* device = nullptr;
        LPWSTR idRaw = nullptr;
        if (SUCCEEDED(collection->Item(i, &device)) &&
            SUCCEEDED(device->GetId(&idRaw)) && idRaw) {
            AudioEndpointInfo info{};
            info.id = idRaw;
            info.name = AudioEndpointFriendlyName(device);
            info.isDefault = info.id == defaultId;
            if (!info.name.empty()) endpoints.push_back(std::move(info));
        }
        CoTaskMemFree(idRaw);
        SafeRelease(device);
    }
    CoTaskMemFree(defaultIdRaw);
    SafeRelease(defaultDevice);
    SafeRelease(collection);
    SafeRelease(enumerator);
    if (uninitialize) CoUninitialize();
    return endpoints;
}

std::wstring ConfiguredAudioEndpointName(
    const std::wstring& endpointId, const wchar_t* missingName,
    const wchar_t* defaultSuffix, const wchar_t* defaultName) {
    const auto endpoints = EnumerateAudioEndpoints();
    if (!endpointId.empty()) {
        for (const auto& endpoint : endpoints) {
            if (endpoint.id == endpointId) return endpoint.name;
        }
        return missingName;
    }
    for (const auto& endpoint : endpoints) {
        if (endpoint.isDefault) return endpoint.name + defaultSuffix;
    }
    return defaultName;
}
