#pragma once

#include "app/AppTypes.h"
#include "capture/DirectShowTypes.h"

#include <mfobjects.h>
#include <memory>

class CompressedDecoder {
public:
    CompressedDecoder();
    ~CompressedDecoder();
    CompressedDecoder(const CompressedDecoder&) = delete;
    CompressedDecoder& operator=(const CompressedDecoder&) = delete;

    HRESULT initialize(VideoPixelFormat inputFormat, int width, int height,
                       int fps, const AM_MEDIA_TYPE* captureType);
    HRESULT decode(IMediaSample* sample, IMFMediaBuffer** output);
    LONG stride() const;
    void reset();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
