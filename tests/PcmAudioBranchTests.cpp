#include "capture/PcmAudioBranch.h"
#include "capture/CaptureGraph.h"
#include "capture/DirectShowTypes.h"
#include "audio/PcmRingBuffer.h"

#include <atomic>
#include <type_traits>

int wmain() {
    static_assert(!std::is_copy_constructible_v<PcmAudioBranch>);
    static_assert(!std::is_copy_assignable_v<PcmAudioBranch>);
    PcmAudioBranch branch;
    WAVEFORMATEX exact{}; exact.wFormatTag=WAVE_FORMAT_PCM; exact.nChannels=2; exact.nSamplesPerSec=48000; exact.wBitsPerSample=16; exact.nBlockAlign=4; exact.nAvgBytesPerSec=192000;
    if(!IsExactCapturePcmFormat(exact))return 1;
    auto wrongRate=exact;wrongRate.nSamplesPerSec=44100;wrongRate.nAvgBytesPerSec=176400;if(IsExactCapturePcmFormat(wrongRate))return 2;
    auto wrongChannels=exact;wrongChannels.nChannels=1;wrongChannels.nBlockAlign=2;wrongChannels.nAvgBytesPerSec=96000;if(IsExactCapturePcmFormat(wrongChannels))return 3;
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 4;
    CaptureGraph graph;if(FAILED(graph.Create())){CoUninitialize();return 5;}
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
