#include "capture/PcmAudioBranch.h"

#include "app/AppTypes.h"
#include "audio/PcmRingBuffer.h"
#include "capture/DirectShowHelpers.h"
#include <ks.h>
#include <ksmedia.h>
#include <memory>

namespace {
template<class T> void Release(T*& value) { if (value) { value->Release(); value=nullptr; } }
AM_MEDIA_TYPE* SelectSupportedCaptureAudioMediaTypeImpl(IPin& pin,
                                                        CaptureAudioFormat& format,
                                                        CaptureAudioFormatRejection* rejection) {
    IEnumMediaTypes* types=nullptr; if(FAILED(pin.EnumMediaTypes(&types))||!types)return nullptr;
    AM_MEDIA_TYPE* selected=nullptr; AM_MEDIA_TYPE* type=nullptr;
    CaptureAudioFormatRejection firstRejection = CaptureAudioFormatRejection::Malformed;
    while(types->Next(1,&type,nullptr)==S_OK){
        const auto result = type ? ClassifyCaptureAudioMediaType(*type)
                                 : CaptureAudioFormatResult{};
        if(result.supported){format=result.format;selected=type;break;}
        if (firstRejection == CaptureAudioFormatRejection::Malformed ||
            result.reason == CaptureAudioFormatRejection::SampleRate) {
            firstRejection = result.reason;
        }
        DeleteMediaType(type);type=nullptr;
    }
    types->Release();
    if (rejection && !selected) *rejection = firstRejection;
    return selected;
}
}

AM_MEDIA_TYPE* SelectSupportedCaptureAudioMediaType(IPin& pin,
                                                     CaptureAudioFormat& format,
                                                     CaptureAudioFormatRejection* rejection) {
    return SelectSupportedCaptureAudioMediaTypeImpl(pin, format, rejection);
}

bool IsSupportedCaptureAudioMediaType(const AM_MEDIA_TYPE& type) noexcept {
    return ClassifyCaptureAudioMediaType(type).supported;
}

PcmAudioBranch::~PcmAudioBranch() { Reset(); }
HRESULT PcmAudioBranch::Connect(IGraphBuilder& graph, IPin& sourcePin, const PcmAudioBranchConfig& config) {
    Reset(); HRESULT hr = CoCreateInstance(CLSID_SampleGrabber, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&grabberFilter_));
    if (FAILED(hr)) return hr; if (FAILED(hr=graph.AddFilter(grabberFilter_, L"PCM Latest Audio"))) return hr;
    if (FAILED(hr=grabberFilter_->QueryInterface(__uuidof(ISampleGrabber), reinterpret_cast<void**>(&grabber_)))) return hr;
    CaptureAudioFormat format{};
    std::unique_ptr<AM_MEDIA_TYPE,decltype(&DeleteMediaType)> type(
        SelectSupportedCaptureAudioMediaType(sourcePin, format),DeleteMediaType);
    if(!type)return VFW_E_TYPE_NOT_ACCEPTED;
    if (FAILED(hr=grabber_->SetMediaType(type.get()))) return hr; if (FAILED(hr=grabber_->SetOneShot(FALSE))) return hr; if (FAILED(hr=grabber_->SetBufferSamples(FALSE))) return hr;
    callback_=CreateAudioCaptureCallback(config.ring, config.stats,
                                          config.trackingStartMs, format);
    if (FAILED(hr=grabber_->SetCallback(callback_,0))) return hr;
    if (FAILED(hr=CoCreateInstance(CLSID_NullRenderer,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&nullRenderer_)))) return hr;
    if (FAILED(hr=graph.AddFilter(nullRenderer_,L"Audio Null Renderer"))) return hr;
    if (FAILED(hr=GetFirstPin(grabberFilter_,PINDIR_INPUT,&grabberIn_)) || FAILED(hr=GetFirstPin(grabberFilter_,PINDIR_OUTPUT,&grabberOut_)) || FAILED(hr=GetFirstPin(nullRenderer_,PINDIR_INPUT,&nullIn_))) return hr;
    if (FAILED(hr=graph.ConnectDirect(&sourcePin,grabberIn_,type.get()))) return hr; ReportConnectedAudioAllocator(grabberIn_,config.allocatorFrames,config.allocatorBuffers);
    return graph.ConnectDirect(grabberOut_,nullIn_,nullptr);
}
void PcmAudioBranch::DetachCallback() noexcept { if (grabber_) static_cast<void>(grabber_->SetCallback(nullptr,0)); }
void PcmAudioBranch::ReleaseGraphReferences() noexcept { Release(nullIn_); Release(grabberOut_); Release(grabberIn_); Release(nullRenderer_); Release(grabber_); Release(grabberFilter_); }
void PcmAudioBranch::ReleaseCallback() noexcept { Release(callback_); }
void PcmAudioBranch::Reset() noexcept { DetachCallback(); ReleaseGraphReferences(); ReleaseCallback(); }
