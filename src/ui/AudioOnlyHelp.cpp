#include "ui/AudioOnlyHelp.h"
#include <string>

bool ShowAudioOnlyHelp(HINSTANCE, HWND owner, int currentVersion,
                       int& versionSeen, AudioOnlyHelpInvocation invocation) {
    const bool allowSuppression=invocation==AudioOnlyHelpInvocation::FirstRun;
    std::wstring text =
        L"영상 + 오디오는 프리뷰와 오디오를 함께 실행합니다.\n"
        L"오디오 전용은 영상 프리뷰를 만들지 않지만 오디오 지연 감소를 "
        L"보장하지 않습니다.\n\n"
        L"Tab 진단의 앱 내부 추정 지연에는 캡처보드, ADC, DAC, 스피커 내부 "
        L"지연이 포함되지 않습니다.\n\n"
        L"PCM 10 ms는 장치에 따라 underrun이 발생할 수 있습니다. Shared와 "
        L"Exclusive 중 더 빠르고 안정적인 방식은 출력 장치에 따라 다릅니다.\n\n"
        L"100%를 넘는 전체 또는 채널별 증폭은 클리핑을 일으킬 수 있습니다.";
    if(allowSuppression)text+=L"\n\n이 도움말을 현재 버전에서 다시 표시하지 않으려면 예를 누르세요.";
    const int answer=MessageBoxW(owner,text.c_str(),L"실행 모드 도움말",(allowSuppression?MB_YESNO:MB_OK)|MB_ICONINFORMATION);
    if(allowSuppression&&answer==IDYES)versionSeen=currentVersion;
    return answer != IDCANCEL;
}
