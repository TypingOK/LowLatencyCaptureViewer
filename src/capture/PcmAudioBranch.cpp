#include "capture/PcmAudioBranch.h"

#include "app/AppTypes.h"
#include "audio/PcmRingBuffer.h"
#include "capture/DirectShowHelpers.h"

namespace {
template<class T> void Release(T*& value) { if (value) { value->Release(); value=nullptr; } }
bool SupportsExactPcm(IPin& pin) {
    IEnumMediaTypes* types=nullptr; if(FAILED(pin.EnumMediaTypes(&types))||!types)return false;
    bool supported=false; AM_MEDIA_TYPE* type=nullptr;
    while(types->Next(1,&type,nullptr)==S_OK){
        if(type&&type->majortype==MEDIATYPE_Audio&&type->subtype==MEDIASUBTYPE_PCM&&type->formattype==FORMAT_WaveFormatEx&&type->cbFormat>=sizeof(WAVEFORMATEX)&&type->pbFormat){
            const auto* wave=reinterpret_cast<const WAVEFORMATEX*>(type->pbFormat);
            supported=IsExactCapturePcmFormat(*wave);
        }
        DeleteMediaType(type);type=nullptr;if(supported)break;
    }
    types->Release();return supported;
}
}

bool IsExactCapturePcmFormat(const WAVEFORMATEX& wave) noexcept { return wave.wFormatTag==WAVE_FORMAT_PCM&&wave.nChannels==kChannels&&wave.nSamplesPerSec==kSampleRate&&wave.wBitsPerSample==kBitsPerSample&&wave.nBlockAlign==4&&wave.nAvgBytesPerSec==kSampleRate*4; }

PcmAudioBranch::~PcmAudioBranch() { Reset(); }
HRESULT PcmAudioBranch::Connect(IGraphBuilder& graph, IPin& sourcePin, const PcmAudioBranchConfig& config) {
    Reset(); HRESULT hr = CoCreateInstance(CLSID_SampleGrabber, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&grabberFilter_));
    if (FAILED(hr)) return hr; if (FAILED(hr=graph.AddFilter(grabberFilter_, L"PCM Latest Audio"))) return hr;
    if (FAILED(hr=grabberFilter_->QueryInterface(__uuidof(ISampleGrabber), reinterpret_cast<void**>(&grabber_)))) return hr;
    WAVEFORMATEX format{}; format.wFormatTag=WAVE_FORMAT_PCM; format.nChannels=kChannels; format.nSamplesPerSec=kSampleRate; format.wBitsPerSample=kBitsPerSample; format.nBlockAlign=4; format.nAvgBytesPerSec=kSampleRate*4;
    AM_MEDIA_TYPE type{}; type.majortype=MEDIATYPE_Audio; type.subtype=MEDIASUBTYPE_PCM; type.bFixedSizeSamples=TRUE; type.lSampleSize=format.nBlockAlign; type.formattype=FORMAT_WaveFormatEx; type.cbFormat=sizeof(format); type.pbFormat=reinterpret_cast<BYTE*>(&format);
    if(!SupportsExactPcm(sourcePin))return VFW_E_TYPE_NOT_ACCEPTED;
    if (FAILED(hr=grabber_->SetMediaType(&type))) return hr; if (FAILED(hr=grabber_->SetOneShot(FALSE))) return hr; if (FAILED(hr=grabber_->SetBufferSamples(FALSE))) return hr;
    callback_=CreateAudioCaptureCallback(config.ring, config.stats, config.trackingStartMs, config.spectrumTap);
    if (FAILED(hr=grabber_->SetCallback(callback_,0))) return hr;
    if (FAILED(hr=CoCreateInstance(CLSID_NullRenderer,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&nullRenderer_)))) return hr;
    if (FAILED(hr=graph.AddFilter(nullRenderer_,L"Audio Null Renderer"))) return hr;
    if (FAILED(hr=GetFirstPin(grabberFilter_,PINDIR_INPUT,&grabberIn_)) || FAILED(hr=GetFirstPin(grabberFilter_,PINDIR_OUTPUT,&grabberOut_)) || FAILED(hr=GetFirstPin(nullRenderer_,PINDIR_INPUT,&nullIn_))) return hr;
    if (FAILED(hr=graph.ConnectDirect(&sourcePin,grabberIn_,&type))) return hr; ReportConnectedAudioAllocator(grabberIn_,config.allocatorFrames,config.allocatorBuffers);
    return graph.ConnectDirect(grabberOut_,nullIn_,nullptr);
}
void PcmAudioBranch::DetachCallback() noexcept { if (grabber_) static_cast<void>(grabber_->SetCallback(nullptr,0)); }
void PcmAudioBranch::ReleaseGraphReferences() noexcept { Release(nullIn_); Release(grabberOut_); Release(grabberIn_); Release(nullRenderer_); Release(grabber_); Release(grabberFilter_); }
void PcmAudioBranch::ReleaseCallback() noexcept { Release(callback_); }
void PcmAudioBranch::Reset() noexcept { DetachCallback(); ReleaseGraphReferences(); ReleaseCallback(); }
