#include "capture/CaptureModePolicy.h"
int wmain(){auto v=PlanForRunMode(RunMode::VideoAndAudio),a=PlanForRunMode(RunMode::AudioOnly);return v.connectVideo&&v.connectAudio&&v.createRenderer&&!a.connectVideo&&a.connectAudio&&!a.createRenderer?0:1;}
