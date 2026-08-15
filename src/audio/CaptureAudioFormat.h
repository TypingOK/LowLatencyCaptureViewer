#pragma once

#include "capture/DirectShowTypes.h"

#include <cstdint>
#include <string>

enum class CaptureAudioEncoding { PcmInteger, Float };
enum class CaptureAudioPath { Direct, Convert };
enum class CaptureAudioFormatRejection {
    None,
    NotAudio,
    Malformed,
    SampleRate,
    Channels,
    Encoding,
    Bits,
};

struct CaptureAudioFormat {
    CaptureAudioEncoding encoding = CaptureAudioEncoding::PcmInteger;
    CaptureAudioPath path = CaptureAudioPath::Convert;
    uint16_t bitsPerSample = 0;
    uint16_t validBitsPerSample = 0;
    uint16_t channels = 0;
    uint16_t blockAlign = 0;
};

struct CaptureAudioFormatResult {
    bool supported = false;
    CaptureAudioFormat format{};
    CaptureAudioFormatRejection reason = CaptureAudioFormatRejection::Malformed;
};

CaptureAudioFormatResult
ClassifyCaptureAudioMediaType(const AM_MEDIA_TYPE& type) noexcept;
std::wstring DescribeCaptureAudioFormat(const CaptureAudioFormat& format,
                                        bool includeRecommendation = true);
std::wstring DescribeCaptureAudioFormatRejection(
    CaptureAudioFormatRejection reason);
