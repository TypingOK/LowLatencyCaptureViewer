#include "capture/AudioOnlyCaptureGraph.h"
#include "app/AppTypes.h"
#include "capture/CaptureGraph.h"
#include "capture/DeviceEnumerator.h"
#include "capture/DirectShowHelpers.h"
#include "capture/PcmAudioBranch.h"

namespace {
template <class T> void Release(T *&value) {
  if (value) {
    value->Release();
    value = nullptr;
  }
}
} // namespace

ExactPcmProbeResult
ProbeExactCapturePcm(const std::wstring &captureDeviceId,
                     const std::wstring &captureAudioDeviceId) {
  ExactPcmProbeResult result{};
  const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (FAILED(init) && init != RPC_E_CHANGED_MODE) {
    result.result = init;
    return result;
  }
  IBaseFilter *source = nullptr;
  IPin *pin = nullptr;
  HRESULT hr = E_FAIL;
  if (!captureAudioDeviceId.empty())
    hr = FindCaptureAudioFilter(captureAudioDeviceId, L"", &source,
                                &result.deviceName);
  else
    hr = FindCaptureFilter(captureDeviceId, &source, &result.deviceName);
  if (SUCCEEDED(hr))
    hr = FindOutputPinByMajorType(source, MEDIATYPE_Audio, &pin);
  if (SUCCEEDED(hr)) {
    IEnumMediaTypes *types = nullptr;
    hr = pin->EnumMediaTypes(&types);
    if (SUCCEEDED(hr) && types) {
      AM_MEDIA_TYPE *type = nullptr;
      while (types->Next(1, &type, nullptr) == S_OK) {
        if (type && IsExactCapturePcmMediaType(*type))
          result.available = true;
        DeleteMediaType(type);
        type = nullptr;
        if (result.available)
          break;
      }
      types->Release();
      hr = result.available ? S_OK : VFW_E_TYPE_NOT_ACCEPTED;
    }
  }
  result.result = hr;
  Release(pin);
  Release(source);
  if (SUCCEEDED(init))
    CoUninitialize();
  return result;
}

void AssignAudioOnlyCaptureNames(bool separateAudioDevice,
                                 const std::wstring &sourceName,
                                 std::wstring &captureDeviceName,
                                 std::wstring &captureAudioDeviceName) {
  captureAudioDeviceName = sourceName;
  if (separateAudioDevice)
    captureDeviceName.clear();
  else
    captureDeviceName = sourceName;
}

bool RunAudioOnlyCapture(AudioOnlyCaptureRuntime &runtime) {
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    return false;
  CaptureGraph graph;
  PcmAudioBranch audioBranch;
  IBaseFilter *source = nullptr;
  IPin *audioPin = nullptr;
  bool running = false;
  bool runAttempted = false;
  do {
    HRESULT hr = E_FAIL;
    if (!runtime.settings.captureAudioDeviceId.empty()) {
      std::wstring sourceName;
      hr = FindCaptureAudioFilter(runtime.settings.captureAudioDeviceId, L"",
                                  &source, &sourceName);
      if (SUCCEEDED(hr))
        AssignAudioOnlyCaptureNames(true, sourceName,
                                    runtime.activeCaptureDeviceName,
                                    runtime.activeCaptureAudioDeviceName);
    } else {
      std::wstring sourceName;
      hr = FindCaptureFilter(runtime.settings.captureDeviceId, &source,
                             &sourceName);
      if (SUCCEEDED(hr)) {
        AssignAudioOnlyCaptureNames(false, sourceName,
                                    runtime.activeCaptureDeviceName,
                                    runtime.activeCaptureAudioDeviceName);
        hr = FindOutputPinByName(source, kAudioPinName, &audioPin);
        if (FAILED(hr))
          hr = FindOutputPinByMajorType(source, MEDIATYPE_Audio, &audioPin);
      }
    }
    if (FAILED(hr) || FAILED(hr = graph.Create()) ||
        FAILED(hr = graph.graph()->AddFilter(source, L"Audio Capture")))
      break;
    if (!audioPin && FAILED(hr = FindOutputPinByMajorType(
                                source, MEDIATYPE_Audio, &audioPin)))
      break;
    SuggestCaptureBuffer(audioPin);
    if (FAILED(hr = audioBranch.Connect(
                   *graph.graph(), *audioPin,
                   {runtime.ring, runtime.stats, runtime.trackingStartMs,
                    &runtime.spectrumTap, runtime.allocatorFrames,
                    runtime.allocatorBuffers})))
      break;
    runAttempted = true;
    if (FAILED(hr = graph.control()->Run()))
      break;
    running = true;
    WaitForSingleObject(runtime.stopEvent, INFINITE);
    graph.control()->Stop();
  } while (false);
  if (runAttempted && graph.control())
    static_cast<void>(graph.control()->Stop());
  audioBranch.DetachCallback();
  audioBranch.ReleaseGraphReferences();
  graph.Reset();
  audioBranch.ReleaseCallback();
  Release(audioPin);
  Release(source);
  CoUninitialize();
  return running;
}
