#pragma once
#include "app/AppTypes.h"
struct CaptureModePlan { bool connectVideo=true; bool connectAudio=true; bool createRenderer=true; };
CaptureModePlan PlanForRunMode(RunMode mode);
