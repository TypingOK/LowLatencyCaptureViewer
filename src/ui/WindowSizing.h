#pragma once

#include "app/AppTypes.h"
#include "config/AppSettings.h"

SIZE CalculateClientPixels(const AppSettings& settings,
                           const VideoPresetInfo& video,
                           SIZE monitorPixels,
                           int fallbackScalePpm);
SIZE OuterSizeForClientPixels(int clientWidth, int clientHeight,
                              DWORD style, DWORD exStyle, UINT dpi);
