#pragma once

#include <windows.h>

struct VideoOutputLayout {
    RECT video{};
    bool hasBorders = false;
};

VideoOutputLayout CalculatePixelPerfectLayout(int inputWidth, int inputHeight,
                                              UINT outputWidth, UINT outputHeight);
