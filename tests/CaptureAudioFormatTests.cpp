#include "audio/CaptureAudioFormat.h"

#include <ks.h>
#include <ksmedia.h>

#include <cstdio>
#include <cstdlib>

namespace {

constexpr WORD kWaveFormatIeeeFloat = 0x0003;

void Require(bool condition, const char* expression) {
    if (!condition) {
        std::fprintf(stderr, "Requirement failed: %s\n", expression);
        std::abort();
    }
}

#define REQUIRE(expression) Require((expression), #expression)

AM_MEDIA_TYPE MakeLegacy(WORD tag, const GUID& subtype, WORD bits,
                         WORD channels, DWORD sampleRate,
                         WAVEFORMATEX& wave) {
    wave = {};
    wave.wFormatTag = tag;
    wave.nChannels = channels;
    wave.nSamplesPerSec = sampleRate;
    wave.wBitsPerSample = bits;
    wave.nBlockAlign = static_cast<WORD>(channels * ((bits + 7) / 8));
    wave.nAvgBytesPerSec = wave.nSamplesPerSec * wave.nBlockAlign;
    AM_MEDIA_TYPE type{};
    type.majortype = MEDIATYPE_Audio;
    type.subtype = subtype;
    type.formattype = FORMAT_WaveFormatEx;
    type.cbFormat = sizeof(wave);
    type.pbFormat = reinterpret_cast<BYTE*>(&wave);
    return type;
}

}  // namespace

int wmain() {
    WAVEFORMATEX pcm16{};
    const auto direct = MakeLegacy(WAVE_FORMAT_PCM, MEDIASUBTYPE_PCM, 16, 2,
                                   48000, pcm16);
    const auto directResult = ClassifyCaptureAudioMediaType(direct);
    REQUIRE(directResult.supported);
    REQUIRE(directResult.format.path == CaptureAudioPath::Direct);

    WAVEFORMATEX pcm24{};
    const auto compatible = MakeLegacy(WAVE_FORMAT_PCM, MEDIASUBTYPE_PCM, 24,
                                       2, 48000, pcm24);
    const auto compatibleResult = ClassifyCaptureAudioMediaType(compatible);
    REQUIRE(compatibleResult.supported);
    REQUIRE(compatibleResult.format.path == CaptureAudioPath::Convert);
    REQUIRE(compatibleResult.format.bitsPerSample == 24);

    WAVEFORMATEX floatMono{};
    const auto floatResult = ClassifyCaptureAudioMediaType(
        MakeLegacy(kWaveFormatIeeeFloat, MEDIASUBTYPE_IEEE_FLOAT, 32, 1,
                   48000, floatMono));
    REQUIRE(floatResult.supported);
    REQUIRE(floatResult.format.encoding == CaptureAudioEncoding::Float);
    REQUIRE(floatResult.format.channels == 1);

    WAVEFORMATEXTENSIBLE extensible{};
    extensible.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    extensible.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    extensible.Format.nChannels = 2;
    extensible.Format.nSamplesPerSec = 48000;
    extensible.Format.wBitsPerSample = 32;
    extensible.Format.nBlockAlign = 8;
    extensible.Format.nAvgBytesPerSec = 384000;
    extensible.Samples.wValidBitsPerSample = 24;
    extensible.dwChannelMask = KSAUDIO_SPEAKER_STEREO;
    extensible.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    AM_MEDIA_TYPE extensibleType{};
    extensibleType.majortype = MEDIATYPE_Audio;
    extensibleType.subtype = MEDIASUBTYPE_PCM;
    extensibleType.formattype = FORMAT_WaveFormatEx;
    extensibleType.cbFormat = sizeof(extensible);
    extensibleType.pbFormat = reinterpret_cast<BYTE*>(&extensible);
    const auto extensibleResult = ClassifyCaptureAudioMediaType(extensibleType);
    REQUIRE(extensibleResult.supported);
    REQUIRE(extensibleResult.format.validBitsPerSample == 24);

    extensible.dwChannelMask = KSAUDIO_SPEAKER_MONO;
    const auto mismatchedStereoMask =
        ClassifyCaptureAudioMediaType(extensibleType);
    REQUIRE(!mismatchedStereoMask.supported);
    REQUIRE(mismatchedStereoMask.reason == CaptureAudioFormatRejection::Channels);
    extensible.dwChannelMask = KSAUDIO_SPEAKER_STEREO;

    extensible.Format.nChannels = 1;
    extensible.Format.nBlockAlign = 4;
    extensible.Format.nAvgBytesPerSec = 192000;
    extensible.dwChannelMask = KSAUDIO_SPEAKER_STEREO;
    const auto mismatchedMonoMask =
        ClassifyCaptureAudioMediaType(extensibleType);
    REQUIRE(!mismatchedMonoMask.supported);
    REQUIRE(mismatchedMonoMask.reason == CaptureAudioFormatRejection::Channels);

    extensible.Format.nChannels = 2;
    extensible.Format.nBlockAlign = 8;
    extensible.Format.nAvgBytesPerSec = 384000;
    extensible.Samples.wValidBitsPerSample = 32;
    extensible.dwChannelMask = KSAUDIO_SPEAKER_STEREO;
    extensible.SubFormat = MEDIASUBTYPE_IEEE_FLOAT;
    extensibleType.subtype = MEDIASUBTYPE_IEEE_FLOAT;
    const auto extensibleFloatResult =
        ClassifyCaptureAudioMediaType(extensibleType);
    REQUIRE(extensibleFloatResult.supported);
    REQUIRE(extensibleFloatResult.format.encoding == CaptureAudioEncoding::Float);

    extensibleType.subtype = MEDIASUBTYPE_PCM;
    extensible.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    extensible.Format.nBlockAlign = 6;
    const auto malformedExtensible =
        ClassifyCaptureAudioMediaType(extensibleType);
    REQUIRE(!malformedExtensible.supported);
    REQUIRE(malformedExtensible.reason == CaptureAudioFormatRejection::Malformed);

    WAVEFORMATEX rate441{};
    const auto rateResult = ClassifyCaptureAudioMediaType(
        MakeLegacy(WAVE_FORMAT_PCM, MEDIASUBTYPE_PCM, 16, 2, 44100, rate441));
    REQUIRE(!rateResult.supported);
    REQUIRE(rateResult.reason == CaptureAudioFormatRejection::SampleRate);

    WAVEFORMATEX surround{};
    const auto surroundResult = ClassifyCaptureAudioMediaType(
        MakeLegacy(WAVE_FORMAT_PCM, MEDIASUBTYPE_PCM, 16, 6, 48000, surround));
    REQUIRE(!surroundResult.supported);
    REQUIRE(surroundResult.reason == CaptureAudioFormatRejection::Channels);
    return 0;
}
