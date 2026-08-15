#include "capture/CaptureGraph.h"

namespace {
template<class T>
void SafeRelease(T*& value) {
    if (value) { value->Release(); value = nullptr; }
}
}

CaptureGraph::~CaptureGraph() { Reset(); }

HRESULT CaptureGraph::Create() {
    Reset();
    HRESULT hr = CoCreateInstance(CLSID_FilterGraph, nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&graph_));
    if (FAILED(hr)) return hr;
    hr = graph_->QueryInterface(IID_PPV_ARGS(&control_));
    if (FAILED(hr)) {
        Reset();
        return hr;
    }
    graph_->QueryInterface(IID_PPV_ARGS(&mediaFilter_));
    if (mediaFilter_) mediaFilter_->SetSyncSource(nullptr);
    return S_OK;
}

void CaptureGraph::Reset() {
    SafeRelease(mediaFilter_);
    SafeRelease(control_);
    SafeRelease(graph_);
}
