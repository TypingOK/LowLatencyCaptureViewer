#include "capture/AudioOnlyCaptureGraph.h"
#include "app/AppTypes.h"
#include "capture/CaptureGraph.h"
#include "capture/DeviceEnumerator.h"
#include "capture/DirectShowHelpers.h"

namespace {
template <class T> void Release(T*& value) { if (value) { value->Release(); value = nullptr; } }
WAVEFORMATEX PcmFormat() { WAVEFORMATEX f{}; f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = kChannels; f.nSamplesPerSec = kSampleRate; f.wBitsPerSample = kBitsPerSample; f.nBlockAlign = 4; f.nAvgBytesPerSec = kSampleRate * f.nBlockAlign; return f; }
}

bool RunAudioOnlyCapture(AudioOnlyCaptureRuntime& runtime) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
    CaptureGraph graph;
    if (FAILED(graph.Create())) { CoUninitialize(); return false; }
    IBaseFilter *source = nullptr, *grabberFilter = nullptr, *nullRenderer = nullptr;
    ISampleGrabber* grabber = nullptr; ISampleGrabberCB* callback = nullptr;
    IPin *audioPin = nullptr, *grabberIn = nullptr, *grabberOut = nullptr, *nullIn = nullptr;
    bool running = false;
    do {
        HRESULT hr = E_FAIL;
        if (!runtime.settings.captureAudioDeviceId.empty()) {
            hr = FindCaptureAudioFilter(runtime.settings.captureAudioDeviceId, L"", &source, &runtime.activeCaptureAudioDeviceName);
        } else {
            hr = FindCaptureFilter(runtime.settings.captureDeviceId, &source, &runtime.activeCaptureDeviceName);
            if (SUCCEEDED(hr)) { runtime.activeCaptureAudioDeviceName = runtime.activeCaptureDeviceName; hr = FindOutputPinByName(source, kAudioPinName, &audioPin); if (FAILED(hr)) hr = FindOutputPinByMajorType(source, MEDIATYPE_Audio, &audioPin); }
        }
        if (FAILED(hr) || FAILED(graph.graph()->AddFilter(source, L"Audio Capture"))) break;
        if (!audioPin && FAILED(FindOutputPinByMajorType(source, MEDIATYPE_Audio, &audioPin))) break;
        SuggestCaptureBuffer(audioPin);
        if (FAILED(CoCreateInstance(CLSID_SampleGrabber, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&grabberFilter))) || FAILED(graph.graph()->AddFilter(grabberFilter, L"PCM Latest Audio")) || FAILED(grabberFilter->QueryInterface(__uuidof(ISampleGrabber), reinterpret_cast<void**>(&grabber)))) break;
        WAVEFORMATEX format = PcmFormat(); AM_MEDIA_TYPE type{}; type.majortype=MEDIATYPE_Audio; type.subtype=MEDIASUBTYPE_PCM; type.bFixedSizeSamples=TRUE; type.lSampleSize=format.nBlockAlign; type.formattype=FORMAT_WaveFormatEx; type.cbFormat=sizeof(format); type.pbFormat=reinterpret_cast<BYTE*>(&format);
        if (FAILED(grabber->SetMediaType(&type))) break;
        grabber->SetOneShot(FALSE); grabber->SetBufferSamples(FALSE);
        callback = CreateAudioCaptureCallback(runtime.ring, runtime.stats, runtime.trackingStartMs, &runtime.spectrumTap);
        if (FAILED(grabber->SetCallback(callback, 0)) || FAILED(CoCreateInstance(CLSID_NullRenderer, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&nullRenderer))) || FAILED(graph.graph()->AddFilter(nullRenderer, L"Audio Null Renderer")) || FAILED(GetFirstPin(grabberFilter, PINDIR_INPUT, &grabberIn)) || FAILED(GetFirstPin(grabberFilter, PINDIR_OUTPUT, &grabberOut)) || FAILED(GetFirstPin(nullRenderer, PINDIR_INPUT, &nullIn)) || FAILED(graph.graph()->Connect(audioPin, grabberIn))) break;
        ReportConnectedAudioAllocator(grabberIn, runtime.allocatorFrames, runtime.allocatorBuffers);
        if (FAILED(graph.graph()->Connect(grabberOut, nullIn)) || FAILED(graph.control()->Run())) break;
        running = true; WaitForSingleObject(runtime.stopEvent, INFINITE); graph.control()->Stop();
    } while (false);
    if (grabber) grabber->SetCallback(nullptr, 0);
    Release(callback); Release(nullIn); Release(grabberOut); Release(grabberIn); Release(audioPin); Release(nullRenderer); Release(grabber); Release(grabberFilter); Release(source);
    CoUninitialize(); return running;
}
