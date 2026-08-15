#include "capture/AudioOnlyCaptureGraph.h"
#include "capture/CaptureModePolicy.h"
int wmain() { const auto plan = PlanForRunMode(RunMode::AudioOnly); return !plan.connectVideo && plan.connectAudio && !plan.createRenderer ? 0 : 1; }
