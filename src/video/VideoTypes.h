#pragma once

#include "app/AppTypes.h"
#include "capture/DirectShowTypes.h"

#include <d3d11.h>
#include <mfapi.h>

inline const wchar_t* PixelFormatName(VideoPixelFormat format) {
    switch (format) {
    case VideoPixelFormat::Mjpeg: return L"MJPEG";
    case VideoPixelFormat::H264: return L"H.264";
    case VideoPixelFormat::Mpeg4: return L"MPEG-4";
    case VideoPixelFormat::Yuy2: return L"YUY2";
    case VideoPixelFormat::Nv12: return L"NV12";
    default: return L"Auto";
    }
}

inline const GUID& PixelFormatSubtype(VideoPixelFormat format) {
    switch (format) {
    case VideoPixelFormat::Mjpeg: return MEDIASUBTYPE_MJPG;
    case VideoPixelFormat::H264: return MEDIASUBTYPE_H264;
    case VideoPixelFormat::Mpeg4: return MFVideoFormat_MP4V;
    case VideoPixelFormat::Yuy2: return MEDIASUBTYPE_YUY2;
    default: return MEDIASUBTYPE_NV12;
    }
}

inline bool IsCompressedVideoFormat(VideoPixelFormat format) {
    return format == VideoPixelFormat::Mjpeg ||
           format == VideoPixelFormat::H264 ||
           format == VideoPixelFormat::Mpeg4;
}

inline VideoPixelFormat VideoPixelFormatFromSubtype(const GUID& subtype) {
    if (subtype == MEDIASUBTYPE_NV12) return VideoPixelFormat::Nv12;
    if (subtype == MEDIASUBTYPE_YUY2) return VideoPixelFormat::Yuy2;
    if (subtype == MEDIASUBTYPE_MJPG || subtype == MFVideoFormat_MJPG) {
        return VideoPixelFormat::Mjpeg;
    }
    if (subtype == MEDIASUBTYPE_H264 || subtype == kMediaSubtypeAvc1 ||
        subtype == MFVideoFormat_H264) {
        return VideoPixelFormat::H264;
    }
    if (subtype == MFVideoFormat_MP4V) return VideoPixelFormat::Mpeg4;
    return VideoPixelFormat::Auto;
}

inline DXGI_FORMAT PixelFormatDxgi(VideoPixelFormat format) {
    return format == VideoPixelFormat::Yuy2 ? DXGI_FORMAT_YUY2
                                            : DXGI_FORMAT_NV12;
}
