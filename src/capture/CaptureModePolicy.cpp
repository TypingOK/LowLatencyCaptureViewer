#include "capture/CaptureModePolicy.h"
CaptureModePlan PlanForRunMode(RunMode mode){return mode==RunMode::AudioOnly?CaptureModePlan{false,true,false}:CaptureModePlan{};}
