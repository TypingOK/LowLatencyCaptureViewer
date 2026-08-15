#pragma once

#include <dshow.h>

class CaptureGraph {
public:
    CaptureGraph() = default;
    ~CaptureGraph();
    CaptureGraph(const CaptureGraph&) = delete;
    CaptureGraph& operator=(const CaptureGraph&) = delete;

    HRESULT Create();
    void Reset();
    IGraphBuilder* graph() const { return graph_; }
    IMediaControl* control() const { return control_; }
    IMediaFilter* mediaFilter() const { return mediaFilter_; }

private:
    IGraphBuilder* graph_ = nullptr;
    IMediaControl* control_ = nullptr;
    IMediaFilter* mediaFilter_ = nullptr;
};
