#include "audio/CaptureAudioFormat.h"

#include "app/AppTypes.h"

#include <ks.h>
#include <ksmedia.h>

namespace {

constexpr WORD kWaveFormatIeeeFloat = 0x0003;

bool IsSupportedPcmBits(WORD bits) noexcept {
    return bits == 16 || bits == 24 || bits == 32;
}

CaptureAudioFormatResult Reject(CaptureAudioFormatRejection reason) noexcept {
    CaptureAudioFormatResult result{};
    result.reason = reason;
    return result;
}

}  // namespace

CaptureAudioFormatResult
ClassifyCaptureAudioMediaType(const AM_MEDIA_TYPE& type) noexcept {
    if (type.majortype != MEDIATYPE_Audio ||
        type.formattype != FORMAT_WaveFormatEx || !type.pbFormat ||
        type.cbFormat < sizeof(WAVEFORMATEX)) {
        return Reject(CaptureAudioFormatRejection::NotAudio);
    }

    const auto& wave = *reinterpret_cast<const WAVEFORMATEX*>(type.pbFormat);
    if (wave.nSamplesPerSec != kSampleRate) {
        return Reject(CaptureAudioFormatRejection::SampleRate);
    }
    if (wave.nChannels != 1 && wave.nChannels != 2) {
        return Reject(CaptureAudioFormatRejection::Channels);
    }
    if (wave.wBitsPerSample == 0 || wave.nBlockAlign !=
            wave.nChannels * ((wave.wBitsPerSample + 7) / 8) ||
        wave.nAvgBytesPerSec != wave.nSamplesPerSec * wave.nBlockAlign) {
        return Reject(CaptureAudioFormatRejection::Malformed);
    }

    CaptureAudioEncoding encoding{};
    WORD validBits = wave.wBitsPerSample;
    if (wave.wFormatTag == WAVE_FORMAT_PCM && type.subtype == MEDIASUBTYPE_PCM) {
        encoding = CaptureAudioEncoding::PcmInteger;
    } else if (wave.wFormatTag == kWaveFormatIeeeFloat &&
               type.subtype == MEDIASUBTYPE_IEEE_FLOAT) {
        encoding = CaptureAudioEncoding::Float;
    } else if (wave.wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
               wave.cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX) &&
               type.cbFormat >= sizeof(WAVEFORMATEXTENSIBLE)) {
        const auto& extensible =
            *reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(type.pbFormat);
        if (extensible.SubFormat == KSDATAFORMAT_SUBTYPE_PCM &&
            type.subtype == MEDIASUBTYPE_PCM) {
            encoding = CaptureAudioEncoding::PcmInteger;
        } else if (extensible.SubFormat == MEDIASUBTYPE_IEEE_FLOAT &&
                   type.subtype == MEDIASUBTYPE_IEEE_FLOAT) {
            encoding = CaptureAudioEncoding::Float;
        } else {
            return Reject(CaptureAudioFormatRejection::Encoding);
        }
        if (extensible.dwChannelMask != 0) {
            const DWORD expectedMask = wave.nChannels == 1
                                           ? KSAUDIO_SPEAKER_MONO
                                           : KSAUDIO_SPEAKER_STEREO;
            if (extensible.dwChannelMask != expectedMask) {
                return Reject(CaptureAudioFormatRejection::Channels);
            }
        }
        validBits = extensible.Samples.wValidBitsPerSample;
    } else {
        return Reject(CaptureAudioFormatRejection::Encoding);
    }

    if ((encoding == CaptureAudioEncoding::PcmInteger &&
         (!IsSupportedPcmBits(wave.wBitsPerSample) ||
          !IsSupportedPcmBits(validBits) || validBits > wave.wBitsPerSample)) ||
        (encoding == CaptureAudioEncoding::Float &&
         (wave.wBitsPerSample != 32 || validBits != 32))) {
        return Reject(CaptureAudioFormatRejection::Bits);
    }

    CaptureAudioFormatResult result{};
    result.supported = true;
    result.reason = CaptureAudioFormatRejection::None;
    result.format = {encoding,
                     encoding == CaptureAudioEncoding::PcmInteger &&
                             wave.wBitsPerSample == 16 && wave.nChannels == 2
                         ? CaptureAudioPath::Direct
                         : CaptureAudioPath::Convert,
                     wave.wBitsPerSample, validBits, wave.nChannels,
                     wave.nBlockAlign};
    return result;
}

std::wstring DescribeCaptureAudioFormat(const CaptureAudioFormat& format,
                                        bool includeRecommendation) {
    const wchar_t* encoding = format.encoding == CaptureAudioEncoding::Float
                                  ? L"32-bit float"
                                  : L"PCM";
    std::wstring result = L"48 kHz / ";
    if (format.encoding == CaptureAudioEncoding::PcmInteger) {
        result += std::to_wstring(format.validBitsPerSample);
        result += L"-bit PCM";
        if (format.validBitsPerSample != format.bitsPerSample) {
            result += L" (" + std::to_wstring(format.bitsPerSample) +
                      L"-bit container)";
        }
    } else {
        result += encoding;
    }
    result += format.channels == 1 ? L" / mono" : L" / stereo";
    if (includeRecommendation) {
        result += format.path == CaptureAudioPath::Direct
                      ? L" · direct (recommended)"
                      : L" · compatible conversion";
    }
    return result;
}

std::wstring DescribeCaptureAudioFormatRejection(
    CaptureAudioFormatRejection reason) {
    switch (reason) {
    case CaptureAudioFormatRejection::SampleRate:
        return L"44.1 kHz and other sample rates are not supported yet";
    case CaptureAudioFormatRejection::Channels:
        return L"Only mono or stereo input is supported";
    case CaptureAudioFormatRejection::Encoding:
        return L"Only uncompressed PCM or 32-bit float input is supported";
    case CaptureAudioFormatRejection::Bits:
        return L"Supported formats are 16/24/32-bit PCM or 32-bit float";
    case CaptureAudioFormatRejection::Malformed:
        return L"The device reported an invalid audio format";
    case CaptureAudioFormatRejection::NotAudio:
        return L"The selected pin is not an audio input";
    case CaptureAudioFormatRejection::None:
        break;
    }
    return L"Unsupported capture audio format";
}
