#include "capture/AudioOnlyCaptureGraph.h"
#include "app/AppTypes.h"
#include "capture/CaptureGraph.h"
#include "capture/DeviceEnumerator.h"
#include "capture/DirectShowHelpers.h"
#include "capture/PcmAudioBranch.h"

namespace { template<class T> void Release(T*& value) { if (value) { value->Release(); value=nullptr; } } }

void AssignAudioOnlyCaptureNames(bool separateAudioDevice,
                                 const std::wstring& sourceName,
                                 std::wstring& captureDeviceName,
                                 std::wstring& captureAudioDeviceName) {
    captureAudioDeviceName = sourceName;
    if (separateAudioDevice) captureDeviceName.clear();
    else captureDeviceName = sourceName;
}

bool RunAudioOnlyCapture(AudioOnlyCaptureRuntime& runtime) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
    CaptureGraph graph; PcmAudioBranch audioBranch; IBaseFilter* source=nullptr; IPin* audioPin=nullptr; bool running=false; bool runAttempted=false;
    do {
        HRESULT hr = E_FAIL;
        if (!runtime.settings.captureAudioDeviceId.empty()) {
            std::wstring sourceName;
            hr=FindCaptureAudioFilter(runtime.settings.captureAudioDeviceId,L"",&source,&sourceName);
            if (SUCCEEDED(hr)) AssignAudioOnlyCaptureNames(true, sourceName,
                runtime.activeCaptureDeviceName, runtime.activeCaptureAudioDeviceName);
        } else {
            std::wstring sourceName;
            hr=FindCaptureFilter(runtime.settings.captureDeviceId,&source,&sourceName);
            if(SUCCEEDED(hr)){
                AssignAudioOnlyCaptureNames(false, sourceName,
                    runtime.activeCaptureDeviceName, runtime.activeCaptureAudioDeviceName);
                hr=FindOutputPinByName(source,kAudioPinName,&audioPin);
                if(FAILED(hr))hr=FindOutputPinByMajorType(source,MEDIATYPE_Audio,&audioPin);
            }
        }
        if (FAILED(hr) || FAILED(hr=graph.Create()) || FAILED(hr=graph.graph()->AddFilter(source,L"Audio Capture"))) break;
        if (!audioPin && FAILED(hr=FindOutputPinByMajorType(source,MEDIATYPE_Audio,&audioPin))) break;
        SuggestCaptureBuffer(audioPin);
        if (FAILED(hr=audioBranch.Connect(*graph.graph(),*audioPin,{runtime.ring,runtime.stats,runtime.trackingStartMs,&runtime.spectrumTap,runtime.allocatorFrames,runtime.allocatorBuffers}))) break;
        runAttempted=true; if (FAILED(hr=graph.control()->Run())) break;
        running=true; WaitForSingleObject(runtime.stopEvent,INFINITE); graph.control()->Stop();
    } while(false);
    if(runAttempted && graph.control()) static_cast<void>(graph.control()->Stop());
    audioBranch.DetachCallback(); audioBranch.ReleaseGraphReferences(); graph.Reset();
    audioBranch.ReleaseCallback(); Release(audioPin); Release(source);
    CoUninitialize(); return running;
}
