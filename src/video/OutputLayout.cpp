#include "video/OutputLayout.h"

#include <algorithm>
#include <cmath>

VideoOutputLayout CalculatePixelPerfectLayout(int inputWidth, int inputHeight,
                                              UINT outputWidth, UINT outputHeight) {
    VideoOutputLayout result{{0, 0, static_cast<LONG>(outputWidth),
                              static_cast<LONG>(outputHeight)}, false};
    if (inputWidth <= 0 || inputHeight <= 0 || outputWidth == 0 || outputHeight == 0) {
        return result;
    }
    const int integerScale = std::min(static_cast<int>(outputWidth) / inputWidth,
                                      static_cast<int>(outputHeight) / inputHeight);
    LONG width = 0;
    LONG height = 0;
    if (integerScale >= 1) {
        width = static_cast<LONG>(inputWidth * integerScale);
        height = static_cast<LONG>(inputHeight * integerScale);
    } else {
        const double scale = std::min(static_cast<double>(outputWidth) / inputWidth,
                                      static_cast<double>(outputHeight) / inputHeight);
        width = std::max(1L, static_cast<LONG>(std::lround(inputWidth * scale)));
        height = std::max(1L, static_cast<LONG>(std::lround(inputHeight * scale)));
    }
    result.video.left = (static_cast<LONG>(outputWidth) - width) / 2;
    result.video.top = (static_cast<LONG>(outputHeight) - height) / 2;
    result.video.right = result.video.left + width;
    result.video.bottom = result.video.top + height;
    result.hasBorders = result.video.left != 0 || result.video.top != 0 ||
                        result.video.right != static_cast<LONG>(outputWidth) ||
                        result.video.bottom != static_cast<LONG>(outputHeight);
    return result;
}
