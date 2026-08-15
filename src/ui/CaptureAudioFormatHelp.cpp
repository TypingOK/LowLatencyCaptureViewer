#include "ui/CaptureAudioFormatHelp.h"

#include <string>

bool IsEnglishUi();

void ShowCaptureAudioFormatHelp(HWND owner) {
    const bool english = IsEnglishUi();
    const std::wstring title = english ? L"Capture audio format help"
                                       : L"캡처 오디오 형식 도움말";
    const std::wstring text = english
        ? L"Recommended: 48 kHz / 16-bit / stereo PCM. This is the lowest-latency path because it reaches the playback ring without conversion.\n\n"
          L"Compatible: 48 kHz mono or stereo 24/32-bit PCM and 32-bit float. These are converted directly while writing the existing playback ring. No extra queue or intentional delay is added, but conversion has a small CPU cost.\n\n"
          L"Not supported yet: 44.1 kHz and other sample rates. They require resampling, which can add latency and may reduce audio quality. Compressed audio is also unsupported.\n\n"
          L"If the selected input does not expose a supported 48 kHz uncompressed format, the app still lets you try to start but warns that audio may fail or be unusable."
        : L"권장: 48 kHz / 16-bit / stereo PCM입니다. 변환 없이 재생 링 버퍼로 바로 전달되므로 가장 낮은 지연 경로입니다.\n\n"
          L"호환: 48 kHz mono/stereo 24/32-bit PCM 및 32-bit float를 지원합니다. 기존 재생 링 버퍼에 기록하면서 즉시 변환하므로 추가 큐나 의도적인 지연은 만들지 않지만, 소량의 CPU 연산이 추가됩니다.\n\n"
          L"현재 미지원: 44.1 kHz를 포함한 다른 샘플레이트는 리샘플링이 필요합니다. 리샘플링은 지연을 늘리거나 음질에 영향을 줄 수 있어 추후 지원합니다. 압축 오디오도 지원하지 않습니다.\n\n"
          L"선택한 입력이 지원되는 48 kHz 비압축 형식을 제공하지 않아도 시작은 시도할 수 있지만, 소리가 정상적으로 나오지 않을 수 있다는 경고를 표시합니다.";
    MessageBoxW(owner, text.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
}
