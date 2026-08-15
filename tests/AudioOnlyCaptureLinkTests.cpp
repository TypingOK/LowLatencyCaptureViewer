#include "capture/AudioOnlyCaptureGraph.h"
#include "capture/CaptureModePolicy.h"

int wmain() {
    const auto plan = PlanForRunMode(RunMode::AudioOnly);
    if (plan.connectVideo || !plan.connectAudio || plan.createRenderer) return 1;
    std::wstring captureName = L"stale video device";
    std::wstring audioName;
    AssignAudioOnlyCaptureNames(true, L"Line In", captureName, audioName);
    if (!captureName.empty() || audioName != L"Line In") return 2;
    AssignAudioOnlyCaptureNames(false, L"GC515", captureName, audioName);
    return captureName == L"GC515" && audioName == L"GC515" ? 0 : 3;
}
