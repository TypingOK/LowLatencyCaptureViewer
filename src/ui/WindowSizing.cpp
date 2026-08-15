#include "ui/WindowSizing.h"

#include <algorithm>

SIZE CalculateClientPixels(const AppSettings& settings,
                           const VideoPresetInfo& video,
                           SIZE monitorPixels,
                           int fallbackScalePpm) {
    if (!settings.relativeWindowSize) {
        return settings.pixelPerfect
                   ? SIZE{video.width, video.height}
                   : SIZE{1280, 720};
    }

    if (monitorPixels.cx <= 0 || monitorPixels.cy <= 0) {
        return SIZE{video.width, video.height};
    }
    int scale = settings.relativeWindowScalePpm;
    if (scale <= 0) scale = fallbackScalePpm;
    if (scale <= 0) scale = kRelativeScaleUnit;
    const int maximumWidth = (std::max)(320,
        MulDiv(monitorPixels.cx, scale, kRelativeScaleUnit));
    const int maximumHeight = (std::max)(180,
        MulDiv(monitorPixels.cy, scale, kRelativeScaleUnit));
    int clientWidth = maximumWidth;
    int clientHeight = MulDiv(clientWidth, video.height, video.width);
    if (clientHeight > maximumHeight) {
        clientHeight = maximumHeight;
        clientWidth = MulDiv(clientHeight, video.width, video.height);
    }
    return SIZE{(std::max)(1, clientWidth), (std::max)(1, clientHeight)};
}

SIZE OuterSizeForClientPixels(int clientWidth, int clientHeight,
                              DWORD style, DWORD exStyle, UINT dpi) {
    RECT rect{0, 0, clientWidth, clientHeight};
    if (!AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi)) {
        AdjustWindowRectEx(&rect, style, FALSE, exStyle);
    }
    return SIZE{rect.right - rect.left, rect.bottom - rect.top};
}
