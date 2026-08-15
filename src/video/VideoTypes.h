#pragma once

#include "app/AppTypes.h"
#include "capture/DirectShowTypes.h"

#include <d3d11.h>
#include <mfapi.h>

inline const wchar_t* PixelFormatName(VideoPixelFormat format) {
    switch (format) {
    case VideoPixelFormat::Mjpeg: return L"MJPEG";
    case VideoPixelFormat::Yuy2: return L"YUY2";
    case VideoPixelFormat::Nv12: return L"NV12";
    default: return L"Auto";
    }
}

inline const GUID& PixelFormatSubtype(VideoPixelFormat format) {
    switch (format) {
    case VideoPixelFormat::Mjpeg: return MEDIASUBTYPE_MJPG;
    case VideoPixelFormat::Yuy2: return MEDIASUBTYPE_YUY2;
    default: return MEDIASUBTYPE_NV12;
    }
}

inline bool IsCompressedVideoFormat(VideoPixelFormat format) {
    return format == VideoPixelFormat::Mjpeg;
}

inline VideoPixelFormat VideoPixelFormatFromSubtype(const GUID& subtype) {
    if (subtype == MEDIASUBTYPE_NV12) return VideoPixelFormat::Nv12;
    if (subtype == MEDIASUBTYPE_YUY2) return VideoPixelFormat::Yuy2;
    if (subtype == MEDIASUBTYPE_MJPG || subtype == MFVideoFormat_MJPG) {
        return VideoPixelFormat::Mjpeg;
    }
    return VideoPixelFormat::Auto;
}

inline DXGI_FORMAT PixelFormatDxgi(VideoPixelFormat format) {
    return format == VideoPixelFormat::Yuy2 ? DXGI_FORMAT_YUY2
                                            : DXGI_FORMAT_NV12;
}
