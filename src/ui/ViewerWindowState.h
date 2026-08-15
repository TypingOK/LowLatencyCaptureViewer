#pragma once

#include <windows.h>

enum class HorizontalSnapEdge { None, Left, Right };
enum class VerticalSnapEdge { None, Top, Bottom };

struct WindowSnapState {
    HorizontalSnapEdge horizontal = HorizontalSnapEdge::None;
    VerticalSnapEdge vertical = VerticalSnapEdge::None;
    int horizontalCursorAnchor = 0;
    int verticalCursorAnchor = 0;
    int horizontalSnapCoordinate = 0;
    int verticalSnapCoordinate = 0;
    bool suppressHorizontal = false;
    bool suppressVertical = false;
};

struct ViewerWindowState {
    bool fullscreen = false;
    bool autoFullscreen = false;
    WINDOWPLACEMENT previousPlacement{sizeof(WINDOWPLACEMENT)};
    LONG_PTR previousStyle = 0;
    RECT lastWindowedRect{};
    bool hasLastWindowedRect = false;
    bool windowPositionPersisted = false;
    HMONITOR relativeMoveMonitor = nullptr;
    bool manualResizeInProgress = false;
    WindowSnapState snap{};
};
