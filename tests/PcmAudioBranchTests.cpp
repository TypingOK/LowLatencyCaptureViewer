#include "capture/PcmAudioBranch.h"
#include "capture/CaptureGraph.h"
#include "capture/DirectShowTypes.h"
#include "audio/PcmRingBuffer.h"

#include <atomic>
#include <ks.h>
#include <ksmedia.h>
#include <type_traits>

int wmain() {
    static_assert(!std::is_copy_constructible_v<PcmAudioBranch>);
    static_assert(!std::is_copy_assignable_v<PcmAudioBranch>);
    PcmAudioBranch branch;
    WAVEFORMATEX exact{}; exact.wFormatTag=WAVE_FORMAT_PCM; exact.nChannels=2; exact.nSamplesPerSec=48000; exact.wBitsPerSample=16; exact.nBlockAlign=4; exact.nAvgBytesPerSec=192000;
    if(!IsExactCapturePcmFormat(exact))return 1;
    auto wrongRate=exact;wrongRate.nSamplesPerSec=44100;wrongRate.nAvgBytesPerSec=176400;if(IsExactCapturePcmFormat(wrongRate))return 2;
    auto wrongChannels=exact;wrongChannels.nChannels=1;wrongChannels.nBlockAlign=2;wrongChannels.nAvgBytesPerSec=96000;if(IsExactCapturePcmFormat(wrongChannels))return 3;
    AM_MEDIA_TYPE legacyType{};legacyType.majortype=MEDIATYPE_Audio;legacyType.subtype=MEDIASUBTYPE_PCM;legacyType.formattype=FORMAT_WaveFormatEx;legacyType.cbFormat=sizeof(exact);legacyType.pbFormat=reinterpret_cast<BYTE*>(&exact);if(!IsExactCapturePcmMediaType(legacyType))return 4;
    WAVEFORMATEXTENSIBLE extended{};extended.Format=exact;extended.Format.wFormatTag=WAVE_FORMAT_EXTENSIBLE;extended.Format.cbSize=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX);extended.Samples.wValidBitsPerSample=16;extended.dwChannelMask=KSAUDIO_SPEAKER_STEREO;extended.SubFormat=KSDATAFORMAT_SUBTYPE_PCM;
    AM_MEDIA_TYPE extendedType=legacyType;extendedType.cbFormat=sizeof(extended);extendedType.pbFormat=reinterpret_cast<BYTE*>(&extended);if(!IsExactCapturePcmMediaType(extendedType))return 5;
    extended.SubFormat=MEDIASUBTYPE_IEEE_FLOAT;if(IsExactCapturePcmMediaType(extendedType))return 6;extended.SubFormat=KSDATAFORMAT_SUBTYPE_PCM;extended.Format.cbSize=0;if(IsExactCapturePcmMediaType(extendedType))return 7;extended.Format.cbSize=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX);extended.Format.nChannels=6;extended.Format.nBlockAlign=12;extended.Format.nAvgBytesPerSec=576000;extended.dwChannelMask=KSAUDIO_SPEAKER_5POINT1;if(IsExactCapturePcmMediaType(extendedType))return 8;
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 9;
    CaptureGraph graph;if(FAILED(graph.Create())){CoUninitialize();return 9;}
    IBaseFilter* nullRenderer=nullptr;IPin* input=nullptr;
    if(FAILED(CoCreateInstance(CLSID_NullRenderer,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&nullRenderer)))){graph.Reset();CoUninitialize();return 6;}
    IEnumPins* pins=nullptr;if(SUCCEEDED(nullRenderer->EnumPins(&pins))&&pins){pins->Next(1,&input,nullptr);pins->Release();}
    if(!input){nullRenderer->Release();graph.Reset();CoUninitialize();return 7;}
    std::atomic<uint64_t> tracking{0};std::atomic<LONG> frames{0},buffers{0};std::atomic<UINT32> packetFrames{0},ringFrames{0};std::atomic<int64_t> interval{0};std::atomic<uint64_t> total{0},callbacks{0},captured{0},monitor{0},last{0},overruns{0},lastOverrun{0};
    PcmRingBuffer ring(64,ringFrames,overruns,lastOverrun);
    const HRESULT partial=branch.Connect(*graph.graph(),*input,{ring,{packetFrames,interval,total,callbacks,captured,monitor,last},tracking,nullptr,frames,buffers});
    if(SUCCEEDED(partial)){branch.Reset();input->Release();nullRenderer->Release();graph.Reset();CoUninitialize();return 8;}
    branch.Reset();branch.Reset();input->Release();nullRenderer->Release();graph.Reset();CoUninitialize();
    branch.DetachCallback();
    branch.ReleaseGraphReferences();
    branch.ReleaseCallback();
    branch.Reset();
    branch.Reset();
    return 0;
}
