#pragma once

#include "app/AppTypes.h"

#include <mmdeviceapi.h>
#include <audioclient.h>

#include <string>
#include <vector>

struct AudioClient3Support {
    bool supported = false;
    HRESULT result = E_FAIL;
    UINT32 defaultFrames = 0;
    UINT32 fundamentalFrames = 0;
    UINT32 minimumFrames = 0;
    UINT32 maximumFrames = 0;
    double probeMilliseconds = 0.0;
};

UINT32 ClosestSupportedSharedPeriod(UINT32 requestedFrames,
                                    const AudioClient3Support& support);
AudioClient3Support ProbeAudioClient3Support(const std::wstring& endpointId);
HRESULT GetConfiguredAudioEndpoint(IMMDeviceEnumerator* enumerator,
                                   const std::wstring& endpointId,
                                   IMMDevice** device);
std::wstring AudioEndpointFriendlyName(IMMDevice* device);
std::vector<AudioEndpointInfo> EnumerateAudioEndpoints();
std::wstring ConfiguredAudioEndpointName(const std::wstring& endpointId,
                                         const wchar_t* missingName,
                                         const wchar_t* defaultSuffix,
                                         const wchar_t* defaultName);
